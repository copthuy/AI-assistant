#include "power.h"

#include <Arduino.h>
#include <esp_sleep.h>

#include "config.h"

bool powerEnterDeepSleep(uint64_t timerWakeUs) {
    // ESP32-S3 uses the EXT1 wake source for deep-sleep GPIO wake. GP1 is an
    // RTC GPIO on the S3, so it can be used here.
    const uint64_t wakeMask = 1ULL << CONFIG_BUTTON_PIN;
    const esp_sleep_ext1_wakeup_mode_t wakeMode =
        CONFIG_BUTTON_ACTIVE_HIGH ? ESP_EXT1_WAKEUP_ANY_HIGH
                                  : ESP_EXT1_WAKEUP_ANY_LOW;

    if (esp_sleep_enable_ext1_wakeup(wakeMask, wakeMode) != ESP_OK) {
        return false;
    }
    if (timerWakeUs > 0 &&
        esp_sleep_enable_timer_wakeup(timerWakeUs) != ESP_OK) {
        return false;
    }

    esp_deep_sleep_start();

    // Deep sleep never returns; report failure if it somehow does.
    return false;
}
