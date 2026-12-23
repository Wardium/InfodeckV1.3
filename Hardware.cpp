#include "Hardware.h"
#include "Storage.h"
#include "SimMode.h"

LiquidCrystal_I2C   lcd(LCD_I2C_ADDR, LCD_COLS, LCD_ROWS);
DFRobotDFPlayerMini dfPlayer;

bool     dfReady            = false;
bool     lcdFound           = false;
bool     lcdBacklightOn     = false;
bool     redLedState        = false;
bool     greenLedState      = false;
bool     rlyIgnState        = false;
bool     rlyStartState      = false;
bool     manualTestOverride = false;
uint32_t lcdTurnOnMs        = 0;

float    battVolts      = 0.0f;
int      rawVoltMv      = 0;
float    baselineVolts  = 0.0f;
uint32_t lastBaselineMs = 0;
int      cachedLdrRaw   = 0;
bool     cachedIsDay    = true;

// Tracks when Red LED was last turned OFF so LDR never reads during LED glow/decay
static uint32_t redLedOffMs   = 0;
static int8_t   currentDfVol  = -1;

DebouncedPin inDoor      = {PIN_DOOR,       true,  false, false, 0};
DebouncedPin inNeutral   = {PIN_N_SENSE,    true,  false, false, 0};
DebouncedPin inParkBrake = {PIN_PARK_BRAKE, true,  false, false, 0};
DebouncedPin inBlinker   = {PIN_BLINKER,    false, false, false, 0};
DebouncedPin inLock      = {PIN_LOCK,       false, false, false, 0};

static const BeepStep* curBeepSeq     = nullptr;
static uint8_t         curBeepLen     = 0;
static uint8_t         curBeepIdx     = 0;
static uint32_t        curBeepStartMs = 0;

const BeepStep BEEP_STARTUP[7]  = {{1047, 90}, {0, 25}, {1319, 90}, {0, 25}, {1568, 90}, {0, 25}, {2093, 180}};
const BeepStep BEEP_SENSED[3]   = {{1800, 90}, {0, 60}, {2200, 90}};
const BeepStep BEEP_IGN_ON[3]   = {{1200, 150}, {0, 80}, {1600, 200}};
const BeepStep BEEP_CRANK[5]    = {{2400, 80}, {0, 60}, {2400, 80}, {0, 60}, {2400, 80}};
const BeepStep BEEP_STARTED[3]  = {{1500, 100}, {2000, 100}, {2600, 220}};
const BeepStep BEEP_SHUTDOWN[3] = {{2000, 140}, {0, 60}, {1200, 250}};
const BeepStep BEEP_FAULT[5]    = {{500, 300}, {0, 120}, {500, 300}, {0, 120}, {500, 400}};

void scanI2CBus() {
  LOGF("I2C", "Scanning I2C bus (SDA=%d, SCL=%d)...", PIN_LCD_SDA, PIN_LCD_SCL);
  int count = 0;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      LOGF("I2C", "  -> Found device at 0x%02X%s", addr, (addr == LCD_I2C_ADDR) ? " (MATCHES LCD)" : "");
      if (addr == LCD_I2C_ADDR) lcdFound = true;
      count++;
    }
  }
  if (count == 0) LOGF("I2C", "  -> WARNING: No I2C devices found!");
}

void applyPinPolarities() {
  inDoor.activeLow      = cfg.doorActiveLow;
  inNeutral.activeLow   = cfg.neutralActiveLow;
  inParkBrake.activeLow = cfg.parkBrakeActiveLow;
  inBlinker.activeLow   = !cfg.blinkerActiveHigh;
  inLock.activeLow      = !cfg.lockActiveHigh;

  pinMode(PIN_DOOR,       cfg.doorActiveLow      ? INPUT_PULLUP : INPUT_PULLDOWN);
  pinMode(PIN_N_SENSE,    cfg.neutralActiveLow   ? INPUT_PULLUP : INPUT_PULLDOWN);
  pinMode(PIN_PARK_BRAKE, cfg.parkBrakeActiveLow ? INPUT_PULLUP : INPUT_PULLDOWN);
  pinMode(PIN_BLINKER,    cfg.blinkerActiveHigh  ? INPUT_PULLDOWN : INPUT_PULLUP);
  pinMode(PIN_LOCK,       cfg.lockActiveHigh     ? INPUT_PULLDOWN : INPUT_PULLUP);
}

