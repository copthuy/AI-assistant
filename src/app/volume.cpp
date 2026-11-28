#include "volume.h"

#include <Preferences.h>
#include <atomic>
#include <cstdio>

#include "audio_out.h"
#include "config.h"

namespace {

constexpr const char* kNamespace = "volume";
constexpr const char* kKeyPercent = "percent";

std::atomic<uint8_t> sPercent(VOLUME_DEFAULT_PERCENT);

float gainForPercent(uint8_t percent) {
    if (percent == 0) {
        return 0.0f;
    }
    // 80 % is unity gain; 100 % adds about 2 dB. OUTPUT_MASTER_GAIN adds a
    // further +5 dB; the PCM clamp prevents overflow but loud clips may
    // distort, so this is intentionally a config knob.
    return ((float)percent / (float)VOLUME_DEFAULT_PERCENT) *
           OUTPUT_MASTER_GAIN;
}

uint8_t radioLevelForPercent(uint8_t percent) {
    if (percent == 0) {
        return 0;
    }
    // The library's 0..21 scale tops out at the normal 80 % setting, which
    // makes the radio as loud as the hardware allows by default.
    const uint8_t level =
        (uint8_t)(((uint16_t)percent * VOLUME_RADIO_MAX_LEVEL +
                   VOLUME_DEFAULT_PERCENT - 1) /
                  VOLUME_DEFAULT_PERCENT);
    return level > VOLUME_RADIO_MAX_LEVEL ? VOLUME_RADIO_MAX_LEVEL : level;
}

void apply() {
    const uint8_t percent = sPercent.load();
    audioOutSetGain(gainForPercent(percent));
}

void save() {
    Preferences prefs;
    if (prefs.begin(kNamespace, false)) {
        prefs.putUChar(kKeyPercent, sPercent.load());
        prefs.end();
    }
}

}  // namespace

void volumeBegin() {
    Preferences prefs;
    uint8_t percent = VOLUME_DEFAULT_PERCENT;
    if (prefs.begin(kNamespace, true)) {
        percent = prefs.getUChar(kKeyPercent, VOLUME_DEFAULT_PERCENT);
        prefs.end();
    }
    if (percent > VOLUME_MAX_PERCENT) {
        percent = VOLUME_MAX_PERCENT;
    }
    sPercent.store(percent);
    apply();
}

uint8_t volumePercent() {
    return sPercent.load();
}

void volumeSetPercent(int percent) {
    if (percent < 0) {
        percent = 0;
    }
    if (percent > VOLUME_MAX_PERCENT) {
        percent = VOLUME_MAX_PERCENT;
    }
    sPercent.store((uint8_t)percent);
    apply();
    save();
}

bool volumeSetFromTool(JsonVariantConst args, char* result, size_t resultLen) {
    const int absolute = args["percent"] | -1;
    const int change = args["change_percent"] | 0;

    int target = (int)sPercent.load();
    if (absolute >= 0) {
        target = absolute;
    } else if (change != 0) {
        target += change;
    } else {
        snprintf(result, resultLen,
                 "Thiếu percent hoặc change_percent. Âm lượng hiện tại %u%%.",
                 (unsigned)sPercent.load());
        return false;
    }

    volumeSetPercent(target);
    snprintf(result, resultLen, "Đã đặt âm lượng %u%%.",
             (unsigned)sPercent.load());
    return true;
}

bool volumeDescribe(char* result, size_t resultLen) {
    snprintf(result, resultLen, "Âm lượng hiện tại %u%%.",
             (unsigned)sPercent.load());
    return true;
}

float volumeAudioGain() {
    return gainForPercent(sPercent.load());
}

uint8_t volumeRadioLevel() {
    return radioLevelForPercent(sPercent.load());
}
