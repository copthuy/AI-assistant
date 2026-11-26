#include "lunar_calendar.h"

#include <cmath>
#include <cstdio>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMoonPhase = 29.530588853;
constexpr int kTimezone = 7;  // Vietnamese lunar calendar is UTC+7
constexpr double kDegToRad = kPi / 180.0;

const char* const kCan[] = {
    "Giáp", "Ất", "Bính", "Đinh", "Mậu",
    "Kỷ", "Canh", "Tân", "Nhâm", "Quý",
};

const char* const kChi[] = {
    "Tý", "Sửu", "Dần", "Mão", "Thìn", "Tỵ",
    "Ngọ", "Mùi", "Thân", "Dậu", "Tuất", "Hợi",
};

const char* const kWholeDayNames[] = {
    "Chủ Nhật", "Thứ 2", "Thứ 3", "Thứ 4", "Thứ 5", "Thứ 6", "Thứ 7",
};

const char* const kLunarMonths[] = {
    "",
    "Giêng", "Hai", "Ba", "Tư", "Năm", "Sáu",
    "Bảy", "Tám", "Chín", "Mười", "Mười Một", "Chạp",
};

const char* const kSolarTerms[] = {
    "Xuân Phân", "Thanh Minh", "Cốc Vũ", "Lập Hạ",
    "Tiểu Mãn", "Mang Chủng", "Hạ Chí", "Tiểu Thử",
    "Đại Thử", "Lập Thu", "Xử Thử", "Bạch Lộ",
    "Thu Phân", "Hàn Lộ", "Sương Giáng", "Lập Đông",
    "Tiểu Tuyết", "Đại Tuyết", "Đông Chí", "Tiểu Hàn",
    "Đại Hàn", "Lập Xuân", "Vũ Thủy", "Kinh Trập",
};

int32_t ifloor(double value) {
    return static_cast<int32_t>(std::floor(value));
}

double sinDeg(double degrees) {
    return std::sin(degrees * kDegToRad);
}

int32_t jdFromDate(int day, int month, int year) {
    const int32_t a = ifloor((14 - month) / 12.0);
    const int32_t y = year + 4800 - a;
    const int32_t m = month + 12 * a - 3;
    int32_t jd = day + ifloor((153 * m + 2) / 5.0) + 365 * y +
                 ifloor(y / 4.0) - ifloor(y / 100.0) + ifloor(y / 400.0) -
                 32045;
    if (jd < 2299161) {
        jd = day + ifloor((153 * m + 2) / 5.0) + 365 * y +
             ifloor(y / 4.0) - 32083;
    }
    return jd;
}

void jdToDate(int32_t jd, int& day, int& month, int& year) {
    int32_t a;
    int32_t b;
    int32_t c;
    if (jd > 2299160) {
        a = jd + 32044;
        b = ifloor((4 * a + 3) / 146097.0);
        c = a - ifloor((b * 146097) / 4.0);
    } else {
        b = 0;
        c = jd + 32082;
    }
    const int32_t d = ifloor((4 * c + 3) / 1461.0);
    const int32_t e = c - ifloor((1461 * d) / 4.0);
    const int32_t m = ifloor((5 * e + 2) / 153.0);
    day = e - ifloor((153 * m + 2) / 5.0) + 1;
    month = m + 3 - 12 * ifloor(m / 10.0);
    year = b * 100 + d - 4800 + ifloor(m / 10.0);
}

int32_t getNewMoonDay(int32_t k) {
    const double t = k / 1236.85;
    const double t2 = t * t;
    const double t3 = t2 * t;
    double jd1 = 2415020.75933 + 29.53058868 * k + 0.0001178 * t2 -
                 0.000000155 * t3;
    jd1 += 0.00033 * sinDeg(166.56 + 132.87 * t - 0.009173 * t2);

    const double m = 359.2242 + 29.10535608 * k - 0.0000333 * t2 -
                     0.00000347 * t3;
    const double mpr = 306.0253 + 385.81691806 * k + 0.0107306 * t2 +
                       0.00001236 * t3;
    const double f = 21.2964 + 390.67050646 * k - 0.0016528 * t2 -
                     0.00000239 * t3;

    double c1 = (0.1734 - 0.000393 * t) * sinDeg(m);
    c1 += 0.0021 * sinDeg(2 * m) - 0.4068 * sinDeg(mpr) +
          0.0161 * sinDeg(2 * mpr);
    c1 -= 0.0004 * sinDeg(3 * mpr) + 0.0104 * sinDeg(2 * f) -
          0.0051 * sinDeg(m + mpr);
    c1 -= 0.0074 * sinDeg(m - mpr) - 0.0004 * sinDeg(2 * f + m) +
          0.0004 * sinDeg(2 * f - m);
    c1 -= 0.0006 * sinDeg(2 * f + mpr) - 0.001 * sinDeg(2 * f - mpr) -
          0.0005 * sinDeg(2 * mpr + m);

    const double deltaT =
        (t < -11) ? 0.001 + 0.000839 * t + 0.0002261 * t2 -
                        0.00000845 * t3 - 0.000000081 * t * t3
                  : -0.000278 + 0.000265 * t + 0.000262 * t2;
    return ifloor(jd1 + c1 - deltaT + 0.5 + kTimezone / 24.0);
}

