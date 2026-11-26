#ifndef GEMINI_ESP32_ALARM_SCHEDULE_H
#define GEMINI_ESP32_ALARM_SCHEDULE_H

#include <ArduinoJson.h>

#include <cstddef>
#include <cstdint>

#include "alarm_types.h"

// Pure scheduling/formatting helpers. They do not touch the alarm list or NVS.

// Parses a weekday list from a Gemini tool argument. Accepts a single day or an
// array of days; numbers use Vietnamese numbering (2=Mon .. 7=Sat, 8=Sun).
uint8_t alarmDayMaskFromJson(JsonVariantConst v);

// Next occurrence strictly after `now`, with mktime() doing DST handling.
int64_t alarmNextWeeklyEpoch(int64_t now, int hour, int minute, uint8_t days);
int64_t alarmNextOneShotEpoch(int64_t now, int hour, int minute,
                              int dayOffset);

// Human-readable schedule used in tool results, e.g.
// "05:30 thứ 2 đến thứ 6" or "2026-11-27 05:30 (một lần)".
void alarmFormatSchedule(const Alarm& a, char* out, size_t outLen);

#endif  // GEMINI_ESP32_ALARM_SCHEDULE_H
