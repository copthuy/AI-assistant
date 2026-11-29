#ifndef GEMINI_ESP32_SECRETS_H
#define GEMINI_ESP32_SECRETS_H

// Copy this file to include/secrets.h, then fill in your own values.
// include/secrets.h is listed in .gitignore and must never be committed.

// Optional first-boot Wi-Fi defaults. You can also configure Wi-Fi and the
// Gemini key through the setup portal (Gemini-Setup, open network).
#define WIFI_SSID     ""
#define WIFI_PASSWORD ""

// Google AI Studio API key with access to the Gemini Live model.
#define GEMINI_API_KEY ""

// Optional Podcast Index fallback. Register for free at
// https://api.podcastindex.org/ and fill both values to enable it.
#define PODCAST_INDEX_KEY    ""
#define PODCAST_INDEX_SECRET ""

// TLS certificate validation is disabled in this prototype.
// Set this to Google's GTS Root R1 PEM before exposing the device to
// untrusted networks.
#define GEMINI_ROOT_CA nullptr

#endif  // GEMINI_ESP32_SECRETS_H
