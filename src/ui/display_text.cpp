#include "display_text.h"

#include <cstring>

LV_FONT_DECLARE(font_vietnamese_10_1);
LV_FONT_DECLARE(font_cjk_10_1);
#define UI_FONT font_vietnamese_10_1

namespace display {
namespace {

// Prefer the Vietnamese font; fall back to the small CJK font for the
// Chinese wake-word phrase shown in the startup hint.
const lv_font_t* ResolveFont(uint32_t cp, lv_font_glyph_dsc_t* dsc) {
    lv_font_glyph_dsc_t tmp = {};
    if (lv_font_get_glyph_dsc(&UI_FONT, &tmp, cp, 0)) {
        *dsc = tmp;
        return &UI_FONT;
    }
    if (lv_font_get_glyph_dsc(&font_cjk_10_1, &tmp, cp, 0)) {
        *dsc = tmp;
        return &font_cjk_10_1;
    }
    lv_font_get_glyph_dsc(&UI_FONT, &tmp, '?', 0);
    *dsc = tmp;
    return &UI_FONT;
}

// Compact 5x7 ASCII glyphs for the solar calendar grid. The full Vietnamese
// font has tall diacritics and a 15 px line height, which cannot fit six date
// rows plus a header on a 64 px panel. The calendar only needs digits and
// "T2".."CN", so the ClockBox-style 5x7 cell font is the right tool here.
const uint8_t* Glyph5x7(char c) {
    static const uint8_t kDigit0[] = {0x3E, 0x51, 0x49, 0x45, 0x3E};
    static const uint8_t kDigit1[] = {0x00, 0x42, 0x7F, 0x40, 0x00};
    static const uint8_t kDigit2[] = {0x42, 0x61, 0x51, 0x49, 0x46};
    static const uint8_t kDigit3[] = {0x21, 0x41, 0x45, 0x4B, 0x31};
    static const uint8_t kDigit4[] = {0x18, 0x14, 0x12, 0x7F, 0x10};
    static const uint8_t kDigit5[] = {0x27, 0x45, 0x45, 0x45, 0x39};
    static const uint8_t kDigit6[] = {0x3C, 0x4A, 0x49, 0x49, 0x30};
    static const uint8_t kDigit7[] = {0x01, 0x71, 0x09, 0x05, 0x03};
    static const uint8_t kDigit8[] = {0x36, 0x49, 0x49, 0x49, 0x36};
    static const uint8_t kDigit9[] = {0x06, 0x49, 0x49, 0x29, 0x1E};
    static const uint8_t kSlash[] = {0x20, 0x10, 0x08, 0x04, 0x02};
    static const uint8_t kLetterT[] = {0x01, 0x01, 0x7F, 0x01, 0x01};
    static const uint8_t kLetterA[] = {0x7E, 0x11, 0x11, 0x11, 0x7E};
    static const uint8_t kLetterC[] = {0x3E, 0x41, 0x41, 0x41, 0x22};
    static const uint8_t kLetterH[] = {0x7F, 0x08, 0x08, 0x08, 0x7F};
    static const uint8_t kLetterN[] = {0x7F, 0x04, 0x08, 0x10, 0x7F};
    static const uint8_t kLetterS[] = {0x46, 0x49, 0x49, 0x49, 0x31};
    static const uint8_t kSpace[] = {0x00, 0x00, 0x00, 0x00, 0x00};

    switch (c) {
        case '0': return kDigit0;
        case '1': return kDigit1;
        case '2': return kDigit2;
        case '3': return kDigit3;
        case '4': return kDigit4;
        case '5': return kDigit5;
        case '6': return kDigit6;
        case '7': return kDigit7;
        case '8': return kDigit8;
        case '9': return kDigit9;
        case '/': return kSlash;
        case 'T': return kLetterT;
        case 'A': return kLetterA;
        case 'C': return kLetterC;
        case 'H': return kLetterH;
        case 'N': return kLetterN;
        case 'S': return kLetterS;
        default: return kSpace;
    }
}

}  // namespace

uint32_t DecodeUtf8(const char*& p) {
    uint8_t c = (uint8_t)*p++;
    if (c < 0x80) {
        return c;
    }
    int extra = 0;
    uint32_t cp = 0;
    if ((c & 0xE0) == 0xC0) {
        cp = c & 0x1F;
        extra = 1;
    } else if ((c & 0xF0) == 0xE0) {
        cp = c & 0x0F;
        extra = 2;
    } else if ((c & 0xF8) == 0xF0) {
        cp = c & 0x07;
        extra = 3;
    } else {
        return '?';
    }
    for (int i = 0; i < extra && *p; ++i) {
        cp = (cp << 6) | ((uint8_t)*p++ & 0x3F);
    }
    return cp;
}

int GlyphAdvance(uint32_t cp) {
    lv_font_glyph_dsc_t dsc = {};
    ResolveFont(cp, &dsc);
    return dsc.adv_w ? dsc.adv_w : 8;
}

void DrawGlyph(Canvas& canvas, uint32_t cp, int x, int y, uint8_t color) {
    lv_font_glyph_dsc_t dsc = {};
    const lv_font_t* font = ResolveFont(cp, &dsc);
    DrawGlyphFont(canvas, font, cp, x, y, color);
}

int TextWidth(const char* text) {
    int width = 0;
    for (const char* p = text; *p;) {
        width += GlyphAdvance(DecodeUtf8(p));
    }
    return width;
}

void DrawTextAt(Canvas& canvas, const char* text, int x, int y,
                uint8_t color) {
    for (const char* p = text; *p;) {
        const uint32_t cp = DecodeUtf8(p);
        DrawGlyph(canvas, cp, x, y, color);
        x += GlyphAdvance(cp);
    }
}

int GlyphAdvanceFont(const lv_font_t* font, uint32_t cp) {
    lv_font_glyph_dsc_t dsc = {};
    if (!lv_font_get_glyph_dsc(font, &dsc, cp, 0)) {
        return 0;
    }
    return dsc.adv_w ? dsc.adv_w : 8;
}

void DrawGlyphFont(Canvas& canvas, const lv_font_t* font, uint32_t cp, int x,
                   int y, uint8_t color) {
    lv_font_glyph_dsc_t dsc = {};
    if (!lv_font_get_glyph_dsc(font, &dsc, cp, 0)) {
        return;
    }
    dsc.req_raw_bitmap = 1;
    const uint8_t* bitmap =
        (const uint8_t*)font->get_glyph_bitmap(&dsc, nullptr);
    if (bitmap == nullptr || dsc.box_w == 0 || dsc.box_h == 0) {
        return;
    }
    const int stride = dsc.stride;
    const int draw_x = x + dsc.ofs_x;
    const int draw_y =
        y + (font->line_height - font->base_line) - dsc.box_h - dsc.ofs_y;
    for (int gy = 0; gy < dsc.box_h; ++gy) {
        for (int gx = 0; gx < dsc.box_w; ++gx) {
            bool on;
            if (stride == 0) {
                const int bit = gy * dsc.box_w + gx;
                on = bitmap[bit >> 3] & (0x80 >> (bit & 7));
            } else {
                on = bitmap[gy * stride + (gx >> 3)] & (0x80 >> (gx & 7));
            }
            if (on) {
                canvas.setPixel(draw_x + gx, draw_y + gy, color);
            }
        }
    }
}

int TextWidth5x7(const char* text) {
    return (int)strlen(text) * 6;
}

void DrawText5x7(Canvas& canvas, const char* text, int x, int y,
                 uint8_t color) {
    for (const char* p = text; *p; ++p) {
        const uint8_t* glyph = Glyph5x7(*p);
        for (int col = 0; col < 5; ++col) {
            const uint8_t bits = glyph[col];
            for (int row = 0; row < 7; ++row) {
                if (bits & (1U << row)) {
                    canvas.setPixel(x + col, y + row, color);
                }
            }
        }
        x += 6;
    }
}

bool GetLocalTimeNow(struct tm& out) {
    const time_t now = time(nullptr);
    localtime_r(&now, &out);
    return out.tm_year >= 2025 - 1900;
}

}  // namespace display
