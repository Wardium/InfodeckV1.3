#include "PowerModes.h"
#include "Storage.h"
#include "Hardware.h"
#include "Display.h"
#include "ObdBle.h"
#include "RemoteStart.h"
#include "WebPortal.h"
#include "SimMode.h"
#include <WiFi.h>
#include "driver/gpio.h"
#include "esp_sleep.h"

SystemMode        sysMode          = SYS_OFF_AWAKE;
bool              wifiActive       = false;
volatile uint32_t lastActivityMs   = 0;
volatile uint32_t wifiGraceUntilMs = 0;

bool     pcWifiFound   = false;
int      pcWifiRssi    = -100;
bool     pcScanRunning = false;
uint32_t pcLastScanMs  = 0;
uint32_t pcScanCount   = 0;

static bool     wifiEventsAttached = false;
static uint32_t pcScanStartMs      = 0;
static uint8_t  pcMissStreak       = 0;
static bool     pcManualScanReq    = false;

const char* modeToStr(SystemMode m) {
  switch (m) {
    case SYS_OFF_AWAKE:    return "OFF_AWAKE";
    case SYS_OFF_SLEEP:    return "OFF_SLEEP";
    case SYS_REMOTE_START: return "REMOTE_START";
    case SYS_DRIVING:      return "DRIVING";
  }
  return "?";
}

void touchActivity() {
  lastActivityMs = millis();
}

bool inWifiConnectGrace() {
  return (int32_t)(wifiGraceUntilMs - millis()) > 0;
}

bool isProchargerActive() {
  if (sim.enabled) return sim.perfMode || (cfg.pcAutoDetect && sim.pcFound);
  return cfg.prochargerMode || (cfg.pcAutoDetect && pcWifiFound);
}

static void onWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_AP_START:
      LOGF("WIFI", "AP STARTED | SSID='%s' | IP=%s | Ch=%d",
           cfg.wifiSsid, WiFi.softAPIP().toString().c_str(), DEFAULT_WIFI_CHANNEL);
      break;
    case ARDUINO_EVENT_WIFI_AP_STOP:
      LOGF("WIFI", "AP STOPPED");
      break;
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
      touchActivity();
      wifiGraceUntilMs = millis() + WIFI_CONNECT_GRACE_MS;
      LOGF("WIFI", ">>> CLIENT CONNECTED | MAC=%02X:%02X:%02X:%02X:%02X:%02X | Heap=%u",
           info.wifi_ap_staconnected.mac[0], info.wifi_ap_staconnected.mac[1],
           info.wifi_ap_staconnected.mac[2], info.wifi_ap_staconnected.mac[3],
           info.wifi_ap_staconnected.mac[4], info.wifi_ap_staconnected.mac[5],
           ESP.getFreeHeap());
      break;
    case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:
      touchActivity();
      LOGF("WIFI", ">>> CLIENT IP ASSIGNED | IP=%s | Heap=%u",
           IPAddress(info.wifi_ap_staipassigned.ip.addr).toString().c_str(), ESP.getFreeHeap());
      break;
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
      LOGF("WIFI", ">>> CLIENT DISCONNECTED | Reason=%d | Heap=%u",
           info.wifi_ap_stadisconnected.reason, ESP.getFreeHeap());
      break;
    default:
      break;
  }
}

void startWifiPortal() {
  if (wifiActive) return;
  bleStopAndFree();
  if (pcScanRunning) {
    WiFi.scanDelete();
    pcScanRunning = false;
  }
  LOGF("WIFI", "Initializing SoftAP+STA (Heap=%u)...", ESP.getFreeHeap());

  if (!wifiEventsAttached) {
    WiFi.onEvent(onWiFiEvent);
    wifiEventsAttached = true;
  }

  WiFi.persistent(false);
  // WIFI_AP_STA allows scanning for ProCharger SSID even while portal is open
  WiFi.mode(WIFI_AP_STA);
  WiFi.disconnect(false, false);
  WiFi.setSleep(false);

  const char* passToUse = (strlen(cfg.wifiPass) >= 8) ? cfg.wifiPass : DEFAULT_WIFI_PASS;
  bool ok = WiFi.softAP(cfg.wifiSsid, passToUse, DEFAULT_WIFI_CHANNEL, 0, 4);
  if (!ok) {
    LOGF("WIFI", "ERROR: WiFi.softAP() returned false!");
  }

  delay(150);
  WiFi.setTxPower(DEFAULT_WIFI_TX_PWR);
  LOGF("WIFI", "Ready IP=%s | TxPwr=%d | Heap=%u",
       WiFi.softAPIP().toString().c_str(), (int)WiFi.getTxPower(), ESP.getFreeHeap());

  server.begin();
  wifiActive = true;
  LOGF("HTTP", "WebServer listening at http://%s", WiFi.softAPIP().toString().c_str());
}

