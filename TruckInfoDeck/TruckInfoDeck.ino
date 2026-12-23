/*
 * ============================================================================
 *  TRUCK INFODECK — ESP32-S3-WROOM (v1.5)
 *  2005 Ford Super Duty (ZF6 Manual, 3.73 Diffs, ProCharger Wi-Fi + OBD BLE)
 *
 *  v1.5 Updates:
 *   - Relays 1 & 2 default to Active-LOW (turn ON to negative / GND) with glitch-free boot init
 *   - GPIO 9 (PIN 1) Parking Brake remote-start safety interlock (must be grounded to start/run)
 *   - Live Diagnostic Test Mode cycling real OBD rate, ProCharger Wi-Fi, Gear R/S & inputs
 *   - Startup OBD Connecting -> "OBD CONNECTION SUCCESSFUL!" screen flow
 *   - Non-blocking ProCharger Wi-Fi STA scan coexisting with OBD BLE (no BLE disconnect)
 *   - Editable ProCharger SSID, Per-Gear RPM/Speed ranges, Blinker sensitivity & expanded WebUI
 * ============================================================================
 */

#include "Config.h"
#include "Storage.h"
#include "Hardware.h"
#include "Display.h"
#include "ObdBle.h"
#include "RemoteStart.h"
#include "PowerModes.h"
#include "WebPortal.h"
#include "SimMode.h"

static uint32_t lastInputPollMs      = 0;
static uint32_t lastVoltPollMs       = 0;
static uint32_t lastLdrPollMs        = 125;
static uint32_t lastHeartbeatMs      = 0;
static uint32_t doorAudioLastMs      = 0;
static uint32_t blinkAudioLastMs     = 0;
static uint16_t blinkClickCount      = 0;
static uint32_t secLedLastMs         = 0;
static uint32_t engineLowVoltStartMs = 0;

static uint8_t  lockPulseCount     = 0;
static uint32_t lockFirstPulseMs   = 0;
static bool     prevLockState      = false;
static bool     prevDoorState      = false;
static bool     prevBlinkState     = false;
static bool     prevNeutralState   = false;
static bool     prevParkBrakeState = false;

// Computes blinker volume: clicks 1..loudClicks full volume, fadeClicks smoothly down to quietVol
static uint8_t computeBlinkerVolume(uint16_t clickNum) {
  uint8_t loud  = cfg.dfVolume;
  uint8_t quiet = min(cfg.blinkQuietVol, loud);
  if (clickNum <= cfg.blinkLoudClicks) return loud;

  uint16_t fadeStep = clickNum - cfg.blinkLoudClicks;
  uint8_t  fadeSpan = max((uint8_t)1, cfg.blinkFadeClicks);
  if (fadeStep >= fadeSpan) return quiet;

  int delta = (int)loud - (int)quiet;
  int vol = (int)loud - (delta * (int)fadeStep + (int)fadeSpan / 2) / (int)fadeSpan;
  return (uint8_t)constrain(vol, (int)quiet, (int)loud);
}

