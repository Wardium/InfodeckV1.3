#include "Display.h"
#include "Storage.h"
#include "Hardware.h"
#include "ObdBle.h"
#include "SimMode.h"

bool greetActive = false;

// Greeting Animation State
static uint32_t greetStartMs    = 0;
static bool     greetBlanked    = false;
static String   activeGreeting  = "";
static uint8_t  greetAnimStep   = 0;
static uint32_t greetAnimLastMs = 0;

// Non-Blocking Wave / Curtain Transition Engine
enum LcdAnimType : uint8_t {
  ANIM_NONE = 0,
  ANIM_SPLASH_ON,    // Diagonal wave reveals F350 splash -> sweeps into HUD (or Perf intro)
  ANIM_PERF_INTRO,   // Diagonal wave reveals PERFORMANCE MODE -> sweeps into ProCharger HUD
  ANIM_TURN_OFF      // Shows SHUTTING DOWN -> dual wave curtains close to center -> LCD OFF
};

static LcdAnimType curAnim       = ANIM_NONE;
static uint8_t     animPhase     = 0;
static int         animStep      = 0;
static uint32_t    animLastMs    = 0;
static uint32_t    animHoldStart = 0;
static char        animLine0[17] = "                ";
static char        animLine1[17] = "                ";

// Custom 5x8 Wave Glyphs loaded into HD44780 CGRAM slots 0..4
static uint8_t WAVE_LEAD[8]   = {0x01, 0x03, 0x07, 0x07, 0x07, 0x07, 0x03, 0x01}; // Right-side thin crest
static uint8_t WAVE_MID[8]    = {0x0F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x0F}; // Rounded solid crest
static uint8_t WAVE_TRAIL[8]  = {0x10, 0x18, 0x1C, 0x1C, 0x1C, 0x1C, 0x18, 0x10}; // Left-side trailing edge
static uint8_t WAVE_BAR_L[8]  = {0x1C, 0x1C, 0x1C, 0x1C, 0x1C, 0x1C, 0x1C, 0x1C}; // Left curtain edge
static uint8_t WAVE_BAR_R[8]  = {0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07, 0x07}; // Right curtain edge

static void padLine16(char dst[17], const char* src) {
  memset(dst, ' ', 16);
  dst[16] = '\0';
  size_t len = min((size_t)16, strlen(src));
  memcpy(dst, src, len);
}

void initLcdAnimations() {
  if (!lcdFound) return;
  lcd.createChar(0, WAVE_LEAD);
  lcd.createChar(1, WAVE_MID);
  lcd.createChar(2, WAVE_TRAIL);
  lcd.createChar(3, WAVE_BAR_L);
  lcd.createChar(4, WAVE_BAR_R);
}

void cancelLcdAnimation() {
  curAnim = ANIM_NONE;
}

bool isLcdAnimActive() {
  return curAnim != ANIM_NONE;
}

// Draws a diagonal wave reveal (waveFront moves 0..20) uncovering `target` text behind it
static void drawWaveRevealRow(uint8_t row, const char target[17], int waveFront) {
  if (!lcdFound) return;
  lcd.setCursor(0, row);
  for (int c = 0; c < LCD_COLS; c++) {
    if (c < waveFront - 2)       lcd.write((uint8_t)target[c]);
    else if (c == waveFront - 2) lcd.write((uint8_t)2); // Trailing wave edge
    else if (c == waveFront - 1) lcd.write((uint8_t)1); // Solid wave crest
    else if (c == waveFront)     lcd.write((uint8_t)0); // Leading wave edge
    else                         lcd.write(' ');
  }
}

