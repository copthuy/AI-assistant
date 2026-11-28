#include "event_reminder.h"

#include <Preferences.h>

#include <cstdio>
#include <cstring>
#include <time.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "config.h"
#include "event_audio.h"
#include "roboeyes_display.h"
#include "text_match.h"

extern RoboEyesDisplay gDisplay;

namespace {

struct EventReminder {
    uint8_t id = 0;
    int64_t eventEpoch = 0;
    uint16_t remindBeforeMin = EVENT_REMIND_BEFORE_MIN;
    uint8_t fired = 0;  // bit0 = T-1h done, bit1 = T0 done
    bool hasClip = false;
    char title[EVENT_TITLE_BYTES] = {};
};

EventReminder sEvents[EVENT_MAX_COUNT];
uint8_t sCount = 0;
SemaphoreHandle_t sMutex = nullptr;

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
        sEvents[i] = sEvents[i + 1];
    }
    --sCount;
    sEvents[sCount] = EventReminder();
}

uint8_t smallestFreeId() {
    for (uint8_t id = 1; id <= EVENT_MAX_COUNT; ++id) {
        bool used = false;
        for (uint8_t i = 0; i < sCount; ++i) {
            if (sEvents[i].id == id) {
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

void copyTitle(const char* src, char* out, size_t outLen) {
    if (out == nullptr || outLen == 0) {
        return;
    }
    const char* text = (src != nullptr && src[0] != '\0') ? src : "Sự kiện";
    strncpy(out, text, outLen - 1);
    out[outLen - 1] = '\0';
}

void formatEpoch(int64_t epoch, char* out, size_t outLen, bool shortForm) {
    const time_t t = (time_t)epoch;
    struct tm local = {};
    if (out == nullptr || outLen == 0) {
        return;
    }
    if (localtime_r(&t, &local) != nullptr) {
        const char* fmt = shortForm ? "%d/%m %H:%M" : "%d/%m/%Y %H:%M";
        if (strftime(out, outLen, fmt, &local) > 0) {
            return;
        }
    }
    snprintf(out, outLen, "?");
}

bool buildEventEpoch(int year, int month, int day, int hour, int minute,
                     int dayOffset, int64_t& outEpoch) {
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return false;
    }

    const time_t nowT = time(nullptr);
    struct tm base = {};
    if (localtime_r(&nowT, &base) == nullptr) {
        return false;
    }

    const bool haveFullDate = year > 0 && month > 0 && day > 0;
    if (!haveFullDate && dayOffset != 0) {
        base.tm_mday += dayOffset;
        base.tm_hour = 12;
        base.tm_min = 0;
        base.tm_sec = 0;
        base.tm_isdst = -1;
        const time_t shifted = mktime(&base);
        if (shifted < 0) {
            return false;
        }
        localtime_r(&shifted, &base);
    }

    int y = year > 0 ? year : base.tm_year + 1900;
    int m = month > 0 ? month : base.tm_mon + 1;
    int d = day > 0 ? day : base.tm_mday;

    if (y < 2024 || y > 2200 || m < 1 || m > 12 || d < 1 || d > 31) {
        return false;
    }

    struct tm target = {};
    target.tm_year = y - 1900;
    target.tm_mon = m - 1;
    target.tm_mday = d;
    target.tm_hour = hour;
    target.tm_min = minute;
    target.tm_sec = 0;
    target.tm_isdst = -1;
    const time_t when = mktime(&target);
    if (when < 0) {
        return false;
    }

    // Reject normalized dates such as 31/02.
    struct tm check = {};
    if (localtime_r(&when, &check) == nullptr ||
        check.tm_year != y - 1900 || check.tm_mon != m - 1 ||
        check.tm_mday != d || check.tm_hour != hour ||
        check.tm_min != minute) {
        return false;
    }

    outEpoch = (int64_t)when;
    return true;
}

void saveLocked() {
    JsonDocument doc;
    JsonArray arr = doc["events"].to<JsonArray>();
    for (uint8_t i = 0; i < sCount; ++i) {
        const EventReminder& e = sEvents[i];
        JsonObject obj = arr.add<JsonObject>();
        obj["id"] = e.id;
        obj["epoch"] = e.eventEpoch;
        obj["remind"] = e.remindBeforeMin;
        obj["fired"] = e.fired;
        obj["title"] = e.title;
    }
    String out;
    serializeJson(doc, out);

    Preferences prefs;
    if (prefs.begin("event", false)) {
        prefs.putString("list", out);
        prefs.end();
    }
}

void load() {
    sCount = 0;
    Preferences prefs;
    if (!prefs.begin("event", true)) {
        return;
    }
    const String blob = prefs.getString("list", "");
    prefs.end();
    if (blob.length() == 0) {
        return;
    }

    JsonDocument doc;
    if (deserializeJson(doc, blob) != DeserializationError::Ok) {
        return;
    }
    for (JsonVariantConst item : doc["events"].as<JsonArrayConst>()) {
        if (sCount >= EVENT_MAX_COUNT) {
            break;
        }
        EventReminder e;
        e.id = item["id"] | 0;
        e.eventEpoch = item["epoch"].as<int64_t>();
        e.remindBeforeMin = item["remind"] | EVENT_REMIND_BEFORE_MIN;
        e.fired = item["fired"] | 0;
        copyTitle(item["title"] | "", e.title, sizeof(e.title));

        if (e.id < 1 || e.id > EVENT_MAX_COUNT || e.eventEpoch <= 0) {
            continue;
        }
        if (e.remindBeforeMin > 1440) {
            e.remindBeforeMin = 1440;
        }
        bool duplicate = false;
        for (uint8_t i = 0; i < sCount; ++i) {
            if (sEvents[i].id == e.id) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            continue;
        }
        e.hasClip = eventAudioHasClip(e.id);
        // A T0 ring that was marked but not completed means the device reset
        // between the announcement and cleanup; drop it.
        if ((e.fired & 0x02) != 0) {
            eventAudioDelete(e.id);
            continue;
        }
        sEvents[sCount++] = e;
    }
}

void buildListTextLocked(int maxLines, char* out, size_t len) {
    if (out == nullptr || len == 0) {
        return;
    }
    out[0] = '\0';
    if (sCount == 0) {
        snprintf(out, len, "Sự kiện\nChưa có sự kiện");
        return;
    }

    // Sort indices by event time.
    uint8_t order[EVENT_MAX_COUNT];
    for (uint8_t i = 0; i < sCount; ++i) {
        order[i] = i;
    }
    for (uint8_t i = 1; i < sCount; ++i) {
        const uint8_t key = order[i];
        int8_t j = (int8_t)i - 1;
        while (j >= 0 && sEvents[order[j]].eventEpoch >
                            sEvents[key].eventEpoch) {
            order[j + 1] = order[j];
            --j;
        }
        order[j + 1] = key;
    }

    size_t used = (size_t)snprintf(out, len, "Sự kiện\n");
    int shown = 0;
    for (uint8_t i = 0; i < sCount && shown < maxLines; ++i) {
        const EventReminder& e = sEvents[order[i]];
        char when[24];
        formatEpoch(e.eventEpoch, when, sizeof(when), true);
        const int n = snprintf(out + used, len - used, "%s %s\n", when,
                               e.title);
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

}  // namespace

void eventReminderBegin() {
    if (sMutex == nullptr) {
        sMutex = xSemaphoreCreateMutex();
    }
    // SPIFFS is mounted later, after the network task has started, so a first
    // boot format does not delay Wi-Fi/Gemini connection.
    Guard lock;
    load();
}

void eventReminderCleanupOrphanClips() {
    Guard lock;
    for (uint8_t id = 1; id <= EVENT_MAX_COUNT; ++id) {
        bool used = false;
        for (uint8_t i = 0; i < sCount; ++i) {
            if (sEvents[i].id == id) {
                used = true;
                break;
            }
        }
        if (!used && eventAudioHasClip(id)) {
            eventAudioDelete(id);
        }
    }
}

bool eventReminderIsSet() {
    Guard lock;
    return sCount > 0;
}

int eventReminderCount() {
    Guard lock;
    return (int)sCount;
}

int64_t eventReminderNextEpoch() {
    Guard lock;
    int64_t best = 0;
    for (uint8_t i = 0; i < sCount; ++i) {
        const EventReminder& e = sEvents[i];
        if ((e.fired & 0x01) == 0) {
            const int64_t before =
                e.eventEpoch - (int64_t)e.remindBeforeMin * 60;
            if (before > 0 && (best == 0 || before < best)) {
                best = before;
            }
        }
        if ((e.fired & 0x02) == 0 && (best == 0 || e.eventEpoch < best)) {
            best = e.eventEpoch;
        }
    }
    return best;
}

bool eventSetFromTool(JsonVariantConst args, char* result, size_t resultLen) {
    Guard lock;

    const time_t now = time(nullptr);
    if (now <= (time_t)NTP_VALID_EPOCH) {
        snprintf(result, resultLen,
                 "Đồng hồ chưa đồng bộ, chưa tạo được sự kiện.");
        return false;
    }

    if (sCount >= EVENT_MAX_COUNT) {
        snprintf(result, resultLen,
                 "Đã đủ %u sự kiện. Hãy hủy bớt trước khi thêm mới.",
                 (unsigned)EVENT_MAX_COUNT);
        return false;
    }

    char title[EVENT_TITLE_BYTES];
    copyTitle(args["title"] | "Sự kiện", title, sizeof(title));

    int remindBefore = args["remind_before_minutes"] | EVENT_REMIND_BEFORE_MIN;
    if (remindBefore < 0) remindBefore = 0;
    if (remindBefore > 1440) remindBefore = 1440;

    const long delaySeconds = args["delay_seconds"] | 0L;
    const int dayOffset = args["day_offset"] | 0;

    int64_t eventEpoch = 0;
    if (delaySeconds > 0) {
        const int64_t maxDelay = 365LL * 24LL * 3600LL;
        const int64_t delay =
            delaySeconds > maxDelay ? maxDelay : (int64_t)delaySeconds;
        eventEpoch = (int64_t)now + delay;
    } else {
        const int year = args["year"] | 0;
        const int month = args["month"] | 0;
        const int day = args["day"] | 0;
        const int hour = args["hour"] | -1;
        const int minute = args["minute"] | -1;
        if (!buildEventEpoch(year, month, day, hour, minute, dayOffset,
                             eventEpoch)) {
            snprintf(result, resultLen,
                     "Thiếu hoặc sai ngày giờ sự kiện. Cần năm/tháng/ngày và "
                     "giờ/phút hợp lệ.");
            return false;
        }
    }

    if (eventEpoch <= (int64_t)now + 10) {
        snprintf(result, resultLen,
                 "Thời gian sự kiện đã qua. Hãy nêu ngày giờ trong tương lai.");
        return false;
    }

    EventReminder e;
    e.id = smallestFreeId();
    e.eventEpoch = eventEpoch;
    e.remindBeforeMin = (uint16_t)remindBefore;
    e.fired = 0;
    e.hasClip = false;
    copyTitle(title, e.title, sizeof(e.title));

    sEvents[sCount++] = e;
    saveLocked();

    // A reused id may still have an orphan clip; clear it before arming.
    eventAudioDelete(e.id);
    const bool armed = eventAudioArm(e.id);
    (void)armed;

    char when[32];
    formatEpoch(e.eventEpoch, when, sizeof(when), false);
    snprintf(result, resultLen,
             "Đã tạo sự kiện: %s lúc %s (nhắc trước %d phút). Hãy nói đúng "
             "một câu ngắn: \"Nhắc bạn: %s lúc %s.\" Câu này sẽ được lưu để "
             "phát lại khi đến giờ nhắc.",
             e.title, when, remindBefore, e.title, when);
    return true;
}

bool eventCancelFromTool(JsonVariantConst args, char* result,
                         size_t resultLen) {
    Guard lock;

    const bool all = args["all"] | false;
    if (all) {
        const uint8_t removed = sCount;
        for (uint8_t i = 0; i < sCount; ++i) {
            eventAudioDelete(sEvents[i].id);
        }
        sCount = 0;
        for (uint8_t i = 0; i < EVENT_MAX_COUNT; ++i) {
            sEvents[i] = EventReminder();
        }
        saveLocked();
        if (removed == 0) {
            snprintf(result, resultLen, "Không có sự kiện nào.");
        } else {
            snprintf(result, resultLen, "Đã hủy toàn bộ %u sự kiện.",
                     (unsigned)removed);
        }
        return removed > 0;
    }

    int id = args["id"] | 0;
    const char* titleQuery = args["title"] | "";

    if (id == 0 && sCount > 0 && titleQuery[0] != '\0') {
        int match = -1;
        int matches = 0;
        for (uint8_t i = 0; i < sCount; ++i) {
            if (textContainsIgnoreCase(sEvents[i].title, titleQuery)) {
                if (match < 0) {
                    match = i;
                }
                ++matches;
            }
        }
        if (matches == 1) {
            const uint8_t eventId = sEvents[match].id;
            char title[EVENT_TITLE_BYTES];
            copyTitle(sEvents[match].title, title, sizeof(title));
            eventAudioDelete(eventId);
            removeAt((uint8_t)match);
            saveLocked();
            snprintf(result, resultLen, "Đã hủy sự kiện: %s.", title);
            return true;
        }
        if (matches > 1) {
            char list[160];
            size_t used = 0;
            list[0] = '\0';
            for (uint8_t i = 0; i < sCount; ++i) {
                if (!textContainsIgnoreCase(sEvents[i].title, titleQuery)) {
                    continue;
                }
                char when[24];
                formatEpoch(sEvents[i].eventEpoch, when, sizeof(when), true);
                const int n = snprintf(list + used, sizeof(list) - used,
                                       "%s%s (%s)", used ? ", " : "",
                                       sEvents[i].title, when);
                if (n < 0 || (size_t)n >= sizeof(list) - used) {
                    break;
                }
                used += (size_t)n;
            }
            snprintf(result, resultLen,
                     "Có %d sự kiện khớp (%s). Hãy nói rõ tên hoặc thời gian.",
                     matches, list);
            return false;
        }
        snprintf(result, resultLen, "Không tìm thấy sự kiện khớp '%s'.",
                 titleQuery);
        return false;
    }

    if (id == 0) {
        if (sCount == 0) {
            snprintf(result, resultLen, "Không có sự kiện nào.");
            return false;
        }
        if (sCount > 1) {
            char list[192];
            size_t used = 0;
            list[0] = '\0';
            for (uint8_t i = 0; i < sCount; ++i) {
                char when[24];
                formatEpoch(sEvents[i].eventEpoch, when, sizeof(when), true);
                const int n = snprintf(list + used, sizeof(list) - used,
                                       "%s%s (%s)", used ? ", " : "",
                                       sEvents[i].title, when);
                if (n < 0 || (size_t)n >= sizeof(list) - used) {
                    break;
                }
                used += (size_t)n;
            }
            snprintf(result, resultLen,
                     "Có %u sự kiện (%s). Hãy nói tên sự kiện cần hủy.",
                     (unsigned)sCount, list);
            return false;
        }
        id = sEvents[0].id;
    }

    for (uint8_t i = 0; i < sCount; ++i) {
        if (sEvents[i].id != (uint8_t)id) {
            continue;
        }
        char title[EVENT_TITLE_BYTES];
        copyTitle(sEvents[i].title, title, sizeof(title));
        eventAudioDelete(sEvents[i].id);
        removeAt(i);
        saveLocked();
        snprintf(result, resultLen, "Đã hủy sự kiện: %s.", title);
        return true;
    }

    snprintf(result, resultLen, "Không tìm thấy sự kiện.");
    return false;
}

bool eventReminderListText(char* result, size_t resultLen) {
    Guard lock;
    if (sCount == 0) {
        snprintf(result, resultLen, "Không có sự kiện nào.");
        return false;
    }

    uint8_t order[EVENT_MAX_COUNT];
    for (uint8_t i = 0; i < sCount; ++i) {
        order[i] = i;
    }
    for (uint8_t i = 1; i < sCount; ++i) {
        const uint8_t key = order[i];
        int8_t j = (int8_t)i - 1;
        while (j >= 0 &&
               sEvents[order[j]].eventEpoch > sEvents[key].eventEpoch) {
            order[j + 1] = order[j];
            --j;
        }
        order[j + 1] = key;
    }

    size_t used = (size_t)snprintf(result, resultLen, "Có %u sự kiện:\n",
                                   (unsigned)sCount);
    for (uint8_t i = 0; i < sCount; ++i) {
        const EventReminder& e = sEvents[order[i]];
        char when[32];
        formatEpoch(e.eventEpoch, when, sizeof(when), false);
        const int n = snprintf(result + used, resultLen - used, " %s: %s\n",
                               when, e.title);
        if (n < 0 || (size_t)n >= resultLen - used) {
            break;
        }
        used += (size_t)n;
    }
    return true;
}

bool eventListFromTool(JsonVariantConst, char* result, size_t resultLen) {
    char screen[256];
    eventReminderFormatList(screen, sizeof(screen));
    const bool haveEvents = eventReminderListText(result, resultLen);
    gDisplay.ShowEventList(screen, APP_SCREEN_HOLD_MS);
    return haveEvents;
}

bool eventReminderTakeDue(int64_t now, char* title, size_t titleLen,
                          uint8_t* idOut, bool* atEventOut) {
    Guard lock;
    bool changed = false;

    // Drop events that have passed beyond the grace window.
    for (uint8_t i = 0; i < sCount;) {
        const EventReminder& e = sEvents[i];
        if (now > e.eventEpoch + EVENT_MISSED_GRACE_SECONDS) {
            eventAudioDelete(e.id);
            removeAt(i);
            changed = true;
            continue;
        }
        ++i;
    }

    int chosen = -1;
    bool atEvent = false;
    int64_t bestDue = 0;

    // Prefer T0 if it is already due, so a late wake does not first fire T-1h.
    for (uint8_t i = 0; i < sCount; ++i) {
        const EventReminder& e = sEvents[i];
        if ((e.fired & 0x02) == 0 && now >= e.eventEpoch) {
            if (chosen < 0 || e.eventEpoch < bestDue) {
                chosen = i;
                atEvent = true;
                bestDue = e.eventEpoch;
            }
        }
    }
    if (chosen < 0) {
        for (uint8_t i = 0; i < sCount; ++i) {
            const EventReminder& e = sEvents[i];
            const int64_t remindAt =
                e.eventEpoch - (int64_t)e.remindBeforeMin * 60;
            if ((e.fired & 0x01) == 0 && now >= remindAt) {
                if (chosen < 0 || remindAt < bestDue) {
                    chosen = i;
                    atEvent = false;
                    bestDue = remindAt;
                }
            }
        }
    }

    if (chosen < 0) {
        if (changed) {
            saveLocked();
        }
        return false;
    }

    EventReminder& e = sEvents[chosen];
    copyTitle(e.title, title, titleLen);
    if (idOut != nullptr) {
        *idOut = e.id;
    }
    if (atEventOut != nullptr) {
        *atEventOut = atEvent;
    }

    e.fired |= atEvent ? 0x03 : 0x01;
    saveLocked();
    return true;
}

void eventReminderComplete(uint8_t id) {
    Guard lock;
    for (uint8_t i = 0; i < sCount; ++i) {
        if (sEvents[i].id != id) {
            continue;
        }
        eventAudioDelete(id);
        removeAt(i);
        saveLocked();
        return;
    }
}

void eventReminderFormatList(char* out, size_t len) {
    Guard lock;
    buildListTextLocked(2, out, len);
}
