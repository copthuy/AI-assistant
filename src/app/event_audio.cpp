#include "event_audio.h"

#include <SPIFFS.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <esp_heap_caps.h>

#include "audio_out.h"
#include "config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace {

constexpr uint32_t kMagic = 0x31524D52;  // "RMR1" little-endian
constexpr uint16_t kChannels = 1;
constexpr size_t kMaxSamples = (size_t)EVENT_CLIP_SECONDS * EVENT_CLIP_RATE;
constexpr size_t kMinSamples = EVENT_CLIP_RATE / 2;  // 0.5 s

struct ClipHeader {
    uint32_t magic;
    uint16_t rate;
    uint16_t channels;
    uint32_t samples;
};

SemaphoreHandle_t sFileMutex = nullptr;
SemaphoreHandle_t sSaveSem = nullptr;
TaskHandle_t sSaveTask = nullptr;

int16_t* sCap = nullptr;    // PSRAM, kMaxSamples
std::atomic<bool> sArmed(false);
std::atomic<bool> sSaving(false);
uint8_t sCaptureId = 0;
size_t sSamples = 0;
size_t sHalfCount = 0;
int32_t sHalfSum = 0;       // one 24 kHz pair goes into one 12 kHz sample
uint8_t sByteCarry = 0;
bool sHaveByte = false;

uint8_t sSaveId = 0;
size_t sSaveSamples = 0;

void pathFor(uint8_t id, char* out, size_t len) {
    snprintf(out, len, "/evt%u.pcm", (unsigned)id);
}

bool writeClip(uint8_t id, const int16_t* samples, size_t count) {
    if (sFileMutex == nullptr || samples == nullptr || count == 0) {
        return false;
    }
    char path[24];
    pathFor(id, path, sizeof(path));

    ClipHeader hdr = {};
    hdr.magic = kMagic;
    hdr.rate = EVENT_CLIP_RATE;
    hdr.channels = kChannels;
    hdr.samples = (uint32_t)count;

    xSemaphoreTake(sFileMutex, portMAX_DELAY);
    File f = SPIFFS.open(path, FILE_WRITE);
    bool ok = false;
    if (f) {
        const size_t wroteHeader = f.write((const uint8_t*)&hdr, sizeof(hdr));
        const size_t wrotePcm =
            f.write((const uint8_t*)samples, count * sizeof(int16_t));
        ok = wroteHeader == sizeof(hdr) && wrotePcm == count * sizeof(int16_t);
        f.close();
    }
    xSemaphoreGive(sFileMutex);
    return ok;
}

bool readHeader(uint8_t id, ClipHeader& hdr) {
    if (sFileMutex == nullptr) {
        return false;
    }
    char path[24];
    pathFor(id, path, sizeof(path));

    xSemaphoreTake(sFileMutex, portMAX_DELAY);
    File f = SPIFFS.open(path, FILE_READ);
    bool ok = false;
    if (f && f.size() >= sizeof(hdr)) {
        ok = f.read((uint8_t*)&hdr, sizeof(hdr)) == sizeof(hdr);
    }
    if (f) {
        f.close();
    }
    xSemaphoreGive(sFileMutex);
    return ok && hdr.magic == kMagic && hdr.rate == EVENT_CLIP_RATE &&
           hdr.channels == kChannels && hdr.samples > 0;
}

