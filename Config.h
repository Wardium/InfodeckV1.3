#pragma once
/*
 * ============================================================================
 *  Config.h — Hardware Pinout, Master Defaults, Macros & Core Data Types
 * ============================================================================
 */

#include <Arduino.h>
#include <WiFi.h>
#include "esp_system.h"

// ============================================================================
//  1. HARDWARE PINOUT (LOCKED TO SOLDERED PCB)
// ============================================================================
#define PIN_12V_SENSE   1    // ADC1_CH0 (Voltage divider: ~16V -> 3.3V)
#define PIN_AUX_2       2    // Spare I/O (PIN 2)
#define PIN_LDR         3    // ADC1_CH2 Photoresistor (next to Red LED)
#define PIN_N_SENSE     4    // Neutral Sense (Grounded = Neutral)
#define PIN_RLY_IGN     5    // RLY 1 — Ignition & Accessories
#define PIN_RLY_START   6    // RLY 2 — Starter Crank
#define PIN_BLINKER     7    // Blinker Sense
#define PIN_DOOR        8    // Door Switch (Grounded = Door Open)
#define PIN_AUX_1       9    // Spare I/O (PIN 1)
#define PIN_AUX_3       10   // Spare I/O (PIN 3)
#define PIN_BUZZER      12   // Passive Buzzer (PWM tone)
#define PIN_LED_GREEN   13   // Green LED
#define PIN_LED_RED     14   // Red LED
#define PIN_LCD_SDA     15   // I2C LCD SDA
#define PIN_LCD_SCL     16   // I2C LCD SCL
#define PIN_DF_TX       17   // ESP32 UART1 TX -> DFPlayer RX (Pin 2)
#define PIN_DF_RX       18   // ESP32 UART1 RX <- DFPlayer TX (Pin 3)
#define PIN_LOCK        46   // Lock Pulse Sense (Step-down, rests LOW)

// ============================================================================
//  2. MASTER CONFIGURATION DEFAULTS
// ============================================================================
#define CONFIG_NVS_VERSION        103   // Bumped for VCT Performance HUD (HP + Timing)

#define DEBUG_SERIAL              true
#define DEBUG_HEARTBEAT_MS        2000

#define INPUT_POLL_MS             20
#define VOLT_POLL_NORMAL_MS       250
#define VOLT_POLL_CRANK_MS        25
#define LDR_POLL_MS               1000
#define LDR_RED_LED_SETTLE_MS     80
#define WIFI_CONNECT_GRACE_MS     3000

#define LCD_I2C_ADDR              0x27
#define LCD_COLS                  16
#define LCD_ROWS                  2

#define DEFAULT_WIFI_SSID         "TruckInfoDeck"
#define DEFAULT_WIFI_PASS         "f250superduty"
#define DEFAULT_WIFI_CHANNEL      6
#define DEFAULT_WIFI_TX_PWR       WIFI_POWER_8_5dBm

// --- 12V Voltage Divider & Thresholds ---
#define DEFAULT_VOLT_SCALE        4.85f
#define DEFAULT_VOLT_OFFSET       0.00f
#define DEFAULT_ALT_ON_VOLTS      13.50f
#define DEFAULT_ENG_OFF_VOLTS     13.05f
#define DEFAULT_KEY_DROP_VOLTS    0.35f

// --- Sensors & Polarity ---
#define DEFAULT_LDR_THRESHOLD     1800
#define DEFAULT_LDR_HIGH_BRIGHT   true
#define DEFAULT_RELAY_ACT_HIGH    true
#define DEFAULT_DOOR_ACT_LOW      true
#define DEFAULT_NEUT_ACT_LOW      true
#define DEFAULT_BLINK_ACT_HIGH    true
#define DEFAULT_LOCK_ACT_HIGH     true
#define DEFAULT_DEBOUNCE_MS       40

// --- DFPlayer Audio (1.33s Door Chime + Blinker Volume Fade) ---
#define DEFAULT_DF_VOLUME         22
#define DEFAULT_DOOR_FOLDER       1
#define DEFAULT_DOOR_TRACK        1
#define DEFAULT_DOOR_DUR_MS       1330
#define DEFAULT_BLINK_FOLDER      2
#define DEFAULT_BLINK_TRACK       1
#define DEFAULT_BLINK_DUR_MS      300
#define DEFAULT_BLINK_LOUD_CLICKS 5
#define DEFAULT_BLINK_FADE_CLICKS 3
#define DEFAULT_BLINK_QUIET_VOL   9
#define DEFAULT_BLINK_RESET_MS    2500