double getSunLongitudeRad(double jdn) {
    const double t = (jdn - 2451545.0) / 36525.0;
    const double t2 = t * t;
    const double m = 357.5291 + 35999.0503 * t - 0.0001559 * t2 -
                     0.00000048 * t * t2;
    const double l0 = 280.46645 + 36000.76983 * t + 0.0003032 * t2;
    double dl = (1.9146 - 0.004817 * t - 0.000014 * t2) * sinDeg(m);
    dl += (0.019993 - 0.000101 * t) * sinDeg(2 * m) + 0.00029 * sinDeg(3 * m);
    const double o = 125.04 - 1934.136 * t;
    double l = l0 + dl - 0.00569 - 0.00478 * sinDeg(o);
    l *= kDegToRad;
    l -= kPi * 2 * ifloor(l / (kPi * 2));
    return l;
}

int32_t getSunZodiac(double jdn) {
    const double t = (jdn - 2451545.5 - kTimezone / 24.0) / 36525.0;
    const double t2 = t * t;
    const double m = 357.52910 + 35999.05030 * t - 0.0001559 * t2 -
                     0.00000048 * t * t2;
    const double l0 = 280.46645 + 36000.76983 * t + 0.0003032 * t2;
    double dl = (1.9146 - 0.004817 * t - 0.000014 * t2) * sinDeg(m);
    dl += (0.019993 - 0.000101 * t) * sinDeg(2 * m) + 0.00029 * sinDeg(3 * m);
    double l = (l0 + dl) * kDegToRad;
    l -= kPi * 2 * ifloor(l / (kPi * 2));
    return ifloor(l / kPi * 6);
}

int32_t getSolarTerm(double jdn) {
    return ifloor(getSunLongitudeRad(jdn + 1.0 - 0.5 - kTimezone / 24.0) /
                  kPi * 12);
}

int32_t getLunarMonth11(int year) {
    const int32_t off = jdFromDate(31, 12, year) - 2415021;
    const int32_t k = ifloor(off / kMoonPhase);
    int32_t nm = getNewMoonDay(k);
    if (getSunZodiac(nm) >= 9) {
        nm = getNewMoonDay(k - 1);
    }
    return nm;
}

int32_t getLeapMonthOffset(int32_t a11) {
    const int32_t k = ifloor((a11 - 2415021.076998695) / kMoonPhase + 0.5);
    int32_t last = 0;
    int32_t i = 1;
    int32_t arc = getSunZodiac(getNewMoonDay(k + i));
    do {
        last = arc;
        ++i;
        arc = getSunZodiac(getNewMoonDay(k + i));
    } while (arc != last && i < 14);
    return i - 1;
}

void solarToLunar(int day, int month, int year, int& lunarDay,
                  int& lunarMonth, int& lunarYear, bool& lunarLeap) {
    const int32_t dayNumber = jdFromDate(day, month, year);
    const int32_t k = ifloor((dayNumber - 2415021.076998695) / kMoonPhase);
    int32_t monthStart = getNewMoonDay(k + 1);
    if (monthStart > dayNumber) {
        monthStart = getNewMoonDay(k);
    }

    int32_t a11 = getLunarMonth11(year);
    int32_t b11 = a11;
    if (a11 >= monthStart) {
        lunarYear = year;
        a11 = getLunarMonth11(year - 1);
    } else {
        lunarYear = year + 1;
        b11 = getLunarMonth11(year + 1);
    }

    lunarDay = dayNumber - monthStart + 1;
    const int32_t diff = ifloor((monthStart - a11) / 29.0);
    lunarLeap = false;
    lunarMonth = diff + 11;

    if (b11 - a11 > 365) {
        const int32_t leapMonthDiff = getLeapMonthOffset(a11);
        if (diff >= leapMonthDiff) {
            lunarMonth = diff + 10;
            if (diff == leapMonthDiff) {
                lunarLeap = true;
            }
        }
    }
    if (lunarMonth > 12) {
        lunarMonth -= 12;
    }
    if (lunarMonth >= 11 && diff < 4) {
        --lunarYear;
    }
}