void saveTask(void*) {
    for (;;) {
        if (xSemaphoreTake(sSaveSem, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (sSaveSamples > 0) {
            const bool ok = writeClip(sSaveId, sCap, sSaveSamples);
#if NET_DEBUG
            Serial.printf("[event] clip #%u %s (%u samples)\n",
                          (unsigned)sSaveId, ok ? "saved" : "FAILED",
                          (unsigned)sSaveSamples);
#endif
            (void)ok;
        }
        sSaveSamples = 0;
        sSaving.store(false);
    }
}

}  // namespace

bool eventAudioBegin() {
    if (sFileMutex != nullptr) {
        return true;
    }
    if (!SPIFFS.begin(true)) {
#if NET_DEBUG
        Serial.println("[event] SPIFFS mount failed");
#endif
        return false;
    }
    sFileMutex = xSemaphoreCreateMutex();
    sSaveSem = xSemaphoreCreateBinary();
    sCap = (int16_t*)heap_caps_malloc(kMaxSamples * sizeof(int16_t),
                                      MALLOC_CAP_SPIRAM);
    if (sFileMutex == nullptr || sSaveSem == nullptr || sCap == nullptr) {
#if NET_DEBUG
        Serial.println("[event] clip buffer unavailable");
#endif
        return false;
    }
    xTaskCreatePinnedToCore(saveTask, "evtaudio", 6144, nullptr, 1, &sSaveTask,
                            0);
    return true;
}

bool eventAudioArm(uint8_t eventId) {
    if (sCap == nullptr || sFileMutex == nullptr || sSaveSem == nullptr ||
        sSaving.load()) {
        return false;
    }
    sCaptureId = eventId;
    sSamples = 0;
    sHalfCount = 0;
    sHalfSum = 0;
    sHaveByte = false;
    sArmed.store(true);
    return true;
}

void eventAudioCapture(const uint8_t* pcm, size_t bytes) {
    if (!sArmed.load() || sCap == nullptr || pcm == nullptr) {
        return;
    }
    if (sSamples >= kMaxSamples) {
        return;
    }

    for (size_t i = 0; i < bytes; ++i) {
        if (!sHaveByte) {
            sByteCarry = pcm[i];
            sHaveByte = true;
            continue;
        }
        const uint8_t lo = sByteCarry;
        const uint8_t hi = pcm[i];
        sHaveByte = false;

        const int16_t sample = (int16_t)((uint16_t)lo | ((uint16_t)hi << 8));
        sHalfSum += sample;
        if (++sHalfCount < 2) {
            continue;
        }

        const int16_t down = (int16_t)(sHalfSum / 2);
        sHalfSum = 0;
        sHalfCount = 0;
        if (sSamples < kMaxSamples) {
            sCap[sSamples++] = down;
        }
    }
}

bool eventAudioIsBusy() {
    return sArmed.load() || sSaving.load();
}

void eventAudioFinish(bool success) {
    if (!sArmed.exchange(false)) {
        return;
    }
    if (!success || sSamples < kMinSamples || sSaving.load() ||
        sSaveSem == nullptr) {
        sSamples = 0;
        return;
    }
    sSaveId = sCaptureId;
    sSaveSamples = sSamples;
    sSaving.store(true);
    sSamples = 0;
    xSemaphoreGive(sSaveSem);
}

bool eventAudioHasClip(uint8_t eventId) {
    ClipHeader hdr = {};
    return readHeader(eventId, hdr);
}

void eventAudioDelete(uint8_t eventId) {
    if (sFileMutex == nullptr) {
        return;
    }
    char path[24];
    pathFor(eventId, path, sizeof(path));
    xSemaphoreTake(sFileMutex, portMAX_DELAY);
    SPIFFS.remove(path);
    xSemaphoreGive(sFileMutex);
}

bool eventAudioPlay(uint8_t eventId) {
    ClipHeader hdr = {};
    if (!readHeader(eventId, hdr)) {
        return false;
    }
    if (hdr.samples > kMaxSamples) {
        return false;
    }

    char path[24];
    pathFor(eventId, path, sizeof(path));

    xSemaphoreTake(sFileMutex, portMAX_DELAY);
    File f = SPIFFS.open(path, FILE_READ);
    if (!f) {
        xSemaphoreGive(sFileMutex);
        return false;
    }
    const bool headerOk = f.read((uint8_t*)&hdr, sizeof(hdr)) == sizeof(hdr);
    if (!headerOk) {
        f.close();
        xSemaphoreGive(sFileMutex);
        return false;
    }

    int16_t src[256];
    int16_t up[512];
    size_t remaining = hdr.samples;
    bool ok = true;

    while (remaining > 0) {
        size_t n = remaining < (sizeof(src) / sizeof(src[0]))
                       ? remaining
                       : (sizeof(src) / sizeof(src[0]));
        const size_t got = f.read((uint8_t*)src, n * sizeof(int16_t));
        if (got == 0) {
            ok = false;
            break;
        }
        const size_t count = got / sizeof(int16_t);
        for (size_t i = 0; i < count; ++i) {
            up[i * 2] = src[i];
            up[i * 2 + 1] = src[i];
        }
        if (audioOutWriteMono(up, count * 2, 1000) < count * 2) {
            ok = false;
            break;
        }
        remaining -= count;
    }

    f.close();
    xSemaphoreGive(sFileMutex);
    return ok;
}