// --- LCD Greeting, Splash & Timeouts ---
#define DEFAULT_MSG_MORNING       "Good Morning"
#define DEFAULT_MSG_EVENING       "Good Evening"
#define DEFAULT_GREET_ANIM        0
#define DEFAULT_GREET_HOLD_MS     3000
#define DEFAULT_LCD_IDLE_MS       120000
#define DEFAULT_SLEEP_IDLE_MS     300000
#define DEFAULT_ENABLE_LSLEEP     false
#define DEFAULT_SEC_LED_INT_MS    2500
#define DEFAULT_SEC_LED_ON_MS     70

// --- Startup Splash & Performance (VCT) Screen ---
#define DEFAULT_SPLASH_LINE1      "F350 KING RANCH"
#define DEFAULT_SPLASH_LINE2      "    LIMITED     "
#define DEFAULT_SPLASH_MS         2200
#define DEFAULT_PROCHARGER_ON     false
#define DEFAULT_HP_MAF_MULT       1.25f // Gas N/A rule: ~1.25 flywheel HP per g/s MAF

// --- Remote Start Parameters & Smart Safety Limits ---
#define DEFAULT_LOCK_PULSES       3
#define DEFAULT_LOCK_WINDOW_MS    5000
#define DEFAULT_IGN_PRECRANK_MS   3000
#define DEFAULT_MAX_CRANK_MS      5000
#define DEFAULT_REMOTE_RUN_MS     300000
#define DEFAULT_RS_BLOCK_VOLTS    14.00f
#define DEFAULT_RS_LOW_VOLT_CUT   10.00f
#define DEFAULT_RS_MAX_SPEED_KMH  1.0f

// --- OBD-II BLE ("IOS-Vlink") & Drivetrain ---
#define DEFAULT_BLE_NAME          "IOS-Vlink"
#define DEFAULT_OBD_PROTO         "ATSP6"
#define DEFAULT_TANK_LITERS       143.8f
#define DEFAULT_ECON_WINDOW_KM    100.0f
#define DEFAULT_DIFF_RATIO        3.73f
#define DEFAULT_TIRE_CIRC_M       2.52f
#define DEFAULT_GEAR_0            5.79f
#define DEFAULT_GEAR_1            3.30f
#define DEFAULT_GEAR_2            2.10f
#define DEFAULT_GEAR_3            1.31f
#define DEFAULT_GEAR_4            1.00f
#define DEFAULT_GEAR_5            0.72f
#define DEFAULT_OPT_RPM_MIN       1450
#define DEFAULT_OPT_RPM_MAX       2250

// ============================================================================
//  3. UTILITY MACROS
// ============================================================================
#if DEBUG_SERIAL
  #define LOGF(tag, fmt, ...) Serial.printf("[%8lu][%-6s] " fmt "\n", millis(), tag, ##__VA_ARGS__)
#else
  #define LOGF(tag, fmt, ...) ((void)0)
#endif

#define hasElapsed(startMs, durMs) ((int32_t)(millis() - (uint32_t)(startMs)) >= (int32_t)(durMs))

// ============================================================================
//  4. SHARED ENUMS & STRUCTS
// ============================================================================
enum SystemMode {
  SYS_OFF_AWAKE,
  SYS_OFF_SLEEP,
  SYS_REMOTE_START,
  SYS_DRIVING
};

enum RemoteStage {
  RS_NONE,
  RS_IGN_WAIT,
  RS_CRANKING,
  RS_RUNNING,
  RS_FAULT_SHOW
};

