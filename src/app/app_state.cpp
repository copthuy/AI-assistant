#include "app_state.h"

#include <cstring>
#include <esp_heap_caps.h>

#include "config.h"

std::atomic<uint8_t> gConv(CONV_BOOT);
std::atomic<bool> gTurnComplete(false);
std::atomic<uint32_t> gTurnCount(0);
std::atomic<bool> gFlushPlayback(false);
std::atomic<bool> gPaused(false);
std::atomic<bool> gMicMuted(false);
std::atomic<bool> gStopRequested(false);
std::atomic<uint32_t> gLastVoiceMs(0);
std::atomic<uint32_t> gLastConversationMs(0);

StreamBufferHandle_t gPcmOut = nullptr;
size_t gPcmStreamBytes = 0;

QueueHandle_t gTxReady = nullptr;
QueueHandle_t gTxFree = nullptr;
uint8_t* gTxSlots = nullptr;
size_t* gTxSlotLen = nullptr;

uint8_t* gWsRxBuf = nullptr;

std::atomic<uint32_t> gDroppedChunks(0);
std::atomic<uint32_t> gOverflows(0);
std::atomic<uint32_t> gReconnects(0);
std::atomic<uint32_t> gRecycles(0);
std::atomic<uint32_t> gUnderruns(0);

static StaticStreamBuffer_t sPcmCtrl;

static void* psAlloc(size_t bytes) {
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
}

bool appStateBegin() {
    if (ESP.getFreePsram() == 0) {
        return false;
    }

    // Try the larger ring first, then step down if PSRAM is fragmented or
    // already partly used. The actual size caps the adaptive prebuffer.
    size_t pcmBytes = PCM_STREAM_BYTES_MAX;
    uint8_t* pcmStore = nullptr;
    while (pcmBytes >= PCM_STREAM_BYTES_MIN) {
        pcmStore = (uint8_t*)psAlloc(pcmBytes + 1);
        if (pcmStore != nullptr) {
            gPcmStreamBytes = pcmBytes;
            break;
        }
        if (pcmBytes == PCM_STREAM_BYTES_MIN) {
            break;
        }
        pcmBytes -= (128 * 1024);
        if (pcmBytes < PCM_STREAM_BYTES_MIN) {
            pcmBytes = PCM_STREAM_BYTES_MIN;
        }
    }
    if (pcmStore == nullptr) {
        return false;
    }
    gPcmOut = xStreamBufferCreateStatic(gPcmStreamBytes, 1, pcmStore,
                                        &sPcmCtrl);
    if (gPcmOut == nullptr) {
        return false;
    }
#if NET_DEBUG
    Serial.printf("[state] PCM ring=%u bytes (free psram=%u)\n",
                  (unsigned)gPcmStreamBytes,
                  (unsigned)ESP.getFreePsram());
#endif

    gTxSlots = (uint8_t*)psAlloc((size_t)TX_SLOT_COUNT * TX_SLOT_BYTES);
    if (gTxSlots == nullptr) {
        return false;
    }
    gTxSlotLen = (size_t*)psAlloc(sizeof(size_t) * TX_SLOT_COUNT);
    if (gTxSlotLen == nullptr) {
        return false;
    }
    memset(gTxSlotLen, 0, sizeof(size_t) * TX_SLOT_COUNT);

    gTxFree = xQueueCreate(TX_SLOT_COUNT, sizeof(uint8_t));
    gTxReady = xQueueCreate(TX_SLOT_COUNT, sizeof(uint8_t));
    if (gTxFree == nullptr || gTxReady == nullptr) {
        return false;
    }
    for (uint8_t i = 0; i < TX_SLOT_COUNT; ++i) {
        xQueueSend(gTxFree, &i, 0);
    }

    gWsRxBuf = (uint8_t*)psAlloc(WS_RX_ASSEMBLY_BYTES);
    if (gWsRxBuf == nullptr) {
        return false;
    }

    return true;
}
