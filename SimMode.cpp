#include "SimMode.h"
#include "Storage.h"
#include "Hardware.h"
#include "Display.h"
#include "ObdBle.h"
#include "RemoteStart.h"
#include "PowerModes.h"

SimState sim;
bool     simJustExited = false;

static uint8_t  lockPulseQueue   = 0;
static bool     lockPulsePinHigh = false;
static uint32_t lockPulseStepMs  = 0;

static bool     blinkFlashState  = false;
static uint32_t blinkFlashLastMs = 0;

void enterTestMode() {
  if (sim.enabled) return;

  forcePhysicalRelaysOff();
  rlyIgnState = false;
  rlyStartState = false;

  sim.enabled        = true;
  sim.perfMode       = cfg.prochargerMode;
  sim.screenOverride = SIM_SCR_AUTO;
  lockPulseQueue     = 0;
  lockPulsePinHigh   = false;
  blinkFlashState    = false;

  baselineVolts = sim.volts;
  battVolts     = sim.volts;
  cachedLdrRaw  = sim.ldrRaw;
  cachedIsDay   = cfg.ldrHighIsBright ? (cachedLdrRaw >= cfg.ldrThreshold) : (cachedLdrRaw <= cfg.ldrThreshold);

  bleStopAndFree();
  if (!wifiActive) startWifiPortal();

  LOGF("SIM", "=== TEST MODE ENABLED (RELAYS LOCKED OFF, REAL INPUTS FROZEN) ===");
}

void exitTestMode() {
  if (!sim.enabled) return;

  forcePhysicalRelaysOff();
  rlyIgnState = false;
  rlyStartState = false;
  wifiKeylessOverride = false;
  rsStage = RS_NONE;
  greetActive = false;
  cancelLcdAnimation();
  setGreenLed(false);
  setRedLed(false);
  setLcdBacklight(false);

  sim.enabled = false;
  sim.screenOverride = SIM_SCR_AUTO;
  lockPulseQueue = 0;
  lockPulsePinHigh = false;
  simJustExited = true;

  readBatteryVoltage();
  baselineVolts = battVolts;
  readPhotoresistorSafe(true);
  sysMode = (battVolts >= cfg.altOnVolts) ? SYS_DRIVING : SYS_OFF_AWAKE;
  touchActivity();

  LOGF("SIM", "=== TEST MODE DISABLED (RETURNED TO LIVE HARDWARE) ===");
}

void simQueueLockPulses(uint8_t count) {
  if (!sim.enabled || count == 0) return;
  lockPulseQueue += count;
  lockPulsePinHigh = false;
  lockPulseStepMs = millis() - 200;
  LOGF("SIM", "Queued %u simulated lock pulse(s)", count);
}

void applySimulatedInputs() {
  inDoor.stableState      = sim.doorOpen;
  inNeutral.stableState   = sim.neutralOn;
  inParkBrake.stableState = sim.parkBrakeOn;

  if (sim.blinkerOn) {
    if (hasElapsed(blinkFlashLastMs, 350)) {
      blinkFlashLastMs = millis();
      blinkFlashState = !blinkFlashState;
    }
    inBlinker.stableState = blinkFlashState;
  } else {
    blinkFlashState = false;
    inBlinker.stableState = false;
  }

  if (lockPulseQueue > 0 || lockPulsePinHigh) {
    if (hasElapsed(lockPulseStepMs, 120)) {
      lockPulseStepMs = millis();
      if (!lockPulsePinHigh && lockPulseQueue > 0) {
        lockPulsePinHigh = true;
        lockPulseQueue--;
      } else {
        lockPulsePinHigh = false;
      }
    }
  }
  inLock.stableState = lockPulsePinHigh;
}

void simApplyPreset(const String &preset) {
  if (!sim.enabled) return;

  if (preset == "off") {
    sim.engineRunning = false;
    sim.keyInIgnition = false;
    sim.obdSignal     = false;
    sim.pcFound       = false;
    sim.volts         = 12.40f;
    sim.rpm           = 0.0f;
    sim.speedKmh      = 0.0f;
    sim.pedalPct      = 0.0f;
    sim.timingAdvDeg  = 0.0f;
    sim.neutralOn     = true;
    sim.parkBrakeOn   = true;
    baselineVolts     = 12.40f;
  } else if (preset == "keyon") {
    baselineVolts     = 12.50f;
    sim.engineRunning = false;
    sim.keyInIgnition = true;
    sim.obdSignal     = true;
    sim.volts         = 11.80f;
    sim.rpm           = 0.0f;
    sim.speedKmh      = 0.0f;
    sim.pedalPct      = 0.0f;
    sim.timingAdvDeg  = 0.0f;
    sim.parkBrakeOn   = true;
  } else if (preset == "idle") {
    sim.engineRunning = true;
    sim.keyInIgnition = true;
    sim.obdSignal     = true;
    sim.volts         = 14.20f;
    sim.neutralOn     = true;
    sim.parkBrakeOn   = true;
    sim.rpm           = 750.0f;
    sim.speedKmh      = 0.0f;
    sim.pedalPct      = 5.0f;
    sim.timingAdvDeg  = 14.0f;
  } else if (preset == "cruise") {
    sim.engineRunning = true;
    sim.keyInIgnition = true;
    sim.obdSignal     = true;
    sim.volts         = 14.30f;
    sim.neutralOn     = false;
    sim.parkBrakeOn   = false;
    sim.rpm           = 1780.0f;
    sim.speedKmh      = 100.0f;
    sim.pedalPct      = 28.0f;
    sim.timingAdvDeg  = 34.0f;
  } else if (preset == "wot") {
    sim.engineRunning = true;
    sim.keyInIgnition = true;
    sim.obdSignal     = true;
    sim.pcFound       = true;
    sim.volts         = 14.10f;
    sim.neutralOn     = false;
    sim.parkBrakeOn   = false;
    sim.rpm           = 4350.0f;
    sim.speedKmh      = 135.0f;
    sim.pedalPct      = 95.0f;
    sim.timingAdvDeg  = 19.0f;
  }
  LOGF("SIM", "Applied preset: %s", preset.c_str());
}
