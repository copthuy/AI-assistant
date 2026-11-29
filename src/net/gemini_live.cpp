#include "gemini_live.h"

#include "app_state.h"
#include "b64.h"
#include "config.h"
#include "countdown.h"
#include "event_audio.h"
#include "credentials.h"
#include "gemini_settings.h"
#include "gemini_tools.h"
#include "radio.h"
#include "secrets.h"
#include "system_prompt.h"
#include "text_match.h"
#include "wifi_mgr.h"
#include "ws_client.h"

#include <ArduinoJson.h>
#include <atomic>
#include <ctype.h>
#include <cstdarg>
#include <cstring>
#include <strings.h>
#include <esp_heap_caps.h>
#include <esp_random.h>

#define STR_HELPER(x) #x
#define TOSTR(x) STR_HELPER(x)

static WsClient ws;
static char* scratch = nullptr;
// The setup JSON contains the full tool schema and system instruction. With
// the calendar/lunar tools it is about 13 KB, so 8 KB is no longer enough.
static const size_t SCRATCH_BYTES = 24 * 1024;

// These flags are only touched by net_task (the WebSocket callback runs from
// ws.poll() on that task), but atomics match the rest of the shared-state
// convention and keep the single-owner rule explicit.
static std::atomic<bool> setupComplete(false);
static std::atomic<bool> goAway(false);
// Set by the main loop after a model change; the net task drops the session
// when playback is idle, then reconnects with the new setup.
static std::atomic<bool> reconnectRequested(false);
// Updated in parseControl() and read in sendSetup(); both run on net_task.
static String resumeHandle;

// Gemini sends input transcription incrementally. Keep a short rolling window
// so phrases split across messages ("tạm" + "biệt") are still matched.
static String sInputTranscript;

// A tool call in the current turn means the user is issuing a command, not
// ending the conversation. Suppress stop-word handling until turnComplete so
// phrases such as "thôi, hủy sự kiện" or "tắt đài" do not pause the assistant.
static bool sToolCalledThisTurn = false;

static int findToken(const uint8_t* buf, size_t len, size_t from, const char* needle) {
    const size_t nlen = strlen(needle);
    if (nlen == 0 || len < nlen || from > len - nlen) {
        return -1;
    }
    for (size_t i = from; i + nlen <= len; ++i) {
        if (memcmp(buf + i, needle, nlen) == 0) {
            return (int)i;
        }
    }
    return -1;
}

// Gemini returns audio in serverContent.modelTurn.parts[].inlineData.data.
// Base64 can never contain a quote, so a raw scan is safe and avoids allocating
// the large audio payload in a JSON document.
static void extractAudio(const uint8_t* buf, size_t len) {
    // The session may stay open while paused/radio/local-clip, but its audio
    // must never reach I2S1 in those states.
    if (radioIsPlaying() || gPaused.load() || gMicMuted.load()) {
        return;
    }

    size_t pos = 0;
    uint8_t out[3072];

    while (pos < len) {
        int anchor = findToken(buf, len, pos, "\"inlineData\"");
        if (anchor < 0) {
            break;
        }
        int d = findToken(buf, len, (size_t)anchor + 12, "\"data\"");
        if (d < 0) {
            break;
        }

        size_t i = (size_t)d + 6;
        while (i < len && isspace((int)buf[i])) ++i;
        if (i >= len || buf[i] != ':') { pos = (size_t)d + 6; continue; }
        ++i;
        while (i < len && isspace((int)buf[i])) ++i;
        if (i >= len || buf[i] != '"') { pos = (size_t)d + 6; continue; }
        ++i;

        const size_t spanStart = i;
        while (i < len && buf[i] != '"') ++i;
        if (i >= len) {
            break;
        }
        const size_t spanEnd = i;
        const size_t spanLen = spanEnd - spanStart;

        if (spanLen > 0) {
            uint8_t expect = CONV_LISTENING;
            if (gConv.compare_exchange_strong(expect, CONV_SPEAKING)) {
                gTurnComplete.store(false);
                gLastConversationMs.store(millis());
            }
        }

        size_t off = 0;
        while (off < spanLen) {
            size_t take = spanLen - off;
            if (take > 4092) {
                take = 4092;  // multiple of 4
            }
            size_t decoded = 0;
            if (!b64Decode((const char*)(buf + spanStart + off), take,
                           out, sizeof(out), &decoded)) {
                break;
            }
            if (decoded > 0) {
                // Tee the assistant's voice into the event-reminder capture
                // buffer before it is queued for playback.
                eventAudioCapture(out, decoded);
                size_t sent = xStreamBufferSend(gPcmOut, out, decoded, pdMS_TO_TICKS(200));
                if (sent < decoded) {
                    gDroppedChunks.fetch_add(1);
                }
            }
            off += take;
        }
        pos = spanEnd + 1;
    }
}

