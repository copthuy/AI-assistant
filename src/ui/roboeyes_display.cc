#include "roboeyes_display.h"

#include <Arduino.h>
#include "config.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lvgl.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "display_canvas.h"
#include "display_text.h"
#include "icons.h"
#include "lunar_calendar.h"
#include "roboeyes_display_impl.h"
#include "weather_icons.h"

LV_FONT_DECLARE(font_vietnamese_10_1);
LV_FONT_DECLARE(font_clock_block_18);
#define UI_FONT font_vietnamese_10_1

using display::DecodeUtf8;
using display::DrawGlyph;
using display::DrawGlyphFont;
using display::DrawText5x7;
using display::DrawTextAt;
using display::GlyphAdvance;
using display::GetLocalTimeNow;
using display::GlyphAdvanceFont;
using display::InitPanel;
using display::kHeight;
using display::kWidth;
using display::TextWidth;
using display::TextWidth5x7;
using display::WriteCommand;

RoboEyesDisplay::RoboEyesDisplay() : impl_(new RoboEyesImpl()) {
    mutex_ = xSemaphoreCreateRecursiveMutex();
}

display::Canvas& RoboEyesDisplay::CanvasRef() {
    return impl_->canvas;
}

RoboEyesDisplay::~RoboEyesDisplay() {
    if (task_) {
        vTaskDelete(task_);
    }
    if (mutex_) {
        vSemaphoreDelete(mutex_);
    }
}

void RoboEyesDisplay::StartTask() {
    if (task_started_) {
        return;
    }
    task_started_ = true;
    xTaskCreate(TaskEntry, "roboeyes", 8192, this, 2, &task_);
}

bool RoboEyesDisplay::Lock(int timeout_ms) {
    if (!mutex_) {
        return false;
    }
    TickType_t ticks = (timeout_ms == 0) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xSemaphoreTakeRecursive(mutex_, ticks) == pdTRUE;
}

void RoboEyesDisplay::Unlock() {
    if (mutex_) {
        xSemaphoreGiveRecursive(mutex_);
    }
}

void RoboEyesDisplay::SetMode(Mode mode) {
    if (mode_ == mode && mode != Mode::Text) {
        return;
    }
    mode_ = mode;
    if (mode != Mode::Text) {
        text_[0] = '\0';
        text_until_ms_ = 0;
        text_dirty_ = false;
    }
    if (mode != Mode::Calendar && mode != Mode::Lunar &&
        mode != Mode::Events) {
        app_until_ms_ = 0;
    }
    if (mode == Mode::Clock || mode == Mode::Calendar || mode == Mode::Lunar ||
        mode == Mode::Events) {
        last_clock_ms_ = 0;
    }
}

void RoboEyesDisplay::SetText(const char* text, int duration_ms) {
    if (!Lock(1000)) {
        return;
    }
    if (!text || !text[0] || duration_ms <= 0) {
        mode_ = Mode::Clock;
        text_[0] = '\0';
        text_until_ms_ = 0;
        text_dirty_ = false;
        last_clock_ms_ = 0;
    } else {
        strncpy(text_, text, sizeof(text_) - 1);
        text_[sizeof(text_) - 1] = '\0';
        text_until_ms_ = millis() + duration_ms;
        mode_ = Mode::Text;
        app_until_ms_ = 0;
        text_dirty_ = true;
    }
    Unlock();
}

void RoboEyesDisplay::Start() {
    if (task_started_) {
        return;
    }

    // Hardware init must happen here, not in the constructor: the global
    // display object is constructed before the Arduino core/SPI driver is ready.
    InitPanel();

    impl_->eyes.begin(kWidth, kHeight, UI_EYES_FPS);
    impl_->eyes.setAutoblinker(ON, 2, 1);
    impl_->eyes.setIdleMode(ON, 2, 2);
    impl_->eyes.setCuriosity(ON);
    impl_->eyes.setMood(DEFAULT);

    StartTask();
}

