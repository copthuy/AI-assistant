#include "battery.h"

#include <Arduino.h>
#if ARDUINO_USB_MODE
#include <HWCDC.h>
#endif

#include <cstdio>

#include "config.h"

namespace {

struct Reading {
    float volts;
    bool valid;
    bool usbPlugged;
};

Reading readBattery() {
    uint32_t sumMv = 0;
    constexpr int kSamples = 8;
    for (int i = 0; i < kSamples; ++i) {
        sumMv += analogReadMilliVolts(BATTERY_ADC_PIN);
        delay(1);
    }

    const float adcVolts = (sumMv / (float)kSamples) / 1000.0f;
    Reading reading = {adcVolts * BATTERY_DIVIDER_RATIO, false, false};

#if ARDUINO_USB_MODE
    // SOF-based detection: true while the native USB port is connected to a
    // host. A dumb 5 V charger provides power but no SOF, so it is not seen.
    reading.usbPlugged = HWCDC::isPlugged();
#endif

    reading.valid = reading.volts > 2.50f && reading.volts < 5.00f;
    return reading;
}

}  // namespace

int batteryReadPercent(bool& valid, bool& usbPlugged) {
    const Reading reading = readBattery();
    valid = reading.valid;
    usbPlugged = reading.usbPlugged;
    if (!reading.valid) {
        return 0;
    }

    float pct = (reading.volts - BATTERY_EMPTY_VOLTS) /
                (BATTERY_FULL_VOLTS - BATTERY_EMPTY_VOLTS) * 100.0f;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return (int)(pct + 0.5f);
}

bool batteryDescribe(char* result, size_t resultLen) {
    const Reading reading = readBattery();
    if (!reading.valid) {
        snprintf(result, resultLen,
                 "Không đọc được mức pin. Có thể chưa gắn pin hoặc chưa có "
                 "chia áp ở GP2.");
        return false;
    }

    float pct = (reading.volts - BATTERY_EMPTY_VOLTS) /
                (BATTERY_FULL_VOLTS - BATTERY_EMPTY_VOLTS) * 100.0f;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    if (reading.usbPlugged) {
        snprintf(result, resultLen,
                 "Pin còn khoảng %d%% (%.2f V), đang cắm nguồn USB.",
                 (int)(pct + 0.5f), reading.volts);
    } else {
        snprintf(result, resultLen, "Pin còn khoảng %d%% (%.2f V).",
                 (int)(pct + 0.5f), reading.volts);
    }
    return true;
}
