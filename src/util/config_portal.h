#ifndef GEMINI_ESP32_CONFIG_PORTAL_H
#define GEMINI_ESP32_CONFIG_PORTAL_H

// Soft-AP Wi-Fi setup portal (captive DNS + web form). The blocking UI flow is
// in app/portal_ui.*.

#include <Arduino.h>

#define CONFIG_PORTAL_SSID     "Gemini-Setup"
#define CONFIG_PORTAL_PASSWORD ""  // empty = open network (no password)
#define CONFIG_PORTAL_URL      "http://192.168.4.1/"

bool configPortalBegin();
void configPortalLoop();

#endif  // GEMINI_ESP32_CONFIG_PORTAL_H
