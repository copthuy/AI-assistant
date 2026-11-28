#ifndef GEMINI_ESP32_SCREEN_APP_H
#define GEMINI_ESP32_SCREEN_APP_H

#include <cstddef>
#include <cstdint>

// Voice-tool glue for the calendar and lunar screens. Kept separate from the
// Gemini protocol code so the tool handlers stay small.

bool screenShowMonthCalendarTool(int year, int month, char* result,
                                 size_t resultLen);
// day/month/year select a solar date; any zero component falls back to the
// current date. day_offset (e.g. 1 = tomorrow, -1 = yesterday) takes priority
// when non-zero.
bool screenShowLunarCalendarTool(int year, int month, int day, int dayOffset,
                                 char* result, size_t resultLen);
bool screenDismissTool(char* result, size_t resultLen);

// Show an arbitrary preformatted list on the event-list screen.
void screenShowList(const char* text, uint32_t holdMs);

bool screenAppActive();
bool screenAppDismiss();

#endif  // GEMINI_ESP32_SCREEN_APP_H
