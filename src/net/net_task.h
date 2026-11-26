#ifndef GEMINI_ESP32_NET_TASK_H
#define GEMINI_ESP32_NET_TASK_H

// Starts the Wi-Fi/Gemini task. It owns the Gemini WebSocket lifecycle,
// reconnects with backoff, recycles long sessions, and powers Wi-Fi down while
// the assistant is stopped.
void netTaskStart();

#endif  // GEMINI_ESP32_NET_TASK_H
