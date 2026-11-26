#include "gemini_tools.h"

#include <cstdio>
#include <cstring>

#include "alarm.h"
#include "credentials.h"
#include "podcast.h"
#include "radio.h"
#include "screen_app.h"
#include "sleep_manager.h"
#include "volume.h"
#include "wifi_mgr.h"

namespace {

// ---- Function declarations ------------------------------------------------
// Keep each declaration next to its handler in kTools below.

const char kDeclGetCurrentTime[] =
    "{\"name\":\"get_current_time\","
    "\"description\":\"Return the current local date, time and timezone from the device. Use whenever the user asks for the current time or date.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclSetAlarm[] =
    "{\"name\":\"set_alarm\","
    "\"description\":\"Add a new alarm or reminder (up to 10; existing alarms are kept). Omit days for a one-shot alarm; provide days for a weekly repeating alarm. For 'mỗi ngày trừ thứ 7 và chủ nhật' send days [mon,tue,wed,thu,fri], or send except_days [sat,sun]. For 'mỗi ngày' send all seven. For relative requests use delay_seconds. For absolute local times use hour and minute, with day_offset 1 for tomorrow.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"delay_seconds\":{\"type\":\"INTEGER\",\"description\":\"Seconds from now for relative one-shot alarms. Use 0 when hour/minute are provided.\"},"
    "\"hour\":{\"type\":\"INTEGER\",\"description\":\"Local hour 0-23.\"},"
    "\"minute\":{\"type\":\"INTEGER\",\"description\":\"Local minute 0-59.\"},"
    "\"day_offset\":{\"type\":\"INTEGER\",\"description\":\"0=today, 1=tomorrow, ... Only for one-shot alarms.\"},"
    "\"days\":{\"type\":\"ARRAY\",\"items\":{\"type\":\"STRING\",\"enum\":[\"mon\",\"tue\",\"wed\",\"thu\",\"fri\",\"sat\",\"sun\"]},\"description\":\"Weekdays for a weekly repeat. All seven = every day. Omit or leave empty for a one-shot alarm. Examples: 'thứ 2 đến thứ 6' -> [mon,tue,wed,thu,fri]; 'cuối tuần' -> [sat,sun]; 'vào các ngày thứ 2, thứ 4, thứ 6' -> [mon,wed,fri]; 'mỗi ngày trừ thứ 7 và chủ nhật' -> [mon,tue,wed,thu,fri] or use except_days. Day numbers 2-7 are weekdays (2=Mon ... 7=Sat), not dates of the month.\"},"
    "\"except_days\":{\"type\":\"ARRAY\",\"items\":{\"type\":\"STRING\",\"enum\":[\"mon\",\"tue\",\"wed\",\"thu\",\"fri\",\"sat\",\"sun\"]},\"description\":\"Weekdays to exclude from a repeating alarm. If days is omitted, the alarm repeats every day except these. Example 'mỗi ngày trừ thứ 7 và chủ nhật' -> [sat,sun]; 'trừ chủ nhật' -> [sun].\"},"
    "\"repeat_daily\":{\"type\":\"BOOLEAN\",\"description\":\"Legacy shortcut for every day. Prefer days or except_days.\"},"
    "\"label\":{\"type\":\"STRING\",\"description\":\"Short alarm or reminder label.\"}"
    "},\"required\":[\"label\"]}}";

const char kDeclCancelAlarm[] =
    "{\"name\":\"cancel_alarm\","
    "\"description\":\"Cancel one alarm by id, or every alarm when all is true. If the user does not give an id and several alarms exist, ask which one (use list_alarms for the ids).\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"id\":{\"type\":\"INTEGER\",\"description\":\"Alarm id shown by list_alarms.\"},"
    "\"all\":{\"type\":\"BOOLEAN\",\"description\":\"true cancels every alarm.\"}"
    "}}}";

const char kDeclListAlarms[] =
    "{\"name\":\"list_alarms\","
    "\"description\":\"Return how many alarms exist and list them with id, schedule and label. Use for 'liệt kê các báo thức' or 'báo thức của tôi'. For 'có bao nhiêu báo thức', call with count_only=true.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"count_only\":{\"type\":\"BOOLEAN\",\"description\":\"true returns only the number of alarms.\"}"
    "}}}";

const char kDeclPlayRadio[] =
    "{\"name\":\"play_radio\","
    "\"description\":\"Open an internet radio station. Use when the user asks to open or turn on a radio station. The radio keeps playing until GP1 is touched.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"channel\":{\"type\":\"STRING\",\"enum\":[\"vov_giao_thong\",\"vov_giao_thong_hcm\",\"vov_giao_thong_hn\",\"vov1\",\"vov2\",\"vov3\",\"voh_fm999\"],\"description\":\"vov_giao_thong = VOV Giao Thông, default TP.HCM; vov_giao_thong_hcm = TP.HCM; vov_giao_thong_hn = Hà Nội; vov1 = VOV1; vov2 = VOV2; vov3 = VOV3; voh_fm999 = VOH FM 99.9\"}"
    "},\"required\":[\"channel\"]}}";

const char kDeclPlayPodcast[] =
    "{\"name\":\"play_podcast\","
    "\"description\":\"Search and play a Vietnamese podcast episode about a topic. Use when the user asks to open or play a podcast about something. Prefer relevant results, then the newest episode, and skip episodes longer than 90 minutes.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"query\":{\"type\":\"STRING\",\"description\":\"Vietnamese topic to search for, e.g. 'công nghệ', 'tâm lý học', 'lịch sử Việt Nam'.\"}"
    "},\"required\":[\"query\"]}}";

const char kDeclNextPodcast[] =
    "{\"name\":\"next_podcast\","
    "\"description\":\"Play the next podcast episode from the current search results.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclPreviousPodcast[] =
    "{\"name\":\"previous_podcast\","
    "\"description\":\"Play the previous podcast episode from the current search results.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclShowLunarCalendar[] =
    "{\"name\":\"show_lunar_calendar\","
    "\"description\":\"Show the Vietnamese lunar calendar and return the lunar date. Use for 'mở lịch âm', 'hôm nay âm lịch là ngày mấy', and for a specific solar date such as 'ngày 20 tháng 11 lịch âm như thế nào' or 'xem lịch âm ngày mai'. Omit all date arguments for today.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"day\":{\"type\":\"INTEGER\",\"description\":\"Solar day 1-31. Omit for today.\"},"
    "\"month\":{\"type\":\"INTEGER\",\"description\":\"Solar month 1-12. Omit for the current month.\"},"
    "\"year\":{\"type\":\"INTEGER\",\"description\":\"Four-digit solar year. Omit for the current year.\"},"
    "\"day_offset\":{\"type\":\"INTEGER\",\"description\":\"Relative days from today: 1=tomorrow, -1=yesterday. Use instead of day/month/year for 'ngày mai' or 'hôm qua'.\"}"
    "}}}";

const char kDeclShowMonthCalendar[] =
    "{\"name\":\"show_month_calendar\","
    "\"description\":\"Show a solar month calendar. Use when the user asks to open or show the calendar, for example 'mở lịch', 'hiện lịch', 'xem lịch tháng này', or 'mở lịch tháng 12 năm 2026'.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"month\":{\"type\":\"INTEGER\",\"description\":\"Month number 1-12. Omit for the current month.\"},"
    "\"year\":{\"type\":\"INTEGER\",\"description\":\"Four-digit year, for example 2026. Omit for the current year.\"}"
    "}}}";

const char kDeclDismissScreen[] =
    "{\"name\":\"dismiss_screen\","
    "\"description\":\"Close the calendar or lunar screen and return to the clock. Use when the user says 'đóng lịch', 'thoát lịch', or 'quay lại đồng hồ'.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclSetVolume[] =
    "{\"name\":\"set_volume\","
    "\"description\":\"Set or change the speaker volume. Use percent for an absolute level (0-100) such as 'tăng âm lượng lên 80%'. Use change_percent for relative requests such as 'tăng âm lượng' or 'giảm âm lượng'.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"percent\":{\"type\":\"INTEGER\",\"description\":\"Absolute volume 0-100.\"},"
    "\"change_percent\":{\"type\":\"INTEGER\",\"description\":\"Relative change, e.g. 10 to increase or -10 to decrease.\"}"
    "}}}";

const char kDeclGetVolume[] =
    "{\"name\":\"get_volume\","
    "\"description\":\"Return the current speaker volume percentage.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclSetSleepTimer[] =
    "{\"name\":\"set_sleep_timer\","
    "\"description\":\"Arm a one-shot sleep timer. The device enters deep sleep after the given number of minutes. Use minutes=0 to cancel.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"minutes\":{\"type\":\"INTEGER\",\"description\":\"Minutes from now until sleep. 0 cancels the timer.\"}"
    "},\"required\":[\"minutes\"]}}";

const char kDeclCancelSleepTimer[] =
    "{\"name\":\"cancel_sleep_timer\","
    "\"description\":\"Cancel the current sleep timer.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclGetSleepTimer[] =
    "{\"name\":\"get_sleep_timer\","
    "\"description\":\"Return the remaining sleep timer, if any.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

// ---- Handlers -------------------------------------------------------------
// Every handler gets the parsed args and a result buffer. Adapters below keep
// the app modules free of Gemini/JSON details.

bool handleGetCurrentTime(JsonVariantConst, char* result, size_t resultLen) {
    char stamp[96] = "";
    if (timeNowLocal(stamp, sizeof(stamp))) {
        snprintf(result, resultLen, "%s (%s)", stamp,
                 credentialsTimezone().c_str());
        return true;
    }
    snprintf(result, resultLen, "Time is not synchronized yet.");
    return false;
}

bool handleSetAlarm(JsonVariantConst args, char* result, size_t resultLen) {
    return alarmSetFromTool(args, result, resultLen);
}

bool handleCancelAlarm(JsonVariantConst args, char* result, size_t resultLen) {
    return alarmCancelFromTool(args, result, resultLen);
}

bool handleListAlarms(JsonVariantConst args, char* result, size_t resultLen) {
    return alarmList(result, resultLen, args["count_only"] | false);
}

bool handlePlayRadio(JsonVariantConst args, char* result, size_t resultLen) {
    return radioSetFromTool(args, result, resultLen);
}

bool handlePlayPodcast(JsonVariantConst args, char* result, size_t resultLen) {
    return podcastPlayFromTool(args, result, resultLen);
}

bool handleNextPodcast(JsonVariantConst, char* result, size_t resultLen) {
    return podcastNextFromTool(result, resultLen);
}

bool handlePreviousPodcast(JsonVariantConst, char* result, size_t resultLen) {
    return podcastPreviousFromTool(result, resultLen);
}

bool handleShowLunarCalendar(JsonVariantConst args, char* result,
                             size_t resultLen) {
    return screenShowLunarCalendarTool(args["year"] | 0, args["month"] | 0,
                                       args["day"] | 0,
                                       args["day_offset"] | 0, result,
                                       resultLen);
}

bool handleShowMonthCalendar(JsonVariantConst args, char* result,
                             size_t resultLen) {
    return screenShowMonthCalendarTool(args["year"] | 0, args["month"] | 0,
                                       result, resultLen);
}

bool handleDismissScreen(JsonVariantConst, char* result, size_t resultLen) {
    return screenDismissTool(result, resultLen);
}

bool handleSetVolume(JsonVariantConst args, char* result, size_t resultLen) {
    return volumeSetFromTool(args, result, resultLen);
}

bool handleGetVolume(JsonVariantConst, char* result, size_t resultLen) {
    return volumeDescribe(result, resultLen);
}

bool handleSetSleepTimer(JsonVariantConst args, char* result,
                         size_t resultLen) {
    return sleepTimerSetFromTool(args, result, resultLen);
}

bool handleCancelSleepTimer(JsonVariantConst, char* result, size_t resultLen) {
    return sleepTimerCancel(result, resultLen);
}

bool handleGetSleepTimer(JsonVariantConst, char* result, size_t resultLen) {
    return sleepTimerDescribe(result, resultLen);
}

struct ToolDef {
    const char* name;
    const char* declaration;
    GeminiToolHandler handler;
};

// Single source of truth: adding a command means adding one row here.
const ToolDef kTools[] = {
    {"get_current_time", kDeclGetCurrentTime, handleGetCurrentTime},
    {"set_alarm", kDeclSetAlarm, handleSetAlarm},
    {"cancel_alarm", kDeclCancelAlarm, handleCancelAlarm},
    {"list_alarms", kDeclListAlarms, handleListAlarms},
    {"play_radio", kDeclPlayRadio, handlePlayRadio},
    {"play_podcast", kDeclPlayPodcast, handlePlayPodcast},
    {"next_podcast", kDeclNextPodcast, handleNextPodcast},
    {"previous_podcast", kDeclPreviousPodcast, handlePreviousPodcast},
    {"show_lunar_calendar", kDeclShowLunarCalendar,
     handleShowLunarCalendar},
    {"show_month_calendar", kDeclShowMonthCalendar, handleShowMonthCalendar},
    {"dismiss_screen", kDeclDismissScreen, handleDismissScreen},
    {"set_volume", kDeclSetVolume, handleSetVolume},
    {"get_volume", kDeclGetVolume, handleGetVolume},
    {"set_sleep_timer", kDeclSetSleepTimer, handleSetSleepTimer},
    {"cancel_sleep_timer", kDeclCancelSleepTimer, handleCancelSleepTimer},
    {"get_sleep_timer", kDeclGetSleepTimer, handleGetSleepTimer},
};

constexpr size_t kToolCount = sizeof(kTools) / sizeof(kTools[0]);

}  // namespace

bool geminiToolsAppendDeclarations(char* dst, size_t cap, size_t* used) {
    if (dst == nullptr || used == nullptr || *used >= cap) {
        return false;
    }
    for (size_t i = 0; i < kToolCount; ++i) {
        if (i > 0) {
            if (*used + 1 >= cap) {
                return false;
            }
            dst[(*used)++] = ',';
        }
        const size_t len = strlen(kTools[i].declaration);
        if (*used + len >= cap) {
            return false;
        }
        memcpy(dst + *used, kTools[i].declaration, len);
        *used += len;
    }
    dst[*used] = '\0';
    return true;
}

bool geminiToolsDispatch(const char* name, JsonVariantConst args, char* result,
                         size_t resultLen) {
    if (name != nullptr) {
        for (size_t i = 0; i < kToolCount; ++i) {
            if (strcmp(name, kTools[i].name) == 0) {
                return kTools[i].handler(args, result, resultLen);
            }
        }
    }
    snprintf(result, resultLen, "Unknown function.");
    return false;
}
