#ifndef GEMINI_ESP32_ROBOEYES_DISPLAY_IMPL_H
#define GEMINI_ESP32_ROBOEYES_DISPLAY_IMPL_H

// Private implementation shared by the display translation units. Not part of
// the public RoboEyesDisplay interface.

#include "display_canvas.h"

#undef DEFAULT
#include "FluxGarage_RoboEyes.h"

struct RoboEyesImpl {
    RoboEyesImpl() : eyes(canvas) {}
    display::Canvas canvas;
    RoboEyes<display::Canvas> eyes;
};

#endif  // GEMINI_ESP32_ROBOEYES_DISPLAY_IMPL_H