void RoboEyesDisplay::ShowClock(const char* status) {
    if (!Lock(1000)) {
        return;
    }

    bool changed = false;
    if (status != nullptr && strcmp(status_, status) != 0) {
        strncpy(status_, status, sizeof(status_) - 1);
        status_[sizeof(status_) - 1] = '\0';
        changed = true;
    }
    if (mode_ != Mode::Clock) {
        SetMode(Mode::Clock);
        changed = true;
    }
    if (changed) {
        last_clock_ms_ = 0;
    }
    Unlock();
}

void RoboEyesDisplay::ShowEyes() {
    if (Lock(1000)) {
        SetMode(Mode::Eyes);
        Unlock();
    }
}

void RoboEyesDisplay::ShowText(const char* text, int duration_ms) {
    SetText(text, duration_ms);
}

bool RoboEyesDisplay::ShowMonthCalendar(uint32_t hold_ms) {
    if (!Lock(1000)) {
        return false;
    }
    calendarYear_ = 0;
    calendarMonth_ = 0;
    mode_ = Mode::Calendar;
    app_until_ms_ = millis() + hold_ms;
    last_clock_ms_ = 0;
    text_dirty_ = false;
    Unlock();
    return true;
}

bool RoboEyesDisplay::ShowMonthCalendarFor(int year, int month,
                                           uint32_t hold_ms) {
    if ((month != 0 && (month < 1 || month > 12)) ||
        (year != 0 && (year < 1970 || year > 2200))) {
        return false;
    }
    if (!Lock(1000)) {
        return false;
    }
    calendarYear_ = year;
    calendarMonth_ = month;
    mode_ = Mode::Calendar;
    app_until_ms_ = millis() + hold_ms;
    last_clock_ms_ = 0;
    text_dirty_ = false;
    Unlock();
    return true;
}

bool RoboEyesDisplay::ShowEventList(const char* text, uint32_t hold_ms) {
    if (!Lock(1000)) {
        return false;
    }
    strncpy(event_text_, text != nullptr ? text : "", sizeof(event_text_) - 1);
    event_text_[sizeof(event_text_) - 1] = '\0';
    mode_ = Mode::Events;
    app_until_ms_ = hold_ms != 0 ? millis() + hold_ms : 0;
    last_clock_ms_ = 0;
    text_dirty_ = false;
    Unlock();
    return true;
}

void RoboEyesDisplay::SetCountdown(int seconds, bool paused, int link) {
    if (!Lock(1000)) {
        return;
    }
    if (mode_ != Mode::Countdown || countdownSeconds_ != seconds ||
        countdownPaused_ != paused || countdownLink_ != link) {
        countdownSeconds_ = seconds < 0 ? 0 : seconds;
        countdownPaused_ = paused;
        countdownLink_ = link;
        mode_ = Mode::Countdown;
        app_until_ms_ = 0;
        last_clock_ms_ = 0;
        text_dirty_ = false;
    }
    Unlock();
}

void RoboEyesDisplay::ClearCountdown() {
    if (!Lock(1000)) {
        return;
    }
    if (mode_ == Mode::Countdown) {
        mode_ = Mode::Clock;
        last_clock_ms_ = 0;
    }
    Unlock();
}

bool RoboEyesDisplay::ShowLunarCalendar(uint32_t hold_ms) {
    if (!Lock(1000)) {
        return false;
    }
    lunarYear_ = 0;
    lunarMonth_ = 0;
    lunarDay_ = 0;
    mode_ = Mode::Lunar;
    app_until_ms_ = millis() + hold_ms;
    last_clock_ms_ = 0;
    text_dirty_ = false;
    Unlock();
    return true;
}

