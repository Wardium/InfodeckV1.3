#include "ObdBle.h"
#include "Storage.h"
#include "Hardware.h"
#include "PowerModes.h"
#include "SimMode.h"
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEClient.h>

ObdData obd;

static const char* BLE_SVC_UUID_1 = "000018f0-0000-1000-8000-00805f9b34fb";
static const char* BLE_RX_UUID_1  = "00002af0-0000-1000-8000-00805f9b34fb";
static const char* BLE_TX_UUID_1  = "00002af1-0000-1000-8000-00805f9b34fb";
static const char* BLE_SVC_UUID_2 = "e7810a71-73ae-499d-8c15-faa9aef0c3f2";
static const char* BLE_RW_UUID_2  = "bef8d6c9-9c21-4c9e-b632-bd58c1009f9f";

static const int ECON_BINS = 100;
static float    econDistBins[ECON_BINS] = {0};
static float    econFuelBins[ECON_BINS] = {0};
static int      econBinIdx              = 0;
static float    econTotalDistSaved      = 0.0f;
static uint32_t lastFuelIntegrateMs     = 0;

static bool                     bleStackInited   = false;
static BLEClient*               pBleClient       = nullptr;
static BLERemoteCharacteristic* pBleTxChar       = nullptr;
static BLERemoteCharacteristic* pBleRxChar       = nullptr;
static BLEAdvertisedDevice*     targetBleDevice  = nullptr;
static bool                     bleDoConnect     = false;
static bool                     bleScanning      = false;
static String                   bleRxBuffer      = "";
static bool                     bleRespReady     = false;
static uint32_t                 lastBleAttemptMs = 0;
static uint32_t                 lastObdPollMs    = 0;
static uint8_t                  obdInitStep      = 0;
static uint8_t                  obdPollStep      = 0;
static bool                     obdWaitingResp   = false;
static uint32_t                 obdCmdSentMs     = 0;

static void bleNotifyCallback(BLERemoteCharacteristic* pChar, uint8_t* pData, size_t length, bool isNotify) {
  (void)pChar; (void)isNotify;
  for (size_t i = 0; i < length; i++) {
    char c = (char)pData[i];
    if (c == '>') bleRespReady = true;
    else if (c != '\r' && c != '\n') bleRxBuffer += c;
  }
}

class BleScanCB : public BLEAdvertisedDeviceCallbacks {
  void onResult(BLEAdvertisedDevice advertisedDevice) {
    String devName = String(advertisedDevice.getName().c_str());
    if (devName.length() > 0) {
      LOGF("BLE", "Saw device: '%s' (%s)", devName.c_str(), advertisedDevice.getAddress().toString().c_str());
    }
    if (devName.equalsIgnoreCase(cfg.bleName)) {
      LOGF("BLE", "MATCH FOUND: '%s' — stopping scan", devName.c_str());
      BLEDevice::getScan()->stop();
      if (targetBleDevice) delete targetBleDevice;
      targetBleDevice = new BLEAdvertisedDevice(advertisedDevice);
      bleDoConnect = true;
      bleScanning = false;
    }
  }
};

class BleClientCB : public BLEClientCallbacks {
  void onConnect(BLEClient* pclient) {
    (void)pclient;
    obd.bleConnected = true;
    LOGF("BLE", "Connected to OBD-II adapter");
  }
  void onDisconnect(BLEClient* pclient) {
    (void)pclient;
    obd.bleConnected       = false;
    obd.elmInitialized     = false;
    obd.updateHz           = 0.0f;
    obd.lastRespIntervalMs = 0;
    obdWaitingResp         = false;
    LOGF("BLE", "Disconnected from OBD-II adapter");
  }
};

static BleScanCB   bleScanCallbackObj;
static BleClientCB bleClientCallbackObj;

void bleInitStack() {
  if (!bleStackInited) {
    LOGF("BLE", "Initializing BLE stack...");
    BLEDevice::init("TruckInfoDeck");
    bleStackInited = true;
  }
  lastBleAttemptMs = 0;
}

