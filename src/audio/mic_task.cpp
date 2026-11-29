#include "mic_task.h"

#include <Arduino.h>

#include "freertos/task.h"

#include "app_state.h"
#include "audio_in.h"
#include "config.h"
#include "gemini_live.h"

namespace {


bool micFlush(const int16_t* pcm, size_t samples) {
    uint8_t idx;
    if (xQueueReceive(gTxFree, &idx, pdMS_TO_TICKS(50)) != pdTRUE) {
        gDroppedChunks.fetch_add(1);
        return false;
    }

    char* slot = (char*)(gTxSlots + (size_t)idx * TX_SLOT_BYTES);
    size_t len = 0;
    if (!geminiBuildAudioMessage(pcm, samples, slot, TX_SLOT_BYTES, &len)) {
        xQueueSend(gTxFree, &idx, 0);
        gDroppedChunks.fetch_add(1);
        return false;
    }

    gTxSlotLen[idx] = len;
    if (xQueueSend(gTxReady, &idx, pdMS_TO_TICKS(50)) != pdTRUE) {
        xQueueSend(gTxFree, &idx, 0);
        gDroppedChunks.fetch_add(1);
        return false;
    }
    return true;
}

void micTask(void*) {
    static int16_t pcm[MIC_CHUNK_SAMPLES];
    uint8_t lastState = CONV_BOOT;
    uint8_t voiceHits = 0;

    for (;;) {
        const uint8_t state = gConv.load();

        if (state == CONV_LISTENING && gMicMuted.load()) {
            // Keep draining the I2S buffer so stale audio is not sent when the
            // mute ends. gConv stays LISTENING, so the UI remains accurate.
            audioInDrain();
            lastState = CONV_LISTENING;
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        if (state != CONV_LISTENING) {
            if (lastState == CONV_LISTENING) {
                audioInDrain();
            }
            lastState = state;
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        if (lastState != CONV_LISTENING) {
            audioInDrain();
            lastState = CONV_LISTENING;
        }

        size_t got = 0;
        while (got < MIC_CHUNK_SAMPLES) {
            const size_t n =
                audioInRead(pcm + got, MIC_CHUNK_SAMPLES - got, 200);
            if (n == 0) {
                break;
            }
            got += n;
        }
        if (got < MIC_CHUNK_SAMPLES) {
            continue;
        }

        audioApplyGain(pcm, MIC_CHUNK_SAMPLES, MIC_GAIN_FACTOR);

        const float rms = audioRms(pcm, MIC_CHUNK_SAMPLES);
#if NET_DEBUG
        static uint32_t micLogs = 0;
        if ((micLogs++ % 10) == 0) {
            Serial.printf("[mic] rms=%u\n", (unsigned)rms);
        }
#endif
        if (rms >= VOICE_RMS_THRESHOLD) {
            if (voiceHits < 2) {
                ++voiceHits;
            }
            if (voiceHits >= 2) {
                // Local RMS only drives the "Đang nghe" label. It must not
                // reset the idle timer; ambient noise would then keep the
                // clock screen forever.
                gLastVoiceMs.store(millis());
            }
        } else {
            voiceHits = 0;
        }

        micFlush(pcm, MIC_CHUNK_SAMPLES);
    }
}

}  // namespace

void micTaskStart() {
    xTaskCreatePinnedToCore(micTask, "mic", 6144, nullptr, 5, nullptr, 1);
}
