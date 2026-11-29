#include "radio.h"

#include <Audio.h>

#include <esp_heap_caps.h>

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>

#include "app_state.h"
#include "audio_out.h"
#include "config.h"
#include "speaker_task.h"
#include "volume.h"

// ESP32-audioI2S 2.0.6 calls audio_info() unconditionally from
// Audio::showCodecParams() for AAC streams. With no definition the weak
// callback is null, so VOV1/VOV2/VOV3 jump to address 0 and reboot as soon as
// decoding starts. A no-op definition keeps the radio path safe. At higher
// debug levels it doubles as a useful codec log.
void audio_info(const char* info) {
#if CORE_DEBUG_LEVEL >= 4
    log_i("[audio] %s", info);
#else
    (void)info;
#endif
}

namespace {

enum Channel : int {
    CH_NONE = 0,
    CH_VOV_GT_HCM,
    CH_VOV_GT_HN,
    CH_VOV1,
    CH_VOV2,
    CH_VOV3,
    CH_VOH_FM9999,
};

enum State : uint8_t {
    STATE_IDLE = 0,
    STATE_CONNECTING,
    STATE_PLAYING,
};

// The str.vov.gov.vn HLS origins pace every segment download at real time, so
// the player can never build a buffer and any reconnect shows up as a break.
// These VOV CDN endpoints serve the same channels as 2-second TS segments that
// download immediately, letting the input buffer get well ahead of playback.
constexpr const char* kUrlVovGtHcm =
    "https://play.vovgiaothong.vn/live/gthcm/playlist.m3u8";
constexpr const char* kUrlVovGtHn =
    "https://play.vovgiaothong.vn/live/gthn/playlist.m3u8";
constexpr const char* kUrlVov1 =
    "https://audio-lss.vov.vn/live/vov1.m3u8";
constexpr const char* kUrlVov2 =
    "https://audio-lss.vov.vn/live/vov2.m3u8";
constexpr const char* kUrlVov3 =
    "https://audio-lss.vov.vn/live/vov3.m3u8";
// VOH FM 99.9 (Voice of Ho Chi Minh City). The CDN signs the master URL with
// a long-lived JWT; the child playlist and AAC segments are relative to it.
constexpr const char* kUrlVohFm9999 =
    "https://1011337676.vnns.net/-eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9."
    "eyJ1cmkiOiIvaHR2Yy9WT0gtRk05OS45LmFkbS50bXMvIiwiZXhwIjoxOTI0OTI1MjI4fQ."
    "zVLoKcCW3tFLySpEQHcYh11PHIxk2ZE1pj5P-GFIm1I-/htvc/VOH-FM99.9.adm.tms/"
    "playlist.m3u8";

// Old origin, paced at real time. Used only if the CDN endpoint cannot be
// reached, so a CDN outage still leaves the radio usable (with occasional
// breaks at segment boundaries).
constexpr const char* kFallbackVovGtHcm =
    "https://str.vov.gov.vn/vovlive/vovGTHCM.sdp_aac/playlist.m3u8";
constexpr const char* kFallbackVovGtHn =
    "https://str.vov.gov.vn/vovlive/vovGTHN.sdp_aac/playlist.m3u8";
constexpr const char* kFallbackVov1 =
    "https://str.vov.gov.vn/vovlive/vov1vov5Vietnamese.sdp_aac/playlist.m3u8";
constexpr const char* kFallbackVov2 =
    "https://str.vov.gov.vn/vovlive/vov2.sdp_aac/playlist.m3u8";
constexpr const char* kFallbackVov3 =
    "https://str.vov.gov.vn/vovlive/vov3.sdp_aac/playlist.m3u8";

std::atomic<uint8_t> sState(STATE_IDLE);
std::atomic<uint8_t> sEvent((uint8_t)RadioEvent::NONE);
std::atomic<bool> sStartRequested(false);
std::atomic<bool> sStopRequested(false);
std::atomic<int> sPending(-1);
std::atomic<int> sChannel(CH_NONE);
std::atomic<bool> sCurrentPodcast(false);
std::atomic<bool> sExternalPending(false);
std::atomic<uint32_t> sPodcastPositionSec(0);

// Single-writer command buffers: the podcast task writes these, then sets
// sExternalPending; the radio task reads them only after exchanging the flag.
char sPendingUrl[512] = {};
char sPendingLabel[64] = {};
float sPendingPreamp = 1.0f;
bool sPendingPodcast = false;
uint32_t sPendingStartSec = 0;

char sStartUrl[512] = {};
char sStartLabel[64] = {};
float sStartPreamp = 1.0f;
bool sStartPodcast = false;
uint32_t sStartSec = 0;
bool sSeekPending = false;
uint32_t sSeekStartMs = 0;

// Owned exclusively by radioTask after radioBegin(). The main task only
// observes the state/event atomics and never touches the Audio object or I2S1.
std::unique_ptr<Audio> sAudio;
TaskHandle_t sTask = nullptr;

const char* stationName(int channel) {
    switch (channel) {
        case CH_VOV_GT_HCM: return "VOV Giao Thông TP.HCM";
        case CH_VOV_GT_HN: return "VOV Giao Thông Hà Nội";
        case CH_VOV1: return "VOV1";
        case CH_VOV2: return "VOV2";
        case CH_VOV3: return "VOV3";
        case CH_VOH_FM9999: return "VOH FM 99.9";
        default: return "";
    }
}

const char* stationShortName(int channel) {
    switch (channel) {
        case CH_VOV_GT_HCM: return "VOVGT.SG";
        case CH_VOV_GT_HN: return "VOVGT.HN";
        case CH_VOV1: return "VOV1";
        case CH_VOV2: return "VOV2";
        case CH_VOV3: return "VOV3";
        case CH_VOH_FM9999: return "FM 99.9";
        default: return "Radio";
    }
}

const char* stationUrl(int channel) {
    switch (channel) {
        case CH_VOV_GT_HCM: return kUrlVovGtHcm;
        case CH_VOV_GT_HN: return kUrlVovGtHn;
        case CH_VOV1: return kUrlVov1;
        case CH_VOV2: return kUrlVov2;
        case CH_VOV3: return kUrlVov3;
        case CH_VOH_FM9999: return kUrlVohFm9999;
        default: return nullptr;
    }
}

const char* stationFallbackUrl(int channel) {
    switch (channel) {
        case CH_VOV_GT_HCM: return kFallbackVovGtHcm;
        case CH_VOV_GT_HN: return kFallbackVovGtHn;
        case CH_VOV1: return kFallbackVov1;
        case CH_VOV2: return kFallbackVov2;
        case CH_VOV3: return kFallbackVov3;
        default: return nullptr;
    }
}

float stationPreamp(int channel) {
    switch (channel) {
        case CH_VOV_GT_HCM: return RADIO_PREAMP_VOV_GT_HCM;
        case CH_VOV_GT_HN: return RADIO_PREAMP_VOV_GT_HN;
        case CH_VOV1: return RADIO_PREAMP_VOV1;
        case CH_VOV2: return RADIO_PREAMP_VOV2;
        case CH_VOV3: return RADIO_PREAMP_VOV3;
        case CH_VOH_FM9999: return RADIO_PREAMP_VOH_FM9999;
        default: return 1.0f;
    }
}

int parseChannel(const char* text) {
    if (text == nullptr) {
        return CH_NONE;
    }
    char norm[40];
    size_t n = 0;
    for (const char* p = text; *p != '\0' && n < sizeof(norm) - 1; ++p) {
        const unsigned char c = (unsigned char)*p;
        if (c == ' ' || c == '_' || c == '-' || c == '\t' || c == '.') {
            continue;
        }
        norm[n++] = (char)tolower(c);
    }
    norm[n] = '\0';

    if (strcmp(norm, "vovgiaothonghn") == 0 ||
        strcmp(norm, "giaothonghn") == 0 ||
        strcmp(norm, "vovgthn") == 0 ||
        strcmp(norm, "vovgiaothonghanoi") == 0 ||
        strcmp(norm, "hanoi") == 0) {
        return CH_VOV_GT_HN;
    }
    if (strcmp(norm, "vovgiaothonghcm") == 0 ||
        strcmp(norm, "giaothonghcm") == 0 ||
        strcmp(norm, "vovgthcm") == 0 ||
        strcmp(norm, "vovgiaothongtphcm") == 0 ||
        strcmp(norm, "hcm") == 0 || strcmp(norm, "tphcm") == 0) {
        return CH_VOV_GT_HCM;
    }
    if (strcmp(norm, "vovgiaothong") == 0 || strcmp(norm, "giaothong") == 0 ||
        strcmp(norm, "vovgt") == 0) {
        // VOV Giao Thông defaults to the Ho Chi Minh City feed.
        return CH_VOV_GT_HCM;
    }
    if (strcmp(norm, "vov1") == 0) return CH_VOV1;
    if (strcmp(norm, "vov2") == 0) return CH_VOV2;
    if (strcmp(norm, "vov3") == 0) return CH_VOV3;
    if (strcmp(norm, "vohfm999") == 0 || strcmp(norm, "vohfm999mhz") == 0 ||
        strcmp(norm, "vohfm") == 0 || strcmp(norm, "voh") == 0 ||
        strcmp(norm, "fm999") == 0 || strcmp(norm, "fm999mhz") == 0 ||
        strcmp(norm, "fm") == 0 || strcmp(norm, "999") == 0) {
        return CH_VOH_FM9999;
    }
    return CH_NONE;
}

// Runs on radioTask only.
void radioTeardown(bool failed, bool finished = false) {
    if (sAudio) {
        sAudio->stopSong();
        sAudio.reset();
    }

    // I2S1 is ours until audioOutBegin() restores the legacy speaker path.
    // Flush any stale Gemini PCM before the speaker task resumes.
    gFlushPlayback.store(true);
    audioOutBegin();
    speakerPathResume();

    gConv.store(CONV_CONNECTING);
    gPaused.store(false);
    gLastConversationMs.store(millis());

    sStopRequested.store(false);
    sStartRequested.store(false);
    sCurrentPodcast.store(false);
    sPodcastPositionSec.store(0);
    sSeekPending = false;
    if (finished) {
        sEvent.store((uint8_t)RadioEvent::FINISHED);
    } else {
        sEvent.store((uint8_t)(failed ? RadioEvent::FAILED : RadioEvent::NONE));
    }
    sState.store(STATE_IDLE);
}

// Runs on radioTask only. Returns true when the state machine should continue
// (success or a fully handled failure); false means the speaker path could not
// be suspended and the caller should report a start failure.
bool radioStartInTask() {
    if (sStartUrl[0] == '\0') {
        return false;
    }

    if (!speakerPathSuspend(3000)) {
        return false;
    }

    gFlushPlayback.store(true);
    audioOutEnd();

    sAudio = std::make_unique<Audio>(false, 3, (uint8_t)I2S_NUM_1);
    bool ok = (sAudio != nullptr);
    if (ok) {
        // Must run before connecttohost(), because the library allocates the
        // buffer on the first connection. Podcasts get a larger buffer than
        // live radio. Cap the request to the largest contiguous PSRAM block
        // and keep a reserve for TLS/decoder allocations; if PSRAM is too
        // fragmented the library falls back to its RAM buffer.
        size_t psramBuf =
            sStartPodcast ? PODCAST_INPUT_BUFFER_PSRAM : RADIO_INPUT_BUFFER_PSRAM;
        const int ramBuf =
            sStartPodcast ? PODCAST_INPUT_BUFFER_RAM : RADIO_INPUT_BUFFER_RAM;
        constexpr size_t kPsramReserve = 96 * 1024;
        const size_t largest =
            heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
        if (largest < psramBuf + kPsramReserve) {
            psramBuf = largest > kPsramReserve + 256 * 1024
                           ? largest - kPsramReserve
                           : 0;
        }
        sAudio->setBufsize(ramBuf, (int)psramBuf);
        ok = sAudio->setPinout(I2S_SPK_BCLK_PIN, I2S_SPK_LRC_PIN,
                               I2S_SPK_DIN_PIN);
    }
    if (ok) {
        sAudio->setVolume(volumeRadioLevel());
        sAudio->setSoftwareGain(sStartPreamp * OUTPUT_MASTER_GAIN);
        // Bound the network stalls so radioStop() can complete promptly.
        sAudio->setConnectionTimeout(3000, 4000);
        ok = sAudio->connecttohost(sStartUrl);
        // A station uses the CDN endpoint first; fall back to the original
        // origin if the CDN host or its redirect cannot be reached.
        if (!ok && sChannel.load() > CH_NONE && !sStopRequested.load()) {
            const char* fallback = stationFallbackUrl(sChannel.load());
            if (fallback != nullptr) {
                ok = sAudio->connecttohost(fallback);
            }
        }
    }

    if (!ok) {
        radioTeardown(true);
        return true;
    }
    if (sStopRequested.load()) {
        radioTeardown(false);
        return true;
    }

    sCurrentPodcast.store(sStartPodcast);
    sPodcastPositionSec.store(0);
    sSeekPending = sStartPodcast && sStartSec > 0;
    sSeekStartMs = millis();
    sState.store(STATE_PLAYING);
    sEvent.store((uint8_t)RadioEvent::STARTED);
    return true;
}

void radioTask(void*) {
    for (;;) {
        const uint8_t state = sState.load();

        if (state == STATE_IDLE) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        if (state == STATE_CONNECTING) {
            if (sStopRequested.load()) {
                sStartRequested.store(false);
                sStopRequested.store(false);
                sEvent.store((uint8_t)RadioEvent::NONE);
                sState.store(STATE_IDLE);
                continue;
            }
            if (!sStartRequested.exchange(false)) {
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }

            if (!radioStartInTask()) {
                sStopRequested.store(false);
                sEvent.store((uint8_t)RadioEvent::FAILED);
                sState.store(STATE_IDLE);
            }
            continue;
        }

        // STATE_PLAYING
        if (sStopRequested.load()) {
            radioTeardown(false);
            continue;
        }
        if (!sAudio) {
            radioTeardown(true);
            continue;
        }

        sAudio->loop();
        if (sSeekPending && sCurrentPodcast.load()) {
            // ESP32-audioI2S only supports seeking for MP3/WAV. Wait until the
            // duration is known so the requested second is not clamped to 0,
            // then give up after a few seconds if the format never reports it.
            const bool timeout = millis() - sSeekStartMs > 5000;
            if (sAudio->getAudioFileDuration() > 0 &&
                sAudio->getAudioCurrentTime() > 0) {
                if (sAudio->setAudioPlayPosition((uint16_t)sStartSec)) {
                    sPodcastPositionSec.store(sStartSec);
                }
                sSeekPending = false;
            } else if (timeout) {
                sSeekPending = false;
            }
        }
        static uint32_t lastPosMs = 0;
        const uint32_t nowMs = millis();
        if (sCurrentPodcast.load() && !sSeekPending &&
            nowMs - lastPosMs >= 1000) {
            lastPosMs = nowMs;
            sPodcastPositionSec.store(sAudio->getAudioCurrentTime());
        }
        if (!sStopRequested.load() && !sAudio->isRunning()) {
            // A podcast reaching EOF is a normal finish; a live stream that
            // stops is still reported as a failure.
            const bool podcast = sCurrentPodcast.load();
            radioTeardown(!podcast, podcast);
            continue;
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

}  // namespace

bool radioBegin() {
    if (sTask != nullptr) {
        return true;
    }
    return xTaskCreatePinnedToCore(radioTask, "radio", 16384, nullptr, 4, &sTask,
                                   0) == pdPASS;
}

bool radioSetFromTool(JsonVariantConst args, char* result, size_t resultLen) {
    const char* requested = args["channel"] | "";
    const int channel = parseChannel(requested);
    if (channel == CH_NONE) {
        snprintf(result, resultLen,
                 "Kênh không hợp lệ. Chọn vov_giao_thong, vov1, vov2, vov3 "
                 "hoặc voh_fm999.");
        return false;
    }

    const int pending = sPending.load();
    if (pending > CH_NONE) {
        snprintf(result, resultLen, "Đang mở đài %s.", stationName(pending));
        return true;
    }
    if (sState.load() != STATE_IDLE) {
        if (sCurrentPodcast.load()) {
            snprintf(result, resultLen, "Đang phát podcast.");
        } else {
            snprintf(result, resultLen, "Đài đang phát: %s.",
                     stationName(sChannel.load()));
        }
        return true;
    }

    sPending.store(channel);
    snprintf(result, resultLen, "Đang mở đài %s.", stationName(channel));
    return true;
}

bool radioPlayUrl(const char* url, const char* label, float preamp, bool podcast,
                  uint32_t startSec) {
    if (url == nullptr || url[0] == '\0' ||
        strlen(url) >= sizeof(sPendingUrl)) {
        return false;
    }

    if (sState.load() != STATE_IDLE) {
        radioStop();
    }
    if (sState.load() != STATE_IDLE) {
        return false;
    }

    strncpy(sPendingUrl, url, sizeof(sPendingUrl) - 1);
    sPendingUrl[sizeof(sPendingUrl) - 1] = '\0';
    const char* name = (label != nullptr && label[0] != '\0') ? label : "Podcast";
    strncpy(sPendingLabel, name, sizeof(sPendingLabel) - 1);
    sPendingLabel[sizeof(sPendingLabel) - 1] = '\0';
    sPendingPreamp = preamp;
    sPendingPodcast = podcast;
    sPendingStartSec = startSec;
    sExternalPending.store(true);
    return true;
}

RadioEvent radioProcess() {
    if (sState.load() == STATE_IDLE) {
        bool haveStart = false;
        if (sExternalPending.exchange(false)) {
            strncpy(sStartUrl, sPendingUrl, sizeof(sStartUrl) - 1);
            sStartUrl[sizeof(sStartUrl) - 1] = '\0';
            strncpy(sStartLabel, sPendingLabel, sizeof(sStartLabel) - 1);
            sStartLabel[sizeof(sStartLabel) - 1] = '\0';
            sStartPreamp = sPendingPreamp;
            sStartPodcast = sPendingPodcast;
            sStartSec = sPendingStartSec;
            sChannel.store(CH_NONE);
            sPending.store(-1);
            haveStart = true;
        } else {
            const int pending = sPending.exchange(-1);
            const char* url = stationUrl(pending);
            if (pending > CH_NONE && url != nullptr) {
                sChannel.store(pending);
                strncpy(sStartUrl, url, sizeof(sStartUrl) - 1);
                sStartUrl[sizeof(sStartUrl) - 1] = '\0';
                strncpy(sStartLabel, stationShortName(pending),
                        sizeof(sStartLabel) - 1);
                sStartLabel[sizeof(sStartLabel) - 1] = '\0';
                sStartPreamp = stationPreamp(pending);
                sStartPodcast = false;
                sStartSec = 0;
                haveStart = true;
            }
        }

        if (haveStart) {
            sEvent.store((uint8_t)RadioEvent::NONE);
            sStopRequested.store(false);
            sStartRequested.store(true);
            gPaused.store(false);
            gConv.store(CONV_RADIO);
            gFlushPlayback.store(true);
            gTurnComplete.store(true);
            gStopRequested.store(false);
            sState.store(STATE_CONNECTING);
        }
    }

    return (RadioEvent)sEvent.exchange((uint8_t)RadioEvent::NONE);
}

bool radioHasPending() {
    return sPending.load() > CH_NONE || sExternalPending.load() ||
           sState.load() == STATE_CONNECTING;
}

const char* radioPendingStationName() {
    if (sState.load() == STATE_CONNECTING) {
        return sStartLabel;
    }
    if (sExternalPending.load()) {
        return sPendingLabel;
    }
    return stationName(sPending.load());
}

bool radioIsPlaying() {
    return sState.load() != STATE_IDLE;
}

const char* radioStationName() {
    return stationName(sChannel.load());
}

const char* radioStationShortName() {
    return stationShortName(sChannel.load());
}

bool radioIsPodcast() {
    return sCurrentPodcast.load();
}

uint32_t radioPodcastPositionSeconds() {
    return sPodcastPositionSec.load();
}

void radioStop() {
    sPending.store(-1);
    sExternalPending.store(false);
    if (sState.load() == STATE_IDLE) {
        sStopRequested.store(false);
        sEvent.store((uint8_t)RadioEvent::NONE);
        return;
    }

    sStopRequested.store(true);
    const uint32_t start = millis();
    while (sState.load() != STATE_IDLE && millis() - start < 8000) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    // Do not clear sStopRequested on timeout: the radio task still needs to
    // complete the teardown when the blocking network call returns.
    if (sState.load() == STATE_IDLE) {
        sEvent.store((uint8_t)RadioEvent::NONE);
    }
}