void lunarToSolar(int lunarDay, int lunarMonth, int lunarYear, bool lunarLeap,
                  int& solarDay, int& solarMonth, int& solarYear) {
    int32_t a11;
    int32_t b11;
    if (lunarMonth < 11) {
        a11 = getLunarMonth11(lunarYear - 1);
        b11 = getLunarMonth11(lunarYear);
    } else {
        a11 = getLunarMonth11(lunarYear);
        b11 = getLunarMonth11(lunarYear + 1);
    }

    int32_t off = lunarMonth - 11;
    if (off < 0) {
        off += 12;
    }

    if (b11 - a11 > 365) {
        const int32_t leapOff = getLeapMonthOffset(a11);
        int32_t leapMonth = leapOff - 2;
        if (leapMonth < 0) {
            leapMonth += 12;
        }
        if (lunarLeap && lunarMonth != leapMonth) {
            solarDay = 0;
            solarMonth = 0;
            solarYear = 0;
            return;
        }
        if (lunarLeap || off >= leapOff) {
            ++off;
        }
    }

    const int32_t k = ifloor(0.5 + (a11 - 2415021.076998695) / kMoonPhase);
    const int32_t monthStart = getNewMoonDay(k + off);
    jdToDate(monthStart + lunarDay - 1, solarDay, solarMonth, solarYear);
}

}  // namespace

int lunarDayOfWeek(int year, int month, int day) {
    static const int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (month < 3) {
        --year;
    }
    return (year + year / 4 - year / 100 + year / 400 +
            offsets[month - 1] + day) % 7;
}

bool lunarIsLeapYear(int year) {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int lunarDaysInMonth(int year, int month) {
    static const int days[] = {31, 28, 31, 30, 31, 30,
                               31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 0;
    }
    if (month == 2 && lunarIsLeapYear(year)) {
        return 29;
    }
    return days[month - 1];
}

LunarDate lunarFromDate(int year, int month, int day, int dayOfWeek) {
    LunarDate cal;
    cal.solarDay = day;
    cal.solarMonth = month;
    cal.solarYear = year;
    cal.dayOfWeek = (dayOfWeek >= 0 && dayOfWeek <= 6)
                        ? dayOfWeek
                        : lunarDayOfWeek(year, month, day);

    solarToLunar(day, month, year, cal.lunarDay, cal.lunarMonth,
                 cal.lunarYear, cal.lunarLeap);

    cal.jd = jdFromDate(day, month, year);
    cal.sunTermIndex = getSolarTerm(cal.jd);

    int firstDay = 0;
    int firstMonth = 0;
    int firstYear = 0;
    lunarToSolar(1, cal.lunarMonth, cal.lunarYear, cal.lunarLeap, firstDay,
                 firstMonth, firstYear);
    const int32_t jd1st = jdFromDate(firstDay, firstMonth, firstYear);
    int testSolarDay = 0;
    int testSolarMonth = 0;
    int testSolarYear = 0;
    jdToDate(jd1st + 29, testSolarDay, testSolarMonth, testSolarYear);
    int testLunarDay = 0;
    int testLunarMonth = 0;
    int testLunarYear = 0;
    bool testLeap = false;
    solarToLunar(testSolarDay, testSolarMonth, testSolarYear, testLunarDay,
                 testLunarMonth, testLunarYear, testLeap);
    cal.monthLength =
        (testLunarMonth == cal.lunarMonth && testLunarYear == cal.lunarYear)
            ? 30
            : 29;
    return cal;
}

const char* lunarWeekdayName(int dayOfWeek) {
    if (dayOfWeek < 0 || dayOfWeek > 6) {
        return "";
    }
    return kWholeDayNames[dayOfWeek];
}

const char* lunarMonthName(int lunarMonth) {
    if (lunarMonth < 1 || lunarMonth > 12) {
        return "";
    }
    return kLunarMonths[lunarMonth];
}

const char* lunarSolarTermName(int index) {
    if (index < 0 || index > 23) {
        return "";
    }
    return kSolarTerms[index];
}

void lunarYearCanChi(int lunarYear, char* out, size_t outLen) {
    const int can = (lunarYear + 6) % 10;
    const int chi = (lunarYear + 8) % 12;
    snprintf(out, outLen, "%s %s", kCan[can], kChi[chi]);
}

void lunarMonthCanChi(int lunarYear, int lunarMonth, char* out, size_t outLen) {
    const int can = (lunarYear * 12 + lunarMonth + 3) % 10;
    const int chi = (lunarMonth + 1) % 12;
    snprintf(out, outLen, "%s %s", kCan[can], kChi[chi]);
}

void lunarDayCanChi(int32_t jd, char* out, size_t outLen) {
    const int can = (jd + 9) % 10;
    const int chi = (jd + 1) % 12;
    snprintf(out, outLen, "%s %s", kCan[can], kChi[chi]);
}
