#ifndef GEMINI_ESP32_DISPLAY_CANVAS_H
#define GEMINI_ESP32_DISPLAY_CANVAS_H

#include <Arduino.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "config.h"

// Low-level SSD1306 canvas and panel initialisation. Rendering code in
// roboeyes_display.cc only sees this small drawing surface.
namespace display {

constexpr int kWidth = DISPLAY_WIDTH;
constexpr int kHeight = DISPLAY_HEIGHT;

void InitPanel();
void WriteCommand(uint8_t cmd, const uint8_t* params = nullptr,
                  size_t len = 0);
void WriteData(const uint8_t* data, size_t len);

class Canvas {
public:
    Canvas() { clearDisplay(); }

    void clearDisplay() {
        memset(buffer_, 0, sizeof(buffer_));
    }

    void display() {
        const uint8_t col_range[2] = {0, (uint8_t)(kWidth - 1)};
        const uint8_t page_range[2] = {0, (uint8_t)(kHeight / 8 - 1)};
        WriteCommand(0x21, col_range, 2);
        WriteCommand(0x22, page_range, 2);
        WriteData(buffer_, sizeof(buffer_));
    }

    void setPixel(int x, int y, uint8_t color) {
        if (x < 0 || x >= kWidth || y < 0 || y >= kHeight) {
            return;
        }
        const int index = (y / 8) * kWidth + x;
        const uint8_t mask = (uint8_t)(1U << (y % 8));
        if (color) {
            buffer_[index] |= mask;
        } else {
            buffer_[index] &= (uint8_t)~mask;
        }
    }

    void fillRect(int x, int y, int w, int h, uint8_t color) {
        if (w <= 0 || h <= 0) {
            return;
        }
        int x0 = std::max(0, x);
        int y0 = std::max(0, y);
        int x1 = std::min(kWidth, x + w);
        int y1 = std::min(kHeight, y + h);
        for (int yy = y0; yy < y1; ++yy) {
            for (int xx = x0; xx < x1; ++xx) {
                setPixel(xx, yy, color);
            }
        }
    }

    void fillRoundRect(int x, int y, int w, int h, int r, uint8_t color) {
        if (w <= 0 || h <= 0) {
            return;
        }
        if (r < 0) {
            r = 0;
        }
        r = std::min(r, std::min(w / 2, h / 2));
        fillRect(x, y + r, w, h - 2 * r, color);
        for (int dy = 0; dy < r; ++dy) {
            const int inset =
                r - (int)std::sqrt((double)(r * r - (r - dy) * (r - dy)));
            fillRect(x + inset, y + dy, w - 2 * inset, 1, color);
            fillRect(x + inset, y + h - 1 - dy, w - 2 * inset, 1, color);
        }
    }

    // Draw an MSB-first 1-bit bitmap (the format used by ClockBox icons).
    // `w` is rounded up to a whole byte per row; `scale` enlarges the icon.
    void drawBitmap(int x, int y, const uint8_t* bitmap, int w, int h,
                    uint8_t color, int scale = 1) {
        if (bitmap == nullptr || w <= 0 || h <= 0 || scale <= 0) {
            return;
        }
        const int bytes_per_row = (w + 7) / 8;
        for (int row = 0; row < h; ++row) {
            for (int col = 0; col < w; ++col) {
                if ((bitmap[row * bytes_per_row + (col >> 3)] &
                     (0x80 >> (col & 7))) == 0) {
                    continue;
                }
                if (scale == 1) {
                    setPixel(x + col, y + row, color);
                } else {
                    fillRect(x + col * scale, y + row * scale, scale, scale,
                             color);
                }
            }
        }
    }

    void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2,
                      uint8_t color) {
        const int minX = std::max(0, std::min(x0, std::min(x1, x2)));
        const int maxX = std::min(kWidth - 1, std::max(x0, std::max(x1, x2)));
        const int minY = std::max(0, std::min(y0, std::min(y1, y2)));
        const int maxY = std::min(kHeight - 1, std::max(y0, std::max(y1, y2)));

        auto edge = [](int ax, int ay, int bx, int by, int px, int py) {
            return (long)(px - ax) * (by - ay) -
                   (long)(py - ay) * (bx - ax);
        };

        for (int y = minY; y <= maxY; ++y) {
            for (int x = minX; x <= maxX; ++x) {
                const long w0 = edge(x1, y1, x2, y2, x, y);
                const long w1 = edge(x2, y2, x0, y0, x, y);
                const long w2 = edge(x0, y0, x1, y1, x, y);
                if ((w0 >= 0 && w1 >= 0 && w2 >= 0) ||
                    (w0 <= 0 && w1 <= 0 && w2 <= 0)) {
                    setPixel(x, y, color);
                }
            }
        }
    }

private:
    uint8_t buffer_[kWidth * kHeight / 8];
};

}  // namespace display

#endif  // GEMINI_ESP32_DISPLAY_CANVAS_H
