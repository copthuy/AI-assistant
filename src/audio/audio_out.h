#ifndef GEMINI_ESP32_AUDIO_OUT_H
#define GEMINI_ESP32_AUDIO_OUT_H

#include <Arduino.h>

bool audioOutBegin();
size_t audioOutWriteMono(const int16_t* mono, size_t samples, uint32_t timeoutMs);
void audioOutSetGain(float gain);
float audioOutGetGain();
void audioOutWriteSilence(uint32_t ms);
void audioOutTestTone(uint32_t freqHz, uint32_t ms);
void audioOutPlayChime();
void audioOutPlayAlarm();
void audioOutPlayCountdownEnd();
void audioOutEnd();

#endif  // GEMINI_ESP32_AUDIO_OUT_H
