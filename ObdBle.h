#pragma once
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
bool isBleBusyForWifiScan();
void updateObdBle();
void updateFuelAndGear();
