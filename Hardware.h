#pragma once
/*
 * ============================================================================
 *  Hardware.h — Low-Level PCB Drivers & Sensor I/O
 * ============================================================================
 */

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DFRobotDFPlayerMini.h>
#include "Config.h"

extern LiquidCrystal_I2C   lcd;
extern DFRobotDFPlayerMini dfPlayer;

extern bool     dfReady;
extern bool     lcdFound;
extern bool     lcdBacklightOn;
extern bool     redLedState;
extern bool     greenLedState;
extern bool     rlyIgnState;
extern bool     rlyStartState;
extern bool     manualTestOverride;
extern uint32_t lcdTurnOnMs;

extern float    battVolts;
extern int      rawVoltMv;
extern float    baselineVolts;
extern uint32_t lastBaselineMs;
extern int      cachedLdrRaw;
extern bool     cachedIsDay;

extern DebouncedPin inDoor;
extern DebouncedPin inNeutral;
extern DebouncedPin inParkBrake;
extern DebouncedPin inBlinker;
extern DebouncedPin inLock;

extern const BeepStep BEEP_STARTUP[7];
extern const BeepStep BEEP_SENSED[3];
extern const BeepStep BEEP_IGN_ON[3];
extern const BeepStep BEEP_CRANK[5];
extern const BeepStep BEEP_STARTED[3];
extern const BeepStep BEEP_SHUTDOWN[3];
extern const BeepStep BEEP_FAULT[5];

void  scanI2CBus();
void  applyPinPolarities();

void  initRelayPinsSafe();
void  forcePhysicalRelaysOff();
void  syncPhysicalRelays();
void  setRelay(uint8_t pin, bool on, bool &stateVar);
void  setRedLed(bool on);
void  setGreenLed(bool on);
void  setLcdBacklight(bool on);
void  lcdWriteLine(uint8_t row, const String &text);

void  startBuzzer(const BeepStep* seq, uint8_t len);
void  updateBuzzer();

int   readPhotoresistorSafe(bool forceLedOff = false);
bool  isDaylight();
float readBatteryVoltage();
bool  updateDebounced(DebouncedPin &d, uint16_t overrideDebounceMs = 0);

void  setDfVolume(uint8_t vol);
void  playDfTrack(uint8_t folder, uint8_t track, int8_t volumeOverride = -1);
