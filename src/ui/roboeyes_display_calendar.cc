#include "roboeyes_display.h"

#include <cstdio>
#include <ctime>

#include "config.h"
#include "display_canvas.h"
#include "display_text.h"
#include "lunar_calendar.h"

using display::DrawText5x7;
using display::DrawTextAt;
using display::GetLocalTimeNow;
using display::kHeight;
using display::kWidth;
using display::TextWidth;
using display::TextWidth5x7;

void RoboEyesDisplay::DrawMonthCalendar() {
    display::Canvas& canvas = CanvasRef();
    canvas.clearDisplay();

    struct tm tm_now = {};
    const bool haveNow = GetLocalTimeNow(tm_now);

    int year = calendarYear_;
    int month = calendarMonth_;
    if (month == 0) {
        if (!haveNow) {
            const char* msg = "Chưa có giờ";
            DrawTextAt(canvas, msg, (kWidth - TextWidth(msg)) / 2, 20);
            canvas.display();
            return;
        }
        month = tm_now.tm_mon + 1;
    }
    if (year == 0) {
        if (!haveNow) {
            const char* msg = "Chưa có giờ";
            DrawTextAt(canvas, msg, (kWidth - TextWidth(msg)) / 2, 20);
            canvas.display();
            return;
        }
        year = tm_now.tm_year + 1900;
    }

    static const char* const kDayHeaders[] = {"T2", "T3", "T4", "T5",
                                              "T6", "T7", "CN"};
    constexpr int kCellWidth = 18;
    for (int col = 0; col < 7; ++col) {
        const int textWidth = TextWidth5x7(kDayHeaders[col]);
        DrawText5x7(canvas, kDayHeaders[col],
                    col * kCellWidth + (kCellWidth - textWidth) / 2, 0);
    }

    // Monday-first grid. tm_wday uses Sunday=0, so shift it.
    const int startCol = (lunarDayOfWeek(year, month, 1) + 6) % 7;
    const int days = lunarDaysInMonth(year, month);

    for (int row = 0; row < 6; ++row) {
        const int y = 10 + row * 9;
        for (int col = 0; col < 7; ++col) {
            const int day = row * 7 + col - startCol + 1;
            if (day < 1 || day > days) {
                continue;
            }

            char number[4];
            snprintf(number, sizeof(number), "%d", day);
            const int textWidth = TextWidth5x7(number);
            const int x = col * kCellWidth + (kCellWidth - textWidth) / 2;
            const bool isToday =
                haveNow && year == tm_now.tm_year + 1900 &&
                month == tm_now.tm_mon + 1 && day == tm_now.tm_mday;
            if (isToday) {
                canvas.fillRect(col * kCellWidth + 1, y - 1, 16, 9, 1);
                DrawText5x7(canvas, number, x, y, 0);
            } else {
                DrawText5x7(canvas, number, x, y, 1);
            }
        }
    }

    canvas.display();
}

void RoboEyesDisplay::DrawLunarCalendar() {
    display::Canvas& canvas = CanvasRef();
    canvas.clearDisplay();

    int year = lunarYear_;
    int month = lunarMonth_;
    int day = lunarDay_;
    if (year == 0 || month == 0 || day == 0) {
        struct tm tm_now = {};
        if (!GetLocalTimeNow(tm_now)) {
            const char* msg = "Chưa có giờ";
            DrawTextAt(canvas, msg, (kWidth - TextWidth(msg)) / 2, 20);
            canvas.display();
            return;
        }
        year = tm_now.tm_year + 1900;
        month = tm_now.tm_mon + 1;
        day = tm_now.tm_mday;
    }
    const LunarDate lunar = lunarFromDate(year, month, day,
                                          lunarDayOfWeek(year, month, day));

    char line[64];
    snprintf(line, sizeof(line), "%s, %02d/%02d/%04d",
             lunarWeekdayName(lunar.dayOfWeek), day, month, year);
    DrawTextAt(canvas, line, 0, 0);

    char canChi[24];

    lunarYearCanChi(lunar.lunarYear, canChi, sizeof(canChi));
    snprintf(line, sizeof(line), "Năm %s", canChi);
    DrawTextAt(canvas, line, 0, 11);

    lunarMonthCanChi(lunar.lunarYear, lunar.lunarMonth, canChi,
                     sizeof(canChi));
    char monthLabel[24];
    if (lunar.lunarLeap) {
        snprintf(monthLabel, sizeof(monthLabel), "%s nhuận",
                 lunarMonthName(lunar.lunarMonth));
    } else {
        snprintf(monthLabel, sizeof(monthLabel), "%s (%s)",
                 lunarMonthName(lunar.lunarMonth),
                 lunar.monthLength == 30 ? "đủ" : "thiếu");
    }
    snprintf(line, sizeof(line), "Tháng %s · %s", monthLabel, canChi);
    if (TextWidth(line) > kWidth) {
        // "Mười Một" plus its Can Chi can exceed the panel; fall back to the
        // numeric month so the full line stays readable.
        snprintf(line, sizeof(line), "Tháng %d%s · %s", lunar.lunarMonth,
                 lunar.lunarLeap ? " nhuận" : "", canChi);
    }
    DrawTextAt(canvas, line, 0, 24);

    lunarDayCanChi(lunar.jd, canChi, sizeof(canChi));
    snprintf(line, sizeof(line), "Ngày: %s (%d)", canChi, lunar.lunarDay);
    DrawTextAt(canvas, line, 0, 35);

    snprintf(line, sizeof(line), "Tiết: %s",
             lunarSolarTermName(lunar.sunTermIndex));
    DrawTextAt(canvas, line, 0, 48);

    canvas.display();
}

