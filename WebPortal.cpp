#include "WebPortal.h"
#include "WebUI.h"
#include "Config.h"
#include "Storage.h"
#include "Hardware.h"
#include "Display.h"
#include "ObdBle.h"
#include "RemoteStart.h"
#include "PowerModes.h"
#include "SimMode.h"

WebServer server(80);

static String jsonEscape(const char* src) {
  String out;
  out.reserve(strlen(src) + 4);
  for (size_t i = 0; src[i]; i++) {
    if (src[i] == '"' || src[i] == '\\') out += '\\';
    out += src[i];
  }
  return out;
}

static String buildSimJson() {
  char j[560];
  snprintf(j, sizeof(j),
    "{\"enabled\":%s,\"engineRunning\":%s,\"keyInIgnition\":%s,\"autoFireOnCrank\":%s,"
    "\"volts\":%.2f,\"neutralOn\":%s,\"parkBrakeOn\":%s,\"doorOpen\":%s,\"blinkerOn\":%s,"
    "\"ldrRaw\":%d,\"obdConnected\":%s,\"obdSignal\":%s,\"pcFound\":%s,\"rpm\":%.0f,\"speedKmh\":%.0f,"
    "\"pedalPct\":%.0f,\"fuelPct\":%.0f,\"timingAdvDeg\":%.0f,"
    "\"perfMode\":%s,\"screenOverride\":%u}",
    sim.enabled ? "true" : "false",
    sim.engineRunning ? "true" : "false",
    sim.keyInIgnition ? "true" : "false",
    sim.autoFireOnCrank ? "true" : "false",
    sim.volts,
    sim.neutralOn ? "true" : "false",
    sim.parkBrakeOn ? "true" : "false",
    sim.doorOpen ? "true" : "false",
    sim.blinkerOn ? "true" : "false",
    sim.ldrRaw,
    sim.obdConnected ? "true" : "false",
    sim.obdSignal ? "true" : "false",
    sim.pcFound ? "true" : "false",
    sim.rpm, sim.speedKmh, sim.pedalPct, sim.fuelPct, sim.timingAdvDeg,
    sim.perfMode ? "true" : "false",
    (unsigned)sim.screenOverride);
  return String(j);
}

