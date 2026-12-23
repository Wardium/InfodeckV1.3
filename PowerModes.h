#pragma once
/*
 * ============================================================================
 *  PowerModes.h — System Modes, SoftAP Wi-Fi Lifecycle & Light Sleep
 * ============================================================================
 *  Coordinates top-level transitions between:
 *    SYS_OFF_AWAKE <-> SYS_OFF_SLEEP <-> SYS_DRIVING
 *  Also handles Wi-Fi SoftAP events and the cross-core client-join grace timer.
 * ============================================================================
 */

#include "Config.h"

extern SystemMode        sysMode;
extern bool              wifiActive;
extern volatile uint32_t lastActivityMs;
extern volatile uint32_t wifiGraceUntilMs;

const char* modeToStr(SystemMode m);
void        touchActivity();
bool        inWifiConnectGrace();

void        startWifiPortal();
void        stopWifiPortal();
void        enterDrivingMode();
void        enterSleepMode();
void        wakeFromSleepMode();
void        runLightSleepCycle();