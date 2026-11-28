#ifndef GEMINI_ESP32_SLEEP_MANAGER_H
#define GEMINI_ESP32_SLEEP_MANAGER_H

#include <Arduino.h>
#include <ArduinoJson.h>

// Sleep-manager app. It owns an optional one-shot countdown that puts the
// board into deep sleep after N minutes. When no timer is armed, the normal
// SLEEP_AFTER_PAUSE_MS inactivity rule applies instead.
void sleepManagerBegin();

// Gemini tools.
bool sleepTimerSetFromTool(JsonVariantConst args, char* result, size_t resultLen);
bool sleepTimerCancel(char* result, size_t resultLen);
bool sleepTimerDescribe(char* result, size_t resultLen);

bool sleepTimerActive();
bool sleepTimerExpired();
uint32_t sleepTimerRemainingSeconds();
void sleepTimerClear();

// Immediate deep-sleep request from the "đi ngủ"/"tắt máy" voice command. The
// tool only arms the request; the main loop enters deep sleep after Gemini
// finishes its short confirmation reply.
void sleepNowRequest();
bool sleepNowPending();
uint32_t sleepNowPendingSinceMs();
void sleepNowClear();

#endif  // GEMINI_ESP32_SLEEP_MANAGER_H
