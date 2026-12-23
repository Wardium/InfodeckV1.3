#include "PowerModes.h"
#include "Storage.h"
#include "Hardware.h"
#include "Display.h"
#include "ObdBle.h"
#include "RemoteStart.h"
#include "WebPortal.h"
#include "SimMode.h"
#include <WiFi.h>
#include "driver/gpio.h"
#include "esp_sleep.h"

SystemMode        sysMode          = SYS_OFF_AWAKE;
bool              wifiActive       = false;
volatile uint32_t lastActivityMs   = 0;
volatile uint32_t wifiGraceUntilMs = 0;

static bool wifiEventsAttached = false;

const char* modeToStr(SystemMode m) {
  switch (m) {
    case SYS_OFF_AWAKE:    return "OFF_AWAKE";
    case SYS_OFF_SLEEP:    return "OFF_SLEEP";
    case SYS_REMOTE_START: return "REMOTE_START";
    case SYS_DRIVING:      return "DRIVING";
  }
  return "?";
}

void touchActivity() {
  lastActivityMs = millis();
}

bool inWifiConnectGrace() {
  return (int32_t)(wifiGraceUntilMs - millis()) > 0;
}

static void onWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_AP_START:
      LOGF("WIFI", "AP STARTED | SSID='%s' | IP=%s | Ch=%d",
           cfg.wifiSsid, WiFi.softAPIP().toString().c_str(), DEFAULT_WIFI_CHANNEL);
      break;
    case ARDUINO_EVENT_WIFI_AP_STOP:
      LOGF("WIFI", "AP STOPPED");
      break;
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
      touchActivity();
      wifiGraceUntilMs = millis() + WIFI_CONNECT_GRACE_MS;
      LOGF("WIFI", ">>> CLIENT CONNECTED | MAC=%02X:%02X:%02X:%02X:%02X:%02X | Pausing ADC %dms | Heap=%u",
           info.wifi_ap_staconnected.mac[0], info.wifi_ap_staconnected.mac[1],
           info.wifi_ap_staconnected.mac[2], info.wifi_ap_staconnected.mac[3],
           info.wifi_ap_staconnected.mac[4], info.wifi_ap_staconnected.mac[5],
           WIFI_CONNECT_GRACE_MS, ESP.getFreeHeap());
      break;
    case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:
      touchActivity();
      LOGF("WIFI", ">>> CLIENT IP ASSIGNED | IP=%s | Heap=%u",
           IPAddress(info.wifi_ap_staipassigned.ip.addr).toString().c_str(), ESP.getFreeHeap());
      break;
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
      LOGF("WIFI", ">>> CLIENT DISCONNECTED | Reason=%d | Heap=%u",
           info.wifi_ap_stadisconnected.reason, ESP.getFreeHeap());
      break;
    default:
      break;
  }
}

void startWifiPortal() {
  if (wifiActive) return;
  bleStopAndFree();
  LOGF("WIFI", "Initializing SoftAP (Heap=%u)...", ESP.getFreeHeap());

  if (!wifiEventsAttached) {
    WiFi.onEvent(onWiFiEvent);
    wifiEventsAttached = true;
  }

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);

  const char* passToUse = (strlen(cfg.wifiPass) >= 8) ? cfg.wifiPass : DEFAULT_WIFI_PASS;
  bool ok = WiFi.softAP(cfg.wifiSsid, passToUse, DEFAULT_WIFI_CHANNEL, 0, 4);
  if (!ok) {
    LOGF("WIFI", "ERROR: WiFi.softAP() returned false!");
  }

  delay(150);
  WiFi.setTxPower(DEFAULT_WIFI_TX_PWR);
  LOGF("WIFI", "Ready IP=%s | TxPwr=%d | Heap=%u",
       WiFi.softAPIP().toString().c_str(), (int)WiFi.getTxPower(), ESP.getFreeHeap());

  server.begin();
  wifiActive = true;
  LOGF("HTTP", "WebServer listening at http://%s", WiFi.softAPIP().toString().c_str());
}

void stopWifiPortal() {
  if (!wifiActive) return;
  LOGF("WIFI", "Stopping WebServer and SoftAP...");
  server.stop();
  WiFi.mode(WIFI_OFF);
  wifiActive = false;
}

void enterDrivingMode() {
  LOGF("MODE", "Transition -> DRIVING (batt=%.2fV, wifiKeyless=%d, sim=%d)",
       battVolts, wifiKeylessOverride, sim.enabled);
  sysMode = SYS_DRIVING;
  rsStage = RS_NONE;
  setRedLed(false);
  setGreenLed(false);
  startTurnOnAnimation();

  if (!wifiKeylessOverride && !sim.enabled) {
    stopWifiPortal();
    bleInitStack();
  }
}

void enterSleepMode() {
  if (wifiKeylessOverride || sim.enabled) return;
  LOGF("MODE", "Idle timeout reached -> Entering SLEEP (lightSleep=%d)", cfg.enableLightSleep);
  stopWifiPortal();
  bleStopAndFree();
  cancelLcdAnimation();
  setLcdBacklight(false);
  setGreenLed(false);
  setRedLed(false);
  sysMode = SYS_OFF_SLEEP;
  setCpuFrequencyMhz(80);
}

void wakeFromSleepMode() {
  setCpuFrequencyMhz(240);
  setRedLed(false);
  sysMode = SYS_OFF_AWAKE;
  touchActivity();
  LOGF("MODE", "Woke from SLEEP -> OFF_AWAKE");
  startWifiPortal();
}

void runLightSleepCycle() {
  setRedLed(true);
  delay(cfg.secLedOnMs);
  setRedLed(false);

  if (!cfg.enableLightSleep) {
    uint32_t waitStart = millis();
    while (!hasElapsed(waitStart, cfg.secLedIntMs)) {
      if (updateDebounced(inDoor) || updateDebounced(inLock) || updateDebounced(inBlinker)) {
        wakeFromSleepMode();
        return;
      }
      if (readBatteryVoltage() >= cfg.altOnVolts) {
        wakeFromSleepMode();
        enterDrivingMode();
        return;
      }
      delay(25);
    }
  } else {
    gpio_wakeup_enable((gpio_num_t)PIN_DOOR,    cfg.doorActiveLow ? GPIO_INTR_LOW_LEVEL : GPIO_INTR_HIGH_LEVEL);
    gpio_wakeup_enable((gpio_num_t)PIN_LOCK,    cfg.lockActiveHigh ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
    gpio_wakeup_enable((gpio_num_t)PIN_BLINKER, cfg.blinkerActiveHigh ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    esp_sleep_enable_timer_wakeup((uint64_t)cfg.secLedIntMs * 1000ULL);
    esp_light_sleep_start();

    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    if (cause == ESP_SLEEP_WAKEUP_GPIO) {
      wakeFromSleepMode();
    } else if (readBatteryVoltage() >= cfg.altOnVolts) {
      wakeFromSleepMode();
      enterDrivingMode();
    }
  }
}