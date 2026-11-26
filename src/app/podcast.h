#ifndef GEMINI_ESP32_PODCAST_H
#define GEMINI_ESP32_PODCAST_H

#include <Arduino.h>
#include <ArduinoJson.h>

// Vietnamese podcast search. iTunes Search API is primary (no key); Podcast
// Index is an optional fallback configured in include/secrets.h.
bool podcastPlayFromTool(JsonVariantConst args, char* result, size_t resultLen);
bool podcastNextFromTool(char* result, size_t resultLen);
bool podcastPreviousFromTool(char* result, size_t resultLen);

#endif  // GEMINI_ESP32_PODCAST_H