void bleStopAndFree() {
  if (pBleClient && pBleClient->isConnected()) {
    LOGF("BLE", "Disconnecting BLE client...");
    pBleClient->disconnect();
  }
  obd.bleConnected       = false;
  obd.elmInitialized     = false;
  obd.lastUpdateMs       = 0;
  obd.updateHz           = 0.0f;
  obd.lastRespIntervalMs = 0;
  bleDoConnect           = false;
  bleScanning            = false;
  obdWaitingResp         = false;
}

bool obdHasSignal() {
  if (sim.enabled) {
    return sim.obdSignal || (sim.obdConnected && (sim.rpm > 10.0f || sim.speedKmh > 0.5f));
  }
  return obd.bleConnected && obd.lastUpdateMs != 0 && !hasElapsed(obd.lastUpdateMs, 4000);
}

bool isBleBusyForWifiScan() {
  return bleScanning || bleDoConnect || obdWaitingResp;
}

static bool bleConnectToVlink() {
  if (!targetBleDevice) return false;
  LOGF("BLE", "Connecting to %s...", targetBleDevice->getAddress().toString().c_str());
  if (!pBleClient) {
    pBleClient = BLEDevice::createClient();
    pBleClient->setClientCallbacks(&bleClientCallbackObj);
  }
  if (!pBleClient->connect(targetBleDevice)) {
    LOGF("BLE", "Connect FAILED");
    return false;
  }

  BLERemoteService* svc = pBleClient->getService(BLE_SVC_UUID_1);
  if (svc) {
    LOGF("BLE", "Using GATT Profile 1 (18F0)");
    pBleRxChar = svc->getCharacteristic(BLE_RX_UUID_1);
    pBleTxChar = svc->getCharacteristic(BLE_TX_UUID_1);
  } else {
    svc = pBleClient->getService(BLE_SVC_UUID_2);
    if (svc) {
      LOGF("BLE", "Using GATT Profile 2 (E7810A71)");
      pBleRxChar = svc->getCharacteristic(BLE_RW_UUID_2);
      pBleTxChar = pBleRxChar;
    }
  }

  if (!pBleRxChar || !pBleTxChar) {
    LOGF("BLE", "GATT characteristics NOT found! Disconnecting.");
    pBleClient->disconnect();
    return false;
  }
  if (pBleRxChar->canNotify()) {
    pBleRxChar->registerForNotify(bleNotifyCallback);
  }

  obd.bleConnected   = true;
  obd.elmInitialized = false;
  obdInitStep        = 0;
  obdWaitingResp     = false;
  return true;
}

static void obdSendCmd(const String &cmd) {
  if (!obd.bleConnected || !pBleTxChar) return;
  bleRxBuffer  = "";
  bleRespReady = false;
  String full  = cmd + "\r";
  pBleTxChar->writeValue((uint8_t*)full.c_str(), full.length(), false);
  obdWaitingResp = true;
  obdCmdSentMs   = millis();
}

static int parseHexByte(const String &s, int idx) {
  if (idx + 2 > (int)s.length()) return -1;
  char tmp[3] = {s[idx], s[idx + 1], '\0'};
  return (int)strtol(tmp, nullptr, 16);
}

static void parseObdResponse(const String &raw) {
  String s = raw;
  s.replace(" ", "");
  s.toUpperCase();
  int pos = s.indexOf("41");
  if (pos < 0 || pos + 6 > (int)s.length()) return;

  int pid = parseHexByte(s, pos + 2);
  int A   = parseHexByte(s, pos + 4);
  int B   = parseHexByte(s, pos + 6);
  if (pid < 0 || A < 0) return;

  uint32_t now = millis();
  if (obd.lastUpdateMs != 0) {
    uint32_t dt = now - obd.lastUpdateMs;
    if (dt > 0 && dt < 10000) {
      obd.lastRespIntervalMs = dt;
      float instHz = 1000.0f / (float)dt;
      obd.updateHz = (obd.updateHz <= 0.01f) ? instHz : (obd.updateHz * 0.7f + instHz * 0.3f);
    }
  }
  obd.lastUpdateMs = now;
  obd.respCount++;

  switch (pid) {
    case 0x0C: if (B >= 0) obd.rpm = ((A * 256.0f) + B) / 4.0f; break;      // Engine RPM
    case 0x0D: obd.speedKmh = (float)A; break;                              // Speed (km/h)
    case 0x10: if (B >= 0) obd.mafGs = ((A * 256.0f) + B) / 100.0f; break;  // MAF (g/s)
    case 0x2F: obd.fuelPct = (A * 100.0f) / 255.0f; break;                  // Fuel Level (%)
    case 0x0E: obd.timingAdvDeg = (A / 2.0f) - 64.0f; break;                // Ignition Timing Advance (° BTDC)
    case 0x04: obd.loadPct = (A * 100.0f) / 255.0f; break;                  // Engine Load (%)
  }
}

