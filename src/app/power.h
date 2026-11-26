#ifndef GEMINI_ESP32_POWER_H
#define GEMINI_ESP32_POWER_H

#include <stdint.h>

// Enter deep sleep with GP1 configured as the wake source. If timerWakeUs is
// non-zero, also wake after that many microseconds (used for alarms). Returns
// false only if a wake source could not be configured, so the caller can stay
// awake instead of sleeping without a way to wake.
bool powerEnterDeepSleep(uint64_t timerWakeUs = 0);

#endif  // GEMINI_ESP32_POWER_H