static void clearInputTranscript() {
    sInputTranscript = "";
}

static void appendInputTranscript(const char* text) {
    if (text == nullptr || text[0] == '\0') {
        return;
    }
    sInputTranscript += text;
    // Keep enough context for a phrase that spans chunks, without letting the
    // buffer grow forever.
    constexpr unsigned kMaxChars = 200;
    if (sInputTranscript.length() > kMaxChars) {
        sInputTranscript =
            sInputTranscript.substring(sInputTranscript.length() - 120);
    }
}

// Gemini's input transcription is the "status" we use for the stop app.
// Accented NFC forms are preferred; unaccented multi-word variants are included
// because ASR spelling varies. Ambiguous single words such as "dung" (dùng /
// dừng) are deliberately not matched unaccented.
static bool isStopCommand(const char* text) {
    static const char* const kStopPhrases[] = {
        // Vietnamese, accented
        "dừng", "dừng lại", "dừnglại", "ngừng", "ngưng", "tạm dừng",
        "kết thúc", "kếtthúc", "tạm biệt", "tạmbiệt", "tạm biết",
        "thôi", "tắt", "chào nhé", "chaonhé", "hẹn gặp lại", "đi nhé",
        "đinhe", "đủ rồi", "không cần nữa",
        // Unaccented multi-word variants
        "dung lai", "dunglai", "ket thuc", "ketthuc", "tam biet",
        "tambiet", "tam dung", "chao nhe", "chaonhe", "hen gap lai",
        "di nhe", "dinhe", "du roi", "khong can nua",
        // English / common
        "bye bye", "bai bai", "bye", "goodbye", "good bye", "stop",
        "see you",
    };
    return textContainsAnyPhrase(
        text, kStopPhrases, sizeof(kStopPhrases) / sizeof(kStopPhrases[0]));
}

// While a countdown is paused, these phrases cancel the timer without ending
// the assistant session. A bare "hủy" is also accepted, but only when it is
// the whole utterance, so "hủy báo thức …" still reaches the alarm tool.
static bool isBareCancelWord(const char* text) {
    if (text == nullptr) {
        return false;
    }
    while (*text == ' ' || *text == '\t' || *text == '\r' ||
           *text == '\n' || *text == '.' || *text == '!' || *text == ',') {
        ++text;
    }
    const char* const kWords[] = {"hủy", "huỷ", "huy"};
    for (const char* word : kWords) {
        const size_t len = strlen(word);
        if (strncasecmp(text, word, len) != 0) {
            continue;
        }
        const char* rest = text + len;
        while (*rest == ' ' || *rest == '\t' || *rest == '\r' ||
               *rest == '\n' || *rest == '.' || *rest == '!' ||
               *rest == ',') {
            ++rest;
        }
        if (*rest == '\0') {
            return true;
        }
    }
    return false;
}

static bool isCountdownCancelCommand(const char* text) {
    static const char* const kPhrases[] = {
        "hủy đếm ngược", "huỷ đếm ngược", "huy dem nguoc",
        "dừng đếm ngược", "dung dem nguoc",
        "kết thúc", "ket thuc",
    };
    return textContainsAnyPhrase(
               text, kPhrases, sizeof(kPhrases) / sizeof(kPhrases[0])) ||
           isBareCancelWord(text);
}

