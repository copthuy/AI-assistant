#ifndef GEMINI_ESP32_ALARM_STORE_H
#define GEMINI_ESP32_ALARM_STORE_H

#include "alarm_types.h"

// NVS persistence for the alarm list. The caller owns the in-memory array and
// serialises access; these helpers do no locking themselves.

void alarmStoreSave(const Alarm* alarms, uint8_t count);

// Fills `alarms` (up to `max`) and writes the number loaded to `count`.
// Migrates the legacy single-alarm layout when present.
void alarmStoreLoad(Alarm* alarms, uint8_t* count, uint8_t max);

#endif  // GEMINI_ESP32_ALARM_STORE_H
