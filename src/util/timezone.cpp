#include "timezone.h"

#include "config.h"

static const TimezoneEntry kTimezones[] = {
    {"Asia/Ho_Chi_Minh", "ICT-7",  "Việt Nam - Hồ Chí Minh"},
    {"Asia/Saigon",      "ICT-7",  "Việt Nam - Sài Gòn"},
    {"Asia/Bangkok",     "ICT-7",  "Thái Lan - Bangkok"},
    {"Asia/Singapore",   "SGT-8",  "Singapore"},
    {"Asia/Kuala_Lumpur","MYT-8",  "Malaysia - Kuala Lumpur"},
    {"Asia/Shanghai",    "CST-8",  "Trung Quốc - Thượng Hải"},
    {"Asia/Hong_Kong",   "HKT-8",  "Hồng Kông"},
    {"Asia/Taipei",      "CST-8",  "Đài Bắc"},
    {"Asia/Tokyo",       "JST-9",  "Nhật Bản - Tokyo"},
    {"Asia/Seoul",       "KST-9",  "Hàn Quốc - Seoul"},
    {"Asia/Kolkata",     "IST-5:30", "Ấn Độ - Kolkata"},
    {"Asia/Dubai",       "GST-4",  "Dubai"},
    {"Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3", "Sydney"},
    {"Pacific/Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3",  "New Zealand"},
    {"Europe/London",    "GMT0BST,M3.5.0/1,M10.5.0",     "London"},
    {"Europe/Paris",     "CET-1CEST,M3.5.0,M10.5.0/3",   "Paris"},
    {"Europe/Berlin",    "CET-1CEST,M3.5.0,M10.5.0/3",   "Berlin"},
    {"America/New_York","EST5EDT,M3.2.0,M11.1.0",        "New York"},
    {"America/Chicago", "CST6CDT,M3.2.0,M11.1.0",        "Chicago"},
    {"America/Denver",  "MST7MDT,M3.2.0,M11.1.0",        "Denver"},
    {"America/Los_Angeles","PST8PDT,M3.2.0,M11.1.0",     "Los Angeles"},
    {"UTC",             "UTC0",   "UTC"},
};

const TimezoneEntry* timezoneEntries(size_t* count) {
    if (count != nullptr) {
        *count = sizeof(kTimezones) / sizeof(kTimezones[0]);
    }
    return kTimezones;
}

String timezoneDefaultIana() {
    return "Asia/Ho_Chi_Minh";
}

String timezonePosix(const String& iana) {
    size_t count = 0;
    const TimezoneEntry* entries = timezoneEntries(&count);
    for (size_t i = 0; i < count; ++i) {
        if (iana == entries[i].iana) {
            return entries[i].posix;
        }
    }
    return NTP_TZ;
}

String timezoneOptionsHtml(const String& selectedIana) {
    String html;
    size_t count = 0;
    const TimezoneEntry* entries = timezoneEntries(&count);
    for (size_t i = 0; i < count; ++i) {
        html += "<option value=\"";
        html += entries[i].iana;
        html += "\"";
        if (selectedIana == entries[i].iana) {
            html += " selected";
        }
        html += ">";
        html += entries[i].label;
        html += "</option>";
    }
    return html;
}
