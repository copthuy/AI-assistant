#ifndef GEMINI_ESP32_WEATHER_H
#define GEMINI_ESP32_WEATHER_H

// Background IP geolocation + Open-Meteo current weather. The task skips
// requests while Wi-Fi is powered off.

#include <Arduino.h>

// WMO weather codes are collapsed into the handful of icons the clock screen
// can draw. The UI adds a day/night variant for the clear and partly cloudy
// cases.
enum class WeatherCondition : uint8_t {
    Clear,
    PartlyCloudy,
    Cloudy,
    Fog,
    Rain,
    Snow,
    Thunder,
};

void weatherBegin();
bool weatherGet(int& temperatureC, int& humidity, WeatherCondition& condition,
                bool& isDay);

#endif  // GEMINI_ESP32_WEATHER_H
