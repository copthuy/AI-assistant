#include "status_led.h"

#include <Arduino.h>
#include <cstdio>
#include <cstring>

#include "config.h"

namespace {

struct LedColor {
    const char* name;
    const char* label;
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

// The first entry is the default colour used by a plain "bật đèn".
constexpr LedColor kLedColors[] = {
    {"warm_white", "trắng ấm", STATUS_LED_DEFAULT_R, STATUS_LED_DEFAULT_G,
     STATUS_LED_DEFAULT_B},
    {"white", "trắng", 255, 255, 255},
    {"red", "đỏ", 255, 0, 0},
    {"green", "xanh lá", 0, 255, 0},
    {"blue", "xanh dương", 0, 0, 255},
    {"yellow", "vàng", 255, 255, 0},
    {"orange", "cam", 255, 140, 0},
    {"purple", "tím", 160, 0, 255},
    {"pink", "hồng", 255, 80, 140},
    {"cyan", "xanh ngọc", 0, 255, 255},
};

constexpr size_t kLedColorCount = sizeof(kLedColors) / sizeof(kLedColors[0]);

size_t gColorIndex = 0;

int findColor(const char* name) {
    if (name == nullptr) {
        return -1;
    }
    for (size_t i = 0; i < kLedColorCount; ++i) {
        // Accept both the enum value and the Vietnamese label so a tool call
        // still works if the model echoes the user's word instead of the enum.
        if (strcmp(name, kLedColors[i].name) == 0 ||
            strcmp(name, kLedColors[i].label) == 0) {
            return (int)i;
        }
    }
    return -1;
}

}  // namespace

void statusLedSet(bool on) {
    if (on) {
        const LedColor& color = kLedColors[gColorIndex];
        neopixelWrite(STATUS_LED_PIN, color.r, color.g, color.b);
    } else {
        neopixelWrite(STATUS_LED_PIN, 0, 0, 0);
    }
}

bool statusLedSetFromTool(JsonVariantConst args, char* result,
                          size_t resultLen) {
    const bool hasOn = args["on"].is<bool>();
    const bool on = args["on"] | true;
    if (hasOn && !on) {
        statusLedSet(false);
        snprintf(result, resultLen, "Dạ, em đã tắt đèn.");
        return true;
    }

    const char* colorName = args["color"] | "";
    if (colorName[0] != '\0') {
        const int index = findColor(colorName);
        if (index < 0) {
            snprintf(result, resultLen,
                     "Em chưa hỗ trợ màu này. Anh hoặc chị chọn đỏ, xanh lá, "
                     "xanh dương, vàng, cam, tím, hồng, trắng, trắng ấm hoặc "
                     "xanh ngọc nhé.");
            return false;
        }
        gColorIndex = (size_t)index;
    }

    statusLedSet(true);
    snprintf(result, resultLen, "Dạ, em đã bật đèn màu %s.",
             kLedColors[gColorIndex].label);
    return true;
}
