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

constexpr uint32_t kMaxBackoffMs = 30000;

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

void netTask(void*) {
    uint32_t backoff = 1000;

    for (;;) {
        if (radioIsPlaying()) {
            if (geminiIsConnected()) {
                geminiDisconnect();
            }
            gConv.store(CONV_RADIO);
            // Radio needs Wi-Fi; keep it powered and stay away from Gemini.
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        if (gPaused.load()) {
            if (geminiIsConnected()) {
                geminiDisconnect();
            }
            gFlushPlayback.store(true);
            gConv.store(CONV_PAUSED);
            if (wifiIsPowered()) {
                wifiPowerOff();
            }
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        if (!wifiIsPowered()) {
            wifiPowerOn();
        }

        if (!wifiIsConnected()) {
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        if (!geminiIsConnected()) {
            gConv.store(CONV_CONNECTING);
            gTurnComplete.store(false);
            gFlushPlayback.store(true);

            if (geminiConnect()) {
                backoff = 1000;
                gConv.store(CONV_LISTENING);
                gLastVoiceMs.store(millis());
                gLastConversationMs.store(millis());
                // Audible confirmation, including a wake-word reconnect.
                audioOutPlayChime();
            } else {
                gReconnects.fetch_add(1);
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
        }

        flushOutboundAudio();
        geminiPoll(20);

        if (geminiShouldRecycle() && gConv.load() == CONV_LISTENING &&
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
