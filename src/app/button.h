#ifndef GEMINI_ESP32_BUTTON_H
#define GEMINI_ESP32_BUTTON_H

#include <Arduino.h>

// Debounced GP1 button with short/long-press events.
class Gp1Button {
public:
    enum Event : uint8_t { NONE, SHORT, LONG };

    void begin();
    Event update();

private:
    static bool isPressed();

    bool raw_ = false;
    bool stable_ = false;
    bool armed_ = false;
    bool longFired_ = false;
    bool pressArmed_ = false;
    bool shortPending_ = false;
    uint32_t lastEdgeMs_ = 0;
    uint32_t pressedAtMs_ = 0;
};

#endif  // GEMINI_ESP32_BUTTON_H
