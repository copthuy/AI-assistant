#include "button.h"

#include "config.h"

namespace {
constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kLongPressMs = 3000;
}  // namespace

void Gp1Button::begin() {
#if CONFIG_BUTTON_ACTIVE_HIGH
    // Touch sensor output idles low; pull down so a disconnected line cannot
    // look like a press.
    pinMode(CONFIG_BUTTON_PIN, INPUT_PULLDOWN);
#else
    // Momentary switch to GND.
    pinMode(CONFIG_BUTTON_PIN, INPUT_PULLUP);
#endif
    raw_ = isPressed();
    stable_ = raw_;
    lastEdgeMs_ = millis();
    armed_ = !raw_;
    pressedAtMs_ = 0;
    longFired_ = false;
    pressArmed_ = false;
    shortPending_ = false;
}

Gp1Button::Event Gp1Button::update() {
    const bool raw = isPressed();
    const uint32_t now = millis();

    if (raw != raw_) {
        raw_ = raw;
        lastEdgeMs_ = now;
    }

    if (now - lastEdgeMs_ >= kDebounceMs && raw != stable_) {
        stable_ = raw;
        if (stable_) {
            pressedAtMs_ = now;
            longFired_ = false;
            pressArmed_ = armed_;
        } else {
            if (pressArmed_ && !longFired_ && now - pressedAtMs_ < kLongPressMs) {
                shortPending_ = true;
            }
            armed_ = true;
        }
    }

    if (stable_ && armed_ && !longFired_ &&
        now - pressedAtMs_ >= kLongPressMs) {
        longFired_ = true;
        shortPending_ = false;
        return LONG;
    }

    if (shortPending_) {
        shortPending_ = false;
        return SHORT;
    }
    return NONE;
}

bool Gp1Button::isPressed() {
#if CONFIG_BUTTON_ACTIVE_HIGH
    return digitalRead(CONFIG_BUTTON_PIN) == HIGH;
#else
    return digitalRead(CONFIG_BUTTON_PIN) == LOW;
#endif
}
