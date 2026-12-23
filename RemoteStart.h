#pragma once
/*
 * ============================================================================
 *  RemoteStart.h — Remote Start & Wi-Fi Keyless State Machine
 * ============================================================================
 *  Enforces Neutral (GPIO 4) AND Parking Brake (GPIO 9) safety interlocks,
 *  ignition pre-crank delay, starter cranking until alternator jump,
 *  key-takeover handoff, and run timeout / voltage / speed cutoffs.
 * ============================================================================
 */

#include "Config.h"

extern RemoteStage rsStage;
extern bool        wifiKeylessOverride;

void abortRemoteStart(const char* line1, const char* line2, bool faultTone);
void triggerRemoteStart(bool keylessWifiMode);
void updateRemoteStart();
