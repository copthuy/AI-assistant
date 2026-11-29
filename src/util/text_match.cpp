#include "text_match.h"

#include <cctype>
#include <cstdint>
#include <cstring>

namespace {

char lowerAscii(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

bool matchesAt(const char* text, const char* phrase) {
    for (size_t i = 0; phrase[i] != '\0'; ++i) {
        if (text[i] == '\0' || lowerAscii(text[i]) != lowerAscii(phrase[i])) {
            return false;
        }
    }
    return true;
}

bool isWordByte(char c) {
    return std::isalnum((unsigned char)c) != 0;
}

uint32_t decodeUtf8(const char*& p) {
    const uint8_t c = (uint8_t)*p++;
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

// Returns the ASCII base letter for a Vietnamese code point, 0 to drop the
// code point (combining marks and unsupported scripts), or the ASCII character
// itself. Precomposed Vietnamese vowels are grouped so no large table is
// needed.
char foldVietnamese(uint32_t cp) {
    if (cp < 0x80) {
        return (char)cp;
    }
    if (cp >= 0x0300 && cp <= 0x0323) {
        return 0;  // NFD combining marks
    }
    if (cp >= 0x1EA0 && cp <= 0x1EB7) {
        return 'a';
    }
    if (cp >= 0x1EB8 && cp <= 0x1EC7) {
        return 'e';
    }
    if (cp >= 0x1EC8 && cp <= 0x1ECB) {
        return 'i';
    }
    if (cp >= 0x1ECC && cp <= 0x1EE3) {
        return 'o';
    }
    if (cp >= 0x1EE4 && cp <= 0x1EF1) {
        return 'u';
    }
    if (cp >= 0x1EF2 && cp <= 0x1EF9) {
        return 'y';
    }
    if ((cp >= 0x00C0 && cp <= 0x00C5) ||
        (cp >= 0x00E0 && cp <= 0x00E5) || cp == 0x0102 || cp == 0x0103) {
        return 'a';
    }
    if ((cp >= 0x00C8 && cp <= 0x00CB) ||
        (cp >= 0x00E8 && cp <= 0x00EB)) {
        return 'e';
    }
    if ((cp >= 0x00CC && cp <= 0x00CF) ||
        (cp >= 0x00EC && cp <= 0x00EF) || cp == 0x0128 || cp == 0x0129) {
        return 'i';
    }
    if ((cp >= 0x00D2 && cp <= 0x00D6) ||
        (cp >= 0x00F2 && cp <= 0x00F6) || cp == 0x01A0 || cp == 0x01A1) {
        return 'o';
    }
    if ((cp >= 0x00D9 && cp <= 0x00DC) ||
        (cp >= 0x00F9 && cp <= 0x00FC) || cp == 0x0168 || cp == 0x0169 ||
        cp == 0x01AF || cp == 0x01B0) {
        return 'u';
    }
    if (cp == 0x00D0 || cp == 0x00F0 || cp == 0x0110 || cp == 0x0111) {
        return 'd';
    }
    if (cp == 0x00D1 || cp == 0x00F1) {
        return 'n';
    }
    if (cp == 0x00DD || cp == 0x00FD || cp == 0x00FF) {
        return 'y';
    }
    return 0;
}

}  // namespace

bool textContainsPhrase(const char* text, const char* phrase) {
    if (text == nullptr || phrase == nullptr || phrase[0] == '\0') {
        return false;
    }

    const size_t phraseLen = strlen(phrase);
    for (const char* p = text; *p != '\0'; ++p) {
        if (!matchesAt(p, phrase)) {
            continue;
        }
        const bool leftOk = p == text || !isWordByte(p[-1]);
        const bool rightOk = !isWordByte(p[phraseLen]);
        if (leftOk && rightOk) {
            return true;
        }
    }
    return false;
}

bool textContainsAnyPhrase(const char* text, const char* const* phrases,
                           size_t count) {
    if (text == nullptr || phrases == nullptr) {
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        if (textContainsPhrase(text, phrases[i])) {
            return true;
        }
    }
    return false;
}

bool textContainsIgnoreCase(const char* text, const char* needle) {
    if (text == nullptr || needle == nullptr || needle[0] == '\0') {
        return false;
    }
    const size_t needleLen = strlen(needle);
    for (const char* p = text; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < needleLen && p[i] != '\0' &&
               lowerAscii(p[i]) == lowerAscii(needle[i])) {
            ++i;
        }
        if (i == needleLen) {
            return true;
        }
    }
    return false;
}

void textNormalize(const char* in, char* out, size_t cap) {
    if (out == nullptr || cap == 0) {
        return;
    }
    out[0] = '\0';
    if (in == nullptr) {
        return;
    }

    size_t n = 0;
    bool pendingSpace = false;
    for (const char* p = in; *p != '\0';) {
        char c = foldVietnamese(decodeUtf8(p));
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c + ('a' - 'A'));
        }
        const bool word = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (!word) {
            if (n > 0) {
                pendingSpace = true;
            }
            continue;
        }
        if (pendingSpace && n + 1 < cap) {
            out[n++] = ' ';
        }
        pendingSpace = false;
        if (n + 1 >= cap) {
            break;
        }
        out[n++] = c;
    }
    out[n] = '\0';
}
