#ifndef GEMINI_ESP32_APP_STATE_H
#define GEMINI_ESP32_APP_STATE_H

// Shared state between the microphone, speaker, network, and UI tasks.
// All cross-task flags are atomics; the PCM stream and TX queues are the
// FreeRTOS hand-off points.

#include <Arduino.h>
#include <atomic>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/stream_buffer.h"

enum ConvState : uint8_t {
    CONV_BOOT = 0,
    CONV_CONNECTING,
    CONV_LISTENING,
    CONV_SPEAKING,
    CONV_TAIL,
    CONV_PAUSED,
    CONV_RADIO,
};

extern std::atomic<uint8_t> gConv;
extern std::atomic<bool> gTurnComplete;
extern std::atomic<bool> gFlushPlayback;
extern std::atomic<bool> gPaused;
// Set when Gemini's input transcription contains a "stop listening" phrase.
extern std::atomic<bool> gStopRequested;
extern std::atomic<uint32_t> gLastVoiceMs;
extern std::atomic<uint32_t> gLastConversationMs;

// Decoded 24 kHz reply PCM: Gemini client -> speaker task.
extern StreamBufferHandle_t gPcmOut;

// Outbound 100 ms JSON frames: microphone task -> network task.
extern QueueHandle_t gTxReady;
extern QueueHandle_t gTxFree;
extern uint8_t* gTxSlots;
extern size_t* gTxSlotLen;

// WebSocket reassembly buffer.
extern uint8_t* gWsRxBuf;

extern std::atomic<uint32_t> gDroppedChunks;
extern std::atomic<uint32_t> gOverflows;
extern std::atomic<uint32_t> gReconnects;  // failed/unexpected reconnects
extern std::atomic<uint32_t> gRecycles;    // planned 8-minute session recycles
extern std::atomic<uint32_t> gUnderruns;

bool appStateBegin();

#endif  // GEMINI_ESP32_APP_STATE_H
