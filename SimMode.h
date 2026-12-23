#pragma once
/*
 * ============================================================================
 *  SimMode.h — Hardware-Safe Test & Vehicle Simulation Controller
 * ============================================================================
 */

#include "Config.h"

extern SimState sim;
extern bool     simJustExited;

void enterTestMode();
void exitTestMode();
void applySimulatedInputs();
void simQueueLockPulses(uint8_t count);
void simApplyPreset(const String &preset);
