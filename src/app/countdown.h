#ifndef GEMINI_ESP32_COUNTDOWN_H
#define GEMINI_ESP32_COUNTDOWN_H

#include <Arduino.h>
#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>

// Countdown app: a single timer up to 60 minutes with a digital-clock screen.
// While it runs the assistant is paused (Wi-Fi off). GP1 pauses/resumes; while
// paused the assistant reconnects so the user can say "hủy đếm ngược".

void countdownBegin();

// Gemini tools.
bool countdownStartFromTool(JsonVariantConst args, char* result,
                            size_t resultLen);
bool countdownCancelFromTool(JsonVariantConst args, char* result,
                             size_t resultLen);

bool countdownIsActive();
bool countdownIsPaused();
int countdownRemainingSeconds();

// Updates the active timer (call from the main loop).
void countdownPoll();

void countdownPause();
void countdownResume();
void countdownCancel();

// True once after the timer reaches zero. Clears the flag.
bool countdownTakeCompleted();

// While true the main loop should pause the assistant after its confirmation
// turn finishes (so the countdown can run with Wi-Fi off).
bool countdownPausePending();
uint32_t countdownPausePendingSinceMs();
void countdownClearPausePending();

#endif  // GEMINI_ESP32_COUNTDOWN_H