bool RoboEyesDisplay::ShowLunarCalendarFor(int year, int month, int day,
                                           uint32_t hold_ms) {
    if (year < 1970 || year > 2200 || month < 1 || month > 12 ||
        day < 1 || day > lunarDaysInMonth(year, month)) {
        return false;
    }
    if (!Lock(1000)) {
        return false;
    }
    lunarYear_ = year;
    lunarMonth_ = month;
    lunarDay_ = day;
    mode_ = Mode::Lunar;
    app_until_ms_ = millis() + hold_ms;
    last_clock_ms_ = 0;
    text_dirty_ = false;
    Unlock();
    return true;
}

bool RoboEyesDisplay::DismissAppScreen() {
    if (!Lock(1000)) {
        return false;
    }
    const bool active = (mode_ == Mode::Calendar || mode_ == Mode::Lunar ||
                         mode_ == Mode::Events);
    if (active) {
        mode_ = Mode::Clock;
        app_until_ms_ = 0;
        last_clock_ms_ = 0;
    }
    Unlock();
    return active;
}

bool RoboEyesDisplay::IsAppScreenActive() {
    if (!Lock(50)) {
        return false;
    }
    const bool active = (mode_ == Mode::Calendar || mode_ == Mode::Lunar ||
                         mode_ == Mode::Events || mode_ == Mode::Countdown);
    Unlock();
    return active;
}

void RoboEyesDisplay::SetPodcast(bool active) {
    if (!Lock(1000)) {
        return;
    }
    if (podcast_active_ != active) {
        podcast_active_ = active;
        if (active) {
            if (mode_ != Mode::Clock) {
                SetMode(Mode::Clock);
            }
            last_clock_ms_ = 0;
        } else if (mode_ == Mode::Clock) {
            last_clock_ms_ = 0;
        }
    }
    Unlock();
}

void RoboEyesDisplay::SetRadio(bool active, const char* station) {
    if (!Lock(1000)) {
        return;
    }

    bool changed = (radio_active_ != active);
    radio_active_ = active;
    if (active) {
        const char* name = (station != nullptr && station[0] != '\0')
                               ? station
                               : "Radio";
        if (strcmp(radio_station_, name) != 0) {
            strncpy(radio_station_, name, sizeof(radio_station_) - 1);
            radio_station_[sizeof(radio_station_) - 1] = '\0';
            changed = true;
        }
        if (mode_ != Mode::Clock) {
            SetMode(Mode::Clock);
            changed = true;
        }
    }

    if (changed && mode_ == Mode::Clock) {
        last_clock_ms_ = 0;
    }
    Unlock();
}

void RoboEyesDisplay::ShowNotification(const char* notification, int duration_ms) {
    SetText(notification, duration_ms);
}

bool RoboEyesDisplay::SetEmotion(const char* emotion) {
    if (!emotion) {
        return false;
    }
    if (!Lock(1000)) {
        return false;
    }
    if (strcmp(emotion, "happy") == 0 || strcmp(emotion, "loving") == 0) {
        impl_->eyes.setMood(HAPPY);
    } else if (strcmp(emotion, "angry") == 0) {
        impl_->eyes.setMood(ANGRY);
    } else if (strcmp(emotion, "sad") == 0 || strcmp(emotion, "tired") == 0) {
        impl_->eyes.setMood(TIRED);
    } else if (strcmp(emotion, "confused") == 0) {
        impl_->eyes.setMood(DEFAULT);
        impl_->eyes.anim_confused();
    } else {
        impl_->eyes.setMood(DEFAULT);
    }
    Unlock();
    return true;
}

void RoboEyesDisplay::SetPowerSaveMode(bool on) {
    if (!Lock(1000)) {
        return;
    }
    power_save_ = on;
    WriteCommand(on ? 0xAE : 0xAF);
    if (!on) {
        last_clock_ms_ = 0;
        if (mode_ == Mode::Text) {
            DrawTextScreen();
        } else if (mode_ == Mode::Events) {
            DrawEventList();
        } else if (mode_ == Mode::Countdown) {
            DrawCountdown();
        } else if (mode_ == Mode::Eyes) {
            impl_->eyes.update();
        } else {
            DrawClock();
        }
    }
    Unlock();
}


