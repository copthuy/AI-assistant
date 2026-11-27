// Firmware entry point: boot sequence, setup portal, module wiring, and the
// clock/status UI state machine.

#include <Arduino.h>
#include <cstdio>
#include <ctime>
#include <esp_sleep.h>

#include "alarm.h"
#include "app_state.h"
#include "audio_in.h"
#include "audio_out.h"
#include "battery.h"
#include "button.h"
#include "config.h"
#include "credentials.h"
#include "gemini_live.h"
#include "mic_task.h"
#include "net_task.h"
#include "portal_ui.h"
#include "power.h"
#include "radio.h"
#include "roboeyes_display.h"
#include "screen_app.h"
#include "sleep_manager.h"
#include "speaker_task.h"
#include "volume.h"
#include "weather.h"
#include "wifi_mgr.h"

RoboEyesDisplay gDisplay;

namespace {

Gp1Button gButton;
uint32_t gPausedAtMs = 0;

void pauseAssistant() {
    gPausedAtMs = millis();
    gPaused.store(true);
    gFlushPlayback.store(true);
    gTurnComplete.store(true);
    gStopRequested.store(false);
    gConv.store(CONV_PAUSED);
    gDisplay.ShowClock("Đã dừng");
}

void toggleAssistantPause() {
    if (!gPaused.load()) {
        pauseAssistant();
    } else {
        gPausedAtMs = 0;
        gPaused.store(false);
        gLastConversationMs.store(millis());
        gConv.store(CONV_CONNECTING);
        gDisplay.ShowClock("Đang kết nối");
    }
}

// Waits for Gemini's short goodbye after a voice stop ("tạm biệt", ...), then
// pauses. A timeout keeps the device from hanging if no reply arrives.
void processVoiceStop() {
    static uint32_t stopAt = 0;
    if (!gStopRequested.load() || gPaused.load()) {
        stopAt = 0;
        return;
    }
    if (stopAt == 0) {
        stopAt = millis();
    }
    const bool replyDone = gTurnComplete.load() &&
                           xStreamBufferIsEmpty(gPcmOut) == pdTRUE;
    if (replyDone || millis() - stopAt >= VOICE_STOP_TIMEOUT_MS) {
        stopAt = 0;
        pauseAssistant();
    }
}

void updateClockUi(uint8_t state) {
    const uint32_t sinceConversation =
        millis() - gLastConversationMs.load();
    const bool recentVoice =
        millis() - gLastVoiceMs.load() < UI_VOICE_STATUS_MS;

    if (state == CONV_LISTENING || state == CONV_PAUSED) {
        // The idle timeout wins over the local voice indicator. This makes the
        // face appear after two minutes even if room noise raises the RMS.
        if (sinceConversation >= UI_IDLE_TIMEOUT_MS) {
            gDisplay.ShowEyes();
        } else if (recentVoice && state == CONV_LISTENING) {
            gDisplay.ShowClock("Đang nghe");
        } else if (state == CONV_PAUSED) {
            gDisplay.ShowClock("Đã dừng");
        } else {
            gDisplay.ShowClock("Sẵn sàng");
        }
    } else if (state == CONV_SPEAKING) {
        gLastConversationMs.store(millis());
        gDisplay.ShowClock("Đang nói");
    } else if (state == CONV_CONNECTING) {
        if (sinceConversation >= UI_IDLE_TIMEOUT_MS) {
            gDisplay.ShowEyes();
        } else {
            gDisplay.ShowClock("Đang kết nối");
        }
    } else if (state == CONV_BOOT) {
        gDisplay.ShowClock("Khởi động");
    }
}

void triggerAlarmIfDue() {
    char label[64];
    const int64_t now = (int64_t)time(nullptr);
    if (!alarmTakeDue(now, label, sizeof(label))) {
        return;
    }

    if (radioIsPlaying()) {
        radioStop();
        gDisplay.SetRadio(false);
        gDisplay.SetPodcast(false);
    }

    if (!gPaused.load()) {
        pauseAssistant();
        delay(100);  // let the speaker task stop the Gemini stream
    }
    gPausedAtMs = millis();

    char text[96];
    snprintf(text, sizeof(text), "Báo thức\n%s", label);
    gDisplay.ShowText(text, 15000);
    audioOutPlayAlarm();
}

void fatal(const char* message) {
#if NET_DEBUG
    Serial.printf("[main] FATAL: %s\n", message);
#endif
    gDisplay.ShowText(message, 600000);
    for (;;) {
        delay(1000);
    }
}

uint64_t alarmWakeUsIfPending() {
    const int64_t nextAlarm = alarmNextEpoch();
    const int64_t now = (int64_t)time(nullptr);
    if (nextAlarm > now && now > (int64_t)NTP_VALID_EPOCH) {
        return (uint64_t)(nextAlarm - now) * 1000000ULL + 2000000ULL;
    }
    return 0;
}

// Shared deep-sleep path for both the pause timeout and the sleep-manager
// countdown.
bool enterDeepSleep(const char* message) {
    if (radioIsPlaying()) {
        radioStop();
        gDisplay.SetRadio(false);
        gDisplay.SetPodcast(false);
        delay(100);
    }
    if (!gPaused.load()) {
        pauseAssistant();
        delay(100);
    }

    gDisplay.ShowText(message, 1000);
    delay(300);
    gDisplay.SetPowerSaveMode(true);
    delay(50);
    if (!powerEnterDeepSleep(alarmWakeUsIfPending())) {
        gDisplay.SetPowerSaveMode(false);
        gDisplay.ShowText("Lỗi chế độ ngủ", 3000);
        return false;
    }
    return true;
}

}  // namespace

