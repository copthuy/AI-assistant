#include "alarm_schedule.h"

#include <cstdio>
#include <cstring>
#include <strings.h>
#include <time.h>

namespace {

const char* const kDayNames[7] = {"T2", "T3", "T4", "T5", "T6", "T7", "CN"};

void formatEpoch(int64_t epoch, char* out, size_t outLen) {
    const time_t t = (time_t)epoch;
    struct tm local = {};
    if (out == nullptr || outLen == 0) {
        return;
    }
    if (localtime_r(&t, &local) != nullptr &&
        strftime(out, outLen, "%Y-%m-%d %H:%M", &local) > 0) {
        return;
    }
    snprintf(out, outLen, "?");
}

void formatDays(uint8_t days, char* out, size_t outLen) {
    if (out == nullptr || outLen == 0) {
        return;
    }
    if (days == kAllDays) {
        snprintf(out, outLen, "hằng ngày");
        return;
    }
    constexpr uint8_t kWeekdays = 0x1F;  // Mon..Fri
    constexpr uint8_t kWeekend = 0x60;   // Sat+Sun
    if (days == kWeekdays) {
        snprintf(out, outLen, "thứ 2 đến thứ 6");
        return;
    }
    if (days == kWeekend) {
        snprintf(out, outLen, "cuối tuần");
        return;
    }
    size_t used = 0;
    out[0] = '\0';
    for (int i = 0; i < 7; ++i) {
        if ((days & (1u << i)) == 0) {
            continue;
        }
        const int n = snprintf(out + used, outLen - used, "%s%s",
                               used ? "," : "", kDayNames[i]);
        if (n < 0 || (size_t)n >= outLen - used) {
            break;
        }
        used += (size_t)n;
    }
}

// Bit 0 = Monday ... bit 6 = Sunday.
int dayBitFromToken(JsonVariantConst item) {
    if (item.is<int>()) {
        // Vietnamese weekday numbers: 2=Mon .. 7=Sat, 8 (or 1) = Sun.
        // This matches "thứ 2, thứ 4, thứ 6" instead of ISO Mon=1.
        const int v = item.as<int>();
        if (v >= 2 && v <= 7) {
            return v - 2;
        }
        if (v == 1 || v == 8) {
            return 6;
        }
        return -1;
    }
    const char* s = item.as<const char*>();
    if (s == nullptr) {
        return -1;
    }
    // Accept a numeric token with the same Vietnamese weekday numbering.
    if (s[1] == '\0') {
        if (s[0] >= '2' && s[0] <= '7') {
            return s[0] - '2';
        }
        if (s[0] == '1' || s[0] == '8') {
            return 6;
        }
    }
    if (!strcasecmp(s, "mon") || !strcasecmp(s, "monday") ||
        !strcasecmp(s, "t2") || !strcasecmp(s, "thu 2") ||
        !strcasecmp(s, "thứ 2")) {
        return 0;
    }
    if (!strcasecmp(s, "tue") || !strcasecmp(s, "tuesday") ||
        !strcasecmp(s, "t3") || !strcasecmp(s, "thu 3") ||
        !strcasecmp(s, "thứ 3")) {
        return 1;
    }
    if (!strcasecmp(s, "wed") || !strcasecmp(s, "wednesday") ||
        !strcasecmp(s, "t4") || !strcasecmp(s, "thu 4") ||
        !strcasecmp(s, "thứ 4")) {
        return 2;
    }
    if (!strcasecmp(s, "thu") || !strcasecmp(s, "thursday") ||
        !strcasecmp(s, "t5") || !strcasecmp(s, "thu 5") ||
        !strcasecmp(s, "thứ 5")) {
        return 3;
    }
    if (!strcasecmp(s, "fri") || !strcasecmp(s, "friday") ||
        !strcasecmp(s, "t6") || !strcasecmp(s, "thu 6") ||
        !strcasecmp(s, "thứ 6")) {
        return 4;
    }
    if (!strcasecmp(s, "sat") || !strcasecmp(s, "saturday") ||
        !strcasecmp(s, "t7") || !strcasecmp(s, "thu 7") ||
        !strcasecmp(s, "thứ 7")) {
        return 5;
    }
    if (!strcasecmp(s, "sun") || !strcasecmp(s, "sunday") ||
        !strcasecmp(s, "cn") || !strcasecmp(s, "chunhat") ||
        !strcasecmp(s, "chu nhat") || !strcasecmp(s, "chủ nhật")) {
        return 6;
    }
    return -1;
}

}  // namespace

uint8_t alarmDayMaskFromJson(JsonVariantConst v) {
    uint8_t mask = 0;
    if (v.isNull()) {
        return 0;
    }
    if (v.is<JsonArrayConst>()) {
        for (JsonVariantConst item : v.as<JsonArrayConst>()) {
            const int bit = dayBitFromToken(item);
            if (bit >= 0) {
                mask |= (uint8_t)(1u << bit);
            }
        }
    } else {
        const int bit = dayBitFromToken(v);
        if (bit >= 0) {
            mask |= (uint8_t)(1u << bit);
        }
    }
    return mask;
}

int64_t alarmNextWeeklyEpoch(int64_t now, int hour, int minute, uint8_t days) {
    if (days == 0) {
        return 0;
    }
    time_t t = (time_t)now;
    struct tm today = {};
    if (localtime_r(&t, &today) == nullptr) {
        return 0;
    }
    for (int offset = 0; offset <= 7; ++offset) {
        struct tm candidate = today;
        candidate.tm_hour = hour;
        candidate.tm_min = minute;
        candidate.tm_sec = 0;
        candidate.tm_mday += offset;
        candidate.tm_isdst = -1;
        const time_t when = mktime(&candidate);
        if (when < 0) {
            continue;
        }
        if ((int64_t)when <= now) {
            continue;
        }
        const int bit = (candidate.tm_wday + 6) % 7;  // Mon=0 .. Sun=6
        if ((days & (1u << bit)) != 0) {
            return (int64_t)when;
        }
    }
    return 0;
}

int64_t alarmNextOneShotEpoch(int64_t now, int hour, int minute,
                              int dayOffset) {
    time_t t = (time_t)now;
    struct tm local = {};
    if (localtime_r(&t, &local) == nullptr) {
        return 0;
    }
    local.tm_hour = hour;
    local.tm_min = minute;
    local.tm_sec = 0;
    local.tm_mday += dayOffset;
    local.tm_isdst = -1;

    int64_t target = (int64_t)mktime(&local);
    if (target > now) {
        return target;
    }
    for (int i = 0; i < 370; ++i) {
        local.tm_mday += 1;
        local.tm_isdst = -1;
        target = (int64_t)mktime(&local);
        if (target > now) {
            return target;
        }
    }
    return 0;
}

void alarmFormatSchedule(const Alarm& a, char* out, size_t outLen) {
    if (a.days != 0) {
        char days[32];
        formatDays(a.days, days, sizeof(days));
        snprintf(out, outLen, "%02u:%02u %s", a.hour, a.minute, days);
        return;
    }
    char when[32];
    formatEpoch(a.epoch, when, sizeof(when));
    snprintf(out, outLen, "%s (một lần)", when);
}
