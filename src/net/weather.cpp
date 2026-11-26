#include "weather.h"

#include "config.h"
#include "wifi_mgr.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static std::atomic<int> s_tempC(-999);
static std::atomic<int> s_humidity(-1);
static std::atomic<int> s_condition((int)WeatherCondition::Cloudy);
static std::atomic<bool> s_isDay(true);
static std::atomic<bool> s_valid(false);
static TaskHandle_t s_task = nullptr;
static float s_latitude = WEATHER_LATITUDE;
static float s_longitude = WEATHER_LONGITUDE;
static uint32_t s_nextGeoMs = 0;

static WeatherCondition conditionFromWmo(int code) {
    if (code == 0) return WeatherCondition::Clear;
    if (code == 1 || code == 2) return WeatherCondition::PartlyCloudy;
    if (code == 3) return WeatherCondition::Cloudy;
    if (code == 45 || code == 48) return WeatherCondition::Fog;
    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
        return WeatherCondition::Rain;
    }
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
        return WeatherCondition::Snow;
    }
    if (code >= 95 && code <= 99) return WeatherCondition::Thunder;
    return WeatherCondition::Cloudy;
}

static bool fetchGeolocation() {
    if (!wifiIsConnected()) {
        return false;
    }

    HTTPClient http;
    http.setTimeout(8000);
    if (!http.begin("http://ip-api.com/json/?fields=status,lat,lon,city")) {
        return false;
    }
    const int code = http.GET();
    if (code != HTTP_CODE_OK) {
#if NET_DEBUG
        Serial.printf("[weather] geo HTTP %d\n", code);
#endif
        http.end();
        return false;
    }

    // Small body: buffering is safe and avoids having to decode chunked
    // transfer framing ourselves.
    const String payload = http.getString();
    http.end();

    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, payload);
    if (err) {
#if NET_DEBUG
        Serial.printf("[weather] geo parse error: %s\n", err.c_str());
#endif
        return false;
    }
    const char* status = doc["status"] | "";
    if (strcmp(status, "success") != 0) {
        return false;
    }

    const float lat = doc["lat"] | WEATHER_LATITUDE;
    const float lon = doc["lon"] | WEATHER_LONGITUDE;
    if (lat < -90.0f || lat > 90.0f || lon < -180.0f || lon > 180.0f) {
        return false;
    }
    s_latitude = lat;
    s_longitude = lon;
#if NET_DEBUG
    Serial.printf("[weather] geo ok lat=%.4f lon=%.4f\n", lat, lon);
#endif
    return true;
}

static void fetchWeather() {
    if (!wifiIsConnected()) {
        return;
    }

    String url = "http://api.open-meteo.com/v1/forecast?latitude=";
    url += String(s_latitude, 4);
    url += "&longitude=";
    url += String(s_longitude, 4);
    url += "&current=temperature_2m,relative_humidity_2m,weather_code,is_day";
    url += "&timezone=auto";

    HTTPClient http;
    http.setTimeout(8000);
    if (!http.begin(url)) {
        return;
    }

    const int code = http.GET();
    if (code != HTTP_CODE_OK) {
#if NET_DEBUG
        Serial.printf("[weather] HTTP %d\n", code);
#endif
        http.end();
        return;
    }

#if NET_DEBUG
    Serial.printf("[weather] HTTP 200 transfer-encoding='%s'\n",
                  http.header("Transfer-Encoding").c_str());
#endif

    // Open-Meteo replies with Transfer-Encoding: chunked. HTTPClient's
    // getStream() exposes the raw chunk framing (e.g. "157\r\n{..."), so
    // ArduinoJson cannot parse it directly. The response is under ~1 KB, so
    // buffering the decoded body is the simplest safe option.
    const String payload = http.getString();
    http.end();
    if (payload.length() == 0) {
#if NET_DEBUG
        Serial.println("[weather] empty payload");
#endif
        return;
    }

    JsonDocument filter;
    JsonObject current = filter["current"].to<JsonObject>();
    current["temperature_2m"] = true;
    current["relative_humidity_2m"] = true;
    current["weather_code"] = true;
    current["is_day"] = true;

    JsonDocument doc;
    const DeserializationError err = deserializeJson(
        doc, payload, DeserializationOption::Filter(filter));
    if (err) {
#if NET_DEBUG
        Serial.printf("[weather] parse error: %s\n", err.c_str());
#endif
        return;
    }

    const float temp = doc["current"]["temperature_2m"] | -999.0f;
    const int hum = doc["current"]["relative_humidity_2m"] | -1;
    const int weatherCode = doc["current"]["weather_code"] | -1;
    const int isDayRaw = doc["current"]["is_day"] | -1;

    if (temp < -50.0f || temp > 60.0f || hum < 0 || hum > 100 ||
        weatherCode < 0 || weatherCode > 99 ||
        (isDayRaw != 0 && isDayRaw != 1)) {
#if NET_DEBUG
        Serial.printf("[weather] invalid values temp=%.1f hum=%d code=%d day=%d\n",
                      temp, hum, weatherCode, isDayRaw);
#endif
        return;
    }

    s_tempC.store((int)lroundf(temp));
    s_humidity.store(hum);
    s_condition.store((int)conditionFromWmo(weatherCode));
    s_isDay.store(isDayRaw != 0);
    s_valid.store(true);
#if NET_DEBUG
    Serial.printf("[weather] ok temp=%d hum=%d code=%d day=%d\n",
                  (int)lroundf(temp), hum, weatherCode, isDayRaw);
#endif
}

static void weatherTask(void*) {
    // Wait for the assistant to settle before the first request.
    vTaskDelay(pdMS_TO_TICKS(10000));
    for (;;) {
        const uint32_t now = millis();
        if (s_nextGeoMs == 0 || (int32_t)(now - s_nextGeoMs) >= 0) {
            const bool geoOk = fetchGeolocation();
            s_nextGeoMs = now + (geoOk ? 6UL * 60UL * 60UL * 1000UL
                                       : 30UL * 60UL * 1000UL);
        }
        fetchWeather();
        vTaskDelay(pdMS_TO_TICKS(WEATHER_INTERVAL_MS));
    }
}

void weatherBegin() {
    if (s_task != nullptr) {
        return;
    }
    xTaskCreatePinnedToCore(weatherTask, "weather", 8192, nullptr, 2, &s_task, 0);
}

bool weatherGet(int& temperatureC, int& humidity, WeatherCondition& condition,
                bool& isDay) {
    if (!s_valid.load()) {
        return false;
    }
    temperatureC = s_tempC.load();
    humidity = s_humidity.load();
    condition = (WeatherCondition)s_condition.load();
    isDay = s_isDay.load();
    return true;
}