// Draws a diagonal wave wipe clearing `prevText` to blank ahead of switching HUDs
static void drawWaveWipeRow(uint8_t row, const char prevText[17], int waveFront) {
  if (!lcdFound) return;
  lcd.setCursor(0, row);
  for (int c = 0; c < LCD_COLS; c++) {
    if (c < waveFront - 2)       lcd.write(' ');
    else if (c == waveFront - 2) lcd.write((uint8_t)2);
    else if (c == waveFront - 1) lcd.write((uint8_t)1);
    else if (c == waveFront)     lcd.write((uint8_t)0);
    else                         lcd.write((uint8_t)prevText[c]);
  }
}

// Draws symmetric left+right curtains closing toward the center (step 0..8)
static void drawCurtainCloseRow(uint8_t row, const char text[17], int step) {
  if (!lcdFound) return;
  lcd.setCursor(0, row);
  for (int c = 0; c < LCD_COLS; c++) {
    if (c < step - 1 || c > (LCD_COLS - step))  lcd.write(' ');
    else if (c == step - 1)                     lcd.write((uint8_t)4);
    else if (c == (LCD_COLS - step))            lcd.write((uint8_t)3);
    else                                        lcd.write((uint8_t)text[c]);
  }
}

void startTurnOnAnimation() {
  greetActive = false;
  setLcdBacklight(true);
  padLine16(animLine0, cfg.splash1);
  padLine16(animLine1, cfg.splash2);
  curAnim    = ANIM_SPLASH_ON;
  animPhase  = 0;
  animStep   = 0;
  animLastMs = 0;
  LOGF("LCD", "Starting Wave Turn-On Splash");
}

void startPerfModeAnimation() {
  greetActive = false;
  setLcdBacklight(true);
  padLine16(animLine0, "PERFORMANCE MODE");
  padLine16(animLine1, "  VCT ENABLED!  ");
  curAnim    = ANIM_PERF_INTRO;
  animPhase  = 0;
  animStep   = 0;
  animLastMs = 0;
  LOGF("LCD", "Starting Performance Mode (VCT) Intro Wave");
}


void startTurnOffAnimation() {
  greetActive = false;
  if (!lcdBacklightOn) {
    curAnim = ANIM_NONE;
    return;
  }
  padLine16(animLine0, "  SEE YA LATER  ");
  padLine16(animLine1, " SHUTTING DOWN  ");
  curAnim       = ANIM_TURN_OFF;
  animPhase     = 0;
  animStep      = 0;
  animHoldStart = millis();
  animLastMs    = 0;
  lcdWriteLine(0, animLine0);
  lcdWriteLine(1, animLine1);
  LOGF("LCD", "Starting Turn-Off Curtain Animation");
}

// Advances whichever wave/curtain animation is active. Returns true while active.
bool updateLcdAnimation() {
  if (curAnim == ANIM_NONE) return false;

  if (curAnim == ANIM_SPLASH_ON || curAnim == ANIM_PERF_INTRO) {
    if (animPhase == 0) {
      // Phase 0: Diagonal Wave Reveal (row 1 trails row 0 by 2 columns)
      if (hasElapsed(animLastMs, 35)) {
        animLastMs = millis();
        drawWaveRevealRow(0, animLine0, animStep);
        drawWaveRevealRow(1, animLine1, animStep - 2);
        animStep++;
        if (animStep > LCD_COLS + 4) {
          animPhase = 1;
          animHoldStart = millis();
        }
      }
    } else if (animPhase == 1) {
      // Phase 1: Hold full text on screen
      uint32_t holdDur = (curAnim == ANIM_PERF_INTRO) ? 1400 : cfg.splashMs;
      if (hasElapsed(animHoldStart, holdDur)) {
        animPhase = 2;
        animStep = 0;
        animLastMs = 0;
      }
    } else if (animPhase == 2) {
      // Phase 2: Diagonal Wave Wipe into the next screen
      if (hasElapsed(animLastMs, 28)) {
        animLastMs = millis();
        drawWaveWipeRow(0, animLine0, animStep);
        drawWaveWipeRow(1, animLine1, animStep - 2);
        animStep++;
        if (animStep > LCD_COLS + 4) {
          LcdAnimType finished = curAnim;
          curAnim = ANIM_NONE;
          // If Turn-On splash finished and ProCharger/Perf mode is active, chain straight into Perf banner
          bool usePerf = sim.enabled ? sim.perfMode : cfg.prochargerMode;
          if (finished == ANIM_SPLASH_ON && usePerf) {
            startPerfModeAnimation();
          }
        }
      }
    }
    return true;
  }

  if (curAnim == ANIM_TURN_OFF) {
    if (animPhase == 0) {
      // Phase 0: Brief goodbye text hold
      if (hasElapsed(animHoldStart, 750)) {
        animPhase = 1;
        animStep = 1;
        animLastMs = 0;
      }
    } else if (animPhase == 1) {
      // Phase 1: Dual wave curtains closing from both sides into the middle
      if (hasElapsed(animLastMs, 55)) {
        animLastMs = millis();
        drawCurtainCloseRow(0, animLine0, animStep);
        drawCurtainCloseRow(1, animLine1, animStep);
        animStep++;
        if (animStep > (LCD_COLS / 2) + 1) {
          curAnim = ANIM_NONE;
          setLcdBacklight(false);
        }
      }
    }
    return true;
  }

  return false;
}

