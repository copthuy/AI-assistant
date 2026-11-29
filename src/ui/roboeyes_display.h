#ifndef GEMINI_ESP32_ROBOEYES_DISPLAY_H
#define GEMINI_ESP32_ROBOEYES_DISPLAY_H

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <memory>

#include "config.h"
#include "weather.h"

namespace display {
class Canvas;
}

struct RoboEyesImpl;

// Standalone SSD1306 SPI display with RoboEyes, a clock/date screen, and
// Vietnamese UTF-8 text. This is adapted from the Xiaozhi board display; it no
// longer derives from Xiaozhi's Display class.
class RoboEyesDisplay {
public:
    RoboEyesDisplay();
    ~RoboEyesDisplay();

    void Start();
    void ShowClock(const char* status = nullptr);
    void ShowEyes();
    void ShowText(const char* text, int duration_ms = 3000);
    void SetRadio(bool active, const char* station = nullptr);
    void SetPodcast(bool active);
    void SetBatteryLevel(int percent, bool valid, bool charging = false);
    void SetWifiSignal(int level);
    void SetClock24Hour(bool h24);
    void SetAlarmActive(bool active);
    void SetEventActive(bool active);
    void SetWeather(int temperatureC, int humidity, WeatherCondition condition,
                    bool isDay, bool valid);
    void ShowNotification(const char* notification, int duration_ms = 3000);
    bool ShowMonthCalendar(uint32_t hold_ms);
    bool ShowMonthCalendarFor(int year, int month, uint32_t hold_ms);
    bool ShowEventList(const char* text, uint32_t hold_ms);
    // Numbered podcast results. The display task pages through them
    // automatically; `items` is copied and may be released by the caller.
    bool ShowPodcastList(const char* const* items, size_t count,
                         uint32_t hold_ms);
    // link: 0 = countdown running, 1 = Gemini connecting, 2 = listening.
    void SetCountdown(int seconds, bool paused, int link = 0);
    void ClearCountdown();
    bool ShowLunarCalendar(uint32_t hold_ms);
    bool ShowLunarCalendarFor(int year, int month, int day, uint32_t hold_ms);
    // Setup-portal screen: 64x64 QR code (left) + AP hints (right).
    void ShowPortalQr(bool openNetwork);
    bool DismissAppScreen();
    bool IsAppScreenActive();
    bool IsPodcastListActive();
    bool SetEmotion(const char* emotion);
    void SetPowerSaveMode(bool on);
    bool Lock(int timeout_ms = 0);
    void Unlock();

private:
    enum class Mode {
        Clock,
        Eyes,
        Text,
        Calendar,
        Lunar,
        Events,
        PodcastList,
        Countdown,
        Portal,
    };

    void StartTask();
    static void TaskEntry(void* arg);
    void TaskLoop();

    display::Canvas& CanvasRef();
    void SetMode(Mode mode);
    void SetText(const char* text, int duration_ms);
    void DrawClock();
    void DrawBattery();
    void DrawWifiSignal();
    void DrawConnectionStatus();
    void DrawWeather();
    void DrawTextScreen();
    void DrawMonthCalendar();
    void DrawLunarCalendar();
    void DrawEventList();
    void DrawPodcastList();
    void LayoutPodcastList();
    void DrawCountdown();
    void DrawPortalQr();
    void DrawWrappedText(const char* text);
    void DrawRadioStatus();
    void DrawPodcastStatus();

    SemaphoreHandle_t mutex_ = nullptr;
    TaskHandle_t task_ = nullptr;
    bool power_save_ = false;
    bool task_started_ = false;
    Mode mode_ = Mode::Clock;
    char text_[1024] = {};
    char event_text_[256] = {};
    struct PodcastLine {
        uint8_t item;
        uint16_t offset;
        uint16_t len;
        uint16_t y;
    };
    char podcast_items_[PODCAST_MAX_RESULTS][PODCAST_LIST_ITEM_BYTES] = {};
    PodcastLine podcast_lines_[PODCAST_LIST_MAX_LINES] = {};
    uint8_t podcast_count_ = 0;
    uint16_t podcast_line_count_ = 0;
    uint16_t podcast_content_height_ = 0;
    uint32_t podcast_scroll_ms_ = 0;
    uint32_t podcast_scroll_q16_ = 0;
    char status_[40] = {};
    int countdownSeconds_ = 0;
    bool countdownPaused_ = false;
    int countdownLink_ = 0;
    char radio_station_[40] = {};
    int batteryPercent_ = 0;
    bool batteryValid_ = false;
    bool batteryCharging_ = false;
    int wifiSignalLevel_ = 0;
    bool clock24Hour_ = false;
    bool alarmActive_ = false;
    bool eventActive_ = false;
    int weatherTemp_ = 0;
    int weatherHumidity_ = 0;
    WeatherCondition weatherCondition_ = WeatherCondition::Cloudy;
    bool weatherIsDay_ = true;
    bool weatherValid_ = false;
    uint32_t text_until_ms_ = 0;
    uint32_t last_clock_ms_ = 0;
    uint32_t app_until_ms_ = 0;
    int calendarYear_ = 0;
    int calendarMonth_ = 0;
    int lunarYear_ = 0;
    int lunarMonth_ = 0;
    int lunarDay_ = 0;
    bool text_dirty_ = false;
    bool radio_active_ = false;
    bool podcast_active_ = false;
    bool portal_open_ = true;
    bool portal_drawn_ = false;
    std::unique_ptr<RoboEyesImpl> impl_;
};

#endif  // GEMINI_ESP32_ROBOEYES_DISPLAY_H
