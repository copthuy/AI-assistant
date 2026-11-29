# Code Review — ESP32-S3 Super Mini Gemini Live Firmware

> Reviewed: 2026-11-29

## Overview

This is a well-structured, embedded C++ firmware project for a Vietnamese voice AI assistant
running directly on an ESP32-S3 chip, connecting to Gemini Live via WebSocket. The
architecture is clean, the module boundaries are well respected, and the code shows
deliberate attention to memory constraints, task priorities, and real-world reliability.

The review below covers **potential bugs, robustness issues, and actionable improvements**,
grouped by component.

---

## 🐛 Potential Bugs

### 1. `alarmTakeDue` — `idOut` parameter unused in caller (`main.cpp`)

`triggerAlarmIfDue()` calls `alarmTakeDue(now, label, sizeof(label))` with no `idOut`
argument (defaults to `nullptr`). Contrast with `triggerEventReminderIfDue()`, which
correctly captures `id` for `eventReminderComplete(id)`. Alarms that are weekly repeating
get rescheduled inside `alarmTakeDue` already, so no ID is strictly needed. Worth a
comment in `main.cpp` to clarify the asymmetry.

---

### 2. `extractAudio` — `gMicMuted` guard discards Gemini audio during local clip

```cpp
// gemini_live.cpp
if (radioIsPlaying() || gPaused.load() || gMicMuted.load()) {
    return;
}
```

`gMicMuted` is set briefly while a local event/alarm clip is playing. During that
2–5-second window, any Gemini audio reply is silently discarded — even if the user
had just spoken before the reminder fired. This can make the device appear unresponsive
right after a reminder.

> **Note:** This is a documented trade-off (DOCUMENT.md §7.1). The session stays open,
> so the user can re-speak immediately. Flagged as a known limitation.

---

### 3. `batteryReadPercent` — blocking `delay(1)` × 8 on the main loop

```cpp
// battery.cpp
for (int i = 0; i < kSamples; ++i) {
    sumMv += analogReadMilliVolts(BATTERY_ADC_PIN);
    delay(1);    // blocks loop() for 8 ms every 5 s
}
```

8 ms is small but cumulative. A per-iteration running average updated each pass through
`loop()` would eliminate the stall entirely.

---

### 4. `net_task.cpp` — Backoff cap documentation mismatch

```cpp
constexpr uint32_t kMaxBackoffMs = 15000;  // actual cap: 15 s
```

DOCUMENT.md §4.1 states "backoff Wi-Fi tối đa 10 s" and §5.2 states "tối đa 30 s".
Neither matches the actual 15 s cap. The documentation should be corrected.

---

## ⚡ Robustness / Reliability Improvements

### 5. `ws_client.cpp` — WS handshake reads headers indefinitely on slow server

The header-reading loop runs for up to 15 s but uses `_tls.readStringUntil('\n')`, which
has no inherent per-line timeout. If the server stalls mid-line, the loop blocks until
the outer wall-clock fires. Consider setting a per-read socket timeout:

```cpp
_tls.setTimeout(5);  // seconds per readStringUntil call
```

---

### 6. `event_reminder.cpp` — T0-fired event silently dropped on reboot

```cpp
// event_reminder.cpp — load()
if ((e.fired & 0x02) != 0) {
    eventAudioDelete(e.id);
    continue;   // ← event disappears without notifying the user
}
```

If the device reboots between T0 ringing and `eventReminderComplete()`, the event is
silently discarded. The user misses the reminder entirely. Consider re-firing once if
the event epoch is still within the grace window on the next boot.

---

### 7. `main.cpp` — `gUiHoldUntil` not reset when radio starts

If a reminder fires (`gUiHoldUntil = millis() + 15000`) and the user starts the radio
before the hold expires, the countdown display can lag up to 15 s before updating.
This is cosmetic but can be surprising.

---

### 8. `alarm.cpp` / `event_reminder.cpp` — Insertion sort duplicated 3×

The epoch-sort pattern appears three times verbatim. Extract to a small helper to
eliminate the duplication:

```cpp
static void sortByEpoch(uint8_t* order, uint8_t count, const int64_t* epochs) {
    for (uint8_t i = 1; i < count; ++i) {
        const uint8_t key = order[i];
        int8_t j = (int8_t)i - 1;
        while (j >= 0 && epochs[order[j]] > epochs[key]) {
            order[j + 1] = order[j];
            --j;
        }
        order[j + 1] = key;
    }
}
```

---

## 🔧 Code Quality Suggestions

### 9. `config.h` — Preview model name may be deprecated

```cpp
#define GEMINI_MODEL_31 "models/gemini-3.1-flash-live-preview"
```

> **Warning:** `gemini-3.1-flash-live-preview` is a preview endpoint that Google may
> deprecate without notice. Add a release-time note to verify model names against the
> API changelog, or move them into NVS (the 3.8 toggle already does this).

