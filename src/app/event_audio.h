#ifndef GEMINI_ESP32_EVENT_AUDIO_H
#define GEMINI_ESP32_EVENT_AUDIO_H

#include <Arduino.h>

#include <cstddef>

// Saves the assistant's spoken confirmation for an event reminder as a small
// 12 kHz mono PCM clip in SPIFFS, and plays it back when the reminder fires.
// Gemini sends 24 kHz 16-bit mono; capture downsamples by averaging pairs.

bool eventAudioBegin();

// Arm capture for the next assistant turn. Returns false when the PSRAM buffer
// is unavailable or a previous clip is still being written.
bool eventAudioArm(uint8_t eventId);

// Feed decoded 24 kHz 16-bit mono PCM while capture is armed.
void eventAudioCapture(const uint8_t* pcm, size_t bytes);

// End the current turn: success=true saves the clip, false discards it.
void eventAudioFinish(bool success);

// True while recording or while a clip is being written to SPIFFS. Callers can
// defer a reminder that would otherwise interrupt the confirmation.
bool eventAudioIsBusy();

bool eventAudioHasClip(uint8_t eventId);
void eventAudioDelete(uint8_t eventId);

// Blocking playback through the speaker. Returns false when no valid clip
// exists.
bool eventAudioPlay(uint8_t eventId);

#endif  // GEMINI_ESP32_EVENT_AUDIO_H
