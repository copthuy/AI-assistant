#ifndef GEMINI_ESP32_CLOCK_SETTINGS_H
#define GEMINI_ESP32_CLOCK_SETTINGS_H

#include <Arduino.h>
#include <ArduinoJson.h>

#include <cstddef>

// User clock preference. It is persisted in NVS (namespace "clock") and
// defaults to the 12-hour display with SA/CH.
void clockSettingsBegin();

bool clockIs24Hour();

// Gemini tools.
bool clockSetFormatFromTool(JsonVariantConst args, char* result,
                            size_t resultLen);
bool clockDescribe(char* result, size_t resultLen);

#endif  // GEMINI_ESP32_CLOCK_SETTINGS_H