void setup() {
  loadDefaultConfig();
  // Safe glitch-free relay initialization (pre-loads OFF level before setting OUTPUT)
  initRelayPinsSafe();

  bootResetReason = esp_reset_reason();

  Serial.begin(115200);
  uint32_t serWait = millis();
  while (!Serial && !hasElapsed(serWait, 2000)) delay(10);

  Serial.println("\n============================================================");
  Serial.println("   TRUCK INFODECK — ESP32-S3-WROOM BOOT DIAGNOSTICS (v1.5)  ");
  Serial.println("============================================================");
  LOGF("BOOT", "Reset Reason : %s (%d)", resetReasonShort(bootResetReason), (int)bootResetReason);
  LOGF("BOOT", "Chip         : %s rev %d | %d MHz", ESP.getChipModel(), ESP.getChipRevision(), ESP.getCpuFreqMHz());
  LOGF("BOOT", "Flash / Heap : %u KB flash | %u B free heap", ESP.getFlashChipSize() / 1024, ESP.getFreeHeap());

  loadConfig();
  // Re-enforce OFF state using loaded relay polarity from NVS
  initRelayPinsSafe();

  pinMode(PIN_LED_RED, OUTPUT);
  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  setRedLed(false);
  setGreenLed(false);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);
  applyPinPolarities();

  Wire.begin(PIN_LCD_SDA, PIN_LCD_SCL);
  scanI2CBus();
  if (lcdFound) {
    lcd.init();
    initLcdAnimations();
    setLcdBacklight(false);
    LOGF("LCD", "Initialized 16x2 LCD at 0x%02X (Wave glyphs loaded)", LCD_I2C_ADDR);
  }

  LOGF("AUDIO", "Initializing DFPlayer Mini (UART1 RX=%d, TX=%d)...", PIN_DF_RX, PIN_DF_TX);
  Serial1.begin(9600, SERIAL_8N1, PIN_DF_RX, PIN_DF_TX);
  if (dfPlayer.begin(Serial1, true, false)) {
    dfReady = true;
    setDfVolume(cfg.dfVolume);
    LOGF("AUDIO", "DFPlayer ONLINE (vol=%u)", cfg.dfVolume);
  } else {
    LOGF("AUDIO", "DFPlayer NOT detected — continuing boot");
  }

  baselineVolts = readBatteryVoltage();
  lastBaselineMs = millis();
  readPhotoresistorSafe(true);
  LOGF("SENS", "Initial 12V=%.2fV (raw=%dmV) | LDR=%d (%s) | RlyActHigh=%d",
       battVolts, rawVoltMv, cachedLdrRaw, cachedIsDay ? "DAY" : "NIGHT", cfg.relayActiveHigh);

  setupWebRoutes();
  touchActivity();
  if (battVolts >= cfg.altOnVolts) {
    enterDrivingMode();
  } else {
    startWifiPortal();
  }

  LOGF("BOOT", "Boot #%lu complete! Playing startup chime.", (unsigned long)bootCount);
  startBuzzer(BEEP_STARTUP, 7);
}

