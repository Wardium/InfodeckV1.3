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

static String buildSimJson() {
  char j[460];
  snprintf(j, sizeof(j),
    "{\"enabled\":%s,\"engineRunning\":%s,\"keyInIgnition\":%s,\"autoFireOnCrank\":%s,"
    "\"volts\":%.2f,\"neutralOn\":%s,\"doorOpen\":%s,\"blinkerOn\":%s,"
    "\"ldrRaw\":%d,\"obdConnected\":%s,\"obdSignal\":%s,\"rpm\":%.0f,\"speedKmh\":%.0f,"
    "\"pedalPct\":%.0f,\"fuelPct\":%.0f,\"timingAdvDeg\":%.0f,"
    "\"perfMode\":%s,\"screenOverride\":%u}",
    sim.enabled ? "true" : "false",
    sim.engineRunning ? "true" : "false",
    sim.keyInIgnition ? "true" : "false",
    sim.autoFireOnCrank ? "true" : "false",
    sim.volts,
    sim.neutralOn ? "true" : "false",
    sim.doorOpen ? "true" : "false",
    sim.blinkerOn ? "true" : "false",
    sim.ldrRaw,
    sim.obdConnected ? "true" : "false",
    sim.obdSignal ? "true" : "false",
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
    char j[640];
    snprintf(j, sizeof(j),
      "{\"mode\":\"%s\",\"sim\":%s,\"boot\":%lu,\"rst\":\"%s\",\"volts\":%.2f,\"rawMv\":%d,\"ldr\":%d,\"day\":%s,"
      "\"neutral\":%s,\"door\":%s,\"blink\":%s,\"lock\":%s,\"obdSig\":%s,"
      "\"rly1\":%s,\"rly2\":%s,\"gear\":\"%c\",\"rpm\":%.0f,\"speed\":%.0f,"
      "\"avgL100\":%.1f,\"kmLeft\":%.0f,\"heap\":%u}",
      modeToStr(sysMode), sim.enabled ? "true" : "false",
      (unsigned long)bootCount, resetReasonShort(bootResetReason),
      battVolts, rawVoltMv, cachedLdrRaw,
      cachedIsDay ? "true" : "false",
      inNeutral.stableState ? "true" : "false",
      inDoor.stableState ? "true" : "false",
      inBlinker.stableState ? "true" : "false",
      inLock.stableState ? "true" : "false",
      obdHasSignal() ? "true" : "false",
      rlyIgnState ? "true" : "false",
      rlyStartState ? "true" : "false",
      obd.gear, obd.rpm, obd.speedKmh,
      obd.avgL100, obd.kmLeft, ESP.getFreeHeap());
    server.send(200, "application/json", j);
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
      if (server.hasArg("doorOpen"))        sim.doorOpen        = server.arg("doorOpen").toInt() != 0;
      if (server.hasArg("blinkerOn"))       sim.blinkerOn       = server.arg("blinkerOn").toInt() != 0;
      if (server.hasArg("obdConnected"))    sim.obdConnected    = server.arg("obdConnected").toInt() != 0;
      if (server.hasArg("obdSignal"))       sim.obdSignal       = server.arg("obdSignal").toInt() != 0;

      if (server.hasArg("perfMode")) {
        bool newPerf = server.arg("perfMode").toInt() != 0;
        bool turnedOn = (!sim.perfMode && newPerf);
        sim.perfMode = newPerf;
        // Play Performance Mode wave banner when toggled ON while driving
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
        SimScreenMode newScr = (SimScreenMode)constrain(server.arg("screenOverride").toInt(), 0, 8);
        bool changed = (newScr != sim.screenOverride);
        sim.screenOverride = newScr;
        if (changed) {
          if (newScr == SIM_SCR_GREETING)        startGreeting();
          else if (newScr == SIM_SCR_SPLASH)     startTurnOnAnimation();
          else if (newScr == SIM_SCR_PERF_INTRO) startPerfModeAnimation();
          else if (newScr == SIM_SCR_TURNOFF)    { setLcdBacklight(true); startTurnOffAnimation(); }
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
    j.reserve(1280);
    j += "{";
    j += "\"wifiSsid\":\"" + String(cfg.wifiSsid) + "\",";
    j += "\"wifiPass\":\"" + String(cfg.wifiPass) + "\",";
    j += "\"voltScale\":" + String(cfg.voltScale, 3) + ",";
    j += "\"voltOffset\":" + String(cfg.voltOffset, 3) + ",";
    j += "\"altOnVolts\":" + String(cfg.altOnVolts, 2) + ",";
    j += "\"engOffVolts\":" + String(cfg.engOffVolts, 2) + ",";
    j += "\"keyDropVolts\":" + String(cfg.keyDropVolts, 2) + ",";
    j += "\"ldrThreshold\":" + String(cfg.ldrThreshold) + ",";
    j += "\"debounceMs\":" + String(cfg.debounceMs) + ",";
    j += "\"relayActiveHigh\":" + String(cfg.relayActiveHigh ? 1 : 0) + ",";
    j += "\"splash1\":\"" + String(cfg.splash1) + "\",";
    j += "\"splash2\":\"" + String(cfg.splash2) + "\",";
    j += "\"prochargerMode\":" + String(cfg.prochargerMode ? 1 : 0) + ",";
    j += "\"greetAnim\":" + String(cfg.greetAnim) + ",";
    j += "\"msgMorning\":\"" + String(cfg.msgMorning) + "\",";
    j += "\"msgEvening\":\"" + String(cfg.msgEvening) + "\",";
    j += "\"dfVolume\":" + String(cfg.dfVolume) + ",";
    j += "\"blinkQuietVol\":" + String(cfg.blinkQuietVol) + ",";
    j += "\"blinkLoudClicks\":" + String(cfg.blinkLoudClicks) + ",";
    j += "\"blinkFadeClicks\":" + String(cfg.blinkFadeClicks) + ",";
    j += "\"doorAudio\":\"" + String(cfg.doorFolder) + "," + String(cfg.doorTrack) + "," + String(cfg.doorTrackMs) + "\",";
    j += "\"blinkAudio\":\"" + String(cfg.blinkFolder) + "," + String(cfg.blinkTrack) + "," + String(cfg.blinkTrackMs) + "\",";
    j += "\"lcdIdleMs\":" + String(cfg.lcdIdleMs) + ",";
    j += "\"lockPulses\":" + String(cfg.lockPulses) + ",";
    j += "\"lockWindowMs\":" + String(cfg.lockWindowMs) + ",";
    j += "\"ignPreCrankMs\":" + String(cfg.ignPreCrankMs) + ",";
    j += "\"maxCrankMs\":" + String(cfg.maxCrankMs) + ",";
    j += "\"remoteRunMs\":" + String(cfg.remoteRunMs) + ",";
    j += "\"rsBlockVolts\":" + String(cfg.rsBlockVolts, 2) + ",";
    j += "\"rsLowVoltCut\":" + String(cfg.rsLowVoltCut, 2) + ",";
    j += "\"rsMaxSpeedKmh\":" + String(cfg.rsMaxSpeedKmh, 1) + ",";
    j += "\"sleepIdleMs\":" + String(cfg.sleepIdleMs) + ",";
    j += "\"bleName\":\"" + String(cfg.bleName) + "\",";
    j += "\"obdProto\":\"" + String(cfg.obdProto) + "\",";
    j += "\"tankLiters\":" + String(cfg.tankLiters, 1) + ",";
    j += "\"econWindowKm\":" + String(cfg.econWindowKm, 1) + ",";
    j += "\"diffRatio\":" + String(cfg.diffRatio, 2) + ",";
    j += "\"tireCircM\":" + String(cfg.tireCircM, 2) + ",";
    j += "\"optRpmMin\":" + String(cfg.optRpmMin) + ",";
    j += "\"optRpmMax\":" + String(cfg.optRpmMax) + ",";
    j += "\"enableLightSleep\":" + String(cfg.enableLightSleep ? 1 : 0);
    j += "}";
    server.send(200, "application/json", j);
  });

  server.on("/api/config", HTTP_POST, []() {
    touchActivity();
    LOGF("HTTP", "POST /api/config (%d args)", server.args());
    if (server.hasArg("wifiSsid"))        strlcpy(cfg.wifiSsid, server.arg("wifiSsid").c_str(), sizeof(cfg.wifiSsid));
    if (server.hasArg("wifiPass") && server.arg("wifiPass").length() >= 8)
                                          strlcpy(cfg.wifiPass, server.arg("wifiPass").c_str(), sizeof(cfg.wifiPass));
    if (server.hasArg("voltScale"))       cfg.voltScale = server.arg("voltScale").toFloat();
    if (server.hasArg("voltOffset"))      cfg.voltOffset = server.arg("voltOffset").toFloat();
    if (server.hasArg("altOnVolts"))      cfg.altOnVolts = server.arg("altOnVolts").toFloat();
    if (server.hasArg("engOffVolts"))     cfg.engOffVolts = server.arg("engOffVolts").toFloat();
    if (server.hasArg("keyDropVolts"))    cfg.keyDropVolts = server.arg("keyDropVolts").toFloat();
    if (server.hasArg("ldrThreshold"))    cfg.ldrThreshold = server.arg("ldrThreshold").toInt();
    if (server.hasArg("debounceMs"))      cfg.debounceMs = server.arg("debounceMs").toInt();
    if (server.hasArg("relayActiveHigh")) cfg.relayActiveHigh = server.arg("relayActiveHigh").toInt() != 0;
    if (server.hasArg("splash1"))         strlcpy(cfg.splash1, server.arg("splash1").c_str(), sizeof(cfg.splash1));
    if (server.hasArg("splash2"))         strlcpy(cfg.splash2, server.arg("splash2").c_str(), sizeof(cfg.splash2));
    if (server.hasArg("prochargerMode")) {
      bool newPc = server.arg("prochargerMode").toInt() != 0;
      bool turnedOn = (!cfg.prochargerMode && newPc);
      cfg.prochargerMode = newPc;
      if (turnedOn && sysMode == SYS_DRIVING && !sim.enabled) {
        startPerfModeAnimation();
      }
    }
    if (server.hasArg("greetAnim"))       cfg.greetAnim = server.arg("greetAnim").toInt();
    if (server.hasArg("msgMorning"))      strlcpy(cfg.msgMorning, server.arg("msgMorning").c_str(), sizeof(cfg.msgMorning));
    if (server.hasArg("msgEvening"))      strlcpy(cfg.msgEvening, server.arg("msgEvening").c_str(), sizeof(cfg.msgEvening));
    if (server.hasArg("dfVolume")) {
      cfg.dfVolume = constrain(server.arg("dfVolume").toInt(), 0, 30);
      setDfVolume(cfg.dfVolume);
    }
    if (server.hasArg("blinkQuietVol"))   cfg.blinkQuietVol   = constrain(server.arg("blinkQuietVol").toInt(), 0, 30);
    if (server.hasArg("blinkLoudClicks")) cfg.blinkLoudClicks = constrain(server.arg("blinkLoudClicks").toInt(), 1, 30);
    if (server.hasArg("blinkFadeClicks")) cfg.blinkFadeClicks = constrain(server.arg("blinkFadeClicks").toInt(), 1, 20);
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
    if (server.hasArg("lcdIdleMs"))       cfg.lcdIdleMs = server.arg("lcdIdleMs").toInt();
    if (server.hasArg("lockPulses"))      cfg.lockPulses = server.arg("lockPulses").toInt();
    if (server.hasArg("lockWindowMs"))    cfg.lockWindowMs = server.arg("lockWindowMs").toInt();
    if (server.hasArg("ignPreCrankMs"))   cfg.ignPreCrankMs = server.arg("ignPreCrankMs").toInt();
    if (server.hasArg("maxCrankMs"))      cfg.maxCrankMs = server.arg("maxCrankMs").toInt();
    if (server.hasArg("remoteRunMs"))     cfg.remoteRunMs = server.arg("remoteRunMs").toInt();
    if (server.hasArg("rsBlockVolts"))    cfg.rsBlockVolts = server.arg("rsBlockVolts").toFloat();
    if (server.hasArg("rsLowVoltCut"))    cfg.rsLowVoltCut = server.arg("rsLowVoltCut").toFloat();
    if (server.hasArg("rsMaxSpeedKmh"))   cfg.rsMaxSpeedKmh = server.arg("rsMaxSpeedKmh").toFloat();
    if (server.hasArg("sleepIdleMs"))     cfg.sleepIdleMs = server.arg("sleepIdleMs").toInt();
    if (server.hasArg("bleName"))         strlcpy(cfg.bleName, server.arg("bleName").c_str(), sizeof(cfg.bleName));
    if (server.hasArg("obdProto"))        strlcpy(cfg.obdProto, server.arg("obdProto").c_str(), sizeof(cfg.obdProto));
    if (server.hasArg("tankLiters"))      cfg.tankLiters = server.arg("tankLiters").toFloat();
    if (server.hasArg("econWindowKm"))    cfg.econWindowKm = server.arg("econWindowKm").toFloat();
    if (server.hasArg("diffRatio"))       cfg.diffRatio = server.arg("diffRatio").toFloat();
    if (server.hasArg("tireCircM"))       cfg.tireCircM = server.arg("tireCircM").toFloat();
    if (server.hasArg("optRpmMin"))       cfg.optRpmMin = server.arg("optRpmMin").toInt();
    if (server.hasArg("optRpmMax"))       cfg.optRpmMax = server.arg("optRpmMax").toInt();
    if (server.hasArg("enableLightSleep"))cfg.enableLightSleep = server.arg("enableLightSleep").toInt() != 0;

    applyPinPolarities();
    if (sim.enabled) forcePhysicalRelaysOff();
    saveConfig();
    server.send(200, "text/plain", "Settings saved to flash! (Reboot to apply new Wi-Fi SSID/Pass)");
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
    else if (cmd == "aux1")       { pinMode(PIN_AUX_1, OUTPUT); digitalWrite(PIN_AUX_1, !digitalRead(PIN_AUX_1)); }
    else if (cmd == "aux2")       { pinMode(PIN_AUX_2, OUTPUT); digitalWrite(PIN_AUX_2, !digitalRead(PIN_AUX_2)); }
    else if (cmd == "aux3")       { pinMode(PIN_AUX_3, OUTPUT); digitalWrite(PIN_AUX_3, !digitalRead(PIN_AUX_3)); }
    else if (cmd == "remote_start")        triggerRemoteStart(false);
    else if (cmd == "wifi_override_start") triggerRemoteStart(true);
    else if (cmd == "remote_stop")         abortRemoteStart("WIFI STOP", "IGNITION OFF", false);
    else if (cmd == "factory_reset") {
      loadDefaultConfig();
      saveConfig();
      applyPinPolarities();
      if (sim.enabled) forcePhysicalRelaysOff();
    }
    server.send(200, "text/plain", "OK: " + cmd);
  });

  server.onNotFound([]() {
    LOGF("HTTP", "404 probe: %s", server.uri().c_str());
    server.send(204, "text/plain", "");
  });
}