void startGreeting() {
  cancelLcdAnimation();
  bool day = isDaylight();
  activeGreeting = day ? String(cfg.msgMorning) : String(cfg.msgEvening);
  LOGF("LCD", "Start greeting '%s' (LDR=%d, %s)", activeGreeting.c_str(), cachedLdrRaw, day ? "DAY" : "NIGHT");
  setLcdBacklight(true);
  if (lcdFound) lcd.clear();
  greetActive = true;
  greetBlanked = false;
  greetStartMs = millis();
  greetAnimStep = 0;
  greetAnimLastMs = 0;
  if (cfg.greetAnim == 2) lcdWriteLine(0, activeGreeting);
}

void updateGreetingAnimation() {
  if (!greetActive) return;

  if (!greetBlanked) {
    if (cfg.greetAnim == 0) {
      if (greetAnimStep <= activeGreeting.length() && hasElapsed(greetAnimLastMs, 75)) {
        greetAnimLastMs = millis();
        lcdWriteLine(0, activeGreeting.substring(0, greetAnimStep));
        greetAnimStep++;
      }
    } else if (cfg.greetAnim == 1) {
      if (greetAnimStep <= LCD_COLS && hasElapsed(greetAnimLastMs, 55)) {
        greetAnimLastMs = millis();
        int spaces = max(0, (int)LCD_COLS - (int)greetAnimStep);
        String line = "";
        for (int i = 0; i < spaces; i++) line += ' ';
        line += activeGreeting;
        lcdWriteLine(0, line);
        greetAnimStep++;
      }
    }

    if (hasElapsed(greetStartMs, cfg.greetHoldMs + 1200)) {
      if (lcdFound) lcd.clear();
      greetBlanked = true;
      LOGF("LCD", "Greeting blanked (backlight on for %lu ms)", (unsigned long)cfg.lcdIdleMs);
    }
  } else {
    if (hasElapsed(lcdTurnOnMs, cfg.lcdIdleMs)) {
      setLcdBacklight(false);
      greetActive = false;
      LOGF("LCD", "Idle backlight timeout — LCD OFF");
    }
  }
}

String buildEconomyScale() {
  if (obd.gear == 'N' || obd.speedKmh < 5.0f) return " [IDLE]";
  float mid = (cfg.optRpmMin + cfg.optRpmMax) * 0.5f;
  float halfSpan = max(200.0f, (cfg.optRpmMax - cfg.optRpmMin) * 0.5f);
  float norm = (obd.rpm - mid) / halfSpan;
  int pos = 2;
  if (norm < -1.1f)      pos = 0;
  else if (norm < -0.4f) pos = 1;
  else if (norm <= 0.4f) pos = 2;
  else if (norm <= 1.1f) pos = 3;
  else                   pos = 4;

  char bar[8] = "L-----H";
  bar[1 + pos] = '*';
  return String(bar);
}

