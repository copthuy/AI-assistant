#ifndef GEMINI_ESP32_PODCAST_H
#define GEMINI_ESP32_PODCAST_H

#include <Arduino.h>
#include <ArduinoJson.h>

// Vietnamese podcast search. iTunes Search API is primary (no key); Podcast
// Index is an optional fallback configured in include/secrets.h.
//
// search_podcast finds episodes and shows them on the list screen; it does not
// start playback. select_podcast then picks one by spoken name or 1-based
// index from that cached list. Results are also written to /podcast.cache so
// "tìm tiếp" needs no network request.
bool podcastSearchFromTool(JsonVariantConst args, char* result,
                           size_t resultLen);
bool podcastMoreFromTool(char* result, size_t resultLen);
bool podcastSelectFromTool(JsonVariantConst args, char* result,
                           size_t resultLen);
bool podcastNextFromTool(char* result, size_t resultLen);
bool podcastPreviousFromTool(char* result, size_t resultLen);

// Last-played episode, persisted in NVS. podcastBegin() loads it at boot.
void podcastBegin();
bool podcastResumeFromTool(char* result, size_t resultLen);
// Persist the current playback position while a podcast is playing.
void podcastSaveProgress(uint32_t positionSec);
void podcastMarkFinished();
// Short diagnostic string for get_status (capacity, raw/cached/rejected).
void podcastDiagnostics(char* out, size_t len);

#endif  // GEMINI_ESP32_PODCAST_H
