#ifndef GEMINI_ESP32_GEMINI_LIVE_H
#define GEMINI_ESP32_GEMINI_LIVE_H

// Gemini Live session: WebSocket setup, 100 ms audio frames, server event
// parsing, input transcription (voice commands), and tool calls.

#include <Arduino.h>

bool geminiBegin();
bool geminiConnect();
void geminiDisconnect();
bool geminiIsConnected();
bool geminiPoll(uint32_t maxMs);
bool geminiSendRaw(const char* json, size_t len);
bool geminiBuildAudioMessage(const int16_t* pcm, size_t samples,
                             char* dst, size_t cap, size_t* outLen);
bool geminiShouldRecycle();

// Drop the current WebSocket session and reconnect with the latest setup
// (used after a Gemini model change). The net task applies this once playback
// is idle; a new model never resumes the previous session handle.
void geminiRequestReconnect();
bool geminiTakeReconnectRequest();

#endif  // GEMINI_ESP32_GEMINI_LIVE_H
