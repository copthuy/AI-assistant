#include "screen_app.h"

#include <cstdio>
#include <ctime>

#include "config.h"
#include "lunar_calendar.h"
#include "roboeyes_display.h"

extern RoboEyesDisplay gDisplay;

bool screenShowMonthCalendarTool(int year, int month, char* result,
                                 size_t resultLen) {
    const bool opened =
        (year == 0 && month == 0)
            ? gDisplay.ShowMonthCalendar(APP_SCREEN_HOLD_MS)
            : gDisplay.ShowMonthCalendarFor(year, month, APP_SCREEN_HOLD_MS);
    if (!opened) {
        snprintf(result, resultLen, "Không mở được lịch tháng.");
        return false;
    }
    if (month >= 1 && month <= 12 && year >= 1970) {
        snprintf(result, resultLen, "Đã mở lịch tháng %d năm %d.", month, year);
    } else if (month >= 1 && month <= 12) {
        snprintf(result, resultLen, "Đã mở lịch tháng %d.", month);
    } else if (year >= 1970) {
        snprintf(result, resultLen, "Đã mở lịch năm %d.", year);
    } else {
        snprintf(result, resultLen, "Đã mở lịch tháng hiện tại.");
    }
    return true;
}

bool screenShowLunarCalendarTool(int year, int month, int day, int dayOffset,
                                 char* result, size_t resultLen) {
    struct tm now = {};
    const time_t nowEpoch = time(nullptr);
    const bool haveNow =
        localtime_r(&nowEpoch, &now) != nullptr && now.tm_year >= 2025 - 1900;

    int y = year;
    int m = month;
    int d = day;

    if (dayOffset != 0) {
        if (!haveNow) {
            snprintf(result, resultLen,
                     "Đồng hồ chưa đồng bộ, chưa xem được lịch âm.");
            return false;
        }
        const time_t shifted = nowEpoch + (time_t)dayOffset * 86400;
        struct tm target = {};
        if (localtime_r(&shifted, &target) == nullptr) {
            snprintf(result, resultLen, "Không tính được ngày cần xem.");
            return false;
        }
        y = target.tm_year + 1900;
        m = target.tm_mon + 1;
        d = target.tm_mday;
    } else if (d > 0) {
        if (m == 0 || y == 0) {
            if (!haveNow) {
                snprintf(result, resultLen,
                         "Đồng hồ chưa đồng bộ, chưa xem được lịch âm.");
                return false;
            }
            if (m == 0) {
                m = now.tm_mon + 1;
            }
            if (y == 0) {
                y = now.tm_year + 1900;
            }
        }
    } else if (haveNow) {
        y = now.tm_year + 1900;
        m = now.tm_mon + 1;
        d = now.tm_mday;
    } else {
        snprintf(result, resultLen,
                 "Đồng hồ chưa đồng bộ, chưa xem được lịch âm.");
        return false;
    }

    if (y < 1970 || y > 2200 || m < 1 || m > 12 || d < 1 ||
        d > lunarDaysInMonth(y, m)) {
        snprintf(result, resultLen,
                 "Ngày %02d/%02d/%04d không hợp lệ.", d, m, y);
        return false;
    }

    const LunarDate lunar = lunarFromDate(y, m, d, lunarDayOfWeek(y, m, d));
    if (!gDisplay.ShowLunarCalendarFor(y, m, d, APP_SCREEN_HOLD_MS)) {
        snprintf(result, resultLen, "Không mở được lịch âm.");
        return false;
    }

    char yearCanChi[24];
    char monthCanChi[24];
    char dayCanChi[24];
    lunarYearCanChi(lunar.lunarYear, yearCanChi, sizeof(yearCanChi));
    lunarMonthCanChi(lunar.lunarYear, lunar.lunarMonth, monthCanChi,
                     sizeof(monthCanChi));
    lunarDayCanChi(lunar.jd, dayCanChi, sizeof(dayCanChi));

    snprintf(result, resultLen,
             "%s, %02d/%02d/%04d dương lịch là ngày %d tháng %s%s năm %s "
             "âm lịch. Tháng %s (%s), ngày %s; tiết %s.",
             lunarWeekdayName(lunar.dayOfWeek), d, m, y, lunar.lunarDay,
             lunarMonthName(lunar.lunarMonth),
             lunar.lunarLeap ? " nhuận" : "", yearCanChi, monthCanChi,
             lunar.monthLength == 30 ? "đủ" : "thiếu", dayCanChi,
             lunarSolarTermName(lunar.sunTermIndex));
    return true;
}

bool screenDismissTool(char* result, size_t resultLen) {
    const bool closed = gDisplay.DismissAppScreen();
    snprintf(result, resultLen,
             closed ? "Đã đóng màn hình." : "Không có màn hình nào đang mở.");
    return closed;
}

void screenShowList(const char* text, uint32_t holdMs) {
    gDisplay.ShowEventList(text, holdMs);
}

bool screenShowPodcastList(const char* const* items, size_t count,
                           uint32_t holdMs) {
    return gDisplay.ShowPodcastList(items, count, holdMs);
}

bool screenAppActive() {
    return gDisplay.IsAppScreenActive();
}

bool screenAppDismiss() {
    return gDisplay.DismissAppScreen();
}

bool screenPodcastListActive() {
    return gDisplay.IsPodcastListActive();
}
