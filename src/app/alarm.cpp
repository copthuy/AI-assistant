#include "alarm.h"

#include <cstdio>
#include <cstring>
#include <time.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "alarm_schedule.h"
#include "alarm_store.h"
#include "alarm_types.h"
#include "config.h"
#include "text_match.h"

namespace {

constexpr int64_t kMaxDelaySeconds = 30LL * 24LL * 3600LL;
// Alarms that are older than this were missed while the device was off. They
// are skipped instead of ringing late (deep-sleep wakes are still on time).
constexpr int64_t kMissedGraceSeconds = 15LL * 60LL;

Alarm sAlarms[kMaxAlarms];
uint8_t sCount = 0;
SemaphoreHandle_t sMutex = nullptr;

// Serialises state changes between the Gemini network task and the main task.
struct Guard {
    Guard() {
        if (sMutex != nullptr) {
            xSemaphoreTake(sMutex, portMAX_DELAY);
        }
    }
    ~Guard() {
        if (sMutex != nullptr) {
            xSemaphoreGive(sMutex);
        }
    }
};

void removeAt(uint8_t index) {
    if (index >= sCount) {
        return;
    }
    for (uint8_t i = index; i + 1 < sCount; ++i) {
        sAlarms[i] = sAlarms[i + 1];
    }
    --sCount;
    sAlarms[sCount] = Alarm();
}

uint8_t smallestFreeId() {
    for (uint8_t id = 1; id <= kMaxAlarms; ++id) {
        bool used = false;
        for (uint8_t i = 0; i < sCount; ++i) {
            if (sAlarms[i].id == id) {
                used = true;
                break;
            }
        }
        if (!used) {
            return id;
        }
    }
    return 1;
}


void copyLabel(const String& label, char* out, size_t outLen) {
    if (out == nullptr || outLen == 0) {
        return;
    }
    const char* src = label.length() ? label.c_str() : "Báo thức";
    strncpy(out, src, outLen - 1);
    out[outLen - 1] = '\0';
}

}  // namespace

void alarmBegin() {
    if (sMutex == nullptr) {
        sMutex = xSemaphoreCreateMutex();
    }
    Guard lock;
    alarmStoreLoad(sAlarms, &sCount, kMaxAlarms);
}

void alarmResync() {
    Guard lock;
    const int64_t now = (int64_t)time(nullptr);
    if (now <= (int64_t)NTP_VALID_EPOCH || sCount == 0) {
        return;
    }

    bool changed = false;
    for (uint8_t i = 0; i < sCount; ++i) {
        Alarm& a = sAlarms[i];
        if (a.days == 0) {
            continue;
        }
        // If the cached epoch no longer lands on the stored local time, the
        // timezone or clock changed. Keep a recent due alarm untouched so it
        // still rings after a deep-sleep wake.
        const time_t t = (time_t)a.epoch;
        struct tm local = {};
        const bool matches =
            localtime_r(&t, &local) != nullptr && local.tm_hour == a.hour &&
            local.tm_min == a.minute;
        if (matches) {
            continue;
        }
        const int64_t next = alarmNextWeeklyEpoch(now, a.hour, a.minute, a.days);
        if (next > now) {
            a.epoch = next;
            changed = true;
        }
    }
    if (changed) {
        alarmStoreSave(sAlarms, sCount);
    }
}

bool alarmIsSet() {
    Guard lock;
    return sCount > 0;
}

int alarmCount() {
    Guard lock;
    return (int)sCount;
}

int64_t alarmNextEpoch() {
    Guard lock;
    int64_t best = 0;
    for (uint8_t i = 0; i < sCount; ++i) {
        const int64_t epoch = sAlarms[i].epoch;
        if (epoch > 0 && (best == 0 || epoch < best)) {
            best = epoch;
        }
    }
    return best;
}

