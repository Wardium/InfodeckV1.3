#pragma once
/*
 * ============================================================================
 *  WebPortal.h — HTTP API & Hardware Test Bench Endpoints
 * ============================================================================
 *  HOW TO ADD A NEW TEST BENCH BUTTON:
 *   1. Add `<button onclick="t('my_cmd')">My Test</button>` in WebUI.h.
 *   2. Add `else if (cmd == "my_cmd") { ... }` in `/api/test` inside WebPortal.cpp.
 * ============================================================================
 */

#include <WebServer.h>

extern WebServer server;

void setupWebRoutes();