enum SimScreenMode : uint8_t {
  SIM_SCR_AUTO       = 0,  // Follow live state machine
  SIM_SCR_OFF        = 1,  // Force LCD backlight OFF
  SIM_SCR_GREETING   = 2,  // Play Day/Night animated greeting
  SIM_SCR_SPLASH     = 3,  // Play F350 Wave Turn-On splash -> HUD
  SIM_SCR_PERF_INTRO = 4,  // Play Performance Mode (VCT) wave -> Perf HUD
  SIM_SCR_TURNOFF    = 5,  // Play Turn-Off curtain-close animation
  SIM_SCR_ECONOMY    = 6,  // Force standard Economy / Gear / Scale HUD
  SIM_SCR_PROCHARGER = 7,  // Force Performance HUD (HP / RPM / Timing / Load)
  SIM_SCR_OBD_SCAN   = 8   // Force "OBD: SCANNING..." fallback screen
};

struct DeckConfig {
  char     wifiSsid[32];
  char     wifiPass[32];
  float    voltScale;
  float    voltOffset;
  float    altOnVolts;
  float    engOffVolts;
  float    keyDropVolts;
  int      ldrThreshold;
  bool     ldrHighIsBright;
  bool     relayActiveHigh;
  bool     doorActiveLow;
  bool     neutralActiveLow;
  bool     blinkerActiveHigh;
  bool     lockActiveHigh;
  uint16_t debounceMs;
  uint8_t  dfVolume;
  uint8_t  doorFolder;
  uint8_t  doorTrack;
  uint32_t doorTrackMs;
  uint8_t  blinkFolder;
  uint8_t  blinkTrack;
  uint32_t blinkTrackMs;
  uint8_t  blinkLoudClicks;
  uint8_t  blinkFadeClicks;
  uint8_t  blinkQuietVol;
  uint32_t blinkResetMs;
  char     msgMorning[17];
  char     msgEvening[17];
  uint8_t  greetAnim;
  uint32_t greetHoldMs;
  uint32_t lcdIdleMs;
  uint32_t sleepIdleMs;
  bool     enableLightSleep;
  uint32_t secLedIntMs;
  uint16_t secLedOnMs;
  char     splash1[17];
  char     splash2[17];
  uint32_t splashMs;
  bool     prochargerMode;
  float    hpMafFactor;
  uint8_t  lockPulses;
  uint32_t lockWindowMs;
  uint32_t ignPreCrankMs;
  uint32_t maxCrankMs;
  uint32_t remoteRunMs;
  float    rsBlockVolts;
  float    rsLowVoltCut;
  float    rsMaxSpeedKmh;
  char     bleName[32];
  char     obdProto[8];
  float    tankLiters;
  float    econWindowKm;
  float    diffRatio;
  float    tireCircM;
  float    gearRatios[6];
  uint16_t optRpmMin;
  uint16_t optRpmMax;
};

struct DebouncedPin {
  uint8_t  pin;
  bool     activeLow;
  bool     stableState;
  bool     lastRaw;
  uint32_t lastChangeMs;
};

struct BeepStep {
  uint16_t freq;
  uint16_t durMs;
};

struct ObdData {
  bool     bleConnected = false;
  bool     elmInitialized = false;
  float    rpm = 0.0f;
  float    speedKmh = 0.0f;
  float    mafGs = 0.0f;
  float    fuelPct = 50.0f;
  float    timingAdvDeg = 14.0f; // Ignition timing advance (deg BTDC, PID 010E)
  float    estHp = 0.0f;         // Estimated live flywheel HP from MAF
  float    loadPct = 0.0f;
  float    instL100 = 0.0f;
  float    avgL100 = 16.5f;
  float    kmLeft = 400.0f;
  char     gear = 'N';
  uint32_t lastUpdateMs = 0;
};

struct SimState {
  bool          enabled         = false;
  bool          engineRunning   = false;
  bool          keyInIgnition   = false;
  bool          autoFireOnCrank = true;
  float         volts           = 12.4f;
  bool          neutralOn       = true;
  bool          doorOpen        = false;
  bool          blinkerOn       = false;
  int           ldrRaw          = 2600;
  bool          obdConnected    = true;
  bool          obdSignal       = false;
  float         rpm             = 0.0f;
  float         speedKmh        = 0.0f;
  float         pedalPct        = 0.0f;
  float         fuelPct         = 65.0f;
  float         timingAdvDeg    = 14.0f; // Simulated ignition timing advance (° BTDC)
  bool          perfMode        = false;
  SimScreenMode screenOverride  = SIM_SCR_AUTO;
};