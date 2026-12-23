#pragma once
/*
 * ============================================================================
 *  ObdBle.h — BLE 4.0 ELM327 ("IOS-Vlink") & Drivetrain Telemetry
 * ============================================================================
 *  Handles BLE scanning, GATT auto-detection, ELM327 AT initialization,
 *  OBD-II PID polling, ZF6 manual gear calculation, and rolling fuel economy.
 *
 *  HOW TO ADD A NEW OBD-II PID:
 *   1. Add the field to `struct ObdData` in Config.h (e.g. `float coolantC;`).
 *   2. Add the hex PID string (e.g. "0105") to the `pids[]` array in `updateObdBle()`.
 *   3. Add a `case 0x05:` formula inside `parseObdResponse()` in ObdBle.cpp.
 *   4. Render it in Display.cpp or expose it in WebPortal.cpp.
 * ============================================================================
 */

/*
 * ============================================================================
 *  ObdBle.h — BLE 4.0 ELM327 ("IOS-Vlink") & Drivetrain Telemetry
 * ============================================================================
 */

#include "Config.h"

extern ObdData obd;

void bleInitStack();
void bleStopAndFree();
bool obdHasSignal();
void updateObdBle();
void updateFuelAndGear();