void RoboEyesDisplay::DrawWrappedText(const char* text) {
    impl_->canvas.clearDisplay();
    const int line_height = UI_FONT.line_height;
    int x = 0;
    int y = 0;
    const char* p = text != nullptr ? text : "";

    while (*p && y + line_height <= kHeight) {
        if (*p == '\r') {
            ++p;
            continue;
        }
        if (*p == '\n') {
            x = 0;
            y += line_height;
            ++p;
            continue;
        }
        if (*p == ' ') {
            ++p;  // leading / repeated spaces
            continue;
        }

        // Measure the whole word (UTF-8 aware) before deciding to wrap.
        const char* word_end = p;
        int word_width = 0;
        while (*word_end && *word_end != ' ' && *word_end != '\n' && *word_end != '\r') {
            uint32_t cp = DecodeUtf8(word_end);
            word_width += GlyphAdvance(cp);
        }

        // Word wrapping: move to the next line before splitting a word.
        if (x > 0 && x + word_width > kWidth) {
            x = 0;
            y += line_height;
            if (y + line_height > kHeight) {
                break;
            }
        }

        // Draw the word. Only a word longer than the full line is split.
        const char* q = p;
        while (q < word_end) {
            uint32_t cp = DecodeUtf8(q);
            int advance = GlyphAdvance(cp);
            if (x > 0 && x + advance > kWidth) {
                x = 0;
                y += line_height;
                if (y + line_height > kHeight) {
                    break;
                }
            }
            DrawGlyph(impl_->canvas, cp, x, y);
            x += advance;
        }

        p = word_end;
        if (y + line_height > kHeight) {
            break;
        }

        // Add one inter-word space if it fits.
        if (*p == ' ') {
            const int space = GlyphAdvance(' ');
            if (x + space <= kWidth) {
                x += space;
            }
            while (*p == ' ') {
                ++p;
            }
        }
    }
    impl_->canvas.display();
}

void RoboEyesDisplay::DrawTextScreen() {
    DrawWrappedText(text_);
}

void RoboEyesDisplay::DrawEventList() {
    DrawWrappedText(event_text_);
}

void RoboEyesDisplay::DrawCountdown() {
    impl_->canvas.clearDisplay();

    int minutes = countdownSeconds_ / 60;
    const int seconds = countdownSeconds_ % 60;
    if (minutes > 99) {
        minutes = 99;
    }
    char clock[16];
    snprintf(clock, sizeof(clock), "%02d:%02d", minutes, seconds);

    const char* title = "ĐẾM NGƯỢC";
    const int tw = TextWidth(title);
    DrawTextAt(impl_->canvas, title, (kWidth - tw) / 2, 10);

    int width = 0;
    for (const char* p = clock; *p; ++p) {
        width += GlyphAdvanceFont(&font_clock_block_18, (uint8_t)*p);
    }
    int x = (kWidth - width) / 2;
    if (x < 0) {
        x = 0;
    }
    for (const char* p = clock; *p; ++p) {
        DrawGlyphFont(impl_->canvas, &font_clock_block_18, (uint8_t)*p, x, 26);
        x += GlyphAdvanceFont(&font_clock_block_18, (uint8_t)*p);
    }

    // Small status icon only: connecting spinner or listening microphone.
    if (countdownLink_ == 1) {
        impl_->canvas.drawBitmap(kWidth - 12, 56, connectingIcon, 12, 8, 1);
    } else if (countdownLink_ == 2) {
        impl_->canvas.drawBitmap(kWidth - 12, 56, microIcon, 12, 8, 1);
    }

    impl_->canvas.display();
}

