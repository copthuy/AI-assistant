#include "net_task.h"

#include <Arduino.h>

#include "freertos/task.h"
#include <esp_random.h>

#include "app_state.h"
#include "audio_out.h"
#include "config.h"
#include "gemini_live.h"
#include "radio.h"
#include "wifi_mgr.h"

namespace {

constexpr uint32_t kMaxBackoffMs = 15000;

void flushOutboundAudio() {
    uint8_t idx;
    while (xQueueReceive(gTxReady, &idx, 0) == pdTRUE) {
        const char* slot =
            (const char*)(gTxSlots + (size_t)idx * TX_SLOT_BYTES);
        const bool ok = geminiSendRaw(slot, gTxSlotLen[idx]);
        xQueueSend(gTxFree, &idx, 0);
        if (!ok) {
            break;
        }
    }
}

// Paused/radio/muted: discard queued microphone frames instead of sending
// stale speech once we reopen the mic.
void dropOutboundAudio() {
    uint8_t idx;
    while (xQueueReceive(gTxReady, &idx, 0) == pdTRUE) {
        xQueueSend(gTxFree, &idx, 0);
    }
}

void netTask(void*) {
    uint32_t backoff = 1000;

    for (;;) {
        const bool radio = radioIsPlaying();
        const bool paused = gPaused.load();
        // Local clips (event/alarm) also count as background: a reconnect must
        // not chime over the clip or flash the UI.
        const bool background = radio || paused || gMicMuted.load();

        // Keep the visible state meaningful without dropping the session.
        if (radio) {
            if (gConv.load() != CONV_RADIO) {
                gConv.store(CONV_RADIO);
            }
        } else if (paused) {
            if (gConv.load() != CONV_PAUSED) {
                gConv.store(CONV_PAUSED);
            }
        }

        if (!wifiIsConnected()) {
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        if (!geminiIsConnected()) {
            // Background reconnects (paused/radio) must not flash the clock UI
            // into "connecting"; their state is preserved instead.
            if (!background) {
                gConv.store(CONV_CONNECTING);
            }
            gTurnComplete.store(false);
            gFlushPlayback.store(true);

            if (geminiConnect()) {
                backoff = 1000;
                if (radioIsPlaying()) {
                    gConv.store(CONV_RADIO);
                } else if (gPaused.load()) {
                    gConv.store(CONV_PAUSED);
                } else if (gMicMuted.load()) {
                    // Local clip owns the speaker; keep the state and stay silent.
                } else {
                    gConv.store(CONV_LISTENING);
                    gLastVoiceMs.store(millis());
                    gLastConversationMs.store(millis());
                    // Audible confirmation only for a user-facing connection.
                    audioOutPlayChime();
                }
            } else {
                gReconnects.fetch_add(1);
                if (!background) {
                    gConv.store(CONV_CONNECTING);
                }
                const uint32_t jitter = backoff / 5;
                const uint32_t wait =
                    backoff - jitter + (esp_random() % (2 * jitter + 1));
#if NET_DEBUG
                Serial.printf("[net] connect failed, retry in %ums, heap=%u psram=%u\n",
                              (unsigned)wait, (unsigned)ESP.getFreeHeap(),
                              (unsigned)ESP.getFreePsram());
#endif
                vTaskDelay(pdMS_TO_TICKS(wait));
                backoff = backoff * 2 > kMaxBackoffMs ? kMaxBackoffMs
                                                      : backoff * 2;
                continue;
            }
        } else if (!radioIsPlaying() && !gPaused.load() &&
                   gConv.load() != CONV_LISTENING &&
                   gConv.load() != CONV_SPEAKING) {
            // A warm session after radio stop, unmute, etc.
            gConv.store(CONV_LISTENING);
            gLastVoiceMs.store(millis());
            gLastConversationMs.store(millis());
        }

        const bool listening = !radioIsPlaying() && !gPaused.load() &&
                               gConv.load() == CONV_LISTENING &&
                               !gMicMuted.load();
        if (listening) {
            flushOutboundAudio();
        } else {
            dropOutboundAudio();
            // Drop stale Gemini playback only for paused/radio, never while a
            // normal assistant reply is playing (CONV_SPEAKING).
            if (radioIsPlaying() || gPaused.load()) {
                gFlushPlayback.store(true);
            }
        }

        geminiPoll(20);

        // A model change asks for a fresh session. Wait until playback is idle
        // so the old model's confirmation is not cut off.
        if (xStreamBufferIsEmpty(gPcmOut) == pdTRUE &&
            gConv.load() != CONV_SPEAKING &&
            geminiTakeReconnectRequest()) {
            if (geminiIsConnected()) {
                geminiDisconnect();
            }
        }

        if (geminiShouldRecycle() &&
            (gConv.load() == CONV_LISTENING || gConv.load() == CONV_PAUSED ||
             gConv.load() == CONV_RADIO) &&
            xStreamBufferIsEmpty(gPcmOut) == pdTRUE) {
            geminiDisconnect();
            // Planned recycle (server goAway or 8-minute limit), not a
            // connectivity failure. Keep it separate from gReconnects so the
            // failure counter remains meaningful.
            gRecycles.fetch_add(1);
        }

        // 5 ms is still far below the 100 ms microphone frame cadence.
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

}  // namespace

void netTaskStart() {
    xTaskCreatePinnedToCore(netTask, "net", 24576, nullptr, 4, nullptr, 0);
}
