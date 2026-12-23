#pragma once
/*
 * ============================================================================
 *  PowerModes.h — System Modes, SoftAP/STA Wi-Fi Lifecycle, ProCharger Scan & Sleep
 * ============================================================================
 */

#include "Config.h"

extern SystemMode        sysMode;
extern bool              wifiActive;      // True when SoftAP + WebPortal is active
extern volatile uint32_t lastActivityMs;
extern volatile uint32_t wifiGraceUntilMs;

// ProCharger Wi-Fi Background Detection (Coexists with OBD BLE via WIFI_STA + modem sleep)
extern bool     pcWifiFound;
extern int      pcWifiRssi;
extern bool     pcScanRunning;
extern uint32_t pcLastScanMs;
extern uint32_t pcScanCount;

const char* modeToStr(SystemMode m);
void        touchActivity();
bool        inWifiConnectGrace();

void        startWifiPortal();
void        stopWifiPortal(bool keepStaForProcharger = false);
void        enterDrivingMode();
void        enterSleepMode();
void        wakeFromSleepMode();
void        runLightSleepCycle();

bool        isProchargerActive();
void        triggerProchargerScanNow();
void        updateProchargerWifiScan();
