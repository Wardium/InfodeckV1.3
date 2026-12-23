#pragma once
/*
 * ============================================================================
 *  RemoteStart.h — Remote Start & Wi-Fi Keyless State Machine
 * ============================================================================
 *  Enforces neutral safety interlock, manages ignition pre-crank delay,
 *  cranks starter until alternator voltage jump (or maxCrankMs safety cutoff),
 *  handles key-takeover detection, and enforces the 5-min run timeout.
 * ============================================================================
 */

#include "Config.h"

extern RemoteStage rsStage;
extern bool        wifiKeylessOverride;

void abortRemoteStart(const char* line1, const char* line2, bool faultTone);
void triggerRemoteStart(bool keylessWifiMode);
void updateRemoteStart();