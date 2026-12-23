#include "RemoteStart.h"
#include "Storage.h"
#include "Hardware.h"
#include "Display.h"
#include "ObdBle.h"
#include "PowerModes.h"
#include "SimMode.h"

RemoteStage rsStage             = RS_NONE;
bool        wifiKeylessOverride = false;

static uint32_t greenBlinkLastMs = 0;
static uint32_t rsStageStartMs   = 0;
static uint32_t rsRunStartMs     = 0;
static uint32_t rsLowVoltStartMs = 0;

void abortRemoteStart(const char* line1, const char* line2, bool faultTone) {
  LOGF("RSTART", "ABORT/STOP: '%s' | '%s' (fault=%d)", line1, line2, faultTone);
  cancelLcdAnimation();
  setRelay(PIN_RLY_START, false, rlyStartState);
  setRelay(PIN_RLY_IGN, false, rlyIgnState);
  setGreenLed(false);
  wifiKeylessOverride = false;
  rsLowVoltStartMs = 0;

  if (sim.enabled && !sim.keyInIgnition) {
    sim.engineRunning = false;
    sim.obdSignal     = false;
    sim.volts         = 12.40f;
    sim.rpm           = 0.0f;
    sim.speedKmh      = 0.0f;
  }

  startBuzzer(faultTone ? BEEP_FAULT : BEEP_SHUTDOWN, faultTone ? 5 : 3);
  setLcdBacklight(true);
  lcdWriteLine(0, line1);
  lcdWriteLine(1, line2);
  rsStage = RS_FAULT_SHOW;
  rsStageStartMs = millis();
}

void triggerRemoteStart(bool keylessWifiMode) {
  touchActivity();
  LOGF("RSTART", "Triggered (keylessWifi=%d, sim=%d, currentMode=%s)",
       keylessWifiMode, sim.enabled, modeToStr(sysMode));

  // If remote start is already running/cranking, toggle it OFF
  if (sysMode == SYS_REMOTE_START && rsStage != RS_FAULT_SHOW) {
    abortRemoteStart("REMOTE START", "CANCELLED", false);
    return;
  }

  // Interlock 1: Already in driving mode
  if (sysMode == SYS_DRIVING) {
    sysMode = SYS_REMOTE_START;
    abortRemoteStart("START ABORTED!", "ALREADY RUNNING", true);
    return;
  }

  // Interlock 2: Transmission MUST be in Neutral
  if (!inNeutral.stableState) {
    sysMode = SYS_REMOTE_START;
    abortRemoteStart("START ABORTED!", "NOT IN NEUTRAL", true);
    return;
  }

  // Interlock 3: Refuse if battery voltage is already >= 14.0V (alternator already charging)
  float vNow = readBatteryVoltage();
  if (vNow >= cfg.rsBlockVolts) {
    LOGF("RSTART", "Blocked: voltage %.2fV >= %.2fV", vNow, cfg.rsBlockVolts);
    sysMode = SYS_REMOTE_START;
    abortRemoteStart("START ABORTED!", "VOLT >= 14.0V!", true);
    return;
  }

  // Interlock 4: Refuse if OBD-II already has any live ECU signal
  if (obdHasSignal()) {
    LOGF("RSTART", "Blocked: OBD-II signal already present");
    sysMode = SYS_REMOTE_START;
    abortRemoteStart("START ABORTED!", "OBD SIGNAL ON!", true);
    return;
  }

  cancelLcdAnimation();
  wifiKeylessOverride = keylessWifiMode;
  sysMode = SYS_REMOTE_START;
  rsStage = RS_IGN_WAIT;
  rsStageStartMs = millis();
  rsLowVoltStartMs = 0;

  setLcdBacklight(true);
  lcdWriteLine(0, keylessWifiMode ? "WIFI KEYLESS ON" : "REMOTE START");
  lcdWriteLine(1, "IGN ON - WAIT...");
  setRelay(PIN_RLY_IGN, true, rlyIgnState);
  setRelay(PIN_RLY_START, false, rlyStartState);
  startBuzzer(BEEP_IGN_ON, 3);
}