static void parseControl(const uint8_t* buf, size_t len) {
    JsonDocument filter;
    filter["setupComplete"] = true;
    filter["goAway"] = true;
    filter["sessionResumptionUpdate"] = true;
    filter["toolCall"] = true;
    filter["error"] = true;
    JsonObject sc = filter["serverContent"].to<JsonObject>();
    sc["turnComplete"] = true;
    sc["interrupted"] = true;
    sc["inputTranscription"] = true;
    sc["outputTranscription"] = true;

    JsonDocument doc;
    DeserializationError err = deserializeJson(
        doc, (const char*)buf, len, DeserializationOption::Filter(filter));
    if (err) {
#if NET_DEBUG
        Serial.printf("[gemini] parse error: %s (len=%u)\n", err.c_str(),
                      (unsigned)len);
#endif
        return;
    }

#if NET_DEBUG
    JsonVariant serverError = doc["error"];
    if (!serverError.isNull()) {
        char errorText[512];
        serializeJson(serverError, errorText, sizeof(errorText));
        Serial.printf("[gemini] server error: %s\n", errorText);
    }
#endif

    if (!doc["setupComplete"].isNull()) {
        setupComplete.store(true);
    }

    if (!doc["goAway"].isNull()) {
        goAway.store(true);
    }

    JsonVariant sru = doc["sessionResumptionUpdate"];
    if (!sru.isNull() && sru["resumable"].as<bool>()) {
        const char* h = sru["newHandle"];
        if (h != nullptr) {
            resumeHandle = h;
        }
    }

    JsonVariant toolCall = doc["toolCall"];
    if (!toolCall.isNull()) {
        // Large enough for a ten-alarm list. Static keeps the net task stack
        // unchanged; parseControl only runs on that one task. Each response is
        // serialized and sent before the next iteration, so reusing the buffers
        // across calls in the same message is safe.
        static char result[1024];
        static char out[1408];
        JsonArray calls = toolCall["functionCalls"];
        for (JsonObject call : calls) {
            const char* id = call["id"];
            const char* name = call["name"];
            if (id == nullptr || name == nullptr) {
                continue;
            }

            geminiToolsDispatch(name, call["args"].as<JsonVariantConst>(),
                                result, sizeof(result));

            // A tool call means the user is actively issuing a command, not
            // ending the conversation. Keep the session alive and ignore a
            // preceding ambiguous stop word such as "thôi" or "tắt" (for
            // example "thôi, hủy sự kiện khám bệnh").
            sToolCalledThisTurn = true;
            gLastConversationMs.store(millis());
            gLastVoiceMs.store(millis());
            gStopRequested.store(false);

            JsonDocument resp;
            JsonArray responses =
                resp["toolResponse"]["functionResponses"].to<JsonArray>();
            JsonObject response = responses.add<JsonObject>();
            response["id"] = id;
            response["name"] = name;
            response["response"]["result"] = result;

            const size_t n = serializeJson(resp, out, sizeof(out));
            if (n > 0) {
                ws.sendText(out, n);
            }
        }
    }

    JsonVariant content = doc["serverContent"];
    if (content.isNull()) {
        return;
    }

    const char* inputText = content["inputTranscription"]["text"];

    // Stop app: Gemini transcribes the user's speech. The rolling buffer lets
    // a phrase match even when the ASR splits it across messages.
    appendInputTranscript(inputText);
    if (!sToolCalledThisTurn && countdownIsActive() &&
        isCountdownCancelCommand(sInputTranscript.c_str())) {
        // Cancel the countdown directly; the model may or may not call the tool.
        countdownCancel();
        clearInputTranscript();
    } else if (!sToolCalledThisTurn &&
               isStopCommand(sInputTranscript.c_str())) {
        clearInputTranscript();
        gTurnComplete.store(false);
        gStopRequested.store(true);
    }

    if (content["interrupted"].as<bool>()) {
        gFlushPlayback.store(true);
        sToolCalledThisTurn = false;
        eventAudioFinish(false);
        // The reply was cancelled. Let the speaker task finish the turn and
        // reopen the microphone instead of waiting for an audio-drain event
        // that the server may never send.
        gTurnComplete.store(true);
        gTurnCount.fetch_add(1);
        clearInputTranscript();
    }

    if (content["turnComplete"].as<bool>()) {
        gTurnComplete.store(true);
        gTurnCount.fetch_add(1);
        gLastConversationMs.store(millis());
        eventAudioFinish(true);
        clearInputTranscript();
        sToolCalledThisTurn = false;
    }
}

static void onWsEvent(WsEvent ev, const uint8_t* payload, size_t len, void* user) {
    (void)user;
    switch (ev) {
        case WS_MESSAGE:
            extractAudio(payload, len);
            parseControl(payload, len);
            break;
        case WS_OVERFLOW:
            gOverflows.fetch_add(1);
            break;
        case WS_DISCONNECTED:
            setupComplete.store(false);
            sToolCalledThisTurn = false;
            eventAudioFinish(false);
            break;
        case WS_CONNECTED:
            break;
        default:
            break;
    }
}

bool geminiBegin() {
#if NET_DEBUG
    Serial.printf("[gemini] begin heap=%u psram=%u\n", (unsigned)ESP.getFreeHeap(),
                  (unsigned)ESP.getFreePsram());
#endif
    if (scratch == nullptr) {
        scratch = (char*)heap_caps_malloc(SCRATCH_BYTES, MALLOC_CAP_SPIRAM);
        if (scratch == nullptr) {
#if NET_DEBUG
            Serial.printf("[gemini] scratch alloc failed (%u bytes)\n",
                          (unsigned)SCRATCH_BYTES);
#endif
            return false;
        }
    }

    String apiKey = credentialsGeminiApiKey();
    if (apiKey.length() == 0) {
#if NET_DEBUG
        Serial.println("[gemini] missing API key");
#endif
        return false;
    }

    static String path;
    path = GEMINI_PATH;
    path += "?key=";
    path += apiKey;

    ws.begin(GEMINI_HOST, GEMINI_PORT, path.c_str(), GEMINI_ROOT_CA,
             gWsRxBuf, WS_RX_ASSEMBLY_BYTES);
    ws.onEvent(onWsEvent, nullptr);
    return true;
}

