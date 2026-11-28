#include "countdown.h"

#include <cstdio>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "config.h"

namespace {

constexpr uint32_t kMaxSeconds = 60UL * 60UL;  // 1 hour

SemaphoreHandle_t sMutex = nullptr;
bool sActive = false;
bool sPaused = false;
bool sCompleted = false;
bool sPausePending = false;
uint32_t sPausePendingAt = 0;
uint32_t sCanceledAt = 0;
uint32_t sRemainingMs = 0;
uint32_t sEndMs = 0;

struct Guard {
    Guard() {
        if (sMutex != nullptr) {
            xSemaphoreTake(sMutex, portMAX_DELAY);
        }
    }
    ~Guard() {
        if (sMutex != nullptr) {
            xSemaphoreGive(sMutex);
        }
    }
};

uint32_t remainingLocked(uint32_t now) {
    if (!sActive) {
        return 0;
    }
    if (sPaused) {
        return sRemainingMs;
    }
    if ((int32_t)(now - sEndMs) >= 0) {
        return 0;
    }
    return sEndMs - now;
}

void formatDuration(uint32_t seconds, char* out, size_t len) {
    const uint32_t hours = seconds / 3600;
    const uint32_t minutes = (seconds % 3600) / 60;
    const uint32_t secs = seconds % 60;
    if (hours > 0 && minutes == 0 && secs == 0) {
        snprintf(out, len, "%u giờ", (unsigned)hours);
    } else if (hours > 0) {
        snprintf(out, len, "%u giờ %u phút", (unsigned)hours,
                 (unsigned)minutes);
    } else if (minutes > 0 && secs == 0) {
        snprintf(out, len, "%u phút", (unsigned)minutes);
    } else if (minutes > 0) {
        snprintf(out, len, "%u phút %u giây", (unsigned)minutes,
                 (unsigned)secs);
    } else {
        snprintf(out, len, "%u giây", (unsigned)secs);
    }
}

}  // namespace

void countdownBegin() {
    if (sMutex == nullptr) {
        sMutex = xSemaphoreCreateMutex();
    }
}

bool countdownStartFromTool(JsonVariantConst args, char* result,
                            size_t resultLen) {
    const long hours = args["hours"] | 0L;
    const long minutes = args["minutes"] | 0L;
    const long seconds = args["seconds"] | 0L;
    const int64_t total = (int64_t)hours * 3600LL + (int64_t)minutes * 60LL +
                          (int64_t)seconds;

    if (total <= 0) {
        snprintf(result, resultLen,
                 "Thiếu thời gian đếm ngược. Hãy nêu số phút hoặc số giây.");
        return false;
    }
    if (total > (int64_t)kMaxSeconds) {
        snprintf(result, resultLen,
                 "Đếm ngược tối đa 60 phút. Hãy chọn thời gian ngắn hơn.");
        return false;
    }

    Guard lock;
    if (sActive) {
        // Starting a new countdown replaces the old one.
        sPaused = false;
    }
    sActive = true;
    sPaused = false;
    sCompleted = false;
    sPausePending = true;
    sPausePendingAt = millis();
    sRemainingMs = (uint32_t)total * 1000UL;
    sEndMs = millis() + sRemainingMs;

    char duration[40];
    formatDuration((uint32_t)total, duration, sizeof(duration));
    snprintf(result, resultLen, "Đã bắt đầu đếm ngược %s.", duration);
    return true;
}

bool countdownCancelFromTool(JsonVariantConst, char* result,
                             size_t resultLen) {
    Guard lock;
    if (!sActive) {
        // The stop-word path may have canceled it a moment before the model
        // called this tool; still report success instead of a confusing error.
        if (sCanceledAt != 0 && millis() - sCanceledAt < 5000) {
            snprintf(result, resultLen, "Đã hủy đếm ngược.");
            return true;
        }
        snprintf(result, resultLen, "Không có đếm ngược nào.");
        return false;
    }
    sActive = false;
    sPaused = false;
    sCompleted = false;
    sPausePending = false;
    sRemainingMs = 0;
    sCanceledAt = millis();
    snprintf(result, resultLen, "Đã hủy đếm ngược.");
    return true;
}

bool countdownIsActive() {
    Guard lock;
    return sActive;
}

bool countdownIsPaused() {
    Guard lock;
    return sActive && sPaused;
}

int countdownRemainingSeconds() {
    Guard lock;
    if (!sActive) {
        return 0;
    }
    const uint32_t ms = remainingLocked(millis());
    return (int)((ms + 999UL) / 1000UL);
}

void countdownPoll() {
    Guard lock;
    if (!sActive || sPaused) {
        return;
    }
    const uint32_t now = millis();
    if ((int32_t)(now - sEndMs) >= 0) {
        sActive = false;
        sPaused = false;
        sCompleted = true;
        sPausePending = false;
        sRemainingMs = 0;
    } else {
        sRemainingMs = sEndMs - now;
    }
}

void countdownPause() {
    Guard lock;
    if (!sActive || sPaused) {
        return;
    }
    const uint32_t now = millis();
    sRemainingMs = remainingLocked(now);
    sPaused = true;
}

void countdownResume() {
    Guard lock;
    if (!sActive || !sPaused) {
        return;
    }
    sEndMs = millis() + sRemainingMs;
    sPaused = false;
}

void countdownCancel() {
    Guard lock;
    sActive = false;
    sPaused = false;
    sCompleted = false;
    sPausePending = false;
    sRemainingMs = 0;
    sCanceledAt = millis();
}

bool countdownTakeCompleted() {
    Guard lock;
    if (!sCompleted) {
        return false;
    }
    sCompleted = false;
    return true;
}

bool countdownPausePending() {
    Guard lock;
    return sPausePending;
}

uint32_t countdownPausePendingSinceMs() {
    Guard lock;
    return sPausePendingAt;
}

void countdownClearPausePending() {
    Guard lock;
    sPausePending = false;
}
