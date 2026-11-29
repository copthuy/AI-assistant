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

// Queue an arbitrary direct audio URL (used by the podcast app). startSec
// resumes an MP3/WAV episode where supported; M4A restarts from the beginning.
bool radioPlayUrl(const char* url, const char* label, float preamp, bool podcast,
                  uint32_t startSec = 0);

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
// Current podcast playback position in seconds (0 for live radio).
uint32_t radioPodcastPositionSeconds();

// Stop playback, restore the Gemini I2S output, and reconnect Gemini.
void radioStop();


#endif  // GEMINI_ESP32_RADIO_H
