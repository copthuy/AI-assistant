#include "speaker_task.h"

#include <Arduino.h>

#include "freertos/task.h"
#include <esp_heap_caps.h>

#include <atomic>

#include "app_state.h"
#include "audio_out.h"
#include "config.h"

namespace {

constexpr size_t kChunkSamples = 512;

std::atomic<bool> sSuspendRequested(false);
std::atomic<bool> sSuspended(false);

// Drain instead of xStreamBufferReset(): reset must not race with the network
// task's xStreamBufferSend(). Receive is safe to call concurrently with send.
void drainPcmOut() {
    uint8_t sink[128];
    while (xStreamBufferReceive(gPcmOut, sink, sizeof(sink), 0) > 0) {
    }
}

void endTurnIfDone() {
    if (gConv.load() != CONV_SPEAKING || !gTurnComplete.load()) {
        return;
    }
    if (xStreamBufferIsEmpty(gPcmOut) != pdTRUE) {
        return;
    }

    // A voice stop waits until Gemini's reply has finished playing, then
    // pauses instead of reopening the microphone.
    if (gStopRequested.exchange(false)) {
        gPaused.store(true);
        gFlushPlayback.store(false);
        gTurnComplete.store(false);
        gConv.store(CONV_PAUSED);
        return;
    }

    // Give the amplifier's DMA and the room a short tail before reopening the
    // microphone. The mic task is muted while state != LISTENING.
    audioOutWriteSilence(SPEAK_TAIL_MS);

    uint8_t expect = CONV_SPEAKING;
    if (gConv.compare_exchange_strong(expect, CONV_LISTENING)) {
        gTurnComplete.store(false);
        gLastVoiceMs.store(millis());
        gLastConversationMs.store(millis());
    }
}

void speakerTask(void*) {
    int16_t* buf = (int16_t*)heap_caps_malloc(kChunkSamples * sizeof(int16_t),
                                              MALLOC_CAP_INTERNAL);
    if (buf == nullptr) {
        vTaskDelete(nullptr);
        return;
    }

    bool haveOddByte = false;
    uint8_t oddByte = 0;
    bool primed = false;
    uint32_t primeStart = 0;

    for (;;) {
        if (sSuspendRequested.load()) {
            // The radio task owns I2S1 while suspended. Acknowledge only after
            // the last audioOutWriteMono() has returned.
            sSuspended.store(true);
            haveOddByte = false;
            primed = false;
            primeStart = 0;
            while (sSuspendRequested.load()) {
                if (gFlushPlayback.exchange(false)) {
                    drainPcmOut();
                }
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            sSuspended.store(false);
            continue;
        }

        if (gFlushPlayback.exchange(false)) {
            drainPcmOut();
            haveOddByte = false;
            primed = false;
            primeStart = 0;
        }

        if (!primed) {
            const size_t have = xStreamBufferBytesAvailable(gPcmOut);

            if (have >= PLAYBACK_PREBUFFER_BYTES) {
                primed = true;
            } else if (have > 0) {
                if (primeStart == 0) {
                    primeStart = millis();
                }
                if (gTurnComplete.load() ||
                    millis() - primeStart >= PLAYBACK_PREBUFFER_MAX_WAIT_MS) {
                    primed = true;
                }
            } else {
                primeStart = 0;
            }

            if (!primed) {
                endTurnIfDone();
                vTaskDelay(pdMS_TO_TICKS(have > 0 ? 5 : 20));
                continue;
            }
        }

        size_t off = 0;
        if (haveOddByte) {
            ((uint8_t*)buf)[0] = oddByte;
            off = 1;
            haveOddByte = false;
        }

        const size_t got = xStreamBufferReceive(
            gPcmOut, (uint8_t*)buf + off,
            kChunkSamples * sizeof(int16_t) - off, pdMS_TO_TICKS(50));
        const size_t total = got + off;

        if (total >= sizeof(int16_t)) {
            const size_t evenBytes = total & ~(size_t)1;
            const size_t want = evenBytes / sizeof(int16_t);

            const size_t wrote = audioOutWriteMono(buf, want, 1000);
            if (wrote < want) {
                gUnderruns.fetch_add(1);
            }

            if (total != evenBytes) {
                oddByte = ((uint8_t*)buf)[evenBytes];
                haveOddByte = true;
            }
            continue;
        }

        if (total == 1) {
            oddByte = ((uint8_t*)buf)[0];
            haveOddByte = true;
        }

        primed = false;
        primeStart = 0;
        if (!gTurnComplete.load() && gConv.load() == CONV_SPEAKING) {
            gUnderruns.fetch_add(1);
        }
        endTurnIfDone();
    }
}

}  // namespace

void speakerTaskStart() {
    xTaskCreatePinnedToCore(speakerTask, "spk", 4096, nullptr, 6, nullptr, 1);
}

bool speakerPathSuspend(uint32_t timeoutMs) {
    sSuspendRequested.store(true);
    const uint32_t start = millis();
    while (!sSuspended.load()) {
        if (millis() - start >= timeoutMs) {
            sSuspendRequested.store(false);
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return true;
}

void speakerPathResume() {
    sSuspendRequested.store(false);
}