bool alarmSetFromTool(JsonVariantConst args, char* result, size_t resultLen) {
    Guard lock;

    const int hour = args["hour"] | -1;
    const int minute = args["minute"] | -1;
    int dayOffset = args["day_offset"] | 0;
    if (dayOffset < 0) dayOffset = 0;
    if (dayOffset > 30) dayOffset = 30;
    long delaySeconds = args["delay_seconds"] | 0L;
    const bool repeatDaily = args["repeat_daily"] | false;
    uint8_t days = alarmDayMaskFromJson(args["days"]);
    const uint8_t exceptDays = alarmDayMaskFromJson(args["except_days"]);
    // "mỗi ngày trừ thứ 7 và chủ nhật" may arrive either as an inclusive list
    // (days=[mon..fri]) or as a full week with exceptions (except_days=[sat,sun]).
    // Treat a standalone exception list as "every day except these".
    const bool wantsRepeat = days != 0 || repeatDaily || exceptDays != 0;
    if (days == 0 && exceptDays != 0) {
        days = kAllDays;
    } else if (days == 0 && repeatDaily) {
        days = kAllDays;
    }
    days &= (uint8_t)~exceptDays;
    const char* labelArg = args["label"] | "Báo thức";

    if (wantsRepeat && days == 0) {
        snprintf(result, resultLen,
                 "Danh sách ngày trống sau khi trừ các ngày ngoại lệ.");
        return false;
    }

    if (sCount >= kMaxAlarms) {
        snprintf(result, resultLen,
                 "Đã đủ %u báo thức. Hãy hủy bớt trước khi thêm mới.",
                 (unsigned)kMaxAlarms);
        return false;
    }

    const time_t now = time(nullptr);
    if (now <= (time_t)NTP_VALID_EPOCH) {
        snprintf(result, resultLen, "Đồng hồ chưa đồng bộ, chưa đặt được báo thức.");
        return false;
    }

    Alarm a;
    int64_t target = 0;

    if (delaySeconds > 0) {
        if (delaySeconds > kMaxDelaySeconds) {
            delaySeconds = (long)kMaxDelaySeconds;
        }
        target = (int64_t)now + delaySeconds;
        days = 0;  // A relative alarm is always one-shot.

        time_t t = (time_t)target;
        struct tm local = {};
        if (localtime_r(&t, &local) != nullptr) {
            a.hour = (uint8_t)local.tm_hour;
            a.minute = (uint8_t)local.tm_min;
        }
    } else {
        if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
            snprintf(result, resultLen,
                     "Thiếu giờ hợp lệ (hour/minute) hoặc delay_seconds.");
            return false;
        }
        a.hour = (uint8_t)hour;
        a.minute = (uint8_t)minute;

        if (days != 0) {
            target = alarmNextWeeklyEpoch((int64_t)now, hour, minute, days);
        } else {
            target = alarmNextOneShotEpoch((int64_t)now, hour, minute, dayOffset);
        }
    }

    if (target <= (int64_t)now) {
        snprintf(result, resultLen, "Không tính được thời điểm báo thức.");
        return false;
    }

    a.id = smallestFreeId();
    a.days = days;
    a.epoch = target;
    a.label = labelArg;
    if (a.label.length() >= kLabelBytes) {
        a.label = a.label.substring(0, kLabelBytes - 1);
    }
    sAlarms[sCount++] = a;
    alarmStoreSave(sAlarms, sCount);

    char schedule[64];
    alarmFormatSchedule(a, schedule, sizeof(schedule));
    snprintf(result, resultLen, "Đã thêm báo thức %s: %s", schedule,
             a.label.c_str());
    return true;
}