void RoboEyesDisplay::DrawRadioStatus() {
    // Right-aligned at the bottom-right, replacing the connection-status icon
    // while the radio is playing. Station name sits above the 12x8 icon.
    int text_width = 0;
    for (const char* p = radio_station_; *p;) {
        const uint32_t cp = DecodeUtf8(p);
        text_width += GlyphAdvance(cp);
    }
    int x = kWidth - text_width;
    if (x < 0) {
        x = 0;
    }
    for (const char* p = radio_station_; *p;) {
        const uint32_t cp = DecodeUtf8(p);
        DrawGlyph(impl_->canvas, cp, x, 42);
        x += GlyphAdvance(cp);
    }
    impl_->canvas.drawBitmap(kWidth - 12, 56, radioIcon, 12, 8, 1);
}

void RoboEyesDisplay::DrawPodcastStatus() {
    impl_->canvas.drawBitmap(kWidth - 12, 56, podcastIcon, 12, 8, 1);
}

void RoboEyesDisplay::DrawBattery() {
    // ClockBox battery bitmap: 0..8 = charge level, 9 = charging/USB.
    int icon_index;
    if (!batteryValid_ || batteryCharging_) {
        icon_index = 9;
    } else {
        int level = batteryPercent_;
        if (level < 0) level = 0;
        if (level > 100) level = 100;
        // Round to the nearest eighth so a nearly full pack shows the full
        // icon; plain truncation made 98 % look like 7/8.
        icon_index = (level * 8 + 50) / 100;
        if (icon_index > 8) icon_index = 8;
    }
    // ClockBox's bitmap has 3 px of trailing padding; x=115 makes the visible
    // 13 px body flush with the top-right edge.
    impl_->canvas.drawBitmap(115, 0, batIcon[icon_index], 16, 8, 1);
}

void RoboEyesDisplay::DrawWifiSignal() {
    // Left of the battery icon (x=115), shifted 3 px left for spacing:
    // x=101..111. Level 0 is the wifi-0 "no connection" icon.
    int level = wifiSignalLevel_;
    if (level < 0) {
        level = 0;
    }
    if (level > 3) {
        level = 3;
    }
    impl_->canvas.drawBitmap(101, 0, wifiLevelIcon[level], 11, 8, 1);
}

void RoboEyesDisplay::DrawConnectionStatus() {
    const uint8_t* icon = nullptr;
    int width = 0;
    if (strcmp(status_, "Đang nghe") == 0 || strcmp(status_, "Sẵn sàng") == 0) {
        icon = microIcon;
        width = 12;
    } else if (strcmp(status_, "Đã dừng") == 0) {
        icon = stopIcon;
        width = 8;
    } else if (strcmp(status_, "Đang kết nối") == 0 ||
               strcmp(status_, "Khởi động") == 0) {
        icon = connectingIcon;
        width = 12;
    } else if (strcmp(status_, "Đang nói") == 0) {
        icon = speakerIcon;
        width = 11;
    }
    if (icon == nullptr) {
        return;
    }

    // Right-aligned on the bottom row. The docs/ icons are 12x8 or 8x8.
    impl_->canvas.drawBitmap(kWidth - width, 56, icon, width, 8, 1);
}

void RoboEyesDisplay::SetAlarmActive(bool active) {
    if (!Lock(1000)) {
        return;
    }
    if (alarmActive_ != active) {
        alarmActive_ = active;
        if (mode_ == Mode::Clock) {
            last_clock_ms_ = 0;
        }
    }
    Unlock();
}

void RoboEyesDisplay::SetBatteryLevel(int percent, bool valid, bool charging) {
    if (!Lock(1000)) {
        return;
    }
    if (batteryPercent_ != percent || batteryValid_ != valid ||
        batteryCharging_ != charging) {
        batteryPercent_ = percent;
        batteryValid_ = valid;
        batteryCharging_ = charging;
        if (mode_ == Mode::Clock) {
            last_clock_ms_ = 0;
        }
    }
    Unlock();
}

void RoboEyesDisplay::SetClock24Hour(bool h24) {
    if (!Lock(1000)) {
        return;
    }
    if (clock24Hour_ != h24) {
        clock24Hour_ = h24;
        if (mode_ == Mode::Clock) {
            last_clock_ms_ = 0;
        }
    }
    Unlock();
}

