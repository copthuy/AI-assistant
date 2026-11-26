#include "alarm_store.h"

#include <ArduinoJson.h>
#include <Preferences.h>

namespace {

constexpr const char* kNamespace = "alarm";

}  // namespace

void alarmStoreSave(const Alarm* alarms, uint8_t count) {
    JsonDocument doc;
    JsonArray arr = doc["alarms"].to<JsonArray>();
    for (uint8_t i = 0; i < count; ++i) {
        const Alarm& a = alarms[i];
        JsonObject obj = arr.add<JsonObject>();
        obj["id"] = a.id;
        obj["hour"] = a.hour;
        obj["minute"] = a.minute;
        obj["days"] = a.days;
        obj["epoch"] = a.epoch;
        obj["label"] = a.label;
    }
    String out;
    serializeJson(doc, out);

    Preferences prefs;
    if (!prefs.begin(kNamespace, false)) {
        return;
    }
    prefs.putString("list", out);
    prefs.end();
}

void alarmStoreLoad(Alarm* alarms, uint8_t* count, uint8_t max) {
    if (alarms == nullptr || count == nullptr || max == 0) {
        return;
    }
    *count = 0;

    Preferences prefs;
    if (!prefs.begin(kNamespace, true)) {
        return;
    }

    if (prefs.isKey("list")) {
        const String blob = prefs.getString("list", "");
        prefs.end();

        JsonDocument doc;
        if (deserializeJson(doc, blob) != DeserializationError::Ok) {
            return;
        }
        for (JsonVariantConst item : doc["alarms"].as<JsonArrayConst>()) {
            if (*count >= max) {
                break;
            }
            Alarm a;
            a.id = item["id"] | 0;
            a.hour = item["hour"] | 0;
            a.minute = item["minute"] | 0;
            a.days = item["days"] | 0;
            a.epoch = item["epoch"].as<int64_t>();
            a.label = item["label"] | "";
            const bool validId = a.id >= 1 && a.id <= kMaxAlarms;
            if (!validId || a.hour > 23 || a.minute > 59 || a.epoch <= 0) {
                continue;
            }
            bool duplicate = false;
            for (uint8_t i = 0; i < *count; ++i) {
                if (alarms[i].id == a.id) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                continue;
            }
            alarms[(*count)++] = a;
        }
        return;
    }

    // Migrate the legacy single-alarm layout (epoch/repeat/hour/minute/label).
    const int64_t epoch = prefs.getLong64("epoch", 0);
    const bool repeat = prefs.getBool("repeat", false);
    const uint8_t hour = prefs.getUChar("hour", 0);
    const uint8_t minute = prefs.getUChar("minute", 0);
    const String label = prefs.getString("label", "");
    prefs.end();

    if (epoch <= 0) {
        return;
    }
    Alarm a;
    a.id = 1;
    a.hour = hour;
    a.minute = minute;
    a.days = repeat ? kAllDays : 0;
    a.epoch = epoch;
    a.label = label;
    alarms[(*count)++] = a;
    alarmStoreSave(alarms, *count);

    Preferences write;
    if (write.begin(kNamespace, false)) {
        write.remove("epoch");
        write.remove("repeat");
        write.remove("hour");
        write.remove("minute");
        write.remove("label");
        write.end();
    }
}