void loop() {
  if (sysMode == SYS_OFF_SLEEP) {
    runLightSleepCycle();
    return;
  }

  // 1. Always Service HTTP Portal & Non-Blocking Buzzer
  if (wifiActive) server.handleClient();
  updateBuzzer();

  bool graceActive = inWifiConnectGrace();

  // 2. Staggered Task A: Digital Inputs (FROZEN when Bench Simulator Mode is enabled)
  if (hasElapsed(lastInputPollMs, INPUT_POLL_MS)) {
    lastInputPollMs = millis();

    bool doorOpen, neutralOn, parkBrakeOn, blinkOn, lockOn;

    if (sim.enabled) {
      applySimulatedInputs();
      doorOpen    = inDoor.stableState;
      neutralOn   = inNeutral.stableState;
      parkBrakeOn = inParkBrake.stableState;
      blinkOn     = inBlinker.stableState;
      lockOn      = inLock.stableState;
    } else {
      doorOpen    = updateDebounced(inDoor);
      neutralOn   = updateDebounced(inNeutral);
      parkBrakeOn = updateDebounced(inParkBrake);
      blinkOn     = updateDebounced(inBlinker, cfg.blinkDebounceMs);
      lockOn      = updateDebounced(inLock);

      if (simJustExited) {
        simJustExited      = false;
        prevDoorState      = doorOpen;
        prevNeutralState   = neutralOn;
        prevParkBrakeState = parkBrakeOn;
        prevBlinkState     = blinkOn;
        prevLockState      = lockOn;
        lockPulseCount     = 0;
        blinkClickCount    = 0;
      }
    }

    if (doorOpen != prevDoorState)           LOGF("INPUT", "DOOR (GPIO %d) -> %s", PIN_DOOR, doorOpen ? "OPEN" : "CLOSED");
    if (neutralOn != prevNeutralState)     { LOGF("INPUT", "NEUTRAL (GPIO %d) -> %s", PIN_N_SENSE, neutralOn ? "NEUTRAL" : "IN_GEAR"); prevNeutralState = neutralOn; }
    if (parkBrakeOn != prevParkBrakeState) { LOGF("INPUT", "PARK BRAKE (GPIO %d) -> %s", PIN_PARK_BRAKE, parkBrakeOn ? "SET" : "RELEASED"); prevParkBrakeState = parkBrakeOn; }
    if (blinkOn != prevBlinkState)           LOGF("INPUT", "BLINKER (GPIO %d) -> %s", PIN_BLINKER, blinkOn ? "ACTIVE" : "IDLE");
    if (lockOn != prevLockState)             LOGF("INPUT", "LOCK (GPIO %d) -> %s", PIN_LOCK, lockOn ? "PULSE_HIGH" : "LOW");

    // Lock Pulse Sequence Detector
    if (lockOn && !prevLockState) {
      touchActivity();
      if (lockPulseCount == 0 || hasElapsed(lockFirstPulseMs, cfg.lockWindowMs)) {
        lockPulseCount = 1;
        lockFirstPulseMs = millis();
      } else {
        lockPulseCount++;
      }
      LOGF("LOCK", "Pulse count: %u / %u", lockPulseCount, cfg.lockPulses);
      if (lockPulseCount >= cfg.lockPulses) {
        lockPulseCount = 0;
        triggerRemoteStart(false);
      }
    }
    prevLockState = lockOn;

    // Door Open Chime: repeats cleanly at full configured volume
    if (doorOpen) {
      touchActivity();
      if (!prevDoorState) {
        playDfTrack(cfg.doorFolder, cfg.doorTrack, cfg.dfVolume);
        doorAudioLastMs = millis();
        if (sysMode == SYS_OFF_AWAKE && !cfg.liveTestMode && (!sim.enabled || sim.screenOverride == SIM_SCR_AUTO)) {
          startGreeting();
        }
      } else if (hasElapsed(doorAudioLastMs, cfg.doorTrackMs)) {
        playDfTrack(cfg.doorFolder, cfg.doorTrack, cfg.dfVolume);
        doorAudioLastMs = millis();
      }
    }
    prevDoorState = doorOpen;

    // Blinker Audio Trigger with Configurable Edge Mode & Sensitivity
    bool blinkTrig = false;
    if (cfg.blinkTriggerMode == 0)      blinkTrig = (blinkOn && !prevBlinkState);  // Rising (ON)
    else if (cfg.blinkTriggerMode == 1) blinkTrig = (blinkOn != prevBlinkState);   // Both (ON + OFF)
    else                                blinkTrig = (!blinkOn && prevBlinkState);  // Falling (OFF)

    if (blinkTrig && hasElapsed(blinkAudioLastMs, cfg.blinkTrackMs)) {
      touchActivity();
      if (blinkClickCount > 0 && hasElapsed(blinkAudioLastMs, cfg.blinkResetMs)) {
        blinkClickCount = 0;
      }
      blinkClickCount++;
      uint8_t vol = computeBlinkerVolume(blinkClickCount);
      LOGF("BLINK", "Click #%u -> vol=%u (db=%ums, mode=%u)", blinkClickCount, vol, cfg.blinkDebounceMs, cfg.blinkTriggerMode);
      playDfTrack(cfg.blinkFolder, cfg.blinkTrack, vol);
      blinkAudioLastMs = millis();
    } else if (!blinkOn && blinkClickCount > 0 && hasElapsed(blinkAudioLastMs, cfg.blinkResetMs)) {
      blinkClickCount = 0;
    }
    prevBlinkState = blinkOn;
  }

  // 3. Staggered Task B: 12V Voltage
  uint32_t voltPeriod = (sysMode == SYS_REMOTE_START && rsStage == RS_CRANKING) ? VOLT_POLL_CRANK_MS : VOLT_POLL_NORMAL_MS;
  if ((!graceActive || sysMode == SYS_REMOTE_START || sim.enabled) && hasElapsed(lastVoltPollMs, voltPeriod)) {
    lastVoltPollMs = millis();
    readBatteryVoltage();
  }

  // 4. Staggered Task C: LDR Photoresistor (STRICTLY skips if Red LED is ON or <80ms since OFF)
  if ((!graceActive || sim.enabled) && hasElapsed(lastLdrPollMs, LDR_POLL_MS)) {
    lastLdrPollMs = millis();
    readPhotoresistorSafe(false);
  }

  // 5. Periodic Serial Diagnostics Heartbeat
  if (hasElapsed(lastHeartbeatMs, DEBUG_HEARTBEAT_MS)) {
    lastHeartbeatMs = millis();
    int sta = wifiActive ? WiFi.softAPgetStationNum() : 0;
    LOGF("STAT", "B#%lu(%s) | %s%s%s | AP=%d(sta=%d) | %.2fV | LDR=%d | D=%d N=%d P=%d B=%d L=%d | OBD=%d(%.1fHz) | PC=%d(%ddBm) | Heap=%u",
         (unsigned long)bootCount, resetReasonShort(bootResetReason), modeToStr(sysMode),
         sim.enabled ? "[SIM]" : "",
         cfg.liveTestMode ? "[LIVE]" : "",
         wifiActive, sta, battVolts, cachedLdrRaw,
         inDoor.stableState, inNeutral.stableState, inParkBrake.stableState,
         inBlinker.stableState, inLock.stableState,
         obdHasSignal(), obd.updateHz, pcWifiFound, pcWifiRssi, ESP.getFreeHeap());
  }

  // 6. Bench Simulator Manual LCD Screen Override
  if (sim.enabled && sim.screenOverride != SIM_SCR_AUTO) {
    updateObdBle();
    updateProchargerWifiScan();
    updateFuelAndGear();
    renderSimScreenOverride();
    delay(2);
    return;
  }

  // 7. Top-Level System State Machine Dispatch
  if (sysMode == SYS_REMOTE_START) {
    updateRemoteStart();
    delay(2);
    return;
  }

  if (sysMode == SYS_OFF_AWAKE) {
    updateProchargerWifiScan();
    if (sim.enabled) {
      updateObdBle();
      updateFuelAndGear();
    }

    if (cfg.liveTestMode && !isLcdAnimActive() && !greetActive) {
      renderLiveTestLcd();
    } else if (!updateLcdAnimation()) {
      updateGreetingAnimation();
    }

    if ((baselineVolts - battVolts) >= cfg.keyDropVolts && battVolts > 9.5f) {
      LOGF("VOLT", "Key-ON voltage drop (base=%.2fV -> now=%.2fV)", baselineVolts, battVolts);
      touchActivity();
      if (!lcdBacklightOn) {
        setLcdBacklight(true);
        if (!cfg.liveTestMode && !greetActive && !isLcdAnimActive()) {
          lcdWriteLine(0, "KEY ON - READY  ");
          lcdWriteLine(1, "WAITING START...");
        }
      }
    }
    if (hasElapsed(lastBaselineMs, 2000)) {
      lastBaselineMs = millis();
      baselineVolts = baselineVolts * 0.8f + battVolts * 0.2f;
    }

    if (battVolts >= cfg.altOnVolts) {
      enterDrivingMode();
      return;
    }

    if (!lcdBacklightOn && !inDoor.stableState && !inBlinker.stableState && !manualTestOverride) {
      if (hasElapsed(secLedLastMs, cfg.secLedIntMs)) {
        secLedLastMs = millis();
        setRedLed(true);
      } else if (redLedState && hasElapsed(secLedLastMs, cfg.secLedOnMs)) {
        setRedLed(false);
      }
    }

    bool clientConnected = wifiActive && (WiFi.softAPgetStationNum() > 0);
    if (!sim.enabled && !cfg.liveTestMode && !inDoor.stableState && !lcdBacklightOn && !clientConnected && hasElapsed(lastActivityMs, cfg.sleepIdleMs)) {
      enterSleepMode();
    }
  }
  else if (sysMode == SYS_DRIVING) {
    updateObdBle();
    updateProchargerWifiScan();
    updateFuelAndGear();
    renderDrivingLcd();

    // Engine shutoff detected -> play Turn-Off curtain animation & restore Wi-Fi Portal
    if (battVolts < cfg.engOffVolts) {
      if (engineLowVoltStartMs == 0) engineLowVoltStartMs = millis();
      if (hasElapsed(engineLowVoltStartMs, cfg.engOffDelayMs)) {
        LOGF("VOLT", "Engine OFF detected (%.2fV < %.2fV for %lums)", battVolts, cfg.engOffVolts, (unsigned long)cfg.engOffDelayMs);
        engineLowVoltStartMs = 0;
        if (!sim.enabled) bleStopAndFree();
        sysMode = SYS_OFF_AWAKE;
        startTurnOffAnimation();
        touchActivity();
        startWifiPortal();
      }
    } else {
      engineLowVoltStartMs = 0;
    }
  }

  delay(2);
}
