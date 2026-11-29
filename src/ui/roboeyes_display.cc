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
#include "portal_qr.h"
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
using display::GlyphAdvanceFont;
using display::InitPanel;
using display::kHeight;
using display::kWidth;
using display::TextWidth;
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
        mode != Mode::Events && mode != Mode::PodcastList) {
        app_until_ms_ = 0;
    }
    if (mode == Mode::Clock || mode == Mode::Calendar || mode == Mode::Lunar ||
        mode == Mode::Events || mode == Mode::PodcastList) {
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

bool RoboEyesDisplay::ShowPodcastList(const char* const* items, size_t count,
                                      uint32_t hold_ms) {
    if (items == nullptr || count == 0 || !Lock(1000)) {
        return false;
    }
    if (count > PODCAST_MAX_RESULTS) {
        count = PODCAST_MAX_RESULTS;
    }
    for (size_t i = 0; i < count; ++i) {
        const char* text = items[i] != nullptr ? items[i] : "";
        strncpy(podcast_items_[i], text, sizeof(podcast_items_[i]) - 1);
        podcast_items_[i][sizeof(podcast_items_[i]) - 1] = '\0';
    }
    podcast_count_ = (uint8_t)count;
    podcast_scroll_ms_ = millis();
    podcast_scroll_q16_ = 0;
    LayoutPodcastList();
    mode_ = Mode::PodcastList;
    app_until_ms_ = millis() + hold_ms;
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

void RoboEyesDisplay::ShowPortalQr(bool openNetwork) {
    if (!Lock(1000)) {
        return;
    }
    portal_open_ = openNetwork;
    portal_drawn_ = false;
    mode_ = Mode::Portal;
    app_until_ms_ = 0;
    last_clock_ms_ = 0;
    text_dirty_ = false;
    Unlock();
}

bool RoboEyesDisplay::DismissAppScreen() {
    if (!Lock(1000)) {
        return false;
    }
    const bool active = (mode_ == Mode::Calendar || mode_ == Mode::Lunar ||
                         mode_ == Mode::Events || mode_ == Mode::PodcastList);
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
                         mode_ == Mode::Events || mode_ == Mode::PodcastList ||
                         mode_ == Mode::Countdown);
    Unlock();
    return active;
}

bool RoboEyesDisplay::IsPodcastListActive() {
    if (!Lock(50)) {
        return false;
    }
    const bool active = mode_ == Mode::PodcastList;
    Unlock();
    return active;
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
        } else if (mode_ == Mode::PodcastList) {
            DrawPodcastList();
        } else if (mode_ == Mode::Countdown) {
            DrawCountdown();
        } else if (mode_ == Mode::Portal) {
            DrawPortalQr();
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

void RoboEyesDisplay::LayoutPodcastList() {
    podcast_line_count_ = 0;
    podcast_content_height_ = 0;

    const int lineHeight = UI_FONT.line_height;
    uint16_t y = 0;
    for (uint8_t item = 0; item < podcast_count_; ++item) {
        const char* text = podcast_items_[item];
        const size_t len = strlen(text);
        size_t pos = 0;
        size_t lineStart = 0;
        size_t lineEnd = 0;
        int x = 0;

        auto addLine = [&](size_t start, size_t end) {
            if (end <= start || podcast_line_count_ >= PODCAST_LIST_MAX_LINES) {
                return;
            }
            PodcastLine& line = podcast_lines_[podcast_line_count_++];
            line.item = item;
            line.offset = (uint16_t)start;
            line.len = (uint16_t)(end - start);
            line.y = y;
        };

        while (pos < len) {
            while (pos < len && text[pos] == ' ') {
                ++pos;
            }
            if (pos >= len) {
                break;
            }

            const size_t wordStart = pos;
            const char* wordPtr = text + pos;
            int wordWidth = 0;
            while (*wordPtr != '\0' && *wordPtr != ' ') {
                wordWidth += GlyphAdvance(DecodeUtf8(wordPtr));
            }
            const size_t wordEnd = (size_t)(wordPtr - text);
            if (wordEnd == wordStart) {
                break;
            }

            if (x > 0 && x + wordWidth > kWidth) {
                addLine(lineStart, lineEnd);
                y += lineHeight;
                x = 0;
                lineStart = wordStart;
                lineEnd = wordStart;
            }
            if (x == 0) {
                lineStart = wordStart;
            }

            if (x == 0 && wordWidth > kWidth) {
                // Split a single long word at the panel edge instead of
                // clipping it.
                const char* p = text + wordStart;
                size_t charStart = wordStart;
                int cx = 0;
                while ((size_t)(p - text) < wordEnd) {
                    const char* before = p;
                    const int advance = GlyphAdvance(DecodeUtf8(p));
                    if (cx > 0 && cx + advance > kWidth) {
                        addLine(charStart, (size_t)(before - text));
                        y += lineHeight;
                        cx = 0;
                        charStart = (size_t)(before - text);
                    }
                    cx += advance;
                }
                x = cx;
                lineStart = charStart;
                lineEnd = wordEnd;
            } else {
                x += wordWidth;
                lineEnd = wordEnd;
            }

            pos = wordEnd;
            if (pos < len && text[pos] == ' ') {
                const int space = GlyphAdvance(' ');
                if (x + space <= kWidth) {
                    x += space;
                }
                while (pos < len && text[pos] == ' ') {
                    ++pos;
                }
            }
        }

        addLine(lineStart, lineEnd);
        y += lineHeight;
        y += PODCAST_LIST_ITEM_GAP;
    }
    podcast_content_height_ = y;
}

void RoboEyesDisplay::DrawPodcastList() {
    impl_->canvas.clearDisplay();

    const int lineHeight = UI_FONT.line_height;
    const int offset = (int)(podcast_scroll_q16_ >> 16);
    const bool scroll = podcast_content_height_ > kHeight;

    for (uint16_t i = 0; i < podcast_line_count_; ++i) {
        const PodcastLine& line = podcast_lines_[i];
        for (int pass = 0; pass < (scroll ? 2 : 1); ++pass) {
            const int y = (int)line.y - offset +
                          (pass != 0 ? (int)podcast_content_height_ : 0);
            if (y <= -lineHeight || y >= kHeight) {
                continue;
            }
            char text[256];
            size_t copyLen = line.len;
            if (copyLen >= sizeof(text)) {
                copyLen = sizeof(text) - 1;
            }
            memcpy(text, podcast_items_[line.item] + line.offset, copyLen);
            text[copyLen] = '\0';
            DrawTextAt(impl_->canvas, text, 0, y);
        }
    }

    impl_->canvas.display();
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

void RoboEyesDisplay::DrawPortalQr() {
    impl_->canvas.clearDisplay();

    // 64x64 QR tile on the left. White background with dark modules is the
    // polarity phone cameras expect (the rest of the OLED stays black).
    constexpr int kQrBox = kPortalQrSize;
    impl_->canvas.fillRect(0, 0, kQrBox, kQrBox, 1);
    impl_->canvas.drawBitmap(0, 0, kPortalQrBitmap, kPortalQrSize,
                             kPortalQrSize, 0);

    // AP hints on the right (62 px wide, four lines at the UI font height).
    const int tx = kQrBox + 2;
    const int line = UI_FONT.line_height;
    DrawTextAt(impl_->canvas, "Gemini-", tx, 0);
    DrawTextAt(impl_->canvas, "Setup", tx, line);
    DrawTextAt(impl_->canvas, portal_open_ ? "Wi-Fi mở" : "Wi-Fi", tx, line * 2);
    DrawTextAt(impl_->canvas, "Quét QR", tx, line * 3);

    impl_->canvas.display();
    portal_drawn_ = true;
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
    if (eventActive_) {
        // Events use a flag on the date line. The Vietnamese UI font has
        // line_height=15 and base_line=3, and the date is drawn at y=20, so
        // its baseline is y=32. Bottom-align the 8 px flag to that baseline.
        constexpr int kDateY = 20;
        const int dateBaseline =
            kDateY + UI_FONT.line_height - UI_FONT.base_line;
        impl_->canvas.drawBitmap(93, dateBaseline - 8, flagIcon, 8, 8, 1);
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
                 mode_ == Mode::Events || mode_ == Mode::PodcastList) &&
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
                case Mode::PodcastList: {
                    const uint32_t now = millis();
                    if (last_clock_ms_ == 0) {
                        DrawPodcastList();
                        last_clock_ms_ = now;
                        podcast_scroll_ms_ = now;
                        break;
                    }
                    if (podcast_content_height_ <= kHeight ||
                        (int32_t)(now - last_clock_ms_) <
                            (int32_t)PODCAST_LIST_FRAME_MS) {
                        break;
                    }
                    const uint32_t dt = now - podcast_scroll_ms_;
                    const uint64_t add =
                        (uint64_t)PODCAST_LIST_SCROLL_PX_PER_SEC * dt * 65536ULL /
                        1000ULL;
                    const uint32_t q = podcast_scroll_q16_ + (uint32_t)add;
                    const uint32_t offsetPx =
                        (q >> 16) % podcast_content_height_;
                    podcast_scroll_q16_ = (offsetPx << 16) | (q & 0xFFFF);
                    podcast_scroll_ms_ = now;
                    DrawPodcastList();
                    last_clock_ms_ = now;
                    break;
                }
                case Mode::Countdown:
                    if (last_clock_ms_ == 0 ||
                        millis() - last_clock_ms_ >= 1000) {
                        DrawCountdown();
                        last_clock_ms_ = millis();
                    }
                    break;
                case Mode::Portal:
                    if (!portal_drawn_) {
                        DrawPortalQr();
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