static void drawEconomyHud() {
  char row0[17], row1[17];
  String scale = buildEconomyScale();
  snprintf(row0, sizeof(row0), "%4.1fL/100   GR:%c", obd.avgL100, obd.gear);
  int km = constrain((int)obd.kmLeft, 0, 999);
  snprintf(row1, sizeof(row1), "%3d left %7s", km, scale.c_str());
  lcdWriteLine(0, row0);
  lcdWriteLine(1, row1);
}

static void drawProchargerHud() {
  // Performance (VCT) HUD:
  // Row 0: "285HP   4800 RPM"
  // Row 1: "IGN+19° G:3  95%"
  char row0[17], row1[17];
  int hp   = constrain((int)roundf(obd.estHp), 0, 999);
  int rpm  = constrain((int)obd.rpm, 0, 9999);
  int adv  = constrain((int)roundf(obd.timingAdvDeg), -64, 63);
  int load = constrain((int)roundf(obd.loadPct), 0, 100);
  snprintf(row0, sizeof(row0), "%3dHP   %4d RPM", hp, rpm);
  snprintf(row1, sizeof(row1), "IGN%+3d\xDF G:%c %3d%%", adv, obd.gear, load);
  lcdWriteLine(0, row0);
  lcdWriteLine(1, row1);
}


static void drawObdScanHud() {
  char row0[17], row1[17];
  snprintf(row0, sizeof(row0), "OBD: SCANNING...");
  snprintf(row1, sizeof(row1), "BATT:%4.1fV  G:%c ", battVolts, obd.gear);
  lcdWriteLine(0, row0);
  lcdWriteLine(1, row1);
}

void renderDrivingLcd() {
  // Let wave splash or performance-mode intro finish before drawing live HUD
  if (updateLcdAnimation()) return;

  static uint32_t lastDrawMs = 0;
  if (!hasElapsed(lastDrawMs, 250)) return;
  lastDrawMs = millis();

  if (!obd.bleConnected) {
    drawObdScanHud();
    return;
  }

  bool useProcharger = sim.enabled ? sim.perfMode : cfg.prochargerMode;
  if (useProcharger) drawProchargerHud();
  else               drawEconomyHud();
}

void renderSimScreenOverride() {
  static uint32_t lastDrawMs = 0;

  if (sim.screenOverride == SIM_SCR_GREETING) {
    updateGreetingAnimation();
    return;
  }

  if (sim.screenOverride == SIM_SCR_SPLASH ||
      sim.screenOverride == SIM_SCR_PERF_INTRO ||
      sim.screenOverride == SIM_SCR_TURNOFF) {
    if (updateLcdAnimation()) return;
    // Once intro animations finish, show the target live HUD automatically
    if (sim.screenOverride == SIM_SCR_TURNOFF) return;
    if (!hasElapsed(lastDrawMs, 250)) return;
    lastDrawMs = millis();
    if (sim.screenOverride == SIM_SCR_PERF_INTRO || sim.perfMode) drawProchargerHud();
    else                                                          drawEconomyHud();
    return;
  }

  if (!hasElapsed(lastDrawMs, 200)) return;
  lastDrawMs = millis();

  switch (sim.screenOverride) {
    case SIM_SCR_OFF:
      if (lcdBacklightOn) setLcdBacklight(false);
      break;
    case SIM_SCR_ECONOMY:
      if (!lcdBacklightOn) setLcdBacklight(true);
      drawEconomyHud();
      break;
    case SIM_SCR_PROCHARGER:
      if (!lcdBacklightOn) setLcdBacklight(true);
      drawProchargerHud();
      break;
    case SIM_SCR_OBD_SCAN:
      if (!lcdBacklightOn) setLcdBacklight(true);
      drawObdScanHud();
      break;
    default:
      break;
  }
}