static void applySimulatedObd() {
  obd.bleConnected   = sim.obdConnected;
  obd.elmInitialized = sim.obdConnected;
  if (!sim.obdConnected) {
    obd.updateHz           = 0.0f;
    obd.lastRespIntervalMs = 0;
    return;
  }

  obd.rpm          = sim.engineRunning ? sim.rpm : 0.0f;
  obd.speedKmh     = sim.speedKmh;
  obd.fuelPct      = sim.fuelPct;
  obd.loadPct      = sim.pedalPct;
  obd.timingAdvDeg = sim.engineRunning ? sim.timingAdvDeg : 0.0f;
  obd.mafGs        = sim.engineRunning ? (4.0f + (obd.rpm / 1000.0f) * (3.5f + 0.55f * sim.pedalPct)) : 0.0f;
  if (sim.obdSignal || obd.rpm > 10.0f || obd.speedKmh > 0.5f) {
    obd.lastUpdateMs       = millis();
    uint16_t pollMs        = max((uint16_t)40, cfg.obdPollMs);
    obd.lastRespIntervalMs = pollMs;
    obd.updateHz           = 1000.0f / (float)pollMs;
  } else {
    obd.updateHz           = 0.0f;
    obd.lastRespIntervalMs = 0;
  }
}

void updateFuelAndGear() {
  uint32_t now = millis();
  if (lastFuelIntegrateMs == 0) lastFuelIntegrateMs = now;
  float dtSec = (now - lastFuelIntegrateMs) / 1000.0f;
  lastFuelIntegrateMs = now;

  // Live estimated flywheel HP from MAF airflow
  obd.estHp = max(0.0f, obd.mafGs * cfg.hpMafFactor);

  // Live RPM per km/h ratio for dialing in per-gear ranges
  obd.rpmPerKmh = (obd.speedKmh >= 1.0f) ? (obd.rpm / obd.speedKmh) : 0.0f;

  if (inNeutral.stableState || obd.speedKmh < cfg.gearMinSpeedKmh || obd.rpm < (float)cfg.gearMinRpm) {
    obd.gear = 'N';
  } else {
    const char labels[6] = {'L', '1', '2', '3', '4', '5'};
    int   bestIdx  = -1;
    float bestDist = 999999.0f;
    for (int i = 0; i < 6; i++) {
      float lo = cfg.gearRpmSpdMin[i];
      float hi = cfg.gearRpmSpdMax[i];
      if (hi > lo && obd.rpmPerKmh >= lo && obd.rpmPerKmh <= hi) {
        float mid  = (lo + hi) * 0.5f;
        float dist = fabsf(obd.rpmPerKmh - mid);
        if (dist < bestDist) {
          bestDist = dist;
          bestIdx  = i;
        }
      }
    }
    obd.gear = (bestIdx >= 0) ? labels[bestIdx] : '-';
  }

  if (dtSec > 0.0f && dtSec < 5.0f && obd.mafGs > 0.5f) {
    float fuelL  = (obd.mafGs / 10951.5f) * dtSec;
    float distKm = (obd.speedKmh / 3600.0f) * dtSec;
    if (obd.speedKmh > 5.0f && distKm > 0.0f) {
      obd.instL100 = constrain((fuelL / distKm) * 100.0f, 3.0f, 99.9f);
    }

    if (sim.enabled && obd.speedKmh > 5.0f) {
      obd.avgL100 = obd.avgL100 * 0.92f + obd.instL100 * 0.08f;
    } else if (!sim.enabled) {
      float binSizeKm = max(0.1f, cfg.econWindowKm / (float)ECON_BINS);
      econDistBins[econBinIdx] += distKm;
      econFuelBins[econBinIdx] += fuelL;
      econTotalDistSaved += distKm;

      if (econDistBins[econBinIdx] >= binSizeKm) {
        econBinIdx = (econBinIdx + 1) % ECON_BINS;
        econDistBins[econBinIdx] = 0.0f;
        econFuelBins[econBinIdx] = 0.0f;
      }

      float sumDist = 0.0f, sumFuel = 0.0f;
      for (int i = 0; i < ECON_BINS; i++) {
        sumDist += econDistBins[i];
        sumFuel += econFuelBins[i];
      }
      if (sumDist > 0.5f) {
        obd.avgL100 = constrain((sumFuel / sumDist) * 100.0f, 5.0f, 99.9f);
      }

      if (econTotalDistSaved >= 5.0f) {
        econTotalDistSaved = 0.0f;
        saveAvgEconomy(obd.avgL100);
      }
    }
  }

  float remLiters = (obd.fuelPct / 100.0f) * cfg.tankLiters;
  obd.kmLeft = (obd.avgL100 > 1.0f) ? (remLiters / (obd.avgL100 / 100.0f)) : 0.0f;
}

