#ifndef GEMINI_ESP32_LUNAR_CALENDAR_H
#define GEMINI_ESP32_LUNAR_CALENDAR_H

#include <cstddef>
#include <cstdint>

// Vietnamese lunar calendar and solar-month helpers. The conversion maths is
// adapted from https://github.com/copthuy/amlich (Hồ Ngọc Đức's algorithm),
// with RTClib/Adafruit types removed so it is portable and host-testable.

struct LunarDate {
    int solarDay = 0;
    int solarMonth = 0;
    int solarYear = 0;

    int lunarDay = 0;
    int lunarMonth = 0;
    int lunarYear = 0;
    bool lunarLeap = false;
    int monthLength = 29;  // 29 = thiếu, 30 = đủ

    int dayOfWeek = 0;     // 0 = Sunday, 1 = Monday, ... 6 = Saturday
    int sunTermIndex = 0;  // 0..23
    int32_t jd = 0;
};

LunarDate lunarFromDate(int year, int month, int day, int dayOfWeek);

const char* lunarWeekdayName(int dayOfWeek);
const char* lunarMonthName(int lunarMonth);
const char* lunarSolarTermName(int index);

void lunarYearCanChi(int lunarYear, char* out, size_t outLen);
void lunarMonthCanChi(int lunarYear, int lunarMonth, char* out, size_t outLen);
void lunarDayCanChi(int32_t jd, char* out, size_t outLen);

bool lunarIsLeapYear(int year);
int lunarDaysInMonth(int year, int month);
int lunarDayOfWeek(int year, int month, int day);

#endif  // GEMINI_ESP32_LUNAR_CALENDAR_H