void stopWifiPortal(bool keepStaForProcharger) {
  if (pcScanRunning) {
    WiFi.scanDelete();
    pcScanRunning = false;
  }
  if (wifiActive) {
    LOGF("WIFI", "Stopping WebServer and SoftAP (keepSta=%d)...", keepStaForProcharger);
    server.stop();
    WiFi.softAPdisconnect(true);
    wifiActive = false;
  }

  if (keepStaForProcharger) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(false, false);
    // Modem sleep MUST be enabled on ESP32-S3 so Wi-Fi STA and OBD BLE share the 2.4GHz radio cleanly
    WiFi.setSleep(true);
    WiFi.setTxPower(DEFAULT_WIFI_TX_PWR);
    LOGF("WIFI", "STA coexistence mode active for ProCharger scan (SSID='%s')", cfg.prochargerSsid);
  } else {
    WiFi.mode(WIFI_OFF);
  }
}

void triggerProchargerScanNow() {
  pcManualScanReq = true;
  pcLastScanMs = 0;
  LOGF("PROCHG", "Manual ProCharger Wi-Fi scan requested (target='%s')", cfg.prochargerSsid);
}

void updateProchargerWifiScan() {
  if (sim.enabled) {
    pcWifiFound   = sim.pcFound;
    pcWifiRssi    = sim.pcFound ? -55 : -100;
    pcScanRunning = false;
    return;
  }

  // 1. Poll in-progress async scan (non-blocking)
  if (pcScanRunning) {
    int16_t res = WiFi.scanComplete();
    if (res == WIFI_SCAN_RUNNING) {
      if (hasElapsed(pcScanStartMs, 5000)) {
        LOGF("PROCHG", "Async Wi-Fi scan timed out — resetting");
        WiFi.scanDelete();
        pcScanRunning = false;
        pcLastScanMs  = millis();
      }
      return;
    }

    pcScanRunning = false;
    pcLastScanMs  = millis();
    pcScanCount++;

    if (res >= 0) {
      bool foundNow = false;
      int  bestRssi = -127;
      for (int16_t i = 0; i < res; i++) {
        String ssid = WiFi.SSID(i);
        int    rssi = WiFi.RSSI(i);
        if (ssid.equalsIgnoreCase(cfg.prochargerSsid) && rssi >= (int)cfg.pcMinRssi) {
          foundNow = true;
          if (rssi > bestRssi) bestRssi = rssi;
        }
      }
      WiFi.scanDelete();

      if (foundNow) {
        pcMissStreak = 0;
        pcWifiRssi   = bestRssi;
        bool wasFound = pcWifiFound;
        pcWifiFound  = true;
        LOGF("PROCHG", "FOUND '%s' (RSSI=%d dBm, nets=%d)", cfg.prochargerSsid, bestRssi, (int)res);
        if (!wasFound && sysMode == SYS_DRIVING && cfg.pcAutoDetect && !cfg.prochargerMode && !cfg.liveTestMode) {
          startPerfModeAnimation();
        }
      } else {
        pcMissStreak++;
        uint8_t needed = max((uint8_t)1, cfg.pcMissCount);
        if (pcMissStreak >= needed) {
          if (pcWifiFound) {
            LOGF("PROCHG", "LOST '%s' after %u missed scans", cfg.prochargerSsid, pcMissStreak);
          }
          pcWifiFound = false;
          pcWifiRssi  = -100;
        }
      }
    } else {
      WiFi.scanDelete();
      LOGF("PROCHG", "Wi-Fi scan returned err=%d", (int)res);
    }
    return;
  }

  // 2. Decide whether to launch a new non-blocking async scan
  if (strlen(cfg.prochargerSsid) == 0) return;

  bool wantPeriodic = false;
  if (sysMode == SYS_DRIVING) {
    wantPeriodic = cfg.pcAutoDetect || cfg.liveTestMode;
  } else if (sysMode == SYS_OFF_AWAKE) {
    // While parked with SoftAP open, scan periodically only if Live Test Mode is ON (or manual request)
    wantPeriodic = cfg.liveTestMode && !inWifiConnectGrace();
  }

  if (!pcManualScanReq && !wantPeriodic) return;

  uint32_t interval = max((uint32_t)3000, cfg.pcScanIntMs);
  if (!pcManualScanReq && pcLastScanMs != 0 && !hasElapsed(pcLastScanMs, interval)) return;

  // Never collide with active BLE scan, BLE connect, or in-flight OBD GATT transaction
  if (!wifiActive && isBleBusyForWifiScan()) return;

  // Ensure STA interface is enabled without disturbing SoftAP or BLE coexistence
  wifi_mode_t curMode = WiFi.getMode();
  if (wifiActive) {
    if (curMode != WIFI_AP_STA) WiFi.mode(WIFI_AP_STA);
  } else {
    if (curMode != WIFI_STA) {
      WiFi.mode(WIFI_STA);
      WiFi.disconnect(false, false);
      WiFi.setSleep(true);
    }
  }

  pcManualScanReq = false;
  // Async active scan, 70ms max per channel -> ~750ms total, non-blocking, BLE stays connected
  int16_t st = WiFi.scanNetworks(true, false, false, 70);
  if (st == WIFI_SCAN_RUNNING) {
    pcScanRunning = true;
    pcScanStartMs = millis();
  } else {
    pcLastScanMs = millis();
    LOGF("PROCHG", "Async scan start returned %d", (int)st);
  }
}