void updateObdBle() {
  if (sim.enabled) {
    applySimulatedObd();
    return;
  }

  // Only pause BLE when the SoftAP WebPortal is active (STA ProCharger scan coexists with BLE!)
  if (wifiActive) return;

  // Decay update rate display if no responses arrived recently
  if (obd.lastUpdateMs != 0 && hasElapsed(obd.lastUpdateMs, 3000)) {
    obd.updateHz = 0.0f;
  }

  if (bleDoConnect) {
    if (pcScanRunning) return; // Let brief async Wi-Fi scan finish before GATT connect
    bleDoConnect = false;
    bleConnectToVlink();
    return;
  }

  if (!obd.bleConnected) {
    if (!bleScanning && !pcScanRunning && hasElapsed(lastBleAttemptMs, 6000)) {
      lastBleAttemptMs = millis();
      bleScanning = true;
      LOGF("BLE", "Scanning for '%s' (2s)...", cfg.bleName);
      BLEScan* scan = BLEDevice::getScan();
      scan->setAdvertisedDeviceCallbacks(&bleScanCallbackObj, false);
      scan->setActiveScan(true);
      scan->start(2, false);
      scan->clearResults();
      bleScanning = false;
    }
    return;
  }

  if (obdWaitingResp) {
    if (bleRespReady) {
      obdWaitingResp = false;
      if (!obd.elmInitialized) {
        LOGF("OBD", "Init step %u resp: '%s'", obdInitStep, bleRxBuffer.c_str());
        obdInitStep++;
      } else {
        parseObdResponse(bleRxBuffer);
      }
    } else if (hasElapsed(obdCmdSentMs, 1500)) {
      LOGF("OBD", "Response timeout (init=%d, step=%u)", obd.elmInitialized, obdInitStep);
      obdWaitingResp = false;
    }
    return;
  }

  // Pause starting a new GATT command during the ~750ms ProCharger Wi-Fi scan (keeps BLE link alive!)
  if (pcScanRunning) return;

  if (!obd.elmInitialized) {
    const char* initCmds[] = {"ATZ", "ATE0", "ATL0", "ATS0", "ATH0", cfg.obdProto};
    if (obdInitStep < 6) {
      LOGF("OBD", "Sending init[%u]: %s", obdInitStep, initCmds[obdInitStep]);
      obdSendCmd(initCmds[obdInitStep]);
    } else {
      obd.elmInitialized = true;
      LOGF("OBD", "ELM327 initialized and ready");
    }
    return;
  }

  uint16_t pollMs = constrain(cfg.obdPollMs, (uint16_t)40, (uint16_t)2000);
  if (hasElapsed(lastObdPollMs, pollMs)) {
    lastObdPollMs = millis();
    if (cfg.liveTestMode) {
      const char* pids[] = {"010C", "010D", "0110", "010E", "0104", "012F"};
      obdSendCmd(pids[obdPollStep % 6]);
    } else if (isProchargerActive()) {
      const char* pids[] = {"010C", "010D", "010E", "0104", "0110"};
      obdSendCmd(pids[obdPollStep % 5]);
    } else {
      const char* pids[] = {"010C", "010D", "0110", "012F"};
      obdSendCmd(pids[obdPollStep % 4]);
    }
    obdPollStep++;
  }
}
