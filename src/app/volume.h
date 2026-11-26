#ifndef GEMINI_ESP32_VOLUME_H
#define GEMINI_ESP32_VOLUME_H

#include <Arduino.h>
#include <ArduinoJson.h>

// Board volume manager. The percentage is shared by every sound source:
// Gemini reply PCM, chimes/alarms, and the internet radio.
void volumeBegin();

uint8_t volumePercent();
void volumeSetPercent(int percent);

// Gemini tools. set_volume accepts an absolute `percent` or a relative
// `change_percent` value.
bool volumeSetFromTool(JsonVariantConst args, char* result, size_t resultLen);
bool volumeDescribe(char* result, size_t resultLen);

// Gain used by the I2S speaker path (audio_out). 1.0 at the default 80 %.
float volumeAudioGain();

// ESP32-audioI2S volume level (0..21) for the internet radio.
uint8_t volumeRadioLevel();

#endif  // GEMINI_ESP32_VOLUME_H