---

### 10. `gemini_live.cpp` — Static `result`/`out` buffers in tool dispatch — invariant undocumented

```cpp
// parseControl()
static char result[1024];
static char out[1408];
```

`static` avoids stack pressure on `net_task` (correct). But if Gemini ever sends two
tool calls simultaneously in one message, the second call could overwrite `result`
before `ws.sendText(out, n)` returns. The for-loop currently sends each response before
the next iteration, keeping it safe — but add a comment making this single-send invariant
explicit.

---

### 11. `gemini_live.cpp` — `appendJsonEscaped` — no early null-terminator on overflow

```cpp
// On the character-by-character path:
dst[(*used)++] = (char)*p;
// buffer is only null-terminated at the very end of the function
```

If the caller's buffer fills mid-string and the function returns `false`, `dst` is left
without a null-terminator at `*used`. Safe today because callers check the return value,
but a defensive `dst[*used] = '\0'` before each `return false` would make the function
reuse-safe.

---

### 12. `mic_task.cpp` — 2-hit RMS threshold for voice indicator

```cpp
if (rms >= VOICE_RMS_THRESHOLD) {
    if (voiceHits < 2) ++voiceHits;
    if (voiceHits >= 2) gLastVoiceMs.store(millis());
} else {
    voiceHits = 0;
}
```

Genuine speech needs ≥ 200 ms above RMS before "Đang nghe" appears. This is intentional
noise rejection, but with the elevated RMS threshold (1600), consider whether a single
hit (100 ms) is sufficient to reduce visible latency.

---

## 🚀 Feature / UX Suggestions

### 13. No voice-accessible diagnostic tool

The counters `gReconnects`, `gRecycles`, `gUnderruns`, `gDroppedChunks` are tracked but
only visible with `NET_DEBUG=1`. A `get_status` tool would let the user diagnose audio
quality issues without a USB cable:

```
"Phiên: 2 lần kết nối lại, 1 lần làm mới, 0 mất frame, 0 âm bị gián đoạn"
```

---

### 14. Sleep timer lost across reboot

```cpp
// sleep_manager.cpp — RAM-only atomics
std::atomic<bool>     sActive(false);
std::atomic<uint32_t> sDeadlineMs(0);
```

A brief NVS save of the deadline epoch (as a Unix timestamp) would let the timer survive
accidental reboots that happen within the sleep window.

---

### 15. `cancel_alarm all` has no confirmation step

`cancel_alarm` with `all=true` deletes every alarm silently. If the model mishears and
calls it, the user loses all alarms without any undo path. Consider requiring a
voice-confirmation step, or at minimum strengthening the system prompt to require
explicit user consent before passing `all=true`.

---

## 📋 Summary Table

| # | Category | Severity | Location |
|---|---|---|---|
| 1 | `alarmTakeDue` asymmetry vs. event reminder | Low | `main.cpp` |
| 2 | Gemini audio discarded during gMicMuted | Medium | `gemini_live.cpp` |
| 3 | Blocking 8 ms delay in battery ADC | Low | `battery.cpp` |
| 4 | Backoff cap doc mismatch (15 s vs. 10/30 s) | Low | `DOCUMENT.md` |
| 5 | WS header read lacks per-line timeout | Low | `ws_client.cpp` |
| 6 | T0-fired event silently dropped on reboot | Medium | `event_reminder.cpp` |
| 7 | `gUiHoldUntil` not cleared on radio start | Low (cosmetic) | `main.cpp` |
| 8 | Insertion sort duplicated 3× | Maintenance | `alarm.cpp`, `event_reminder.cpp` |
| 9 | Preview model name may be deprecated | Medium | `config.h` |
| 10 | Static result/out invariant undocumented | Low | `gemini_live.cpp` |
| 11 | No early null-terminator in `appendJsonEscaped` | Low | `gemini_live.cpp` |
| 12 | 2-hit RMS threshold adds 100 ms UI latency | Low | `mic_task.cpp` |
| 13 | No voice-accessible `get_status` diagnostic tool | Feature | `gemini_tools.cpp` |
| 14 | Sleep timer lost across reboot | Feature | `sleep_manager.cpp` |
| 15 | `cancel_alarm all` has no confirmation step | UX | `gemini_tools.cpp` |

---

## Open Questions

1. **Gemini 3.1 endpoint stability**: Is `gemini-3.1-flash-live-preview` still the
   intended production name, or has it been promoted to a stable endpoint?
2. **T0 missed event on reboot** (issue #6): Re-fire on next boot, or keep silent discard?
3. **`get_status` tool** (issue #13): In scope for the next release?
4. **`cancel_alarm all` confirmation** (issue #15): Voice confirmation or system prompt
   reinforcement?
