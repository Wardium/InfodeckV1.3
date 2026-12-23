#pragma once
/*
 * ============================================================================
 *  Storage.h — Persistent NVS Flash Settings & Boot Diagnostics
 * ============================================================================
 */

#include <Preferences.h>
#include "Config.h"

extern DeckConfig         cfg;
extern Preferences        prefs;
extern uint32_t           bootCount;
extern esp_reset_reason_t bootResetReason;

void        loadDefaultConfig();
void        loadConfig();
void        saveConfig();
void        saveAvgEconomy(float avgL100);
const char* resetReasonShort(esp_reset_reason_t r);
