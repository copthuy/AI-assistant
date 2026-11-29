#ifndef GEMINI_ESP32_TEXT_MATCH_H
#define GEMINI_ESP32_TEXT_MATCH_H

#include <cstddef>

// Small, allocation-free helpers for matching spoken command phrases.
// Matching is ASCII case-insensitive; UTF-8 bytes (Vietnamese diacritics) are
// compared exactly and work best when the phrase table uses lowercase.

// True when `text` contains `phrase` as a whole word/phrase. A neighbouring
// ASCII letter or digit blocks the match, so "stopping" does not match "stop".
bool textContainsPhrase(const char* text, const char* phrase);

// Convenience wrapper for a static phrase table.
bool textContainsAnyPhrase(const char* text, const char* const* phrases,
                           size_t count);

// True when `text` contains `needle` as a substring (ASCII case-insensitive).
// Used to match a spoken label/title against stored names without needing ids.
bool textContainsIgnoreCase(const char* text, const char* needle);

// Folds Vietnamese UTF-8 text to lowercase ASCII for tolerant matching:
// diacritics are removed (ă/â/à -> a, đ -> d, ư -> u, ...), punctuation
// becomes a space, repeated spaces are collapsed, and leading/trailing spaces
// are dropped. `out` is always NUL-terminated when cap > 0.
void textNormalize(const char* in, char* out, size_t cap);

#endif  // GEMINI_ESP32_TEXT_MATCH_H
