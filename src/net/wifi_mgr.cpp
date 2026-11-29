#include "wifi_mgr.h"
#include "config.h"
#include "credentials.h"
#include "timezone.h"
#include <WiFi.h>
#include <time.h>

static uint32_t sBackoffMs   = 1000;
static uint32_t sNextAttempt = 0;
static uint32_t sDownSince   = 0;

bool wifiIsConnected() {
    return WiFi.status() == WL_CONNECTED;
}

bool wifiSignalLevel(int& level) {
    if (!wifiIsConnected()) {
        return false;
    }
    const int rssi = WiFi.RSSI();
    if (rssi >= WIFI_SIGNAL_FULL_DBM) {
        level = 3;
    } else if (rssi >= WIFI_SIGNAL_67_DBM) {
        level = 2;
    } else {
        // Associated: show at least one bar. Level 0 means "no connection".
        level = 1;
    }
#if NET_DEBUG
    static int lastLogged = -1;
    if (level != lastLogged) {
        lastLogged = level;
        Serial.printf("[wifi] rssi=%d dBm level=%d\n", rssi, level);
    }
#endif
    return true;
}

bool wifiBegin(uint32_t timeoutMs) {
    String ssid = credentialsWifiSsid();
    String password = credentialsWifiPassword();
    if (ssid.length() == 0) {
        return false;
    }

    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
#if !WIFI_MODEM_SLEEP
    // Keep the radio awake during association as well; the driver may apply
    // modem sleep as soon as the STA interface starts.
    WiFi.setSleep(false);
#endif
    WiFi.begin(ssid.c_str(), password.c_str());

    // setTxPower() needs the STA interface to be started, so call it after
    // begin(). The macro lives in config.h so it is easy to tune.
    WiFi.setTxPower(WIFI_TX_POWER);

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
        delay(300);
    }

    if (WiFi.status() != WL_CONNECTED) {
        return false;
    }

    // Re-apply after association: some drivers reset TX power and power-save
    // mode during the connect sequence.
    WiFi.setTxPower(WIFI_TX_POWER);
#if WIFI_MODEM_SLEEP
    // WIFI_PS_MIN_MODEM: the STA naps between DTIM beacons but still receives
    // buffered TCP data at every wakeup. The CPU/mic never sleep.
    WiFi.setSleep(true);
#else
    WiFi.setSleep(false);
#endif
    sBackoffMs = 1000;
    return true;
}

void wifiEnsure() {
    if (wifiIsConnected()) {
        if (sDownSince != 0) {
            // A recovery/roaming reconnect can reset the PHY settings.
            WiFi.setTxPower(WIFI_TX_POWER);
#if WIFI_MODEM_SLEEP
            WiFi.setSleep(true);
#else
            WiFi.setSleep(false);
#endif
            sDownSince = 0;
            sBackoffMs = 1000;
        }
        return;
    }

    uint32_t now = millis();
    if (sDownSince == 0) {
        sDownSince   = now;
        sNextAttempt = now + 5000;   // give the built-in auto-reconnect a chance first
        return;
    }

    if ((int32_t)(now - sNextAttempt) < 0) {
        return;
    }

    String ssid = credentialsWifiSsid();
    String password = credentialsWifiPassword();
    if (ssid.length() == 0) {
        return;
    }
    WiFi.disconnect();
#if !WIFI_MODEM_SLEEP
    WiFi.setSleep(false);
#endif
    WiFi.begin(ssid.c_str(), password.c_str());

    sNextAttempt = now + sBackoffMs;
    sBackoffMs   = (sBackoffMs * 2 > 10000) ? 10000 : sBackoffMs * 2;
}

// -----------------------------------------------------------------------------
// Clock
//
// configTzTime rather than configTime: it sets TZ as well as the servers, so
// localtime_r below returns the configured local time and no offset arithmetic is done by
// hand anywhere in the firmware.
// -----------------------------------------------------------------------------
void timeSyncBegin() {
    String tzName = credentialsTimezone();
    String tz = timezonePosix(tzName);
    configTzTime(tz.c_str(), NTP_SERVER_1, NTP_SERVER_2);
}

bool timeIsSynced() {
    return time(nullptr) > (time_t)NTP_VALID_EPOCH;
}

bool timeWaitSync(uint32_t timeoutMs) {
    if (!wifiIsConnected()) {
        return false;
    }

    const uint32_t start = millis();
    while (!timeIsSynced()) {
        if (millis() - start >= timeoutMs) {
            return false;
        }
        delay(50);
    }

    char stamp[64];
    timeNowLocal(stamp, sizeof(stamp));
    return true;
}

bool timeNowLocal(char* out, size_t n) {
    if (out == nullptr || n == 0) {
        return false;
    }
    out[0] = '\0';

    const time_t now = time(nullptr);
    if (now <= (time_t)NTP_VALID_EPOCH) {
        return false;
    }

    struct tm local;
    if (localtime_r(&now, &local) == nullptr) {
        return false;
    }
    return strftime(out, n, TIME_PROMPT_FORMAT, &local) > 0;
}
