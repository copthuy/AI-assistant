#include "gemini_tools.h"

#include <cstdio>
#include <cstring>

#include "alarm.h"
#include "app_state.h"
#include "battery.h"
#include "clock_settings.h"
#include "config.h"
#include "countdown.h"
#include "credentials.h"
#include "event_reminder.h"
#include "gemini_settings.h"
#include "podcast.h"
#include "radio.h"
#include "screen_app.h"
#include "sleep_manager.h"
#include "status_led.h"
#include "volume.h"
#include "wifi_mgr.h"

#include <WiFi.h>

namespace {

// ---- Function declarations ------------------------------------------------
// Keep each declaration next to its handler in kTools below.

const char kDeclGetCurrentTime[] =
    "{\"name\":\"get_current_time\","
    "\"description\":\"Return the current local date, time and timezone from the device. Use whenever the user asks for the current time or date.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclGetStatus[] =
    "{\"name\":\"get_status\","
    "\"description\":\"Report device diagnostics: Wi-Fi signal, reconnect counts, dropped microphone frames, playback underruns, free memory and uptime. Use when the user asks about connection quality, lag, choppy or interrupted audio, microphone problems, or 'kiểm tra thiết bị'.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclGetBattery[] =
    "{\"name\":\"get_battery\","
    "\"description\":\"Return the battery percentage, voltage and whether USB power is connected. Use when the user asks about the battery, for example 'kiểm tra mức pin', 'pin còn bao nhiêu %', 'pin còn nhiều không', 'pin yếu không', 'có đang sạc không', or 'kiểm tra pin'.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclSetLed[] =
    "{\"name\":\"set_led\","
    "\"description\":\"Turn the built-in LED on or off and optionally set its colour. Use on=true for 'bật đèn', 'mở đèn'; on=false for 'tắt đèn'. Pass color for 'mở đèn đỏ', 'bật đèn xanh dương', 'đổi màu đèn sang tím'. Map Vietnamese colour words to the enum: đỏ=red, xanh lá=green, xanh dương=blue, vàng=yellow, cam=orange, tím=purple, hồng=pink, trắng=white, trắng ấm=warm_white, xanh ngọc=cyan. If the user says only 'xanh' and the meaning is unclear, ask whether they mean xanh lá or xanh dương. Without color, keep the current colour (warm white by default).\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"on\":{\"type\":\"BOOLEAN\",\"description\":\"true turns the LED on, false turns it off. Omit to change colour and turn it on.\"},"
    "\"color\":{\"type\":\"STRING\",\"enum\":[\"warm_white\",\"white\",\"red\",\"green\",\"blue\",\"yellow\",\"orange\",\"purple\",\"pink\",\"cyan\"],\"description\":\"LED colour: warm_white (trắng ấm, default), white, red (đỏ), green (xanh lá), blue (xanh dương), yellow (vàng), orange (cam), purple (tím), pink (hồng), cyan (xanh ngọc).\"}"
    "}}}";

const char kDeclSetClockFormat[] =
    "{\"name\":\"set_clock_format\","
    "\"description\":\"Set the clock display format. Use 12h for a 12-hour clock with SA/CH, or 24h for a 24-hour clock. Use for 'đặt kiểu giờ 12 giờ', 'chuyển sang 24 giờ', etc.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"format\":{\"type\":\"STRING\",\"enum\":[\"12h\",\"24h\"],\"description\":\"12h or 24h.\"}"
    "},\"required\":[\"format\"]}}";

const char kDeclGetClockFormat[] =
    "{\"name\":\"get_clock_format\","
    "\"description\":\"Return the current clock display format (12-hour or 24-hour).\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclSetGeminiVersion[] =
    "{\"name\":\"set_gemini_version\","
    "\"description\":\"Switch the Gemini Live model version. The device reconnects after the confirmation. Default is 3.1. Use for 'đổi gemini 3.8', 'đổi mô hình 3.8', 'đổi phiên bản 3.8', 'chuyển sang mô hình 3.1', and similar requests.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"version\":{\"type\":\"STRING\",\"enum\":[\"3.1\",\"3.8\"],\"description\":\"Gemini model version: 3.1 or 3.8.\"}"
    "},\"required\":[\"version\"]}}";

const char kDeclGetGeminiVersion[] =
    "{\"name\":\"get_gemini_version\","
    "\"description\":\"Return the Gemini model version currently in use.\","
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
    "\"description\":\"Cancel one alarm by label (the name or part of the name), or every alarm when all is true. Never ask the user for an id. If several labels match, ask the user to clarify the label or time.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"label\":{\"type\":\"STRING\",\"description\":\"Alarm label or part of it, for example 'uống thuốc'.\"},"
    "\"all\":{\"type\":\"BOOLEAN\",\"description\":\"true cancels every alarm.\"}"
    "}}}";

const char kDeclListAlarms[] =
    "{\"name\":\"list_alarms\","
    "\"description\":\"Return how many alarms exist and list them with schedule and label. Use for 'liệt kê các báo thức' or 'báo thức của tôi'. For 'có bao nhiêu báo thức', call with count_only=true. Do not read or ask for ids.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"count_only\":{\"type\":\"BOOLEAN\",\"description\":\"true returns only the number of alarms.\"}"
    "}}}";

const char kDeclSetEventReminder[] =
    "{\"name\":\"set_event_reminder\","
    "\"description\":\"Create a one-shot dated event reminder for an appointment, event, or reminder. Use for 'đặt lịch hẹn khám bệnh lúc ... ngày ...', 'tạo lịch sự kiện ...', or 'tạo nhắc nhở ...'. Do not use set_alarm for dated events. The reminder rings 1 hour before and at the event time. After success, speak exactly one short sentence starting with 'Nhắc bạn:' that contains the title and time; the device records that sentence and replays it.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"title\":{\"type\":\"STRING\",\"description\":\"Short event title, e.g. 'khám bệnh', 'họp lớp', 'đám cưới'.\"},"
    "\"year\":{\"type\":\"INTEGER\",\"description\":\"Four-digit year, e.g. 2026.\"},"
    "\"month\":{\"type\":\"INTEGER\",\"description\":\"Month 1-12.\"},"
    "\"day\":{\"type\":\"INTEGER\",\"description\":\"Day of month 1-31.\"},"
    "\"hour\":{\"type\":\"INTEGER\",\"description\":\"Local hour 0-23.\"},"
    "\"minute\":{\"type\":\"INTEGER\",\"description\":\"Local minute 0-59.\"},"
    "\"day_offset\":{\"type\":\"INTEGER\",\"description\":\"Relative day when the date is omitted: 0=today, 1=tomorrow, -1=yesterday.\"},"
    "\"delay_seconds\":{\"type\":\"INTEGER\",\"description\":\"Seconds from now for a relative event; use 0 when date/time are provided.\"},"
    "\"remind_before_minutes\":{\"type\":\"INTEGER\",\"description\":\"Minutes before the event for the first reminder. Default 60.\"}"
    "},\"required\":[\"title\"]}}";

const char kDeclListEvents[] =
    "{\"name\":\"list_events\","
    "\"description\":\"List stored event reminders with time and title, and open the event screen. Use for 'liệt kê sự kiện', 'lịch hẹn của tôi', or 'có sự kiện gì'. For 'có bao nhiêu sự kiện', call with count_only=true. Do not read or ask for ids.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"count_only\":{\"type\":\"BOOLEAN\",\"description\":\"true returns only the number of events.\"}"
    "}}}";

const char kDeclCancelEvent[] =
    "{\"name\":\"cancel_event\","
    "\"description\":\"Cancel one event reminder by title (the name or part of the name), or every event when all is true. Never ask the user for an id. If several titles match, ask the user to clarify the name or time.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"title\":{\"type\":\"STRING\",\"description\":\"Event title or part of it, for example 'khám bệnh'.\"},"
    "\"all\":{\"type\":\"BOOLEAN\",\"description\":\"true cancels every event.\"}"
    "}}}";

const char kDeclPlayRadio[] =
    "{\"name\":\"play_radio\","
    "\"description\":\"Open an internet radio station. Use when the user asks to open or turn on a radio station. The radio keeps playing until GP1 is touched.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"channel\":{\"type\":\"STRING\",\"enum\":[\"vov_giao_thong\",\"vov_giao_thong_hcm\",\"vov_giao_thong_hn\",\"vov1\",\"vov2\",\"vov3\",\"voh_fm999\"],\"description\":\"vov_giao_thong = VOV Giao Thông, default TP.HCM; vov_giao_thong_hcm = TP.HCM; vov_giao_thong_hn = Hà Nội; vov1 = VOV1; vov2 = VOV2; vov3 = VOV3; voh_fm999 = VOH FM 99.9\"}"
    "},\"required\":[\"channel\"]}}";

const char kDeclSearchPodcast[] =
    "{\"name\":\"search_podcast\","
    "\"description\":\"Search Vietnamese podcasts about a topic, cache up to 100 relevance-ranked episodes, and show the first 5 on the device screen. Use when the user asks to open, find, or play a podcast about something. This does not start playback: after it returns, ask which result the user wants to hear and do not read the whole list aloud.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"query\":{\"type\":\"STRING\",\"description\":\"Vietnamese topic to search for, e.g. 'công nghệ', 'tâm lý học', 'lịch sử Việt Nam'.\"}"
    "},\"required\":[\"query\"]}}";

const char kDeclSelectPodcast[] =
    "{\"name\":\"select_podcast\","
    "\"description\":\"Play one podcast episode from the current search list. Use when the podcast list is on screen and the user says a result name, or a result number/order such as 'số 3' or 'cái thứ hai'. Pass the spoken name in name, or the 1-based result number in index. Do not use before search_podcast.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"name\":{\"type\":\"STRING\",\"description\":\"Result name exactly as the user said it, for example 'Cà phê công nghệ' or 'VOV Khoa học Công nghệ'.\"},"
    "\"index\":{\"type\":\"INTEGER\",\"description\":\"1-based result number from the list. Use when the user says 'số 3', 'cái thứ hai', or 'kết quả đầu tiên'.\"}"
    "}}}";

const char kDeclMorePodcasts[] =
    "{\"name\":\"more_podcasts\","
    "\"description\":\"Show the next 5 results from the currently cached podcast search. Use when the user says 'tìm tiếp', 'tiếp tục tìm thêm', 'xem thêm', 'còn kết quả nào không', or 'thêm kết quả'. This reads the saved result file and does not download again. Do not use it to search a new topic, and do not read the whole page aloud.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclResumePodcast[] =
    "{\"name\":\"resume_podcast\","
    "\"description\":\"Reopen the most recently played podcast episode and resume near the saved position. Use for 'mở podcast đang nghe đó', 'mở podcast lần trước', 'nghe tiếp podcast', 'mở lại podcast vừa rồi'. Do not use search_podcast for these requests.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{}}}";

const char kDeclNextPodcast[] =
    "{\"name\":\"next_podcast\","
    "\"description\":\"Play the next podcast episode from the current search results. Use after an episode has been selected, or to start from the top result when nothing has played yet.\","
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
    "\"description\":\"Close the calendar, lunar, or event screen and return to the clock. Use when the user says 'đóng lịch', 'thoát lịch', 'đóng sự kiện', or 'quay lại đồng hồ'.\","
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

const char kDeclStartCountdown[] =
    "{\"name\":\"start_countdown\","
    "\"description\":\"Start a countdown timer, maximum 60 minutes. Use for 'đếm ngược 10 phút', 'hẹn giờ 1 giờ', or 'đếm ngược 90 giây'. The device shows a digital countdown; GP1 pauses/resumes it. When paused, the assistant reconnects and the user can ask to cancel.\","
    "\"parameters\":{\"type\":\"OBJECT\",\"properties\":{"
    "\"hours\":{\"type\":\"INTEGER\",\"description\":\"Hours (0 or 1; total must not exceed 60 minutes).\"},"
    "\"minutes\":{\"type\":\"INTEGER\",\"description\":\"Minutes, 0-60.\"},"
    "\"seconds\":{\"type\":\"INTEGER\",\"description\":\"Additional seconds, 0-59.\"}"
    "}}}";

const char kDeclCancelCountdown[] =
    "{\"name\":\"cancel_countdown\","
    "\"description\":\"Cancel the active countdown timer. Use when the user says 'hủy đếm ngược', 'kết thúc', or 'hủy' while a countdown is running or paused. Do not use for sleep timers.\","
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

const char kDeclSleepNow[] =
    "{\"name\":\"sleep_now\","
    "\"description\":\"Put the device into deep sleep immediately, with no delay. Use only when the user explicitly asks to sleep or power off right now, such as 'đi ngủ', 'ngủ đi', 'tắt máy', 'vào chế độ ngủ ngay', or 'deep sleep'. If the user mentions a duration such as 'sau 5 phút', use set_sleep_timer instead. Do not use for pausing the assistant. The user must press GP1 to wake the device.\","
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

bool handleGetStatus(JsonVariantConst, char* result, size_t resultLen) {
    char wifi[48];
    if (wifiIsConnected()) {
        snprintf(wifi, sizeof(wifi), "Wi-Fi OK, RSSI %d dBm", WiFi.RSSI());
    } else {
        snprintf(wifi, sizeof(wifi), "Wi-Fi mất kết nối");
    }

    uint32_t bufferedMs = 0;
    if (gPcmOut != nullptr) {
        bufferedMs = (uint32_t)(xStreamBufferBytesAvailable(gPcmOut) /
                                (SPK_SAMPLE_RATE * 2 / 1000));
    }

    const uint32_t upSec = millis() / 1000;
    const uint32_t days = upSec / 86400;
    const uint32_t hours = (upSec / 3600) % 24;
    const uint32_t minutes = (upSec / 60) % 60;

    snprintf(result, resultLen,
             "%s. Báo thức %d, sự kiện %d. Kết nối lại %u lần, làm mới phiên "
             "%u lần. Mất frame mic %u, hụt âm thanh %u, tràn WebSocket %u. "
             "Buffer phát %u ms. RAM %u KB, PSRAM %u KB. Đã chạy %u ngày %u "
             "giờ %u phút.",
             wifi, alarmCount(), eventReminderCount(),
             (unsigned)gReconnects.load(), (unsigned)gRecycles.load(),
             (unsigned)gDroppedChunks.load(), (unsigned)gUnderruns.load(),
             (unsigned)gOverflows.load(), (unsigned)bufferedMs,
             (unsigned)(ESP.getFreeHeap() / 1024),
             (unsigned)(ESP.getFreePsram() / 1024), (unsigned)days,
             (unsigned)hours, (unsigned)minutes);
    size_t used = strlen(result);
    if (used + 1 < resultLen) {
        char diag[128];
        podcastDiagnostics(diag, sizeof(diag));
        snprintf(result + used, resultLen - used, " %s", diag);
    }
    return true;
}

bool handleGetBattery(JsonVariantConst, char* result, size_t resultLen) {
    return batteryDescribe(result, resultLen);
}

bool handleSetLed(JsonVariantConst args, char* result, size_t resultLen) {
    return statusLedSetFromTool(args, result, resultLen);
}

bool handleSetClockFormat(JsonVariantConst args, char* result,
                          size_t resultLen) {
    return clockSetFormatFromTool(args, result, resultLen);
}

bool handleGetClockFormat(JsonVariantConst, char* result, size_t resultLen) {
    return clockDescribe(result, resultLen);
}

bool handleSetGeminiVersion(JsonVariantConst args, char* result,
                            size_t resultLen) {
    return geminiSetVersionFromTool(args, result, resultLen);
}

bool handleGetGeminiVersion(JsonVariantConst, char* result,
                            size_t resultLen) {
    return geminiDescribeVersion(result, resultLen);
}

bool handleSetAlarm(JsonVariantConst args, char* result, size_t resultLen) {
    return alarmSetFromTool(args, result, resultLen);
}

bool handleCancelAlarm(JsonVariantConst args, char* result, size_t resultLen) {
    return alarmCancelFromTool(args, result, resultLen);
}

bool handleListAlarms(JsonVariantConst args, char* result, size_t resultLen) {
    const bool countOnly = args["count_only"] | false;
    const bool ok = alarmList(result, resultLen, countOnly);
    if (!countOnly) {
        char screen[256];
        alarmFormatScreen(screen, sizeof(screen), 2);
        screenShowList(screen, APP_SCREEN_HOLD_MS);
    }
    return ok;
}

bool handleSetEventReminder(JsonVariantConst args, char* result,
                            size_t resultLen) {
    return eventSetFromTool(args, result, resultLen);
}

bool handleListEvents(JsonVariantConst args, char* result, size_t resultLen) {
    if (args["count_only"] | false) {
        const int count = eventReminderCount();
        if (count == 0) {
            snprintf(result, resultLen, "Không có sự kiện nào.");
            return false;
        }
        snprintf(result, resultLen, "Có %d sự kiện.", count);
        return true;
    }
    return eventListFromTool(args, result, resultLen);
}

bool handleCancelEvent(JsonVariantConst args, char* result, size_t resultLen) {
    return eventCancelFromTool(args, result, resultLen);
}

bool handlePlayRadio(JsonVariantConst args, char* result, size_t resultLen) {
    return radioSetFromTool(args, result, resultLen);
}

bool handleSearchPodcast(JsonVariantConst args, char* result,
                         size_t resultLen) {
    return podcastSearchFromTool(args, result, resultLen);
}

bool handleMorePodcasts(JsonVariantConst, char* result, size_t resultLen) {
    return podcastMoreFromTool(result, resultLen);
}

bool handleResumePodcast(JsonVariantConst, char* result, size_t resultLen) {
    return podcastResumeFromTool(result, resultLen);
}

bool handleSelectPodcast(JsonVariantConst args, char* result,
                         size_t resultLen) {
    return podcastSelectFromTool(args, result, resultLen);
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

bool handleStartCountdown(JsonVariantConst args, char* result,
                          size_t resultLen) {
    return countdownStartFromTool(args, result, resultLen);
}

bool handleCancelCountdown(JsonVariantConst args, char* result,
                           size_t resultLen) {
    return countdownCancelFromTool(args, result, resultLen);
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

bool handleSleepNow(JsonVariantConst, char* result, size_t resultLen) {
    // Arm the request; the main loop sleeps after the confirmation reply has
    // finished playing.
    sleepNowRequest();
    snprintf(result, resultLen, "Dạ, em chuẩn bị vào chế độ ngủ.");
    return true;
}

struct ToolDef {
    const char* name;
    const char* declaration;
    GeminiToolHandler handler;
};

// Single source of truth: adding a command means adding one row here.
const ToolDef kTools[] = {
    {"get_current_time", kDeclGetCurrentTime, handleGetCurrentTime},
    {"get_status", kDeclGetStatus, handleGetStatus},
    {"get_battery", kDeclGetBattery, handleGetBattery},
    {"set_led", kDeclSetLed, handleSetLed},
    {"set_clock_format", kDeclSetClockFormat, handleSetClockFormat},
    {"get_clock_format", kDeclGetClockFormat, handleGetClockFormat},
    {"set_gemini_version", kDeclSetGeminiVersion, handleSetGeminiVersion},
    {"get_gemini_version", kDeclGetGeminiVersion, handleGetGeminiVersion},
    {"set_alarm", kDeclSetAlarm, handleSetAlarm},
    {"cancel_alarm", kDeclCancelAlarm, handleCancelAlarm},
    {"list_alarms", kDeclListAlarms, handleListAlarms},
    {"set_event_reminder", kDeclSetEventReminder, handleSetEventReminder},
    {"list_events", kDeclListEvents, handleListEvents},
    {"cancel_event", kDeclCancelEvent, handleCancelEvent},
    {"play_radio", kDeclPlayRadio, handlePlayRadio},
    {"search_podcast", kDeclSearchPodcast, handleSearchPodcast},
    {"more_podcasts", kDeclMorePodcasts, handleMorePodcasts},
    {"resume_podcast", kDeclResumePodcast, handleResumePodcast},
    {"select_podcast", kDeclSelectPodcast, handleSelectPodcast},
    {"next_podcast", kDeclNextPodcast, handleNextPodcast},
    {"previous_podcast", kDeclPreviousPodcast, handlePreviousPodcast},
    {"show_lunar_calendar", kDeclShowLunarCalendar,
     handleShowLunarCalendar},
    {"show_month_calendar", kDeclShowMonthCalendar, handleShowMonthCalendar},
    {"dismiss_screen", kDeclDismissScreen, handleDismissScreen},
    {"set_volume", kDeclSetVolume, handleSetVolume},
    {"get_volume", kDeclGetVolume, handleGetVolume},
    {"start_countdown", kDeclStartCountdown, handleStartCountdown},
    {"cancel_countdown", kDeclCancelCountdown, handleCancelCountdown},
    {"set_sleep_timer", kDeclSetSleepTimer, handleSetSleepTimer},
    {"cancel_sleep_timer", kDeclCancelSleepTimer, handleCancelSleepTimer},
    {"get_sleep_timer", kDeclGetSleepTimer, handleGetSleepTimer},
    {"sleep_now", kDeclSleepNow, handleSleepNow},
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
