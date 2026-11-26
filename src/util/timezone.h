#ifndef GEMINI_ESP32_TIMEZONE_H
#define GEMINI_ESP32_TIMEZONE_H

// Small IANA -> POSIX TZ table used by the setup portal and SNTP.

#include <Arduino.h>

struct TimezoneEntry {
    const char* iana;
    const char* posix;
    const char* label;
};

const TimezoneEntry* timezoneEntries(size_t* count);
String timezoneDefaultIana();
String timezonePosix(const String& iana);
String timezoneOptionsHtml(const String& selectedIana);

#endif  // GEMINI_ESP32_TIMEZONE_H
