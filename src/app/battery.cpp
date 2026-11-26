#include "battery.h"

#include <Arduino.h>
#if ARDUINO_USB_MODE
#include <HWCDC.h>
#endif

#include "config.h"

int batteryReadPercent(bool& valid, bool& usbPlugged) {
    uint32_t sumMv = 0;
    constexpr int kSamples = 8;
    for (int i = 0; i < kSamples; ++i) {
        sumMv += analogReadMilliVolts(BATTERY_ADC_PIN);
        delay(1);
    }

    const float adcVolts = (sumMv / (float)kSamples) / 1000.0f;
    const float batteryVolts = adcVolts * BATTERY_DIVIDER_RATIO;

#if ARDUINO_USB_MODE
    // SOF-based detection: true while the native USB port is connected to a
    // host. A dumb 5 V charger provides power but no SOF, so it is not seen.
    usbPlugged = HWCDC::isPlugged();
#else
    usbPlugged = false;
#endif

    valid = batteryVolts > 2.50f && batteryVolts < 5.00f;
    if (!valid) {
        return 0;
    }

    float pct = (batteryVolts - BATTERY_EMPTY_VOLTS) /
                (BATTERY_FULL_VOLTS - BATTERY_EMPTY_VOLTS) * 100.0f;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return (int)(pct + 0.5f);
}