// Pre-loads OFF logic level BEFORE setting OUTPUT so active-LOW relays never click at boot
void initRelayPinsSafe() {
  int offLevel = cfg.relayActiveHigh ? LOW : HIGH;
  digitalWrite(PIN_RLY_IGN,   offLevel);
  digitalWrite(PIN_RLY_START, offLevel);
  pinMode(PIN_RLY_IGN,   OUTPUT);
  pinMode(PIN_RLY_START, OUTPUT);
  digitalWrite(PIN_RLY_IGN,   offLevel);
  digitalWrite(PIN_RLY_START, offLevel);
  rlyIgnState   = false;
  rlyStartState = false;
}

void forcePhysicalRelaysOff() {
  int offLevel = cfg.relayActiveHigh ? LOW : HIGH;
  digitalWrite(PIN_RLY_IGN,   offLevel);
  digitalWrite(PIN_RLY_START, offLevel);
}

void syncPhysicalRelays() {
  if (sim.enabled) {
    forcePhysicalRelaysOff();
    return;
  }
  digitalWrite(PIN_RLY_IGN,   (rlyIgnState   == cfg.relayActiveHigh) ? HIGH : LOW);
  digitalWrite(PIN_RLY_START, (rlyStartState == cfg.relayActiveHigh) ? HIGH : LOW);
}

void setRelay(uint8_t pin, bool on, bool &stateVar) {
  if (sim.enabled) {
    forcePhysicalRelaysOff();
    if (stateVar != on) {
      LOGF("SIM", "VIRTUAL RELAY GPIO %d (%s) -> %s [PHYSICAL PIN LOCKED OFF]",
           pin, (pin == PIN_RLY_IGN) ? "RLY1_IGN" : "RLY2_START", on ? "ON" : "OFF");
    }
    stateVar = on;
    return;
  }

  int pinLevel = (on == cfg.relayActiveHigh) ? HIGH : LOW;
  if (stateVar != on) {
    LOGF("RELAY", "GPIO %d (%s) -> %s (level=%s, actHigh=%d)",
         pin, (pin == PIN_RLY_IGN) ? "RLY1_IGN" : "RLY2_START",
         on ? "ON" : "OFF", pinLevel == HIGH ? "HIGH" : "LOW", cfg.relayActiveHigh);
  }
  stateVar = on;
  digitalWrite(pin, pinLevel);
}

void setRedLed(bool on) {
  if (redLedState && !on) {
    redLedOffMs = millis(); // Start CdS dark-recovery timer
  }
  redLedState = on;
  digitalWrite(PIN_LED_RED, on ? HIGH : LOW);
}

void setGreenLed(bool on) {
  greenLedState = on;
  digitalWrite(PIN_LED_GREEN, on ? HIGH : LOW);
}

void setLcdBacklight(bool on) {
  lcdBacklightOn = on;
  if (!lcdFound) return;
  if (on) {
    lcd.backlight();
    lcdTurnOnMs = millis();
  } else {
    lcd.clear();
    lcd.noBacklight();
  }
}

void lcdWriteLine(uint8_t row, const String &text) {
  if (!lcdFound) return;
  char buf[LCD_COLS + 1];
  memset(buf, ' ', LCD_COLS);
  buf[LCD_COLS] = '\0';
  size_t len = min((size_t)LCD_COLS, text.length());
  memcpy(buf, text.c_str(), len);
  lcd.setCursor(0, row);
  lcd.print(buf);
}

void startBuzzer(const BeepStep* seq, uint8_t len) {
  curBeepSeq = seq;
  curBeepLen = len;
  curBeepIdx = 0;
  curBeepStartMs = millis();
  if (seq[0].freq > 0) tone(PIN_BUZZER, seq[0].freq);
  else noTone(PIN_BUZZER);
}