void setupWebRoutes() {
  server.on("/", HTTP_GET, []() {
    touchActivity();
    LOGF("HTTP", "GET / from %s (Heap=%u)", server.client().remoteIP().toString().c_str(), ESP.getFreeHeap());
    server.send_P(200, "text/html", WEB_HTML);
  });

  server.on("/api/status", HTTP_GET, []() {
    touchActivity();
    char j[896];
    snprintf(j, sizeof(j),
      "{\"mode\":\"%s\",\"sim\":%s,\"liveTest\":%s,\"boot\":%lu,\"rst\":\"%s\","
      "\"volts\":%.2f,\"rawMv\":%d,\"ldr\":%d,\"day\":%s,"
      "\"neutral\":%s,\"parkBrake\":%s,\"door\":%s,\"blink\":%s,\"lock\":%s,"
      "\"obdConn\":%s,\"obdInit\":%s,\"obdSig\":%s,\"obdHz\":%.1f,\"obdMs\":%lu,"
      "\"pcFound\":%s,\"pcRssi\":%d,\"pcScan\":%s,\"pcActive\":%s,"
      "\"rly1\":%s,\"rly2\":%s,\"gear\":\"%c\",\"rpm\":%.0f,\"speed\":%.0f,\"rpmPerKmh\":%.1f,"
      "\"hp\":%.0f,\"adv\":%.0f,\"avgL100\":%.1f,\"kmLeft\":%.0f,\"heap\":%u}",
      modeToStr(sysMode),
      sim.enabled ? "true" : "false",
      cfg.liveTestMode ? "true" : "false",
      (unsigned long)bootCount, resetReasonShort(bootResetReason),
      battVolts, rawVoltMv, cachedLdrRaw,
      cachedIsDay ? "true" : "false",
      inNeutral.stableState ? "true" : "false",
      inParkBrake.stableState ? "true" : "false",
      inDoor.stableState ? "true" : "false",
      inBlinker.stableState ? "true" : "false",
      inLock.stableState ? "true" : "false",
      obd.bleConnected ? "true" : "false",
      obd.elmInitialized ? "true" : "false",
      obdHasSignal() ? "true" : "false",
      obd.updateHz, (unsigned long)obd.lastRespIntervalMs,
      pcWifiFound ? "true" : "false", pcWifiRssi,
      pcScanRunning ? "true" : "false",
      isProchargerActive() ? "true" : "false",
      rlyIgnState ? "true" : "false",
      rlyStartState ? "true" : "false",
      obd.gear, obd.rpm, obd.speedKmh, obd.rpmPerKmh,
      obd.estHp, obd.timingAdvDeg,
      obd.avgL100, obd.kmLeft, ESP.getFreeHeap());
    server.send(200, "application/json", j);
  });

  server.on("/api/livetest", HTTP_POST, []() {
    touchActivity();
    if (server.hasArg("enabled")) {
      cfg.liveTestMode = server.arg("enabled").toInt() != 0;
      if (cfg.liveTestMode) {
        cancelLcdAnimation();
        greetActive = false;
        resetLiveTestPage();
        setLcdBacklight(true);
        triggerProchargerScanNow();
      } else if (sysMode == SYS_OFF_AWAKE && !sim.enabled) {
        setLcdBacklight(false);
      }
      saveConfig();
      LOGF("LCD", "Live Test Mode -> %s", cfg.liveTestMode ? "ON" : "OFF");
    }
    server.send(200, "application/json", String("{\"liveTest\":") + (cfg.liveTestMode ? "true}" : "false}"));
  });

  server.on("/api/sim", HTTP_GET, []() {
    touchActivity();
    server.send(200, "application/json", buildSimJson());
  });

  server.on("/api/sim", HTTP_POST, []() {
    touchActivity();

    if (server.hasArg("enabled")) {
      bool wantOn = server.arg("enabled").toInt() != 0;
      if (wantOn && !sim.enabled)       enterTestMode();
      else if (!wantOn && sim.enabled)  exitTestMode();
    }

    if (sim.enabled) {
      if (server.hasArg("preset")) {
        simApplyPreset(server.arg("preset"));
      }
      if (server.hasArg("action")) {
        String a = server.arg("action");
        if (a == "lock1") simQueueLockPulses(1);
        else if (a == "lock3") simQueueLockPulses(cfg.lockPulses);
      }

      if (server.hasArg("engineRunning"))   sim.engineRunning   = server.arg("engineRunning").toInt() != 0;
      if (server.hasArg("keyInIgnition"))   sim.keyInIgnition   = server.arg("keyInIgnition").toInt() != 0;
      if (server.hasArg("autoFireOnCrank")) sim.autoFireOnCrank = server.arg("autoFireOnCrank").toInt() != 0;
      if (server.hasArg("neutralOn"))       sim.neutralOn       = server.arg("neutralOn").toInt() != 0;
      if (server.hasArg("parkBrakeOn"))     sim.parkBrakeOn     = server.arg("parkBrakeOn").toInt() != 0;
      if (server.hasArg("doorOpen"))        sim.doorOpen        = server.arg("doorOpen").toInt() != 0;
      if (server.hasArg("blinkerOn"))       sim.blinkerOn       = server.arg("blinkerOn").toInt() != 0;
      if (server.hasArg("obdConnected"))    sim.obdConnected    = server.arg("obdConnected").toInt() != 0;
      if (server.hasArg("obdSignal"))       sim.obdSignal       = server.arg("obdSignal").toInt() != 0;
      if (server.hasArg("pcFound"))         sim.pcFound         = server.arg("pcFound").toInt() != 0;

      if (server.hasArg("perfMode")) {
        bool newPerf = server.arg("perfMode").toInt() != 0;
        bool turnedOn = (!sim.perfMode && newPerf);
        sim.perfMode = newPerf;
        if (turnedOn && sysMode == SYS_DRIVING && sim.screenOverride == SIM_SCR_AUTO) {
          startPerfModeAnimation();
        }
      }

      if (server.hasArg("volts"))           sim.volts           = server.arg("volts").toFloat();
      if (server.hasArg("ldrRaw"))          sim.ldrRaw          = constrain(server.arg("ldrRaw").toInt(), 0, 4095);
      if (server.hasArg("rpm"))             sim.rpm             = server.arg("rpm").toFloat();
      if (server.hasArg("speedKmh"))        sim.speedKmh        = server.arg("speedKmh").toFloat();
      if (server.hasArg("pedalPct"))        sim.pedalPct        = server.arg("pedalPct").toFloat();
      if (server.hasArg("fuelPct"))         sim.fuelPct         = server.arg("fuelPct").toFloat();
      if (server.hasArg("timingAdvDeg"))    sim.timingAdvDeg    = server.arg("timingAdvDeg").toFloat();

      if (server.hasArg("screenOverride")) {
        SimScreenMode newScr = (SimScreenMode)constrain(server.arg("screenOverride").toInt(), 0, 10);
        bool changed = (newScr != sim.screenOverride);
        sim.screenOverride = newScr;
        if (changed) {
          if (newScr == SIM_SCR_GREETING)        startGreeting();
          else if (newScr == SIM_SCR_SPLASH)     startTurnOnAnimation();
          else if (newScr == SIM_SCR_PERF_INTRO) startPerfModeAnimation();
          else if (newScr == SIM_SCR_TURNOFF)    { setLcdBacklight(true); startTurnOffAnimation(); }
          else if (newScr == SIM_SCR_LIVE_TEST)  { cancelLcdAnimation(); resetLiveTestPage(); }
          else                                   cancelLcdAnimation();
        }
      }

      readBatteryVoltage();
      readPhotoresistorSafe(false);
    }

    server.send(200, "application/json", buildSimJson());
  });

  server.on("/api/config", HTTP_GET, []() {
    touchActivity();
    LOGF("HTTP", "GET /api/config (Heap=%u)", ESP.getFreeHeap());
    String j;
    j.reserve(2800);
    j += "{";
    j += "\"wifiSsid\":\"" + jsonEscape(cfg.wifiSsid) + "\",";
    j += "\"wifiPass\":\"" + jsonEscape(cfg.wifiPass) + "\",";
    j += "\"voltScale\":" + String(cfg.voltScale, 3) + ",";
    j += "\"voltOffset\":" + String(cfg.voltOffset, 3) + ",";
    j += "\"altOnVolts\":" + String(cfg.altOnVolts, 2) + ",";
    j += "\"engOffVolts\":" + String(cfg.engOffVolts, 2) + ",";
    j += "\"engOffDelayMs\":" + String(cfg.engOffDelayMs) + ",";
    j += "\"keyDropVolts\":" + String(cfg.keyDropVolts, 2) + ",";
    j += "\"ldrThreshold\":" + String(cfg.ldrThreshold) + ",";
    j += "\"ldrHighIsBright\":" + String(cfg.ldrHighIsBright ? 1 : 0) + ",";
    j += "\"debounceMs\":" + String(cfg.debounceMs) + ",";
    j += "\"relayActiveHigh\":" + String(cfg.relayActiveHigh ? 1 : 0) + ",";
    j += "\"doorActiveLow\":" + String(cfg.doorActiveLow ? 1 : 0) + ",";
    j += "\"neutralActiveLow\":" + String(cfg.neutralActiveLow ? 1 : 0) + ",";
    j += "\"parkBrakeActiveLow\":" + String(cfg.parkBrakeActiveLow ? 1 : 0) + ",";
    j += "\"blinkerActiveHigh\":" + String(cfg.blinkerActiveHigh ? 1 : 0) + ",";
    j += "\"lockActiveHigh\":" + String(cfg.lockActiveHigh ? 1 : 0) + ",";
    j += "\"splash1\":\"" + jsonEscape(cfg.splash1) + "\",";
    j += "\"splash2\":\"" + jsonEscape(cfg.splash2) + "\",";
    j += "\"splashMs\":" + String(cfg.splashMs) + ",";
    j += "\"prochargerMode\":" + String(cfg.prochargerMode ? 1 : 0) + ",";
    j += "\"prochargerSsid\":\"" + jsonEscape(cfg.prochargerSsid) + "\",";
    j += "\"pcAutoDetect\":" + String(cfg.pcAutoDetect ? 1 : 0) + ",";
    j += "\"pcScanIntMs\":" + String(cfg.pcScanIntMs) + ",";
    j += "\"pcMinRssi\":" + String((int)cfg.pcMinRssi) + ",";
    j += "\"pcMissCount\":" + String(cfg.pcMissCount) + ",";
    j += "\"hpMafFactor\":" + String(cfg.hpMafFactor, 2) + ",";
    j += "\"liveTestMode\":" + String(cfg.liveTestMode ? 1 : 0) + ",";
    j += "\"liveTestIntMs\":" + String(cfg.liveTestIntMs) + ",";
    j += "\"obdConnOkMs\":" + String(cfg.obdConnOkMs) + ",";
    j += "\"greetAnim\":" + String(cfg.greetAnim) + ",";
    j += "\"greetHoldMs\":" + String(cfg.greetHoldMs) + ",";
    j += "\"msgMorning\":\"" + jsonEscape(cfg.msgMorning) + "\",";
    j += "\"msgEvening\":\"" + jsonEscape(cfg.msgEvening) + "\",";
    j += "\"secLedIntMs\":" + String(cfg.secLedIntMs) + ",";
    j += "\"secLedOnMs\":" + String(cfg.secLedOnMs) + ",";
    j += "\"dfVolume\":" + String(cfg.dfVolume) + ",";
    j += "\"blinkQuietVol\":" + String(cfg.blinkQuietVol) + ",";
    j += "\"blinkLoudClicks\":" + String(cfg.blinkLoudClicks) + ",";
    j += "\"blinkFadeClicks\":" + String(cfg.blinkFadeClicks) + ",";
    j += "\"blinkDebounceMs\":" + String(cfg.blinkDebounceMs) + ",";
    j += "\"blinkTriggerMode\":" + String(cfg.blinkTriggerMode) + ",";
    j += "\"blinkResetMs\":" + String(cfg.blinkResetMs) + ",";
    j += "\"doorAudio\":\"" + String(cfg.doorFolder) + "," + String(cfg.doorTrack) + "," + String(cfg.doorTrackMs) + "\",";
    j += "\"blinkAudio\":\"" + String(cfg.blinkFolder) + "," + String(cfg.blinkTrack) + "," + String(cfg.blinkTrackMs) + "\",";
    j += "\"lcdIdleMs\":" + String(cfg.lcdIdleMs) + ",";
    j += "\"rsRequireParkBrake\":" + String(cfg.rsRequireParkBrake ? 1 : 0) + ",";
    j += "\"lockPulses\":" + String(cfg.lockPulses) + ",";
    j += "\"lockWindowMs\":" + String(cfg.lockWindowMs) + ",";
    j += "\"ignPreCrankMs\":" + String(cfg.ignPreCrankMs) + ",";
    j += "\"maxCrankMs\":" + String(cfg.maxCrankMs) + ",";
    j += "\"remoteRunMs\":" + String(cfg.remoteRunMs) + ",";
    j += "\"rsBlockVolts\":" + String(cfg.rsBlockVolts, 2) + ",";
    j += "\"rsLowVoltCut\":" + String(cfg.rsLowVoltCut, 2) + ",";
    j += "\"rsMaxSpeedKmh\":" + String(cfg.rsMaxSpeedKmh, 1) + ",";
    j += "\"sleepIdleMs\":" + String(cfg.sleepIdleMs) + ",";
    j += "\"bleName\":\"" + jsonEscape(cfg.bleName) + "\",";
    j += "\"obdProto\":\"" + jsonEscape(cfg.obdProto) + "\",";
    j += "\"obdPollMs\":" + String(cfg.obdPollMs) + ",";
    j += "\"tankLiters\":" + String(cfg.tankLiters, 1) + ",";
    j += "\"econWindowKm\":" + String(cfg.econWindowKm, 1) + ",";
    j += "\"diffRatio\":" + String(cfg.diffRatio, 2) + ",";
    j += "\"tireCircM\":" + String(cfg.tireCircM, 2) + ",";
    j += "\"gearMinSpeedKmh\":" + String(cfg.gearMinSpeedKmh, 1) + ",";
    j += "\"gearMinRpm\":" + String(cfg.gearMinRpm) + ",";
    for (int i = 0; i < 6; i++) {
      j += "\"gr" + String(i) + "\":" + String(cfg.gearRatios[i], 2) + ",";
      j += "\"gmin" + String(i) + "\":" + String(cfg.gearRpmSpdMin[i], 1) + ",";
      j += "\"gmax" + String(i) + "\":" + String(cfg.gearRpmSpdMax[i], 1) + ",";
    }
    j += "\"optRpmMin\":" + String(cfg.optRpmMin) + ",";
    j += "\"optRpmMax\":" + String(cfg.optRpmMax) + ",";
    j += "\"enableLightSleep\":" + String(cfg.enableLightSleep ? 1 : 0);
    j += "}";
    server.send(200, "application/json", j);
  });

  server.on("/api/config", HTTP_POST, []() {
    touchActivity();
    LOGF("HTTP", "POST /api/config (%d args)", server.args());
    if (server.hasArg("wifiSsid"))           strlcpy(cfg.wifiSsid, server.arg("wifiSsid").c_str(), sizeof(cfg.wifiSsid));
    if (server.hasArg("wifiPass") && server.arg("wifiPass").length() >= 8)
                                             strlcpy(cfg.wifiPass, server.arg("wifiPass").c_str(), sizeof(cfg.wifiPass));
    if (server.hasArg("voltScale"))          cfg.voltScale = server.arg("voltScale").toFloat();
    if (server.hasArg("voltOffset"))         cfg.voltOffset = server.arg("voltOffset").toFloat();
    if (server.hasArg("altOnVolts"))         cfg.altOnVolts = server.arg("altOnVolts").toFloat();
    if (server.hasArg("engOffVolts"))        cfg.engOffVolts = server.arg("engOffVolts").toFloat();
    if (server.hasArg("engOffDelayMs"))      cfg.engOffDelayMs = max(500L, server.arg("engOffDelayMs").toInt());
    if (server.hasArg("keyDropVolts"))       cfg.keyDropVolts = server.arg("keyDropVolts").toFloat();
    if (server.hasArg("ldrThreshold"))       cfg.ldrThreshold = constrain(server.arg("ldrThreshold").toInt(), 0, 4095);
    if (server.hasArg("ldrHighIsBright"))    cfg.ldrHighIsBright = server.arg("ldrHighIsBright").toInt() != 0;
    if (server.hasArg("debounceMs"))         cfg.debounceMs = constrain(server.arg("debounceMs").toInt(), 5, 500);
    if (server.hasArg("relayActiveHigh"))    cfg.relayActiveHigh = server.arg("relayActiveHigh").toInt() != 0;
    if (server.hasArg("doorActiveLow"))      cfg.doorActiveLow = server.arg("doorActiveLow").toInt() != 0;
    if (server.hasArg("neutralActiveLow"))   cfg.neutralActiveLow = server.arg("neutralActiveLow").toInt() != 0;
    if (server.hasArg("parkBrakeActiveLow")) cfg.parkBrakeActiveLow = server.arg("parkBrakeActiveLow").toInt() != 0;
    if (server.hasArg("blinkerActiveHigh"))  cfg.blinkerActiveHigh = server.arg("blinkerActiveHigh").toInt() != 0;
    if (server.hasArg("lockActiveHigh"))     cfg.lockActiveHigh = server.arg("lockActiveHigh").toInt() != 0;

    if (server.hasArg("splash1"))            strlcpy(cfg.splash1, server.arg("splash1").c_str(), sizeof(cfg.splash1));
    if (server.hasArg("splash2"))            strlcpy(cfg.splash2, server.arg("splash2").c_str(), sizeof(cfg.splash2));
    if (server.hasArg("splashMs"))           cfg.splashMs = constrain(server.arg("splashMs").toInt(), 300, 10000);
    if (server.hasArg("prochargerMode")) {
      bool newPc = server.arg("prochargerMode").toInt() != 0;
      bool turnedOn = (!cfg.prochargerMode && newPc);
      cfg.prochargerMode = newPc;
      if (turnedOn && sysMode == SYS_DRIVING && !sim.enabled && !cfg.liveTestMode) {
        startPerfModeAnimation();
      }
    }
    if (server.hasArg("prochargerSsid"))     strlcpy(cfg.prochargerSsid, server.arg("prochargerSsid").c_str(), sizeof(cfg.prochargerSsid));
    if (server.hasArg("pcAutoDetect"))       cfg.pcAutoDetect = server.arg("pcAutoDetect").toInt() != 0;
    if (server.hasArg("pcScanIntMs"))        cfg.pcScanIntMs = constrain(server.arg("pcScanIntMs").toInt(), 3000, 60000);
    if (server.hasArg("pcMinRssi"))          cfg.pcMinRssi = (int8_t)constrain(server.arg("pcMinRssi").toInt(), -100, -20);
    if (server.hasArg("pcMissCount"))        cfg.pcMissCount = (uint8_t)constrain(server.arg("pcMissCount").toInt(), 1, 10);
    if (server.hasArg("hpMafFactor"))        cfg.hpMafFactor = max(0.1f, server.arg("hpMafFactor").toFloat());

    if (server.hasArg("liveTestMode")) {
      bool wantLt = server.arg("liveTestMode").toInt() != 0;
      if (wantLt && !cfg.liveTestMode) resetLiveTestPage();
      cfg.liveTestMode = wantLt;
    }
    if (server.hasArg("liveTestIntMs"))      cfg.liveTestIntMs = constrain(server.arg("liveTestIntMs").toInt(), 800, 15000);
    if (server.hasArg("obdConnOkMs"))        cfg.obdConnOkMs = constrain(server.arg("obdConnOkMs").toInt(), 500, 10000);

    if (server.hasArg("greetAnim"))          cfg.greetAnim = constrain(server.arg("greetAnim").toInt(), 0, 2);
    if (server.hasArg("greetHoldMs"))        cfg.greetHoldMs = constrain(server.arg("greetHoldMs").toInt(), 500, 15000);
    if (server.hasArg("msgMorning"))         strlcpy(cfg.msgMorning, server.arg("msgMorning").c_str(), sizeof(cfg.msgMorning));
    if (server.hasArg("msgEvening"))         strlcpy(cfg.msgEvening, server.arg("msgEvening").c_str(), sizeof(cfg.msgEvening));
    if (server.hasArg("secLedIntMs"))        cfg.secLedIntMs = constrain(server.arg("secLedIntMs").toInt(), 300, 30000);
    if (server.hasArg("secLedOnMs"))         cfg.secLedOnMs = constrain(server.arg("secLedOnMs").toInt(), 10, 1000);

    if (server.hasArg("dfVolume")) {
      cfg.dfVolume = constrain(server.arg("dfVolume").toInt(), 0, 30);
      setDfVolume(cfg.dfVolume);
    }
    if (server.hasArg("blinkQuietVol"))      cfg.blinkQuietVol   = constrain(server.arg("blinkQuietVol").toInt(), 0, 30);
    if (server.hasArg("blinkLoudClicks"))    cfg.blinkLoudClicks = constrain(server.arg("blinkLoudClicks").toInt(), 1, 30);
    if (server.hasArg("blinkFadeClicks"))    cfg.blinkFadeClicks = constrain(server.arg("blinkFadeClicks").toInt(), 1, 20);
    if (server.hasArg("blinkDebounceMs"))    cfg.blinkDebounceMs = constrain(server.arg("blinkDebounceMs").toInt(), 5, 300);
    if (server.hasArg("blinkTriggerMode"))   cfg.blinkTriggerMode = constrain(server.arg("blinkTriggerMode").toInt(), 0, 2);
    if (server.hasArg("blinkResetMs"))       cfg.blinkResetMs = constrain(server.arg("blinkResetMs").toInt(), 500, 15000);

    if (server.hasArg("doorAudio")) {
      int f, tr; unsigned long dur;
      if (sscanf(server.arg("doorAudio").c_str(), "%d,%d,%lu", &f, &tr, &dur) == 3) {
        cfg.doorFolder = f; cfg.doorTrack = tr; cfg.doorTrackMs = dur;
      }
    }
    if (server.hasArg("blinkAudio")) {
      int f, tr; unsigned long dur;
      if (sscanf(server.arg("blinkAudio").c_str(), "%d,%d,%lu", &f, &tr, &dur) == 3) {
        cfg.blinkFolder = f; cfg.blinkTrack = tr; cfg.blinkTrackMs = dur;
      }
    }
    if (server.hasArg("lcdIdleMs"))          cfg.lcdIdleMs = server.arg("lcdIdleMs").toInt();
    if (server.hasArg("rsRequireParkBrake")) cfg.rsRequireParkBrake = server.arg("rsRequireParkBrake").toInt() != 0;
    if (server.hasArg("lockPulses"))         cfg.lockPulses = constrain(server.arg("lockPulses").toInt(), 1, 10);
    if (server.hasArg("lockWindowMs"))       cfg.lockWindowMs = server.arg("lockWindowMs").toInt();
    if (server.hasArg("ignPreCrankMs"))      cfg.ignPreCrankMs = server.arg("ignPreCrankMs").toInt();
    if (server.hasArg("maxCrankMs"))         cfg.maxCrankMs = server.arg("maxCrankMs").toInt();
    if (server.hasArg("remoteRunMs"))        cfg.remoteRunMs = server.arg("remoteRunMs").toInt();
    if (server.hasArg("rsBlockVolts"))       cfg.rsBlockVolts = server.arg("rsBlockVolts").toFloat();
    if (server.hasArg("rsLowVoltCut"))       cfg.rsLowVoltCut = server.arg("rsLowVoltCut").toFloat();
    if (server.hasArg("rsMaxSpeedKmh"))      cfg.rsMaxSpeedKmh = server.arg("rsMaxSpeedKmh").toFloat();
    if (server.hasArg("sleepIdleMs"))        cfg.sleepIdleMs = server.arg("sleepIdleMs").toInt();
    if (server.hasArg("bleName"))            strlcpy(cfg.bleName, server.arg("bleName").c_str(), sizeof(cfg.bleName));
    if (server.hasArg("obdProto"))           strlcpy(cfg.obdProto, server.arg("obdProto").c_str(), sizeof(cfg.obdProto));
    if (server.hasArg("obdPollMs"))          cfg.obdPollMs = constrain(server.arg("obdPollMs").toInt(), 40, 2000);
    if (server.hasArg("tankLiters"))         cfg.tankLiters = server.arg("tankLiters").toFloat();
    if (server.hasArg("econWindowKm"))       cfg.econWindowKm = server.arg("econWindowKm").toFloat();
    if (server.hasArg("diffRatio"))          cfg.diffRatio = server.arg("diffRatio").toFloat();
    if (server.hasArg("tireCircM"))          cfg.tireCircM = server.arg("tireCircM").toFloat();
    if (server.hasArg("gearMinSpeedKmh"))    cfg.gearMinSpeedKmh = max(0.5f, server.arg("gearMinSpeedKmh").toFloat());
    if (server.hasArg("gearMinRpm"))         cfg.gearMinRpm = constrain(server.arg("gearMinRpm").toInt(), 100, 3000);

    for (int i = 0; i < 6; i++) {
      String kR   = "gr" + String(i);
      String kMin = "gmin" + String(i);
      String kMax = "gmax" + String(i);
      if (server.hasArg(kR))   cfg.gearRatios[i]    = max(0.1f, server.arg(kR).toFloat());
      if (server.hasArg(kMin)) cfg.gearRpmSpdMin[i] = max(0.0f, server.arg(kMin).toFloat());
      if (server.hasArg(kMax)) cfg.gearRpmSpdMax[i] = max(0.0f, server.arg(kMax).toFloat());
    }

    if (server.hasArg("optRpmMin"))          cfg.optRpmMin = server.arg("optRpmMin").toInt();
    if (server.hasArg("optRpmMax"))          cfg.optRpmMax = server.arg("optRpmMax").toInt();
    if (server.hasArg("enableLightSleep"))   cfg.enableLightSleep = server.arg("enableLightSleep").toInt() != 0;

    applyPinPolarities();
    syncPhysicalRelays();
    saveConfig();
    server.send(200, "text/plain", "Settings saved to flash! (Reboot to apply new Wi-Fi AP SSID/Pass)");
  });

  server.on("/api/test", HTTP_POST, []() {
    touchActivity();
    String cmd = server.arg("cmd");
    LOGF("TEST", "Web command: '%s' (sim=%d)", cmd.c_str(), sim.enabled);
    if (cmd == "rly1")            setRelay(PIN_RLY_IGN, !rlyIgnState, rlyIgnState);
    else if (cmd == "rly2_pulse") {
      setRelay(PIN_RLY_START, true, rlyStartState);
      delay(400);
      setRelay(PIN_RLY_START, false, rlyStartState);
    }
    else if (cmd == "red_led")    { manualTestOverride = true; setRedLed(!redLedState); }
    else if (cmd == "green_led")  { manualTestOverride = true; setGreenLed(!greenLedState); }
    else if (cmd == "buzzer")     startBuzzer(BEEP_STARTUP, 7);
    else if (cmd == "df_door")    playDfTrack(cfg.doorFolder, cfg.doorTrack, cfg.dfVolume);
    else if (cmd == "df_blink")   playDfTrack(cfg.blinkFolder, cfg.blinkTrack, cfg.dfVolume);
    else if (cmd == "df_stop")    { if (dfReady) dfPlayer.stop(); }
    else if (cmd == "lcd_test")   { cancelLcdAnimation(); setLcdBacklight(true); lcdWriteLine(0, cfg.splash1); lcdWriteLine(1, "LCD TEST OK!"); }
    else if (cmd == "lcd_bl")     setLcdBacklight(!lcdBacklightOn);
    else if (cmd == "pc_scan")    triggerProchargerScanNow();
    else if (cmd == "aux2")       { pinMode(PIN_AUX_2, OUTPUT); digitalWrite(PIN_AUX_2, !digitalRead(PIN_AUX_2)); }
    else if (cmd == "aux3")       { pinMode(PIN_AUX_3, OUTPUT); digitalWrite(PIN_AUX_3, !digitalRead(PIN_AUX_3)); }
    else if (cmd == "remote_start")        triggerRemoteStart(false);
    else if (cmd == "wifi_override_start") triggerRemoteStart(true);
    else if (cmd == "remote_stop")         abortRemoteStart("WIFI STOP", "IGNITION OFF", false);
    else if (cmd == "factory_reset") {
      loadDefaultConfig();
      saveConfig();
      applyPinPolarities();
      syncPhysicalRelays();
    }
    server.send(200, "text/plain", "OK: " + cmd);
  });

  server.onNotFound([]() {
    LOGF("HTTP", "404 probe: %s", server.uri().c_str());
    server.send(204, "text/plain", "");
  });
}
