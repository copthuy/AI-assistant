#include "sleep_manager.h"

#include <atomic>
#include <cstdio>

#include "config.h"

namespace {

// The signed millis() difference is valid while the interval is below 2^31 ms.
static_assert(SLEEP_TIMER_MAX_MINUTES * 60UL * 1000UL < 0x80000000UL,
              "sleep timer interval must fit the signed millis() window");

std::atomic<bool> sActive(false);
std::atomic<uint32_t> sDeadlineMs(0);
std::atomic<uint32_t> sDurationMinutes(0);

std::atomic<bool> sSleepNowPending(false);
std::atomic<uint32_t> sSleepNowAt(0);

}  // namespace

void sleepManagerBegin() {
    sleepTimerClear();
    sleepNowClear();
}

bool sleepTimerSetFromTool(JsonVariantConst args, char* result,
                           size_t resultLen) {
    int minutes = args["minutes"] | -1;
    if (minutes < 0) {
        snprintf(result, resultLen,
                 "Thiếu số phút. Ví dụ: đặt chế độ nghỉ sau 30 phút.");
        return false;
    }
    if (minutes == 0) {
        return sleepTimerCancel(result, resultLen);
    }
    if (minutes > SLEEP_TIMER_MAX_MINUTES) {
        minutes = SLEEP_TIMER_MAX_MINUTES;
    }

    const uint32_t durationMs = (uint32_t)minutes * 60UL * 1000UL;
    sDurationMinutes.store((uint32_t)minutes);
    sDeadlineMs.store(millis() + durationMs);
    sActive.store(true);

    snprintf(result, resultLen, "Đã hẹn chế độ nghỉ sau %d phút.", minutes);
    return true;
}

bool sleepTimerCancel(char* result, size_t resultLen) {
    const bool wasActive = sActive.exchange(false);
    snprintf(result, resultLen,
             wasActive ? "Đã hủy hẹn giờ nghỉ."
                       : "Không có hẹn giờ nghỉ nào.");
    return wasActive;
}

bool sleepTimerDescribe(char* result, size_t resultLen) {
    if (!sActive.load()) {
        snprintf(result, resultLen, "Không có hẹn giờ nghỉ nào.");
        return false;
    }
    const uint32_t remaining = sleepTimerRemainingSeconds();
    snprintf(result, resultLen,
             "Còn khoảng %u phút nữa thì thiết bị vào chế độ nghỉ.",
             (unsigned)((remaining + 59) / 60));
    return true;
}

bool sleepTimerActive() {
    return sActive.load();
}

bool sleepTimerExpired() {
    if (!sActive.load()) {
        return false;
    }
    return (int32_t)(millis() - sDeadlineMs.load()) >= 0;
}

uint32_t sleepTimerRemainingSeconds() {
    if (!sActive.load()) {
        return 0;
    }
    const int32_t remainingMs = (int32_t)(sDeadlineMs.load() - millis());
    if (remainingMs <= 0) {
        return 0;
    }
    return (uint32_t)(remainingMs / 1000);
}

void sleepTimerClear() {
    sActive.store(false);
    sDeadlineMs.store(0);
    sDurationMinutes.store(0);
}

void sleepNowRequest() {
    sSleepNowAt.store(millis());
    sSleepNowPending.store(true);
}

bool sleepNowPending() {
    return sSleepNowPending.load();
}

uint32_t sleepNowPendingSinceMs() {
    return sSleepNowAt.load();
}

void sleepNowClear() {
    sSleepNowPending.store(false);
    sSleepNowAt.store(0);
}
