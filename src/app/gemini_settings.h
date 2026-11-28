#ifndef GEMINI_ESP32_GEMINI_SETTINGS_H
#define GEMINI_ESP32_GEMINI_SETTINGS_H

#include <Arduino.h>
#include <ArduinoJson.h>

#include <cstddef>

// User-selectable Gemini Live model version. Persisted in NVS (namespace
// "gemini", key "v38") and defaults to 3.1. Changing it requires a new
// WebSocket session because the model is part of the setup message.
void geminiSettingsBegin();

bool geminiIs38();
const char* geminiModelName();
const char* geminiVersionLabel();

// Gemini tools.
bool geminiSetVersionFromTool(JsonVariantConst args, char* result,
                              size_t resultLen);
bool geminiDescribeVersion(char* result, size_t resultLen);

// The tool only arms the change; the main loop reconnects after the spoken
// confirmation finishes.
bool geminiVersionChangePending();
uint32_t geminiVersionChangePendingSinceMs();
void geminiVersionChangeClear();

#endif  // GEMINI_ESP32_GEMINI_SETTINGS_H
