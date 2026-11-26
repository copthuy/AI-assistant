#include "credentials.h"

#include "config.h"
#include "secrets.h"
#include "timezone.h"

#include <Preferences.h>

static String s_ssid;
static String s_password;
static String s_apiKey;
static String s_timezone;
static bool s_timezoneSaved = false;

static bool isPlaceholder(const String& value, const char* placeholder) {
    return value.length() == 0 || value == placeholder;
}

void credentialsBegin() {
    Preferences prefs;
    prefs.begin("gemini", false);

    s_ssid = prefs.getString("ssid", WIFI_SSID);
    s_password = prefs.getString("pass", WIFI_PASSWORD);
    s_apiKey = prefs.getString("api_key", GEMINI_API_KEY);
    s_timezoneSaved = prefs.isKey("tz");
    s_timezone = prefs.getString("tz", timezoneDefaultIana());

    prefs.end();

    if (isPlaceholder(s_ssid, "YOUR_WIFI_SSID")) s_ssid = "";
    if (isPlaceholder(s_password, "YOUR_WIFI_PASSWORD")) s_password = "";
    if (isPlaceholder(s_apiKey, "YOUR_GEMINI_API_KEY")) s_apiKey = "";
}

bool credentialsSave(const String& ssid, const String& password, const String& apiKey,
                     const String& timezone) {
    if (ssid.length() == 0 || apiKey.length() == 0) {
        return false;
    }

    Preferences prefs;
    if (!prefs.begin("gemini", false)) {
        return false;
    }

    bool ok = prefs.putString("ssid", ssid) == ssid.length();
    ok = prefs.putString("pass", password) == password.length() && ok;
    ok = prefs.putString("api_key", apiKey) == apiKey.length() && ok;
    ok = prefs.putString("tz", timezone) == timezone.length() && ok;
    prefs.end();

    if (ok) {
        s_ssid = ssid;
        s_password = password;
        s_apiKey = apiKey;
        s_timezone = timezone.length() ? timezone : timezoneDefaultIana();
        s_timezoneSaved = true;
    }
    return ok;
}

const String& credentialsWifiSsid() { return s_ssid; }
const String& credentialsWifiPassword() { return s_password; }
const String& credentialsGeminiApiKey() { return s_apiKey; }
const String& credentialsTimezone() { return s_timezone; }
bool credentialsHasTimezone() { return s_timezoneSaved; }

bool credentialsHaveWifi() {
    return s_ssid.length() > 0;
}

bool credentialsHaveApiKey() {
    return s_apiKey.length() > 0;
}

bool credentialsComplete() {
    return credentialsHaveWifi() && credentialsHaveApiKey();
}

void credentialsRequestPortal() {
    Preferences prefs;
    if (prefs.begin("gemini", false)) {
        prefs.putBool("portal", true);
        prefs.end();
    }
}

bool credentialsConsumePortalRequest() {
    Preferences prefs;
    if (!prefs.begin("gemini", false)) {
        return false;
    }
    const bool requested = prefs.getBool("portal", false);
    if (requested) {
        prefs.remove("portal");
    }
    prefs.end();
    return requested;
}

void credentialsClear() {
    Preferences prefs;
    if (prefs.begin("gemini", false)) {
        prefs.clear();
        prefs.end();
    }
    s_ssid = "";
    s_password = "";
    s_apiKey = "";
    s_timezone = timezoneDefaultIana();
    s_timezoneSaved = false;
}