void updateBuzzer() {
  if (!curBeepSeq) return;
  if (hasElapsed(curBeepStartMs, curBeepSeq[curBeepIdx].durMs)) {
    curBeepIdx++;
    if (curBeepIdx >= curBeepLen) {
      noTone(PIN_BUZZER);
      curBeepSeq = nullptr;
      return;
    }
    curBeepStartMs = millis();
    if (curBeepSeq[curBeepIdx].freq > 0) tone(PIN_BUZZER, curBeepSeq[curBeepIdx].freq);
    else noTone(PIN_BUZZER);
  }
}

/*
 * STRICT LDR ISOLATION (Red LED sits physically beside the photoresistor):
 *  - forceLedOff == false (background polls): NEVER reads if Red LED is ON or
 *    turned off less than LDR_RED_LED_SETTLE_MS (80 ms) ago; returns cached value.
 *  - forceLedOff == true (door greeting / boot): forces Red LED OFF, waits the
 *    full CdS dark-recovery window, reads ADC, and leaves Red LED OFF.
 */
int readPhotoresistorSafe(bool forceLedOff) {
  if (sim.enabled) {
    cachedLdrRaw = sim.ldrRaw;
    cachedIsDay = cfg.ldrHighIsBright ? (cachedLdrRaw >= cfg.ldrThreshold) : (cachedLdrRaw <= cfg.ldrThreshold);
    return cachedLdrRaw;
  }

  if (!forceLedOff) {
    if (redLedState || !hasElapsed(redLedOffMs, LDR_RED_LED_SETTLE_MS)) {
      return cachedLdrRaw;
    }
  } else {
    if (redLedState) {
      setRedLed(false);
    }
    uint32_t waited = millis() - redLedOffMs;
    if (waited < LDR_RED_LED_SETTLE_MS) {
      delay(LDR_RED_LED_SETTLE_MS - waited);
    }
  }

  uint32_t sum = 0;
  for (int i = 0; i < 4; i++) {
    sum += analogRead(PIN_LDR);
  }
  cachedLdrRaw = (int)(sum / 4);
  cachedIsDay = cfg.ldrHighIsBright ? (cachedLdrRaw >= cfg.ldrThreshold) : (cachedLdrRaw <= cfg.ldrThreshold);
  return cachedLdrRaw;
}

bool isDaylight() {
  readPhotoresistorSafe(true);
  return cachedIsDay;
}

float readBatteryVoltage() {
  if (sim.enabled) {
    battVolts = sim.volts;
    rawVoltMv = (int)(((sim.volts - cfg.voltOffset) / max(0.1f, cfg.voltScale)) * 1000.0f);
    return battVolts;
  }

  uint32_t sumMv = 0;
  for (int i = 0; i < 8; i++) {
    sumMv += analogReadMilliVolts(PIN_12V_SENSE);
  }
  rawVoltMv = (int)(sumMv / 8);
  battVolts = ((float)rawVoltMv / 1000.0f) * cfg.voltScale + cfg.voltOffset;
  return battVolts;
}

bool updateDebounced(DebouncedPin &d, uint16_t overrideDebounceMs) {
  uint16_t dbMs = (overrideDebounceMs > 0) ? overrideDebounceMs : cfg.debounceMs;
  bool raw = digitalRead(d.pin);
  if (d.activeLow) raw = !raw;
  if (raw != d.lastRaw) {
    d.lastRaw = raw;
    d.lastChangeMs = millis();
  }
  if (hasElapsed(d.lastChangeMs, dbMs)) {
    d.stableState = raw;
  }
  return d.stableState;
}

void setDfVolume(uint8_t vol) {
  vol = constrain(vol, (uint8_t)0, (uint8_t)30);
  if (!dfReady || currentDfVol == (int8_t)vol) return;
  dfPlayer.volume(vol);
  currentDfVol = (int8_t)vol;
  delay(25);
}

void playDfTrack(uint8_t folder, uint8_t track, int8_t volumeOverride) {
  uint8_t targetVol = (volumeOverride >= 0) ? (uint8_t)constrain(volumeOverride, 0, 30) : cfg.dfVolume;
  LOGF("AUDIO", "Play folder=%u track=%u vol=%u (dfReady=%d)", folder, track, targetVol, dfReady);
  if (!dfReady) return;
  setDfVolume(targetVol);
  dfPlayer.playFolder(folder, track);
}
