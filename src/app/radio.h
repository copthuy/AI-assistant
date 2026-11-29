#ifndef GEMINI_ESP32_RADIO_H
#define GEMINI_ESP32_RADIO_H

#include <Arduino.h>
#include <ArduinoJson.h>

enum class RadioEvent : uint8_t {
    NONE,
    STARTED,
    FAILED,
    FINISHED,
};

// Gemini tool: queue a station. The main loop starts it via radioProcess().
bool radioSetFromTool(JsonVariantConst args, char* result, size_t resultLen);

// Queue an arbitrary direct audio URL (used by the podcast app).
bool radioPlayUrl(const char* url, const char* label, float preamp, bool podcast);

// Starts the persistent radio task. It owns the Audio object and I2S1 for the
// entire radio lifetime; the main task only observes state/events.
bool radioBegin();

// Called from the main loop. Queues a pending station and reports asynchronous
// STARTED/FAILED/FINISHED events from the radio task. FINISHED means a podcast
// reached the end of its file; live radio failures still report FAILED.
RadioEvent radioProcess();

bool radioHasPending();
const char* radioPendingStationName();

bool radioIsPlaying();
const char* radioStationName();
// Short display name for the radio screen ("VOV GT", "VOV1", ...).
const char* radioStationShortName();
bool radioIsPodcast();

// Stop playback, restore the Gemini I2S output, and reconnect Gemini.
void radioStop();


#endif  // GEMINI_ESP32_RADIO_H