bool alarmCancelFromTool(JsonVariantConst args, char* result,
                         size_t resultLen) {
    Guard lock;

    const bool all = args["all"] | false;
    if (all) {
        const uint8_t removed = sCount;
        sCount = 0;
        for (uint8_t i = 0; i < kMaxAlarms; ++i) {
            sAlarms[i] = Alarm();
        }
        alarmStoreSave(sAlarms, sCount);
        if (removed == 0) {
            snprintf(result, resultLen, "Không có báo thức nào.");
            return false;
        }
        snprintf(result, resultLen, "Đã hủy toàn bộ %u báo thức.",
                 (unsigned)removed);
        return true;
    }

    const char* labelQuery = args["label"] | "";
    if (labelQuery[0] != '\0') {
        int match = -1;
        int matches = 0;
        for (uint8_t i = 0; i < sCount; ++i) {
            if (textContainsIgnoreCase(sAlarms[i].label.c_str(), labelQuery)) {
                if (match < 0) {
                    match = i;
                }
                ++matches;
            }
        }
        if (matches == 1) {
            char label[64];
            copyLabel(sAlarms[match].label, label, sizeof(label));
            removeAt((uint8_t)match);
            alarmStoreSave(sAlarms, sCount);
            snprintf(result, resultLen, "Đã hủy báo thức: %s.", label);
            return true;
        }
        if (matches > 1) {
            char list[192];
            size_t used = 0;
            list[0] = '\0';
            for (uint8_t i = 0; i < sCount; ++i) {
                if (!textContainsIgnoreCase(sAlarms[i].label.c_str(),
                                            labelQuery)) {
                    continue;
                }
                char schedule[64];
                alarmFormatSchedule(sAlarms[i], schedule, sizeof(schedule));
                const int n = snprintf(list + used, sizeof(list) - used,
                                       "%s%s (%s)", used ? ", " : "",
                                       sAlarms[i].label.c_str(), schedule);
                if (n < 0 || (size_t)n >= sizeof(list) - used) {
                    break;
                }
                used += (size_t)n;
            }
            snprintf(result, resultLen,
                     "Có %d báo thức khớp (%s). Hãy nói rõ tên hoặc giờ.",
                     matches, list);
            return false;
        }
        snprintf(result, resultLen, "Không tìm thấy báo thức khớp '%s'.",
                 labelQuery);
        return false;
    }

    int id = args["id"] | 0;
    if (id == 0) {
        if (sCount == 0) {
            snprintf(result, resultLen, "Không có báo thức nào.");
            return false;
        }
        if (sCount > 1) {
            char list[192];
            size_t used = 0;
            list[0] = '\0';
            for (uint8_t i = 0; i < sCount; ++i) {
                char schedule[64];
                alarmFormatSchedule(sAlarms[i], schedule, sizeof(schedule));
                const int n = snprintf(list + used, sizeof(list) - used,
                                       "%s%s (%s)", used ? ", " : "",
                                       sAlarms[i].label.c_str(), schedule);
                if (n < 0 || (size_t)n >= sizeof(list) - used) {
                    break;
                }
                used += (size_t)n;
            }
            snprintf(result, resultLen,
                     "Có %u báo thức (%s). Hãy nói tên báo thức cần hủy.",
                     (unsigned)sCount, list);
            return false;
        }
        id = sAlarms[0].id;
    }

    for (uint8_t i = 0; i < sCount; ++i) {
        if (sAlarms[i].id != (uint8_t)id) {
            continue;
        }
        char label[64];
        copyLabel(sAlarms[i].label, label, sizeof(label));
        removeAt(i);
        alarmStoreSave(sAlarms, sCount);
        snprintf(result, resultLen, "Đã hủy báo thức: %s.", label);
        return true;
    }

    snprintf(result, resultLen, "Không tìm thấy báo thức.");
    return false;
}

bool alarmList(char* result, size_t resultLen, bool countOnly) {
    Guard lock;

    if (sCount == 0) {
        snprintf(result, resultLen, "Không có báo thức nào.");
        return false;
    }

    if (countOnly) {
        snprintf(result, resultLen, "Có %u báo thức.", (unsigned)sCount);
        return true;
    }

    // Sort a view by next occurrence, earliest first.
    uint8_t order[kMaxAlarms];
    for (uint8_t i = 0; i < sCount; ++i) {
        order[i] = i;
    }
    for (uint8_t i = 1; i < sCount; ++i) {
        const uint8_t key = order[i];
        int8_t j = (int8_t)i - 1;
        while (j >= 0 && sAlarms[order[j]].epoch > sAlarms[key].epoch) {
            order[j + 1] = order[j];
            --j;
        }
        order[j + 1] = key;
    }

    size_t used = (size_t)snprintf(result, resultLen, "Có %u báo thức:\n",
                                   (unsigned)sCount);
    for (uint8_t i = 0; i < sCount; ++i) {
        if (used >= resultLen) {
            break;
        }
        const Alarm& a = sAlarms[order[i]];
        char schedule[64];
        alarmFormatSchedule(a, schedule, sizeof(schedule));
        const int n = snprintf(result + used, resultLen - used, " %s: %s\n",
                               schedule,
                               a.label.length() ? a.label.c_str() : "Báo thức");
        if (n < 0) {
            break;
        }
        used += (size_t)n;
    }
    return true;
}