// Appends formatted text to a fixed buffer, keeping `used` within `cap`.
static bool appendFormat(char* dst, size_t cap, size_t* used,
                         const char* fmt, ...) {
    if (dst == nullptr || used == nullptr || fmt == nullptr ||
        *used >= cap) {
        return false;
    }
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(dst + *used, cap - *used, fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= cap - *used) {
        return false;
    }
    *used += (size_t)n;
    return true;
}

// Appends a JSON string body with quotes/backslashes/control characters
// escaped. Use this for anything that is not a compile-time JSON literal.
static bool appendJsonEscaped(char* dst, size_t cap, size_t* used,
                              const char* text) {
    if (dst == nullptr || used == nullptr) {
        return false;
    }
    if (text == nullptr) {
        text = "";
    }
    // Keep the destination reusable even on failure.
    auto terminate = [&]() {
        if (cap > 0) {
            dst[*used < cap ? *used : cap - 1] = '\0';
        }
    };
    for (const unsigned char* p = (const unsigned char*)text; *p != '\0';
         ++p) {
        const char* escaped = nullptr;
        char unicode[7];
        switch (*p) {
            case '"': escaped = "\\\""; break;
            case '\\': escaped = "\\\\"; break;
            case '\b': escaped = "\\b"; break;
            case '\f': escaped = "\\f"; break;
            case '\n': escaped = "\\n"; break;
            case '\r': escaped = "\\r"; break;
            case '\t': escaped = "\\t"; break;
            default:
                if (*p < 0x20) {
                    snprintf(unicode, sizeof(unicode), "\\u%04x", *p);
                    escaped = unicode;
                } else {
                    if (*used + 1 >= cap) {
                        terminate();
                        return false;
                    }
                    dst[(*used)++] = (char)*p;
                }
                break;
        }
        if (escaped != nullptr) {
            const size_t n = strlen(escaped);
            if (*used + n >= cap) {
                terminate();
                return false;
            }
            memcpy(dst + *used, escaped, n);
            *used += n;
        }
    }
    if (*used >= cap) {
        terminate();
        return false;
    }
    dst[*used] = '\0';
    return true;
}

static bool sendSetup() {
    char stamp[96] = "";
    char timeNote[256] = "";
    if (timeNowLocal(stamp, sizeof(stamp))) {
        snprintf(timeNote, sizeof(timeNote),
                 " Current local device time: %s. Device timezone: %s. "
                 "Use this for any current date/time question. If the user asks "
                 "for the exact time later, call get_current_time.",
                 stamp, credentialsTimezone().c_str());
    }

    size_t used = 0;
    if (!appendFormat(
            scratch, SCRATCH_BYTES, &used,
            "{\"setup\":{"
              "\"model\":\"%s\","
              "\"generationConfig\":{"
                "\"responseModalities\":[\"AUDIO\"],"
                "\"speechConfig\":{\"voice_config\":{\"prebuilt_voice_config\":"
                  "{\"voice_name\":\"%s\"}}}"
              "},"
              "\"inputAudioTranscription\":{},"
              "\"systemInstruction\":{\"parts\":[{\"text\":\"",
            geminiModelName(), GEMINI_VOICE)) {
        return false;
    }
    if (!appendJsonEscaped(scratch, SCRATCH_BYTES, &used,
                           SYSTEM_INSTRUCTION) ||
        !appendJsonEscaped(scratch, SCRATCH_BYTES, &used, timeNote)) {
        return false;
    }
    if (!appendFormat(
            scratch, SCRATCH_BYTES, &used,
            "\"}],\"role\":\"user\"},"
            "\"realtimeInputConfig\":{\"automatic_activity_detection\":{"
              "\"start_of_speech_sensitivity\":\"%s\","
              "\"end_of_speech_sensitivity\":\"%s\","
              "\"prefix_padding_ms\":%d,"
              "\"silence_duration_ms\":%d}},"
            "\"contextWindowCompression\":{\"triggerTokens\":104857,"
              "\"slidingWindow\":{\"targetTokens\":52428}},"
            "\"tools\":[{\"functionDeclarations\":[",
            VAD_START_SENSITIVITY, VAD_END_SENSITIVITY,
            VAD_PREFIX_PADDING_MS, VAD_SILENCE_DURATION_MS)) {
        return false;
    }
    if (!geminiToolsAppendDeclarations(scratch, SCRATCH_BYTES, &used)) {
        return false;
    }
    if (!appendFormat(scratch, SCRATCH_BYTES, &used, "]}]")) {
        return false;
    }
    if (resumeHandle.length() > 0) {
        if (!appendFormat(scratch, SCRATCH_BYTES, &used,
                          ",\"sessionResumption\":{\"handle\":\"") ||
            !appendJsonEscaped(scratch, SCRATCH_BYTES, &used,
                               resumeHandle.c_str()) ||
            !appendFormat(scratch, SCRATCH_BYTES, &used, "\"}")) {
            return false;
        }
    } else if (!appendFormat(scratch, SCRATCH_BYTES, &used,
                             ",\"sessionResumption\":{}")) {
        return false;
    }
    if (!appendFormat(scratch, SCRATCH_BYTES, &used, "}}")) {
        return false;
    }
#if NET_DEBUG
    Serial.printf("[gemini] setup bytes=%u heap=%u psram=%u\n", (unsigned)used,
                  (unsigned)ESP.getFreeHeap(),
                  (unsigned)ESP.getFreePsram());
#endif
    return ws.sendText(scratch, used);
}

