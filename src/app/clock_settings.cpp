#include "clock_settings.h"

#include <Preferences.h>

#include <atomic>
#include <cstdio>
#include <strings.h>

namespace {

constexpr const char* kNamespace = "clock";
constexpr const char* kKey = "h24";

std::atomic<bool> s24Hour(false);

void save() {
    Preferences prefs;
    if (prefs.begin(kNamespace, false)) {
        prefs.putBool(kKey, s24Hour.load());
        prefs.end();
    }
}

}  // namespace

void clockSettingsBegin() {
    Preferences prefs;
    bool h24 = false;  // 12-hour is the default
    if (prefs.begin(kNamespace, true)) {
        h24 = prefs.getBool(kKey, false);
        prefs.end();
    }
    s24Hour.store(h24);
}

bool clockIs24Hour() {
    return s24Hour.load();
}

bool clockSetFormatFromTool(JsonVariantConst args, char* result,
                            size_t resultLen) {
    const char* format = args["format"] | "";
    bool h24;
    if (strcasecmp(format, "24h") == 0 || strcmp(format, "24") == 0) {
        h24 = true;
    } else if (strcasecmp(format, "12h") == 0 || strcmp(format, "12") == 0) {
        h24 = false;
    } else {
        snprintf(result, resultLen, "Chọn kiểu giờ 12h hoặc 24h.");
        return false;
    }

    s24Hour.store(h24);
    save();
    snprintf(result, resultLen, "Đã đặt kiểu giờ %s.", h24 ? "24 giờ" : "12 giờ");
    return true;
}

bool clockDescribe(char* result, size_t resultLen) {
    snprintf(result, resultLen, "Kiểu giờ hiện tại: %s.",
             s24Hour.load() ? "24 giờ" : "12 giờ");
    return true;
}
