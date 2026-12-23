/*
 * ============================================================================
 *  TRUCK INFODECK — ESP32-S3-WROOM (v1.4 — Animations, Fade & Smart Remote Start)
 *  2005 Ford Super Duty (ZF6 Manual, 3.73 Diffs, Optional ProCharger Mode)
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

static uint8_t  lockPulseCount   = 0;
static uint32_t lockFirstPulseMs = 0;
static bool     prevLockState    = false;
static bool     prevDoorState    = false;
static bool     prevBlinkState   = false;
static bool     prevNeutralState = false;

// Computes blinker volume: clicks 1..5 full volume, next 3 fade smoothly down to quietVol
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
  pinMode(PIN_RLY_IGN, OUTPUT);
  pinMode(PIN_RLY_START, OUTPUT);
  setRelay(PIN_RLY_IGN, false, rlyIgnState);
  setRelay(PIN_RLY_START, false, rlyStartState);

  bootResetReason = esp_reset_reason();

  Serial.begin(115200);
  uint32_t serWait = millis();
  while (!Serial && !hasElapsed(serWait, 2000)) delay(10);

  Serial.println("\n============================================================");
  Serial.println("   TRUCK INFODECK — ESP32-S3-WROOM BOOT DIAGNOSTICS (v1.4)  ");
  Serial.println("============================================================");
  LOGF("BOOT", "Reset Reason : %s (%d)", resetReasonShort(bootResetReason), (int)bootResetReason);
  LOGF("BOOT", "Chip         : %s rev %d | %d MHz", ESP.getChipModel(), ESP.getChipRevision(), ESP.getCpuFreqMHz());
  LOGF("BOOT", "Flash / Heap : %u KB flash | %u B free heap", ESP.getFlashChipSize() / 1024, ESP.getFreeHeap());

  loadConfig();
  setRelay(PIN_RLY_IGN, false, rlyIgnState);
  setRelay(PIN_RLY_START, false, rlyStartState);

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
    initLcdAnimations(); // Load custom wave glyphs into LCD CGRAM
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
  LOGF("SENS", "Initial 12V=%.2fV (raw=%dmV) | LDR=%d (%s)",
       battVolts, rawVoltMv, cachedLdrRaw, cachedIsDay ? "DAY" : "NIGHT");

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

  // 2. Staggered Task A: Digital Inputs (FROZEN when Test Mode is enabled)
  if (hasElapsed(lastInputPollMs, INPUT_POLL_MS)) {
    lastInputPollMs = millis();

    bool doorOpen, neutralOn, blinkOn, lockOn;

    if (sim.enabled) {
      applySimulatedInputs();
      doorOpen  = inDoor.stableState;
      neutralOn = inNeutral.stableState;
      blinkOn   = inBlinker.stableState;
      lockOn    = inLock.stableState;
    } else {
      doorOpen  = updateDebounced(inDoor);
      neutralOn = updateDebounced(inNeutral);
      blinkOn   = updateDebounced(inBlinker);
      lockOn    = updateDebounced(inLock);

      if (simJustExited) {
        simJustExited    = false;
        prevDoorState    = doorOpen;
        prevNeutralState = neutralOn;
        prevBlinkState   = blinkOn;
        prevLockState    = lockOn;
        lockPulseCount   = 0;
        blinkClickCount  = 0;
      }
    }

    if (doorOpen != prevDoorState)       LOGF("INPUT", "DOOR (GPIO %d) -> %s", PIN_DOOR, doorOpen ? "OPEN" : "CLOSED");
    if (neutralOn != prevNeutralState) { LOGF("INPUT", "NEUTRAL (GPIO %d) -> %s", PIN_N_SENSE, neutralOn ? "NEUTRAL" : "IN_GEAR"); prevNeutralState = neutralOn; }
    if (blinkOn != prevBlinkState)       LOGF("INPUT", "BLINKER (GPIO %d) -> %s", PIN_BLINKER, blinkOn ? "HIGH" : "LOW");
    if (lockOn != prevLockState)         LOGF("INPUT", "LOCK (GPIO %d) -> %s", PIN_LOCK, lockOn ? "PULSE_HIGH" : "LOW");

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

    // Door Open Chime: repeats cleanly every 1.33s at full configured volume
    if (doorOpen) {
      touchActivity();
      if (!prevDoorState) {
        playDfTrack(cfg.doorFolder, cfg.doorTrack, cfg.dfVolume);
        doorAudioLastMs = millis();
        if (sysMode == SYS_OFF_AWAKE && (!sim.enabled || sim.screenOverride == SIM_SCR_AUTO)) {
          startGreeting();
        }
      } else if (hasElapsed(doorAudioLastMs, cfg.doorTrackMs)) {
        playDfTrack(cfg.doorFolder, cfg.doorTrack, cfg.dfVolume);
        doorAudioLastMs = millis();
      }
    }
    prevDoorState = doorOpen;

    // Blinker Audio Trigger: 5 loud clicks -> smooth 3-click fade -> stays quiet
    if (blinkOn && !prevBlinkState && hasElapsed(blinkAudioLastMs, cfg.blinkTrackMs)) {
      touchActivity();
      if (blinkClickCount > 0 && hasElapsed(blinkAudioLastMs, cfg.blinkResetMs)) {
        blinkClickCount = 0; // Blinker had been turned off -> restart loud
      }
      blinkClickCount++;
      uint8_t vol = computeBlinkerVolume(blinkClickCount);
      LOGF("BLINK", "Click #%u -> vol=%u", blinkClickCount, vol);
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
    LOGF("STAT", "B#%lu(%s) | %s%s | WiFi=%d(sta=%d) | %.2fV | LDR=%d | D=%d N=%d B=%d L=%d | OBD=%d | Heap=%u",
         (unsigned long)bootCount, resetReasonShort(bootResetReason), modeToStr(sysMode),
         sim.enabled ? "[SIM]" : "",
         wifiActive, sta, battVolts, cachedLdrRaw,
         inDoor.stableState, inNeutral.stableState, inBlinker.stableState, inLock.stableState,
         obdHasSignal(), ESP.getFreeHeap());
  }

  // 6. Test Mode Manual LCD Screen Override
  if (sim.enabled && sim.screenOverride != SIM_SCR_AUTO) {
    updateObdBle();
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
    // Finish any Turn-Off curtain animation before running idle/greeting logic
    if (!updateLcdAnimation()) {
      updateGreetingAnimation();
    }

    if ((baselineVolts - battVolts) >= cfg.keyDropVolts && battVolts > 9.5f) {
      LOGF("VOLT", "Key-ON voltage drop (base=%.2fV -> now=%.2fV)", baselineVolts, battVolts);
      touchActivity();
      if (!lcdBacklightOn) setLcdBacklight(true);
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
    if (!sim.enabled && !inDoor.stableState && !lcdBacklightOn && !clientConnected && hasElapsed(lastActivityMs, cfg.sleepIdleMs)) {
      enterSleepMode();
    }
  }
  else if (sysMode == SYS_DRIVING) {
    updateObdBle();
    updateFuelAndGear();
    renderDrivingLcd();

    // Engine shutoff detected -> play Turn-Off curtain animation & restore Wi-Fi
    if (battVolts < cfg.engOffVolts) {
      if (engineLowVoltStartMs == 0) engineLowVoltStartMs = millis();
      if (hasElapsed(engineLowVoltStartMs, 3000)) {
        LOGF("VOLT", "Engine OFF detected (%.2fV < %.2fV for 3s)", battVolts, cfg.engOffVolts);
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