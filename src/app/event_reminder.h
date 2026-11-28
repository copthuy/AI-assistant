#ifndef GEMINI_ESP32_EVENT_REMINDER_H
#define GEMINI_ESP32_EVENT_REMINDER_H

#include <Arduino.h>
#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>

// One-shot dated event reminders ("lịch hẹn khám bệnh", "sự kiện", "nhắc
// nhở"). Each event rings EVENT_REMIND_BEFORE_MIN minutes before the event and
// again at the event time. The assistant's confirmation sentence is captured
// as a small PCM clip and replayed at the first ring.
//
// Events are stored separately from clock alarms so the two apps keep distinct
// semantics.

void eventReminderBegin();

// Delete SPIFFS clips that no longer belong to an event. Call after the audio
// layer has mounted SPIFFS.
void eventReminderCleanupOrphanClips();

// Gemini tools.
bool eventSetFromTool(JsonVariantConst args, char* result, size_t resultLen);
bool eventCancelFromTool(JsonVariantConst args, char* result,
                         size_t resultLen);
bool eventListFromTool(JsonVariantConst args, char* result, size_t resultLen);
// Builds the event list text without touching the display.
bool eventReminderListText(char* result, size_t resultLen);

bool eventReminderIsSet();
int eventReminderCount();

// Earliest pending ring (T-1h or T0). May be in the past when a ring is due.
int64_t eventReminderNextEpoch();

// Returns the next due ring. atEvent=false means the T-1h reminder, atEvent=true
// means the event time. On T0 the event stays in the list until
// eventReminderComplete() is called, so the caller can still play its clip.
bool eventReminderTakeDue(int64_t now, char* title, size_t titleLen,
                          uint8_t* idOut, bool* atEventOut);

// Removes the event and deletes its clip after the T0 announcement.
void eventReminderComplete(uint8_t id);

// Formatted "Sự kiện" screen text (up to a few upcoming events).
void eventReminderFormatList(char* out, size_t len);

#endif  // GEMINI_ESP32_EVENT_REMINDER_H
