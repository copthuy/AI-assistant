#include "gemini_settings.h"

#include <Preferences.h>

#include <atomic>
#include <cstdio>
#include <cstring>

#include "config.h"

namespace {

constexpr const char* kNamespace = "gemini";
constexpr const char* kKey = "v38";

std::atomic<bool> s38(false);
std::atomic<bool> sChangePending(false);
std::atomic<uint32_t> sChangeAt(0);

void save() {
    Preferences prefs;
    if (prefs.begin(kNamespace, false)) {
        prefs.putBool(kKey, s38.load());
        prefs.end();
    }
}

bool parseVersion(const char* value, bool* is38) {
    if (value == nullptr || value[0] == '\0') {
        return false;
    }
    // Accept "3.8", "38", "gemini-3.8" and similar forms.
    if (strstr(value, "3.8") != nullptr || strcmp(value, "38") == 0) {
        *is38 = true;
        return true;
    }
    if (strstr(value, "3.1") != nullptr || strcmp(value, "31") == 0) {
        *is38 = false;
        return true;
    }
    return false;
}

}  // namespace

void geminiSettingsBegin() {
    Preferences prefs;
    bool v38 = false;  // 3.1 is the default
    if (prefs.begin(kNamespace, true)) {
        v38 = prefs.getBool(kKey, false);
        prefs.end();
    }
    s38.store(v38);
    sChangePending.store(false);
    sChangeAt.store(0);
}

bool geminiIs38() {
    return s38.load();
}

const char* geminiModelName() {
    return s38.load() ? GEMINI_MODEL_38 : GEMINI_MODEL_31;
}

const char* geminiVersionLabel() {
    return s38.load() ? "3.8" : "3.1";
}

bool geminiSetVersionFromTool(JsonVariantConst args, char* result,
                              size_t resultLen) {
    const char* version = args["version"] | "";
    bool want38;
    if (!parseVersion(version, &want38)) {
        snprintf(result, resultLen,
                 "Chọn phiên bản Gemini 3.1 hoặc 3.8.");
        return false;
    }

    if (want38 == s38.load()) {
        snprintf(result, resultLen, "Đang dùng Gemini %s rồi.",
                 geminiVersionLabel());
        return true;
    }

    s38.store(want38);
    save();
    sChangeAt.store(millis());
    sChangePending.store(true);
    snprintf(result, resultLen,
             "Đã chọn Gemini %s. Em sẽ kết nối lại ngay sau câu này.",
             want38 ? "3.8" : "3.1");
    return true;
}

bool geminiDescribeVersion(char* result, size_t resultLen) {
    snprintf(result, resultLen, "Đang dùng Gemini %s (%s).",
             geminiVersionLabel(), geminiModelName());
    return true;
}

bool geminiVersionChangePending() {
    return sChangePending.load();
}

uint32_t geminiVersionChangePendingSinceMs() {
    return sChangeAt.load();
}

void geminiVersionChangeClear() {
    sChangePending.store(false);
    sChangeAt.store(0);
}
