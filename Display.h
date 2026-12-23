#pragma once
/*
 * ============================================================================
 *  Display.h — 16x2 LCD Wave Animations, Greeting, OBD Connect Banner & Live Test
 * ============================================================================
 */

#include "Config.h"

extern bool greetActive;

void   initLcdAnimations();
void   cancelLcdAnimation();
bool   isLcdAnimActive();
bool   updateLcdAnimation();

void   startTurnOnAnimation();
void   startPerfModeAnimation();
void   startTurnOffAnimation();

void   resetObdConnectBanner();
void   resetLiveTestPage();
void   renderLiveTestLcd();

void   startGreeting();
void   updateGreetingAnimation();
String buildEconomyScale();
void   renderDrivingLcd();
void   renderSimScreenOverride();