void updateRemoteStart() {
  if (rsStage != RS_FAULT_SHOW && hasElapsed(greenBlinkLastMs, 300)) {
    greenBlinkLastMs = millis();
    setGreenLed(!greenLedState);
  }

  // Poll OBD while waiting/running (live BLE in non-Wi-Fi RS_RUNNING, or simulated in Test Mode)
  if (rsStage == RS_RUNNING || sim.enabled) {
    updateObdBle();
  }

  // Safety Interlock A: Vehicle movement sensed via OBD-II speed -> immediate shutoff
  if (rsStage != RS_FAULT_SHOW && obdHasSignal() && obd.speedKmh >= cfg.rsMaxSpeedKmh) {
    LOGF("RSTART", "SPEED DETECTED (%.1f km/h >= %.1f) -> KILLING IGNITION!", obd.speedKmh, cfg.rsMaxSpeedKmh);
    abortRemoteStart("SPEED DETECTED!", "IGNITION CUT", true);
    return;
  }

  // Safety Interlock B: Shifter pulled out of Neutral -> cut relays (check for Key Takeover)
  if (rsStage != RS_FAULT_SHOW && !inNeutral.stableState) {
    LOGF("RSTART", "NEUTRAL LOST! Cutting ignition relay immediately.");
    setRelay(PIN_RLY_START, false, rlyStartState);
    setRelay(PIN_RLY_IGN, false, rlyIgnState);
    setGreenLed(false);

    if (sim.enabled && !sim.keyInIgnition) {
      sim.engineRunning = false;
      sim.obdSignal     = false;
      sim.volts         = 12.40f;
      sim.rpm           = 0.0f;
    }

    delay(250);
    if (readBatteryVoltage() >= cfg.altOnVolts) {
      LOGF("RSTART", "Engine still running after relay cut -> Key Takeover!");
      wifiKeylessOverride = false;
      enterDrivingMode();
      return;
    }
    abortRemoteStart("NEUTRAL LOST!", "IGNITION CUT", true);
    return;
  }

  switch (rsStage) {
    case RS_IGN_WAIT:
      if (hasElapsed(rsStageStartMs, cfg.ignPreCrankMs)) {
        LOGF("RSTART", "Pre-crank wait complete -> CRANKING");
        rsStage = RS_CRANKING;
        rsStageStartMs = millis();
        lcdWriteLine(0, "REMOTE START");
        lcdWriteLine(1, "CRANKING...");
        startBuzzer(BEEP_CRANK, 5);
        setRelay(PIN_RLY_START, true, rlyStartState);
      }
      break;

    case RS_CRANKING: {
      if (sim.enabled && sim.autoFireOnCrank && hasElapsed(rsStageStartMs, 1200)) {
        sim.engineRunning = true;
        sim.obdSignal     = true;
        sim.volts         = 14.20f;
        sim.rpm           = 750.0f;
        LOGF("SIM", "Simulated engine fired during crank -> 14.20V");
      }

      float v = readBatteryVoltage();
      if (v >= cfg.altOnVolts) {
        setRelay(PIN_RLY_START, false, rlyStartState);
        LOGF("RSTART", "Alternator detected (%.2fV >= %.2fV) -> Starter OFF", v, cfg.altOnVolts);
        rsStage = RS_RUNNING;
        rsRunStartMs = millis();
        rsLowVoltStartMs = 0;
        startBuzzer(BEEP_STARTED, 3);
        lcdWriteLine(0, wifiKeylessOverride ? "KEYLESS RUNNING" : "REMOTE RUNNING");
        lcdWriteLine(1, "ENGINE STARTED!");

        // Enable BLE OBD monitoring during lock-triggered remote start so speed is watched live
        if (!wifiKeylessOverride && !sim.enabled) {
          stopWifiPortal();
          bleInitStack();
        }
        return;
      }
      if (hasElapsed(rsStageStartMs, cfg.maxCrankMs)) {
        abortRemoteStart("CRANK TIMEOUT", "START FAILED", true);
      }
      break;
    }

    case RS_RUNNING: {
      // Safety Interlock C: Voltage dips below 10.0V while engine should be running -> Fault Kill
      if (battVolts < cfg.rsLowVoltCut) {
        if (rsLowVoltStartMs == 0) rsLowVoltStartMs = millis();
        if (hasElapsed(rsLowVoltStartMs, 250)) {
          LOGF("RSTART", "CRITICAL LOW VOLT (%.2fV < %.2fV) -> KILLING TRUCK!", battVolts, cfg.rsLowVoltCut);
          abortRemoteStart("LOW VOLT <10V!", "ENGINE STOPPED", true);
          return;
        }
      } else {
        rsLowVoltStartMs = 0;
      }

      uint32_t runElapsed = millis() - rsRunStartMs;
      static uint32_t lastLcdUpd = 0;
      if (hasElapsed(lastLcdUpd, 500)) {
        lastLcdUpd = millis();
        char buf[17];
        if (wifiKeylessOverride) {
          snprintf(buf, sizeof(buf), "WIFI ON %4.1fV", battVolts);
        } else {
          uint32_t remSec = (cfg.remoteRunMs > runElapsed) ? (cfg.remoteRunMs - runElapsed) / 1000 : 0;
          snprintf(buf, sizeof(buf), "LEFT %02u:%02u %4.1fV", remSec / 60, remSec % 60, battVolts);
        }
        lcdWriteLine(0, wifiKeylessOverride ? "KEYLESS OVERRIDE" : "REMOTE RUNNING");
        lcdWriteLine(1, buf);
      }
      if (!wifiKeylessOverride && hasElapsed(rsRunStartMs, cfg.remoteRunMs)) {
        abortRemoteStart("REMOTE START", "5 MIN TIMEOUT", false);
      }
      break;
    }

    case RS_FAULT_SHOW:
      if (hasElapsed(rsStageStartMs, 3000)) {
        rsStage = RS_NONE;
        sysMode = SYS_OFF_AWAKE;
        if (!sim.enabled) {
          bleStopAndFree();
          startWifiPortal();
        }
        startTurnOffAnimation();
        touchActivity();
        LOGF("MODE", "Returned to OFF_AWAKE");
      }
      break;

    default:
      break;
  }
}