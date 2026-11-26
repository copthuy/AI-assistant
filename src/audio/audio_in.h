#ifndef GEMINI_ESP32_AUDIO_IN_H
#define GEMINI_ESP32_AUDIO_IN_H

#include <Arduino.h>

// INMP441 on a standard I2S RX channel. The ESP32-S3 receives the microphone's
// 24-bit data in 32-bit slots; audioInRead converts to signed 16-bit PCM.
bool audioInBegin();
size_t audioInRead(int16_t* dst, size_t maxSamples, uint32_t timeoutMs);
void audioInDrain();
void audioApplyGain(int16_t* buf, size_t sampleCount, float gain);
float audioRms(const int16_t* buf, size_t sampleCount);
void audioInEnd();

#endif  // GEMINI_ESP32_AUDIO_IN_H
