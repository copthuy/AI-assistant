#ifndef GEMINI_ESP32_STATUS_LED_H
#define GEMINI_ESP32_STATUS_LED_H

#include <ArduinoJson.h>

// Onboard WS2812 status LED on STATUS_LED_PIN. The LED keeps its last colour
// until it is changed, so turning it off is explicit rather than a timeout.
void statusLedSet(bool on);

// Gemini tool handler for "bật đèn" / "tắt đèn".
bool statusLedSetFromTool(JsonVariantConst args, char* result, size_t resultLen);

#endif  // GEMINI_ESP32_STATUS_LED_H