void enterDrivingMode() {
  LOGF("MODE", "Transition -> DRIVING (batt=%.2fV, wifiKeyless=%d, sim=%d)",
       battVolts, wifiKeylessOverride, sim.enabled);
  sysMode = SYS_DRIVING;
  rsStage = RS_NONE;
  setRedLed(false);
  setGreenLed(false);
  resetObdConnectBanner();
  resetLiveTestPage();
  startTurnOnAnimation();

  if (!wifiKeylessOverride && !sim.enabled) {
    bool keepSta = (cfg.pcAutoDetect || cfg.liveTestMode) && (strlen(cfg.prochargerSsid) > 0);
    stopWifiPortal(keepSta);
    bleInitStack();
  }
}

void enterSleepMode() {
  if (wifiKeylessOverride || sim.enabled || cfg.liveTestMode) return;
  LOGF("MODE", "Idle timeout reached -> Entering SLEEP (lightSleep=%d)", cfg.enableLightSleep);
  stopWifiPortal(false);
  bleStopAndFree();
  cancelLcdAnimation();
  setLcdBacklight(false);
  setGreenLed(false);
  setRedLed(false);
  sysMode = SYS_OFF_SLEEP;
  setCpuFrequencyMhz(80);
}

void wakeFromSleepMode() {
  setCpuFrequencyMhz(240);
  setRedLed(false);
  sysMode = SYS_OFF_AWAKE;
  touchActivity();
  LOGF("MODE", "Woke from SLEEP -> OFF_AWAKE");
  startWifiPortal();
}

void runLightSleepCycle() {
  setRedLed(true);
  delay(cfg.secLedOnMs);
  setRedLed(false);

  if (!cfg.enableLightSleep) {
    uint32_t waitStart = millis();
    while (!hasElapsed(waitStart, cfg.secLedIntMs)) {
      if (updateDebounced(inDoor) || updateDebounced(inLock) || updateDebounced(inBlinker, cfg.blinkDebounceMs)) {
        wakeFromSleepMode();
        return;
      }
      if (readBatteryVoltage() >= cfg.altOnVolts) {
        wakeFromSleepMode();
        enterDrivingMode();
        return;
      }
      delay(25);
    }
  } else {
    gpio_wakeup_enable((gpio_num_t)PIN_DOOR,    cfg.doorActiveLow ? GPIO_INTR_LOW_LEVEL : GPIO_INTR_HIGH_LEVEL);
    gpio_wakeup_enable((gpio_num_t)PIN_LOCK,    cfg.lockActiveHigh ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
    gpio_wakeup_enable((gpio_num_t)PIN_BLINKER, cfg.blinkerActiveHigh ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    esp_sleep_enable_timer_wakeup((uint64_t)cfg.secLedIntMs * 1000ULL);
    esp_light_sleep_start();

    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    if (cause == ESP_SLEEP_WAKEUP_GPIO) {
      wakeFromSleepMode();
    } else if (readBatteryVoltage() >= cfg.altOnVolts) {
      wakeFromSleepMode();
      enterDrivingMode();
    }
  }
}
