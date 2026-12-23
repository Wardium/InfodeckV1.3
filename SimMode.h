#pragma once
/*
 * ============================================================================
 *  SimMode.h — Hardware-Safe Test & Vehicle Simulation Controller
 * ============================================================================
 *  When `sim.enabled` is true:
 *   - Physical relays are HARD-LOCKED OFF in Hardware.cpp (zero chance of output)
 *   - Physical GPIOs & ADCs are frozen and never polled
 *   - Virtual inputs (door, blinker flasher, lock pulses, neutral, 12V, LDR,
 *     OBD RPM/speed/pedal/fuel/boost/IAT) drive the REAL InfoDeck state machine,
 *     LCD, LEDs, buzzer, and DFPlayer audio.
 * ============================================================================
 */

#include "Config.h"

extern SimState sim;
extern bool     simJustExited; // Signals main loop to cleanly resync real edge trackers

void enterTestMode();
void exitTestMode();
void applySimulatedInputs();
void simQueueLockPulses(uint8_t count);
void simApplyPreset(const String &preset);