void RoboEyesDisplay::SetWifiSignal(int level) {
    if (!Lock(1000)) {
        return;
    }
    if (wifiSignalLevel_ != level) {
        wifiSignalLevel_ = level;
        if (mode_ == Mode::Clock) {
            last_clock_ms_ = 0;
        }
    }
    Unlock();
}

void RoboEyesDisplay::SetWeather(int temperatureC, int humidity,
                                 WeatherCondition condition, bool isDay,
                                 bool valid) {
    if (!Lock(1000)) {
        return;
    }
    if (weatherTemp_ != temperatureC || weatherHumidity_ != humidity ||
        weatherCondition_ != condition || weatherIsDay_ != isDay ||
        weatherValid_ != valid) {
        weatherTemp_ = temperatureC;
        weatherHumidity_ = humidity;
        weatherCondition_ = condition;
        weatherIsDay_ = isDay;
        weatherValid_ = valid;
        if (mode_ == Mode::Clock) {
            last_clock_ms_ = 0;
        }
    }
    Unlock();
}

void RoboEyesDisplay::DrawWeather() {
    if (!weatherValid_) {
        return;
    }

    char temp[8];
    char hum[8];
    snprintf(temp, sizeof(temp), "%d°", weatherTemp_);
    snprintf(hum, sizeof(hum), "%d%%", weatherHumidity_);

    // Temperature and humidity sit to the right of the 24 px condition icon,
    // starting at 24 + 5 = 29 px. Text y is offset by 4 px because the 10 px
    // UI font draws its 8 px glyphs 4 px below the requested line origin.
    impl_->canvas.drawBitmap(29, 44, tempIcon, 8, 8, 1);
    DrawTextAt(impl_->canvas, temp, 39, 40);

    impl_->canvas.drawBitmap(29, 54, humIcon, 8, 8, 1);
    DrawTextAt(impl_->canvas, hum, 39, 50);

    // Current-condition icon, bottom-left. Radio/podcast labels are
    // right-aligned and start well to the right of this 24 px block, so the
    // icon can stay visible while audio is playing.
    impl_->canvas.drawBitmap(
        0, 40, WeatherIconBitmap(weatherCondition_, weatherIsDay_),
        kWeatherIconSize, kWeatherIconSize, 1);
}

