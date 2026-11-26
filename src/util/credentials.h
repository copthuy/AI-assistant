#ifndef GEMINI_ESP32_CREDENTIALS_H
#define GEMINI_ESP32_CREDENTIALS_H

#include <Arduino.h>

// Credentials live in NVS (the ESP32 equivalent of EEPROM). Compile-time
// values in include/secrets.h are used only as first-boot defaults.
void credentialsBegin();
bool credentialsSave(const String& ssid, const String& password, const String& apiKey,
                     const String& timezone);

const String& credentialsWifiSsid();
const String& credentialsWifiPassword();
const String& credentialsGeminiApiKey();
const String& credentialsTimezone();

bool credentialsHaveWifi();
bool credentialsHaveApiKey();
bool credentialsComplete();
bool credentialsHasTimezone();
void credentialsClear();
void credentialsRequestPortal();
bool credentialsConsumePortalRequest();

#endif  // GEMINI_ESP32_CREDENTIALS_H
