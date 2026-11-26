#ifndef GEMINI_ESP32_DISPLAY_TEXT_H
#define GEMINI_ESP32_DISPLAY_TEXT_H

#include <ctime>
#include <cstdint>

#include <lvgl.h>

#include "display_canvas.h"

// UTF-8 text rendering helpers for the SSD1306 canvas. Vietnamese glyphs use
// the generated Vietnamese font; missing glyphs fall back to the CJK font.
namespace display {

uint32_t DecodeUtf8(const char*& p);
int GlyphAdvance(uint32_t cp);
void DrawGlyph(Canvas& canvas, uint32_t cp, int x, int y, uint8_t color = 1);

int TextWidth(const char* text);

void DrawTextAt(Canvas& canvas, const char* text, int x, int y,
                uint8_t color = 1);

int GlyphAdvanceFont(const lv_font_t* font, uint32_t cp);
void DrawGlyphFont(Canvas& canvas, const lv_font_t* font, uint32_t cp, int x,
                   int y, uint8_t color = 1);

// Compact 5x7 ASCII glyphs for the solar calendar grid (digits and T2..CN).
int TextWidth5x7(const char* text);
void DrawText5x7(Canvas& canvas, const char* text, int x, int y,
                 uint8_t color = 1);

bool GetLocalTimeNow(struct tm& out);

}  // namespace display

#endif  // GEMINI_ESP32_DISPLAY_TEXT_H