void alarmFormatScreen(char* out, size_t len, int maxLines) {
    Guard lock;
    if (out == nullptr || len == 0) {
        return;
    }
    if (sCount == 0) {
        snprintf(out, len, "Báo thức\nChưa có báo thức");
        return;
    }

    uint8_t order[kMaxAlarms];
    for (uint8_t i = 0; i < sCount; ++i) {
        order[i] = i;
    }
    for (uint8_t i = 1; i < sCount; ++i) {
        const uint8_t key = order[i];
        int8_t j = (int8_t)i - 1;
        while (j >= 0 && sAlarms[order[j]].epoch > sAlarms[key].epoch) {
            order[j + 1] = order[j];
            --j;
        }
        order[j + 1] = key;
    }

    size_t used = (size_t)snprintf(out, len, "Báo thức\n");
    int shown = 0;
    for (uint8_t i = 0; i < sCount && shown < maxLines; ++i) {
        const Alarm& a = sAlarms[order[i]];
        char schedule[64];
        alarmFormatSchedule(a, schedule, sizeof(schedule));
        const int n = snprintf(out + used, len - used, "%s %s\n", schedule,
                               a.label.length() ? a.label.c_str() : "Báo thức");
        if (n < 0 || (size_t)n >= len - used) {
            break;
        }
        used += (size_t)n;
        ++shown;
    }
    if (sCount > (uint8_t)shown && used < len) {
        snprintf(out + used, len - used, "... +%u\n",
                 (unsigned)(sCount - shown));
    }
}

bool alarmTakeDue(int64_t now, char* label, size_t labelLen,
                  uint8_t* idOut) {
    Guard lock;
    if (sCount == 0) {
        return false;
    }

    if (now > (int64_t)NTP_VALID_EPOCH) {
        // Retire alarms that were missed while the device was powered off.
        bool changed = false;
        for (uint8_t i = 0; i < sCount;) {
            Alarm& a = sAlarms[i];
            if (a.epoch > 0 && now > a.epoch + kMissedGraceSeconds) {
                if (a.days != 0) {
                    const int64_t next =
                        alarmNextWeeklyEpoch(now, a.hour, a.minute, a.days);
                    if (next > now) {
                        a.epoch = next;
                        changed = true;
                        ++i;
                        continue;
                    }
                }
                removeAt(i);
                changed = true;
                continue;
            }
            ++i;
        }
        if (changed) {
            alarmStoreSave(sAlarms, sCount);
        }
    }

    int due = -1;
    int64_t best = 0;
    for (uint8_t i = 0; i < sCount; ++i) {
        const int64_t epoch = sAlarms[i].epoch;
        if (epoch > 0 && now >= epoch && (due < 0 || epoch < best)) {
            due = i;
            best = epoch;
        }
    }
    if (due < 0) {
        return false;
    }

    Alarm& a = sAlarms[due];
    copyLabel(a.label, label, labelLen);
    if (idOut != nullptr) {
        *idOut = a.id;
    }

    if (a.days != 0) {
        const int64_t next = alarmNextWeeklyEpoch(now, a.hour, a.minute, a.days);
        if (next > now) {
            a.epoch = next;
        } else {
            removeAt((uint8_t)due);
        }
    } else {
        removeAt((uint8_t)due);
    }
    alarmStoreSave(sAlarms, sCount);
    return true;
}