void RoboEyesDisplay::DrawClock() {
    time_t now = time(nullptr);
    struct tm tm_now = {};
    localtime_r(&now, &tm_now);

    char time_str[8];
    char date_str[24];
    bool haveTime = false;
    bool pm = false;
    if (tm_now.tm_year >= 2025 - 1900) {
        haveTime = true;
        int hour = tm_now.tm_hour;
        pm = hour >= 12;
        if (!clock24Hour_) {
            hour %= 12;
            if (hour == 0) {
                hour = 12;
            }
            // 12-hour clock drops the leading zero: "1:13", not "01:13".
            snprintf(time_str, sizeof(time_str), "%d:%02d", hour, tm_now.tm_min);
        } else {
            snprintf(time_str, sizeof(time_str), "%02d:%02d", hour, tm_now.tm_min);
        }
        static const char* weekdays[] = {"Chủ Nhật", "Thứ 2", "Thứ 3", "Thứ 4",
                                         "Thứ 5", "Thứ 6", "Thứ 7"};
        snprintf(date_str, sizeof(date_str), "%s, %02d/%02d",
                 weekdays[tm_now.tm_wday], tm_now.tm_mday, tm_now.tm_mon + 1);
    } else {
        snprintf(time_str, sizeof(time_str), "--:--");
        snprintf(date_str, sizeof(date_str), "--/--");
    }

    impl_->canvas.clearDisplay();

    // Clock and date are left-aligned at the top. The connection status is
    // shown as an icon next to the battery instead of as text.
    // ClockBox look: Adafruit's classic 5x7 glyphs scaled 3x (18 px advance,
    // 24 px cell) via the generated font_clock_block_18 font.
    int x = 0;
    const int y = 0;
    for (const char* p = time_str; *p; ++p) {
        if (*p == ':') {
            // Pull 3 px off each side of the colon: keep the dots centred in
            // the tightened gap (gaps go from 9 px to 6 px on both sides).
            DrawGlyphFont(impl_->canvas, &font_clock_block_18, (uint8_t)*p,
                          x - 3, y);
            x += 12;
            continue;
        }
        DrawGlyphFont(impl_->canvas, &font_clock_block_18, (uint8_t)*p, x, y);
        x += GlyphAdvanceFont(&font_clock_block_18, (uint8_t)*p);
    }
    if (haveTime && !clock24Hour_) {
        // 5x7 SA/CH, top-aligned 3 px after the minute glyphs (x is the pen
        // position after the time, so the suffix starts in the next cell).
        DrawText5x7(impl_->canvas, pm ? "CH" : "SA", x, 0);
    }

    int date_x = 0;
    for (const char* p = date_str; *p;) {
        uint32_t cp = DecodeUtf8(p);
        DrawGlyph(impl_->canvas, cp, date_x, 20);
        date_x += GlyphAdvance(cp);
    }

    DrawWeather();
    DrawBattery();
    DrawWifiSignal();
    if (alarmActive_) {
        // Bottom-aligned with the 24 px clock digits, just right of the hour.
        impl_->canvas.drawBitmap(93, 16, alarmIcon, 8, 8, 1);
    }
    if (radio_active_) {
        DrawRadioStatus();
    } else if (podcast_active_) {
        DrawPodcastStatus();
    } else {
        DrawConnectionStatus();
    }
    impl_->canvas.display();
    text_dirty_ = false;
}

void RoboEyesDisplay::TaskEntry(void* arg) {
    static_cast<RoboEyesDisplay*>(arg)->TaskLoop();
}

void RoboEyesDisplay::TaskLoop() {
    vTaskDelay(pdMS_TO_TICKS(200));
    while (true) {
        if (!power_save_ && Lock(100)) {
            if (mode_ == Mode::Text && text_until_ms_ <= millis()) {
                mode_ = Mode::Clock;
                text_dirty_ = false;
                last_clock_ms_ = 0;
            }
            if ((mode_ == Mode::Calendar || mode_ == Mode::Lunar ||
                 mode_ == Mode::Events) &&
                app_until_ms_ != 0 &&
                (int32_t)(millis() - app_until_ms_) >= 0) {
                mode_ = Mode::Clock;
                app_until_ms_ = 0;
                last_clock_ms_ = 0;
            }
            switch (mode_) {
                case Mode::Eyes:
                    impl_->eyes.update();
                    break;
                case Mode::Text:
                    if (text_dirty_) {
                        DrawTextScreen();
                    }
                    break;
                case Mode::Calendar:
                    if (millis() - last_clock_ms_ >= 1000) {
                        DrawMonthCalendar();
                        last_clock_ms_ = millis();
                    }
                    break;
                case Mode::Lunar:
                    if (millis() - last_clock_ms_ >= 1000) {
                        DrawLunarCalendar();
                        last_clock_ms_ = millis();
                    }
                    break;
                case Mode::Events:
                    if (millis() - last_clock_ms_ >= 1000) {
                        DrawEventList();
                        last_clock_ms_ = millis();
                    }
                    break;
                case Mode::Countdown:
                    if (last_clock_ms_ == 0 ||
                        millis() - last_clock_ms_ >= 1000) {
                        DrawCountdown();
                        last_clock_ms_ = millis();
                    }
                    break;
                case Mode::Clock:
                default:
                    if (millis() - last_clock_ms_ >= 1000) {
                        DrawClock();
                        last_clock_ms_ = millis();
                    }
                    break;
            }
            Unlock();
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
