#ifndef GEMINI_ESP32_ALARM_H
#define GEMINI_ESP32_ALARM_H

#include <Arduino.h>
#include <ArduinoJson.h>

// Multiple alarms/reminders persisted in NVS. Each alarm has a stable short id
// (1..10). Alarms with a weekday mask repeat weekly; alarms without one fire
// once. Repeating alarms reschedule themselves after they ring.
void alarmBegin();

// Recomputes weekly alarm times after the clock/timezone becomes available.
// Recent (not yet expired) alarms are kept so a deep-sleep wake still rings.
void alarmResync();

// Gemini tools. Each writes a short human-readable result for the model.
bool alarmSetFromTool(JsonVariantConst args, char* result, size_t resultLen);
bool alarmCancelFromTool(JsonVariantConst args, char* result,
                         size_t resultLen);
// Lists every alarm with its schedule and label. Also reports the count.
// With countOnly=true it returns just the number, for "có bao nhiêu báo thức".
bool alarmList(char* result, size_t resultLen, bool countOnly = false);

// Compact alarm list for the on-device screen: "Báo thức" header plus up to
// maxLines entries, without ids.
void alarmFormatScreen(char* out, size_t len, int maxLines);

bool alarmIsSet();
int alarmCount();
int64_t alarmNextEpoch();

// If an alarm is due at `now`, copies its label and either reschedules it
// (weekly) or removes it (one-shot). `idOut` receives the alarm id if set.
bool alarmTakeDue(int64_t now, char* label, size_t labelLen,
                  uint8_t* idOut = nullptr);

#endif  // GEMINI_ESP32_ALARM_H
