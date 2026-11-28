#include "text_match.h"

#include <cctype>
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