bool geminiConnect() {
    setupComplete.store(false);
    goAway.store(false);
    clearInputTranscript();

#if NET_DEBUG
    Serial.printf("[gemini] connecting heap=%u psram=%u\n",
                  (unsigned)ESP.getFreeHeap(),
                  (unsigned)ESP.getFreePsram());
#endif
    if (!ws.connect()) {
#if NET_DEBUG
        Serial.println("[gemini] ws.connect failed");
#endif
        return false;
    }
    if (!sendSetup()) {
#if NET_DEBUG
        Serial.println("[gemini] sendSetup failed");
#endif
        ws.disconnect();
        return false;
    }

    uint32_t start = millis();
    while (!setupComplete.load() && millis() - start < 10000) {
        if (!ws.poll(50)) {
#if NET_DEBUG
            Serial.println("[gemini] poll failed while waiting setupComplete");
#endif
            return false;
        }
        delay(5);
    }

    if (!setupComplete.load()) {
#if NET_DEBUG
        Serial.println("[gemini] setupComplete timeout");
#endif
        ws.disconnect();
        return false;
    }
#if NET_DEBUG
    Serial.printf("[gemini] connected heap=%u psram=%u\n",
                  (unsigned)ESP.getFreeHeap(),
                  (unsigned)ESP.getFreePsram());
#endif
    return true;
}

void geminiDisconnect() {
    ws.disconnect();
    setupComplete.store(false);
    clearInputTranscript();
}

bool geminiIsConnected() {
    return ws.isConnected() && setupComplete.load();
}

bool geminiPoll(uint32_t maxMs) {
    return ws.poll(maxMs);
}

bool geminiSendRaw(const char* json, size_t len) {
    return ws.sendText(json, len);
}

bool geminiBuildAudioMessage(const int16_t* pcm, size_t samples,
                             char* dst, size_t cap, size_t* outLen) {
    static const char PRE[] = "{\"realtimeInput\":{\"audio\":{\"data\":\"";
    static const char POST[] =
        "\",\"mimeType\":\"audio/pcm;rate=" TOSTR(MIC_SAMPLE_RATE) "\"}}}";

    const size_t preLen = sizeof(PRE) - 1;
    const size_t postLen = sizeof(POST) - 1;
    const size_t rawBytes = samples * sizeof(int16_t);

    if (preLen + b64EncodedLen(rawBytes) + postLen > cap) {
        return false;
    }

    memcpy(dst, PRE, preLen);
    size_t enc = 0;
    if (!b64Encode((const uint8_t*)pcm, rawBytes, dst + preLen, cap - preLen, &enc)) {
        return false;
    }
    memcpy(dst + preLen + enc, POST, postLen);
    *outLen = preLen + enc + postLen;
    return true;
}

bool geminiShouldRecycle() {
    return goAway.load() ||
           ws.connectedForMs() > SESSION_RECYCLE_MS;
}

void geminiRequestReconnect() {
    reconnectRequested.store(true);
}

bool geminiTakeReconnectRequest() {
    if (!reconnectRequested.exchange(false)) {
        return false;
    }
    // A new model must start a fresh session; a resumption handle belongs to
    // the previous model/setup.
    resumeHandle = "";
    return true;
}
