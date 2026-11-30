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
#include "clock_settings.h"
#include "config.h"
#include "countdown.h"
#include "credentials.h"
#include "event_audio.h"
#include "event_reminder.h"
#include "gemini_live.h"
#include "gemini_settings.h"
#include "mic_task.h"
#include "net_task.h"
#include "podcast.h"
#include "portal_ui.h"
#include "power.h"
#include "radio.h"
#include "roboeyes_display.h"
#include "screen_app.h"
#include "sleep_manager.h"
#include "speaker_task.h"
#include "status_led.h"
#include "volume.h"
#include "weather.h"
#include "wifi_mgr.h"

RoboEyesDisplay gDisplay;

namespace {

Gp1Button gButton;
uint32_t gPausedAtMs = 0;
uint32_t gUiHoldUntil = 0;
bool gIdleEyes = false;

bool enterDeepSleep(const char* message);

void pauseAssistant() {
    gPausedAtMs = millis();
    gPaused.store(true);
    gFlushPlayback.store(true);
    gTurnComplete.store(true);
    gStopRequested.store(false);
    gConv.store(CONV_PAUSED);
    gDisplay.ShowClock("Đã dừng");
}

int countdownLinkState() {
    if (!countdownIsPaused()) {
        return 0;
    }
    const uint8_t state = gConv.load();
    if (state == CONV_CONNECTING) {
        return 1;
    }
    if (state == CONV_LISTENING) {
        return 2;
    }
    return 0;
}

// Reopens the microphone. The Gemini/WebSocket session is already warm, so
// this is instant unless the background reconnect happens to be in flight.
void resumeAssistant() {
    gPausedAtMs = 0;
    gPaused.store(false);
    gMicMuted.store(false);
    gFlushPlayback.store(true);
    gLastConversationMs.store(millis());
    gLastVoiceMs.store(millis());
    if (geminiIsConnected()) {
        gConv.store(CONV_LISTENING);
        gDisplay.ShowClock("Sẵn sàng");
    } else {
        gConv.store(CONV_CONNECTING);
        gDisplay.ShowClock("Đang kết nối");
    }
}

void toggleAssistantPause() {
    if (!gPaused.load()) {
        pauseAssistant();
    } else {
        resumeAssistant();
    }
}

// Stop Internet radio/podcast and clear both status indicators. The caller
// decides what to show next.
void stopRadioWithUi() {
    if (radioIsPlaying()) {
        if (radioIsPodcast()) {
            podcastSaveProgress(radioPodcastPositionSeconds());
        }
        radioStop();
    }
    gDisplay.SetRadio(false);
    gDisplay.SetPodcast(false);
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

    // RoboEyes is the idle/rest screen. Turn the LED off on the transition,
    // not on every loop, so the user can still switch it back on by voice
    // while the eyes are showing.
    const bool eyesNow =
        (state == CONV_LISTENING || state == CONV_PAUSED ||
         state == CONV_CONNECTING) &&
        sinceConversation >= UI_IDLE_TIMEOUT_MS;
    if (eyesNow) {
        if (!gIdleEyes) {
            gIdleEyes = true;
            statusLedSet(false);
        }
        gDisplay.ShowEyes();
        return;
    }
    gIdleEyes = false;

    if (state == CONV_LISTENING || state == CONV_PAUSED) {
        // The idle timeout wins over the local voice indicator. This makes the
        // face appear after two minutes even if room noise raises the RMS.
        if (recentVoice && state == CONV_LISTENING) {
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
        gDisplay.ShowClock("Đang kết nối");
    } else if (state == CONV_BOOT) {
        gDisplay.ShowClock("Khởi động");
    }
}

void triggerEventReminderIfDue() {
    // Remember whether this boot was a timer wake for a reminder. If the timer
    // was for something else (or no reminder is due right now), later
    // reminders in this same awake session must not send the device to sleep.
    static bool bootWakeChecked = false;
    static bool wakeForEvent = false;
    if (!bootWakeChecked) {
        bootWakeChecked = true;
        wakeForEvent =
            esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER;
    }

    // Let the assistant finish speaking and let the confirmation clip finish
    // saving before interrupting for a reminder.
    if (eventAudioIsBusy() || gConv.load() == CONV_SPEAKING) {
        return;
    }
    char title[EVENT_TITLE_BYTES];
    uint8_t id = 0;
    bool atEvent = false;
    if (!eventReminderTakeDue((int64_t)time(nullptr), title, sizeof(title), &id,
                              &atEvent)) {
        wakeForEvent = false;
        return;
    }

    stopRadioWithUi();

    // Keep the Gemini session and gConv intact. Only mute the mic and lend
    // I2S1 to the reminder for a few seconds; gConv must not be changed here or
    // the mic can stay off after the reminder.
    const bool micWasMuted = gMicMuted.load();
    gMicMuted.store(true);

    char text[96];
    if (atEvent) {
        snprintf(text, sizeof(text), "Sự kiện bắt đầu\n%s", title);
    } else {
        snprintf(text, sizeof(text), "Nhắc nhở\n%s", title);
    }
    gDisplay.ShowText(text, 15000);
    gUiHoldUntil = millis() + 15000;

    // Drop any stale Gemini PCM before taking over I2S1.
    gFlushPlayback.store(true);
    const bool suspended = speakerPathSuspend(1000);
    audioOutPlayChime();
    eventAudioPlay(id);
    if (suspended) {
        speakerPathResume();
    }
    gMicMuted.store(micWasMuted);

    gLastVoiceMs.store(millis());
    gLastConversationMs.store(millis());

    if (atEvent) {
        eventReminderComplete(id);
    }

    // A timer wake that rang a reminder returns to deep sleep once it has
    // finished, just like a wake-up alarm. The next event/reminder is
    // scheduled as the next timer wake.
    if (wakeForEvent) {
        wakeForEvent = false;
        delay(1000);
        enterDeepSleep("Đang ngủ...");
        return;
    }
}

void triggerAlarmIfDue() {
    // Remember whether this boot was a timer wake for an alarm. If the timer
    // was for something else (or no alarm is due right now), later alarms in
    // this same awake session must not send the device back to sleep.
    static bool bootWakeChecked = false;
    static bool wakeForAlarm = false;
    if (!bootWakeChecked) {
        bootWakeChecked = true;
        wakeForAlarm =
            esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER;
    }

    char label[64];
    const int64_t now = (int64_t)time(nullptr);
    if (!alarmTakeDue(now, label, sizeof(label))) {
        wakeForAlarm = false;
        return;
    }
    // No idOut needed: repeating alarms are rescheduled inside alarmTakeDue(),
    // and one-shot alarms delete themselves. Event reminders do need the id to
    // delete the saved confirmation clip.

    stopRadioWithUi();

    // Keep an active Gemini session alive after the alarm, just like an event
    // reminder. A paused device stays paused.
    const bool micWasMuted = gMicMuted.load();
    gMicMuted.store(true);
    gFlushPlayback.store(true);
    if (!gPaused.load()) {
        // End any in-flight reply; the speaker task will return to LISTENING
        // once the alarm has played and the stream is drained.
        gTurnComplete.store(true);
    }

    char text[96];
    snprintf(text, sizeof(text), "Báo thức\n%s", label);
    gDisplay.ShowText(text, 15000);
    gUiHoldUntil = millis() + 15000;

    const bool suspended = speakerPathSuspend(1000);
    audioOutPlayAlarm();
    if (suspended) {
        speakerPathResume();
    }
    gMicMuted.store(micWasMuted);

    gLastVoiceMs.store(millis());
    gLastConversationMs.store(millis());

    // A timer wake that rang an alarm is a wake-up alarm, so return to deep
    // sleep once it has finished. The display stays on the alarm text for a
    // moment before the board powers down.
    if (wakeForAlarm) {
        wakeForAlarm = false;
        delay(1000);
        enterDeepSleep("Đang ngủ...");
        return;
    }

    if (gPaused.load()) {
        gPausedAtMs = millis();
    }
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

uint64_t nextWakeUsIfPending() {
    int64_t next = alarmNextEpoch();
    const int64_t nextEvent = eventReminderNextEpoch();
    if (nextEvent > 0 && (next == 0 || nextEvent < next)) {
        next = nextEvent;
    }
    const int64_t now = (int64_t)time(nullptr);
    if (now > (int64_t)NTP_VALID_EPOCH) {
        if (next > now) {
            return (uint64_t)(next - now) * 1000000ULL + 2000000ULL;
        }
        if (next > 0) {
            // A ring is already due but was not handled (for example the
            // assistant was speaking). Sleep only briefly, then try again.
            return 5ULL * 1000000ULL;
        }
    }
    return 0;
}

// Shared deep-sleep path for both the pause timeout and the sleep-manager
// countdown.
bool enterDeepSleep(const char* message) {
    if (radioIsPlaying()) {
        stopRadioWithUi();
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
    if (!powerEnterDeepSleep(nextWakeUsIfPending())) {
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
    statusLedSet(false);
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
    clockSettingsBegin();
    gDisplay.SetClock24Hour(clockIs24Hour());
    geminiSettingsBegin();
    podcastBegin();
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
    eventReminderBegin();
#if NET_DEBUG
    Serial.printf("[main] alarms=%d events=%d\n", alarmCount(),
                  eventReminderCount());
#endif
    countdownBegin();
    gDisplay.SetAlarmActive(alarmIsSet());
    gDisplay.SetEventActive(eventReminderIsSet());
    // A timer wake from deep sleep should sound the reminder before Wi-Fi.
    triggerAlarmIfDue();
    triggerEventReminderIfDue();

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
    // Mount SPIFFS/search for clips after the net task has started connecting.
    // The first mount may format the partition, which must not delay Gemini.
    eventAudioBegin();
    eventReminderCleanupOrphanClips();
    // A countdown/event timer that woke the board is handled now that clips
    // can be played; the loop will also catch anything due later.
    triggerEventReminderIfDue();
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


    const Gp1Button::Event event = gButton.update();
    if (event == Gp1Button::SHORT) {
        if (countdownIsActive()) {
            countdownClearPausePending();
            if (countdownIsPaused()) {
                countdownResume();
                pauseAssistant();  // mute while the countdown runs
            } else {
                countdownPause();
                resumeAssistant();  // warm session: unmute instantly
            }
            gDisplay.SetCountdown(countdownRemainingSeconds(),
                                  countdownIsPaused(),
                                  countdownLinkState());
        } else if (screenAppDismiss()) {
            // Short press closes a voice-opened calendar/lunar screen.
        } else if (radioIsPlaying()) {
            stopRadioWithUi();
            gDisplay.ShowText("Đã tắt", 1500);
            gUiHoldUntil = millis() + 1500;
        } else {
            toggleAssistantPause();
        }
    } else if (event == Gp1Button::LONG) {
        gDisplay.ShowText("Đang mở cài đặt...", 600000);
        credentialsRequestPortal();
        delay(1000);
        ESP.restart();
    }

    countdownPoll();

    // Let Gemini finish the confirmation turn, then pause the assistant so
    // the countdown runs with Wi-Fi off. Require a new turnComplete so we do
    // not pause before the model has even started speaking.
    static bool countdownPauseArmed = false;
    static uint32_t countdownPauseTurn = 0;
    if (countdownPausePending()) {
        if (!countdownPauseArmed) {
            countdownPauseArmed = true;
            countdownPauseTurn = gTurnCount.load();
        }
        const uint32_t pendingMs =
            millis() - countdownPausePendingSinceMs();
        const bool turnDone =
            gTurnCount.load() != countdownPauseTurn &&
            gConv.load() == CONV_LISTENING;
        if ((turnDone && pendingMs >= 1000) || pendingMs >= 10000) {
            stopRadioWithUi();
            pauseAssistant();
            countdownClearPausePending();
            gDisplay.SetCountdown(countdownRemainingSeconds(),
                                  countdownIsPaused(),
                                  countdownLinkState());
            countdownPauseArmed = false;
        }
    } else {
        countdownPauseArmed = false;
    }

    // A Gemini model change needs a fresh WebSocket session. Let the old
    // model finish the confirmation reply, then ask the net task to reconnect
    // with the new model.
    static bool modelChangeArmed = false;
    static uint32_t modelChangeTurn = 0;
    if (geminiVersionChangePending()) {
        if (!modelChangeArmed) {
            modelChangeArmed = true;
            modelChangeTurn = gTurnCount.load();
        }
        const uint32_t pendingMs =
            millis() - geminiVersionChangePendingSinceMs();
        const bool turnDone =
            gTurnCount.load() != modelChangeTurn &&
            gConv.load() == CONV_LISTENING &&
            xStreamBufferIsEmpty(gPcmOut) == pdTRUE;
        if (((turnDone || radioIsPlaying() || gPaused.load()) &&
             pendingMs >= 1000) ||
            pendingMs >= 15000) {
            geminiVersionChangeClear();
            modelChangeArmed = false;
            geminiRequestReconnect();
        }
    } else {
        modelChangeArmed = false;
    }

    const bool countdownCompleted = countdownTakeCompleted();
    static bool countdownWasActive = false;
    const bool countdownActive = countdownIsActive();

    if (countdownCompleted) {
        stopRadioWithUi();
        audioOutPlayCountdownEnd();
        gDisplay.ClearCountdown();
        // The chime has finished: unmute and return to the clock. The Gemini
        // session was kept warm during the countdown, so this is instant.
        resumeAssistant();
    }

    if (countdownWasActive && !countdownActive) {
        // Canceled from voice while paused.
        gDisplay.ClearCountdown();
    }
    countdownWasActive = countdownActive;

    static uint32_t lastCountdownUi = 0;
    if (countdownActive && !radioIsPlaying() &&
        millis() - lastCountdownUi >= 200) {
        lastCountdownUi = millis();
        if (millis() >= gUiHoldUntil) {
            gDisplay.SetCountdown(countdownRemainingSeconds(),
                                  countdownIsPaused(),
                                  countdownLinkState());
        }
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
        // Radio owns the screen now; do not let an old reminder hold mask it.
        gUiHoldUntil = 0;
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
        gUiHoldUntil = millis() + 3000;
    } else if (radioEvent == RadioEvent::FINISHED) {
        // Podcast reached EOF: stop cleanly, clear the podcast icon and return
        // to the clock instead of showing the generic playback error.
        podcastMarkFinished();
        gDisplay.SetRadio(false);
        gDisplay.SetPodcast(false);
        gDisplay.ShowText("Đã hết podcast", 2000);
        gUiHoldUntil = millis() + 2000;
    }

    // Persist the podcast position periodically so a power loss or deep sleep
    // still lets the user resume the episode later.
    static uint32_t lastPodcastSaveMs = 0;
    if (radioIsPodcast() &&
        millis() - lastPodcastSaveMs >= PODCAST_SAVE_INTERVAL_MS) {
        lastPodcastSaveMs = millis();
        podcastSaveProgress(radioPodcastPositionSeconds());
    }


    // Voice deep sleep: let Gemini finish the short confirmation reply, then
    // enter deep sleep. Require a new turnComplete so we do not sleep before
    // the model has spoken; fall back to a timeout.
    static bool sleepNowArmed = false;
    static uint32_t sleepNowTurn = 0;
    if (sleepNowPending()) {
        if (!sleepNowArmed) {
            sleepNowArmed = true;
            sleepNowTurn = gTurnCount.load();
        }
        const uint32_t pendingMs = millis() - sleepNowPendingSinceMs();
        const bool turnDone =
            gTurnCount.load() != sleepNowTurn &&
            gConv.load() == CONV_LISTENING &&
            xStreamBufferIsEmpty(gPcmOut) == pdTRUE;
        if (((turnDone || radioIsPlaying()) && pendingMs >= 1000) ||
            pendingMs >= 10000) {
            sleepNowClear();
            sleepNowArmed = false;
            gStopRequested.store(false);
            if (!enterDeepSleep("Đang ngủ...")) {
                gPausedAtMs = 0;
            }
        }
    } else {
        sleepNowArmed = false;
    }

    // A pending voice sleep takes over the stop handling so "tắt máy"/"đi ngủ"
    // does not pause the assistant first.
    if (!radioIsPlaying() && !sleepNowPending()) {
        processVoiceStop();
    }

    static bool clock24 = false;
    const bool clock24Now = clockIs24Hour();
    if (clock24Now != clock24) {
        clock24 = clock24Now;
        gDisplay.SetClock24Hour(clock24Now);
    }

    static bool timeResynced = false;
    if (!timeResynced && timeIsSynced()) {
        timeResynced = true;
        // NTP may land after boot; fix weekly alarm epochs once it does.
        alarmResync();
    }

    static uint32_t lastAlarmCheck = 0;
    if (millis() - lastAlarmCheck >= 1000) {
        lastAlarmCheck = millis();
        triggerAlarmIfDue();
        triggerEventReminderIfDue();
        gDisplay.SetAlarmActive(alarmIsSet());
    gDisplay.SetEventActive(eventReminderIsSet());
    }

    // While the podcast list is scrolling, the user may be reading silently.
    // Keep the session alive so the list is not replaced by the clock before
    // they choose an episode.
    if (screenPodcastListActive()) {
        gLastConversationMs.store(millis());
    }

    // Auto-pause: no conversation for two minutes means the user left. Stop
    // the session, turn Wi-Fi off, and fall back to the idle screen.
    const uint8_t state = gConv.load();
    if (!radioIsPlaying() && !countdownIsActive() && state != CONV_PAUSED &&
        state != CONV_BOOT &&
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
    const bool alarmClockReady =
        (!alarmIsSet() && !eventReminderIsSet()) || timeIsSynced();
    if (SLEEP_AFTER_PAUSE_MS > 0 && !sleepTimerActive() &&
        !radioIsPlaying() && !countdownIsActive() && gPaused.load() &&
        gPausedAtMs != 0 && alarmClockReady &&
        millis() - gPausedAtMs >= SLEEP_AFTER_PAUSE_MS) {
        if (!enterDeepSleep("Đang ngủ...")) {
            gPausedAtMs = 0;
        }
    }

    if (millis() - lastUi >= 100) {
        lastUi = millis();
        if (!radioIsPlaying() && millis() >= gUiHoldUntil &&
            !screenAppActive()) {
            updateClockUi(gConv.load());
        }
    }

    delay(5);
}
