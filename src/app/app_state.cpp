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

    uint8_t* pcmStore = (uint8_t*)psAlloc(PCM_STREAM_BYTES + 1);
    if (pcmStore == nullptr) {
        return false;
    }
    gPcmOut = xStreamBufferCreateStatic(PCM_STREAM_BYTES, 1, pcmStore, &sPcmCtrl);
    if (gPcmOut == nullptr) {
        return false;
    }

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