void setup() {
#if NET_DEBUG
    Serial.begin(115200);
    delay(500);
    Serial.printf("[main] setup start heap=%u psram=%u\n",
                  (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());
    Serial.flush();
#endif
    setCpuFrequencyMhz(CPU_FREQ_MHZ);
    delay(300);

    // The onboard WS2812 latches its last colour across reset; force it off.
    neopixelWrite(STATUS_LED_PIN, 0, 0, 0);
    gButton.begin();

    analogReadResolution(12);
    analogSetPinAttenuation(BATTERY_ADC_PIN, ADC_11db);

    gDisplay.Start();
    gDisplay.ShowText("Đang khởi động...", 5000);

    credentialsBegin();
#if NET_DEBUG
    Serial.printf("[main] credentials complete=%d ssid_len=%u key_len=%u\n",
                  credentialsComplete() ? 1 : 0,
                  (unsigned)credentialsWifiSsid().length(),
                  (unsigned)credentialsGeminiApiKey().length());
#endif
    if (credentialsConsumePortalRequest() || !credentialsComplete()) {
        runConfigPortal(gDisplay, gButton);
    }

    volumeBegin();
    sleepManagerBegin();

    if (ESP.getFreePsram() == 0) {
        fatal("Không có PSRAM");
    }
    if (!audioOutBegin()) {
        fatal("Lỗi loa");
    }
    if (!audioInBegin()) {
        fatal("Lỗi micro");
    }
    if (!appStateBegin()) {
        fatal("Lỗi bộ nhớ");
    }
#if NET_DEBUG
    Serial.printf("[main] appState ok heap=%u psram=%u\n",
                  (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());
#endif

    // Set the local timezone before any alarm rescheduling. SNTP starts here
    // too, but the timezone is applied immediately even without Wi-Fi.
    timeSyncBegin();
    alarmBegin();
    gDisplay.SetAlarmActive(alarmIsSet());
    // A timer wake from deep sleep should sound the alarm before Wi-Fi.
    triggerAlarmIfDue();

    if (!wifiBegin(20000)) {
#if NET_DEBUG
        Serial.println("[main] wifiBegin failed, opening portal");
#endif
        runConfigPortal(gDisplay, gButton);
    }
#if NET_DEBUG
    Serial.printf("[main] wifi ok heap=%u psram=%u\n",
                  (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());
#endif
    timeWaitSync(NTP_BOOT_WAIT_MS);
    // Fix weekly alarms after a clock/timezone change, then catch a due alarm
    // on a cold boot now that the clock is available.
    alarmResync();
    triggerAlarmIfDue();

    if (!geminiBegin()) {
        fatal("Lỗi Gemini");
    }
#if NET_DEBUG
    Serial.println("[main] geminiBegin ok");
#endif
    weatherBegin();

    speakerTaskStart();
    if (!radioBegin()) {
        fatal("Lỗi radio");
    }
    micTaskStart();
    netTaskStart();
#if NET_DEBUG
    Serial.printf("[main] tasks started heap=%u psram=%u\n",
                  (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());
#endif

    gDisplay.ShowText("Sẵn sàng", 2000);
}

void loop() {
    static uint32_t lastUi = 0;
    static uint32_t lastBattery = 0;
    static uint32_t lastWeather = 0;
    static uint32_t lastWifiSignal = 0;
    static uint32_t uiHoldUntil = 0;

    const Gp1Button::Event event = gButton.update();
    if (event == Gp1Button::SHORT) {
        if (screenAppDismiss()) {
            // Short press closes a voice-opened calendar/lunar screen.
        } else if (radioIsPlaying()) {
            radioStop();
            gDisplay.SetRadio(false);
            gDisplay.SetPodcast(false);
            gDisplay.ShowText("Đã tắt", 1500);
            uiHoldUntil = millis() + 1500;
        } else {
            toggleAssistantPause();
        }
    } else if (event == Gp1Button::LONG) {
        gDisplay.ShowText("Đang mở cài đặt...", 600000);
        credentialsRequestPortal();
        delay(1000);
        ESP.restart();
    }

    if (millis() - lastBattery >= BATTERY_ADC_INTERVAL_MS) {
        lastBattery = millis();
        bool valid = false;
        bool usbPlugged = false;
        const int percent = batteryReadPercent(valid, usbPlugged);
        gDisplay.SetBatteryLevel(percent, valid, usbPlugged);
    }

    if (millis() - lastWeather >= 5000) {
        lastWeather = millis();
        int temperature = 0;
        int humidity = 0;
        WeatherCondition condition = WeatherCondition::Cloudy;
        bool isDay = true;
        const bool valid = weatherGet(temperature, humidity, condition, isDay);
        gDisplay.SetWeather(temperature, humidity, condition, isDay, valid);
    }

    if (millis() - lastWifiSignal >= 2000) {
        lastWifiSignal = millis();
        // wifiSignalLevel() leaves level at 0 when disconnected, which draws
        // the wifi-0 "no connection" icon.
        int level = 0;
        wifiSignalLevel(level);
        gDisplay.SetWifiSignal(level);
    }

    wifiEnsure();

    static bool radioOpeningShown = false;
    const bool radioOpening = radioHasPending();
    if (radioOpening && !radioOpeningShown) {
        char text[96];
        snprintf(text, sizeof(text), "Đang mở\n%s",
                 radioPendingStationName());
        gDisplay.ShowText(text, 86400000);
        radioOpeningShown = true;
    } else if (!radioOpening) {
        radioOpeningShown = false;
    }
    const RadioEvent radioEvent = radioProcess();
    if (radioEvent == RadioEvent::STARTED) {
        if (radioIsPodcast()) {
            gDisplay.SetRadio(false);
            gDisplay.SetPodcast(true);
        } else {
            gDisplay.SetPodcast(false);
            gDisplay.SetRadio(true, radioStationShortName());
        }
    } else if (radioEvent == RadioEvent::FAILED) {
        gDisplay.SetRadio(false);
        gDisplay.SetPodcast(false);
        gDisplay.ShowText("Không mở được nội dung", 3000);
        uiHoldUntil = millis() + 3000;
    }


    if (!radioIsPlaying()) {
        processVoiceStop();
    }

    static uint32_t lastAlarmCheck = 0;
    if (millis() - lastAlarmCheck >= 1000) {
        lastAlarmCheck = millis();
        triggerAlarmIfDue();
        gDisplay.SetAlarmActive(alarmIsSet());
    }

    // Auto-pause: no conversation for two minutes means the user left. Stop
    // the session, turn Wi-Fi off, and fall back to the idle screen.
    const uint8_t state = gConv.load();
    if (!radioIsPlaying() && state != CONV_PAUSED && state != CONV_BOOT &&
        millis() - gLastConversationMs.load() >= UI_IDLE_TIMEOUT_MS) {
        pauseAssistant();
    }

    // Sleep-manager countdown overrides the normal pause timeout. It works
    // even while the radio is playing, like a music sleep timer.
    if (sleepTimerExpired()) {
        sleepTimerClear();
        if (!enterDeepSleep("Hết giờ nghỉ")) {
            gPausedAtMs = 0;
        }
    }

    // Deep sleep after a pause. GP1 wakes the board; a pending alarm also
    // schedules a timer wake. If the clock is not synced we stay awake rather
    // than risk missing a stored alarm. An armed sleep-manager timer takes
    // precedence over this inactivity rule.
    const bool alarmClockReady = !alarmIsSet() || timeIsSynced();
    if (SLEEP_AFTER_PAUSE_MS > 0 && !sleepTimerActive() &&
        !radioIsPlaying() && gPaused.load() && gPausedAtMs != 0 &&
        alarmClockReady &&
        millis() - gPausedAtMs >= SLEEP_AFTER_PAUSE_MS) {
        if (!enterDeepSleep("Đang ngủ...")) {
            gPausedAtMs = 0;
        }
    }

    if (millis() - lastUi >= 100) {
        lastUi = millis();
        if (!radioIsPlaying() && millis() >= uiHoldUntil &&
            !screenAppActive()) {
            updateClockUi(gConv.load());
        }
    }

    delay(5);
}
