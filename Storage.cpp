#include "Storage.h"
#include "ObdBle.h"

DeckConfig         cfg;
Preferences        prefs;
uint32_t           bootCount = 0;
esp_reset_reason_t bootResetReason = ESP_RST_UNKNOWN;

void loadDefaultConfig() {
  strlcpy(cfg.wifiSsid, DEFAULT_WIFI_SSID, sizeof(cfg.wifiSsid));
  strlcpy(cfg.wifiPass, DEFAULT_WIFI_PASS, sizeof(cfg.wifiPass));
  cfg.voltScale        = DEFAULT_VOLT_SCALE;
  cfg.voltOffset       = DEFAULT_VOLT_OFFSET;
  cfg.altOnVolts       = DEFAULT_ALT_ON_VOLTS;
  cfg.engOffVolts      = DEFAULT_ENG_OFF_VOLTS;
  cfg.keyDropVolts     = DEFAULT_KEY_DROP_VOLTS;
  cfg.ldrThreshold     = DEFAULT_LDR_THRESHOLD;
  cfg.ldrHighIsBright  = DEFAULT_LDR_HIGH_BRIGHT;
  cfg.relayActiveHigh  = DEFAULT_RELAY_ACT_HIGH;
  cfg.doorActiveLow    = DEFAULT_DOOR_ACT_LOW;
  cfg.neutralActiveLow = DEFAULT_NEUT_ACT_LOW;
  cfg.blinkerActiveHigh= DEFAULT_BLINK_ACT_HIGH;
  cfg.lockActiveHigh   = DEFAULT_LOCK_ACT_HIGH;
  cfg.debounceMs       = DEFAULT_DEBOUNCE_MS;
  cfg.dfVolume         = DEFAULT_DF_VOLUME;
  cfg.doorFolder       = DEFAULT_DOOR_FOLDER;
  cfg.doorTrack        = DEFAULT_DOOR_TRACK;
  cfg.doorTrackMs      = DEFAULT_DOOR_DUR_MS;
  cfg.blinkFolder      = DEFAULT_BLINK_FOLDER;
  cfg.blinkTrack       = DEFAULT_BLINK_TRACK;
  cfg.blinkTrackMs     = DEFAULT_BLINK_DUR_MS;
  cfg.blinkLoudClicks  = DEFAULT_BLINK_LOUD_CLICKS;
  cfg.blinkFadeClicks  = DEFAULT_BLINK_FADE_CLICKS;
  cfg.blinkQuietVol    = DEFAULT_BLINK_QUIET_VOL;
  cfg.blinkResetMs     = DEFAULT_BLINK_RESET_MS;
  strlcpy(cfg.msgMorning, DEFAULT_MSG_MORNING, sizeof(cfg.msgMorning));
  strlcpy(cfg.msgEvening, DEFAULT_MSG_EVENING, sizeof(cfg.msgEvening));
  cfg.greetAnim        = DEFAULT_GREET_ANIM;
  cfg.greetHoldMs      = DEFAULT_GREET_HOLD_MS;
  cfg.lcdIdleMs        = DEFAULT_LCD_IDLE_MS;
  cfg.sleepIdleMs      = DEFAULT_SLEEP_IDLE_MS;
  cfg.enableLightSleep = DEFAULT_ENABLE_LSLEEP;
  cfg.secLedIntMs      = DEFAULT_SEC_LED_INT_MS;
  cfg.secLedOnMs       = DEFAULT_SEC_LED_ON_MS;
  strlcpy(cfg.splash1, DEFAULT_SPLASH_LINE1, sizeof(cfg.splash1));
  strlcpy(cfg.splash2, DEFAULT_SPLASH_LINE2, sizeof(cfg.splash2));
  cfg.splashMs         = DEFAULT_SPLASH_MS;
  cfg.prochargerMode   = DEFAULT_PROCHARGER_ON;
  cfg.hpMafFactor      = DEFAULT_HP_MAF_MULT;
  cfg.lockPulses       = DEFAULT_LOCK_PULSES;
  cfg.lockWindowMs     = DEFAULT_LOCK_WINDOW_MS;
  cfg.ignPreCrankMs    = DEFAULT_IGN_PRECRANK_MS;
  cfg.maxCrankMs       = DEFAULT_MAX_CRANK_MS;
  cfg.remoteRunMs      = DEFAULT_REMOTE_RUN_MS;
  cfg.rsBlockVolts     = DEFAULT_RS_BLOCK_VOLTS;
  cfg.rsLowVoltCut     = DEFAULT_RS_LOW_VOLT_CUT;
  cfg.rsMaxSpeedKmh    = DEFAULT_RS_MAX_SPEED_KMH;
  strlcpy(cfg.bleName, DEFAULT_BLE_NAME, sizeof(cfg.bleName));
  strlcpy(cfg.obdProto, DEFAULT_OBD_PROTO, sizeof(cfg.obdProto));
  cfg.tankLiters       = DEFAULT_TANK_LITERS;
  cfg.econWindowKm     = DEFAULT_ECON_WINDOW_KM;
  cfg.diffRatio        = DEFAULT_DIFF_RATIO;
  cfg.tireCircM        = DEFAULT_TIRE_CIRC_M;
  cfg.gearRatios[0]    = DEFAULT_GEAR_0;
  cfg.gearRatios[1]    = DEFAULT_GEAR_1;
  cfg.gearRatios[2]    = DEFAULT_GEAR_2;
  cfg.gearRatios[3]    = DEFAULT_GEAR_3;
  cfg.gearRatios[4]    = DEFAULT_GEAR_4;
  cfg.gearRatios[5]    = DEFAULT_GEAR_5;
  cfg.optRpmMin        = DEFAULT_OPT_RPM_MIN;
  cfg.optRpmMax        = DEFAULT_OPT_RPM_MAX;
}

void saveConfig() {
  prefs.begin("infodeck", false);
  prefs.putBytes("cfg", &cfg, sizeof(DeckConfig));
  prefs.putUInt("ver", CONFIG_NVS_VERSION);
  prefs.end();
  LOGF("NVS", "Config saved (%u bytes)", (unsigned)sizeof(DeckConfig));
}

void loadConfig() {
  loadDefaultConfig();
  prefs.begin("infodeck", false);
  bootCount = prefs.getUInt("bootCnt", 0) + 1;
  prefs.putUInt("bootCnt", bootCount);
  uint32_t ver = prefs.getUInt("ver", 0);
  if (ver == CONFIG_NVS_VERSION && prefs.getBytesLength("cfg") == sizeof(DeckConfig)) {
    prefs.getBytes("cfg", &cfg, sizeof(DeckConfig));
    LOGF("NVS", "Loaded saved config (ver=%u, boot#%u)", ver, bootCount);
  } else {
    LOGF("NVS", "Using default config (ver=%u, boot#%u)", ver, bootCount);
  }
  obd.avgL100 = prefs.getFloat("avgL100", 16.5f);
  prefs.end();
}

void saveAvgEconomy(float avgL100) {
  prefs.begin("infodeck", false);
  prefs.putFloat("avgL100", avgL100);
  prefs.end();
}

const char* resetReasonShort(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_EXT:       return "EXT_RST";
    case ESP_RST_SW:        return "SW_RST";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT!";
    case ESP_RST_SDIO:      return "SDIO";
    default:                return "UNKNOWN";
  }
}