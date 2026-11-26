#ifndef GEMINI_ESP32_ALARM_TYPES_H
#define GEMINI_ESP32_ALARM_TYPES_H

#include <Arduino.h>

#include <cstddef>
#include <cstdint>

// In-memory alarm record shared by the alarm store, scheduler, and voice tools.
// `days` is a weekday mask (bit0 = Monday .. bit6 = Sunday); 0 means one-shot.
struct Alarm {
    uint8_t id = 0;
    uint8_t hour = 0;
    uint8_t minute = 0;
    uint8_t days = 0;
    int64_t epoch = 0;
    String label;
};

constexpr uint8_t kMaxAlarms = 10;
constexpr uint8_t kAllDays = 0x7F;  // bit0=Mon .. bit6=Sun
constexpr size_t kLabelBytes = 48;

#endif  // GEMINI_ESP32_ALARM_TYPES_H
