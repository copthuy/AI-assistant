// Status-bar and small-icon rendering: battery, Wi-Fi, connection state,
// radio/podcast indicators, and their setters. Kept separate from the clock and
// app-screen drawing so both files stay maintainable.

#include "roboeyes_display.h"

#include <Arduino.h>

#include <cstring>

#include "config.h"
#include "display_canvas.h"
#include "display_text.h"
#include "icons.h"

using display::DecodeUtf8;
using display::DrawGlyph;
using display::GlyphAdvance;
using display::kWidth;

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
        DrawGlyph(CanvasRef(), cp, x, 42);
        x += GlyphAdvance(cp);
    }
    CanvasRef().drawBitmap(kWidth - 12, 56, radioIcon, 12, 8, 1);
}

void RoboEyesDisplay::DrawPodcastStatus() {
    CanvasRef().drawBitmap(kWidth - 12, 56, podcastIcon, 12, 8, 1);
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
    CanvasRef().drawBitmap(115, 0, batIcon[icon_index], 16, 8, 1);
}

void RoboEyesDisplay::DrawWifiSignal() {
    // Left of the battery icon (x=115), centered in the old 11 px slot:
    // 9 px wide icons occupy x=102..110.
    int level = wifiSignalLevel_;
    if (level < 0) {
        level = 0;
    }
    if (level > 3) {
        level = 3;
    }
    const int width = wifiLevelWidth[level];
    const int x = 101 + (11 - width) / 2;
    CanvasRef().drawBitmap(x, 0, wifiLevelIcon[level], width, 8, 1);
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
    CanvasRef().drawBitmap(kWidth - width, 56, icon, width, 8, 1);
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

void RoboEyesDisplay::SetEventActive(bool active) {
    if (!Lock(1000)) {
        return;
    }
    if (eventActive_ != active) {
        eventActive_ = active;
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
