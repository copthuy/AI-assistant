#ifndef GEMINI_ESP32_CONFIG_H
#define GEMINI_ESP32_CONFIG_H

#include <driver/gpio.h>

// =============================================================================
// ESP32-S3 Super Mini — direct Gemini Live voice assistant
// =============================================================================

// ---- Board / display ----
#define DISPLAY_SCK_PIN    GPIO_NUM_7
#define DISPLAY_MOSI_PIN   GPIO_NUM_6
#define DISPLAY_DC_PIN     GPIO_NUM_4
#define DISPLAY_CS_PIN     GPIO_NUM_3
#define DISPLAY_RESET_PIN  GPIO_NUM_5
#define DISPLAY_WIDTH      128
#define DISPLAY_HEIGHT     64
#define DISPLAY_MIRROR_X   true
#define DISPLAY_MIRROR_Y   true

// ---- INMP441 (I2S0, standard I2S RX) ----
#define I2S_MIC_BCLK_PIN   9
#define I2S_MIC_WS_PIN     8
#define I2S_MIC_DIN_PIN    10

// ---- MAX98357A (I2S1, standard I2S TX) ----
#define I2S_SPK_BCLK_PIN   11
#define I2S_SPK_LRC_PIN    12
#define I2S_SPK_DIN_PIN    13

// Onboard WS2812. It is explicitly turned off in setup and can be switched
// from voice ("bật đèn"/"tắt đèn"). This is the default colour used when the
// user does not name one; "mở đèn đỏ", "bật đèn xanh dương", ... change it.
#define STATUS_LED_PIN          48
#define STATUS_LED_DEFAULT_R    255
#define STATUS_LED_DEFAULT_G    220
#define STATUS_LED_DEFAULT_B    160

// 240 MHz keeps the audio path, TLS, and local wake-word inference responsive.
// Lower it to 160 MHz to save power if the wake-word latency is still acceptable.
#define CPU_FREQ_MHZ       240

// 1 = Wi-Fi modem sleep (WIFI_PS_MIN_MODEM). The CPU and microphone stay
// fully awake; only the radio naps between AP beacons. Trades a little
// latency for lower current and heat. Measured on this board: no temperature
// benefit, but the mic TX queue starts dropping chunks, so keep it off.
#define WIFI_MODEM_SLEEP   0

// Transmit power. 17 dBm was marginal with a distant router; use the maximum
// supported by the ESP32-S3 (19.5 dBm) for a more reliable uplink. Re-applied
// after association because the driver can reset it.
#define WIFI_TX_POWER      WIFI_POWER_19_5dBm

// Config input on GP1. Do not use BOOT/GPIO0.
// The touch sensor idles LOW and drives HIGH while touched (active-high).
// Set CONFIG_BUTTON_ACTIVE_HIGH to 0 for a momentary switch wired to GND.
#define CONFIG_BUTTON_PIN         1
#define CONFIG_BUTTON_ACTIVE_HIGH 1

// Battery voltage divider on GP2. Default is a 1:1 divider (100k/100k),
// so the ADC sees half the battery voltage. Adjust if your divider differs.
// FULL is calibrated to the measured 4.18 V charge voltage on this board;
// at 4.20 V the old mapping reported only ~98 %, so the icon never reached
// its last bar.
#define BATTERY_ADC_PIN        2
#define BATTERY_DIVIDER_RATIO  2.0f
#define BATTERY_EMPTY_VOLTS    3.30f
#define BATTERY_FULL_VOLTS     4.18f
#define BATTERY_ADC_INTERVAL_MS 5000

// Open-Meteo uses a plain HTTP endpoint here, avoiding a second TLS session.
#define WEATHER_LATITUDE       10.8231f   // Ho Chi Minh City
#define WEATHER_LONGITUDE      106.6297f
#define WEATHER_INTERVAL_MS    (15UL * 60UL * 1000UL)

// ---- Wi-Fi signal icon ----
// RSSI bands for the clock icon. >= FULL shows the full icon, >= MID shows
// 67 %, and anything weaker (but still connected) shows 33 %. Level 0 is
// reserved for "no connection". Relative dBm values are negative.
#define WIFI_SIGNAL_FULL_DBM (-65)
#define WIFI_SIGNAL_67_DBM   (-75)

// ---- Audio format ----
#define MIC_SAMPLE_RATE    16000
#define SPK_SAMPLE_RATE    24000
// +6 dB over the previous 2.0; a soft limiter in audioApplyGain prevents hard
// clipping on loud speech.
#define MIC_GAIN_FACTOR    4.0f

// 80 % is the normal listening level. Above that the Gemini/reply path gets a
// little extra software gain, while the radio output is already at its maximum.
#define VOLUME_DEFAULT_PERCENT 80
#define VOLUME_MAX_PERCENT     100
#define VOLUME_RADIO_MAX_LEVEL 21
// Extra master gain on top of the 0-100 % curve, about +4 dB. It helps quiet
// sources but can clip loud material; lower it if the speaker distorts.
#define OUTPUT_MASTER_GAIN     1.585f

// Radio preamps are calibrated from 120 s EBU R128 captures of the CDN feeds,
// targeting roughly -16 LUFS at the output and keeping true peaks below
// -0.4 dBFS. Measured source loudness: GT-HCM -15.2, GT-HN -21.8, VOV1 -34.3,
// VOV2 -30.3, VOV3 -24.3, VOH FM 99.9 -23.0 LUFS. GT-HCM is the loudest
// source, so it runs at unity and the others get makeup gain. VOV1 has a high
// crest factor and still lands about 3 LU below the rest without clipping.
#define RADIO_PREAMP_VOV_GT_HCM 1.0f
#define RADIO_PREAMP_VOV_GT_HN  1.88f
#define RADIO_PREAMP_VOV1       6.3f
#define RADIO_PREAMP_VOV2       5.0f
#define RADIO_PREAMP_VOV3       2.66f
#define RADIO_PREAMP_VOH_FM9999 2.51f

// Podcast sources are often quieter than the calibrated radio streams, and the
// ESP32-audioI2S volume scale already reaches its maximum at the 80 % default.
// This makeup gain (about +8 dB) is applied only to podcast playback.
#define PODCAST_PREAMP 2.5f

// ---- Podcast app ----
// iTunes Search API is the primary source (no key); Podcast Index is an
// optional fallback configured in include/secrets.h. Episodes longer than this
// are ignored (audiobooks and multi-hour shows).
// iTunes has no offset parameter, so one search fetches a large relevance
// pool (up to 100), writes it to /podcast.cache, and pages through it five at
// a time without further network requests.
#define PODCAST_MAX_RESULTS     100
#define PODCAST_PAGE_SIZE       5
#define PODCAST_SAVE_INTERVAL_MS (30UL * 1000UL)

// Search results are shown on a wrapped list screen while Gemini asks which
// episode to play. Titles wrap instead of being clipped and the whole list
// scrolls upward smoothly, looping at the end.
#define PODCAST_LIST_HOLD_MS          300000UL
#define PODCAST_LIST_ITEM_BYTES       272
#define PODCAST_LIST_MAX_LINES        160
#define PODCAST_LIST_ITEM_GAP         6
#define PODCAST_LIST_SCROLL_PX_PER_SEC 10
#define PODCAST_LIST_FRAME_MS         40

#define MIC_CHUNK_MS       100
#define MIC_CHUNK_SAMPLES  (MIC_SAMPLE_RATE * MIC_CHUNK_MS / 1000)  // 1600

// ---- Audio buffers (PSRAM) ----
// This board has 2 MB PSRAM. The PCM ring is allocated at boot with a
// fallback if the larger size does not fit alongside the radio/WS buffers.
// 768 KB is ~16.4 s of 24 kHz mono 16-bit audio; 512 KB is ~10.9 s.
#define PCM_STREAM_BYTES_MAX      (768 * 1024)
#define PCM_STREAM_BYTES_MIN      (512 * 1024)
#define WS_RX_ASSEMBLY_BYTES      (96 * 1024)

// ---- Internet radio buffer ----
// ESP32-audioI2S keeps its HLS input buffer in PSRAM. The library default is
// 300 KB, which is only ~9 s of the 256 kbps Giao Thông feeds. 512 KB gives
// roughly 16 s, enough to ride out a slow TLD/TLS handshake or a CDN hiccup.
// The RAM value is only used if PSRAM is unavailable.
#define RADIO_INPUT_BUFFER_PSRAM  (512 * 1024)
#define RADIO_INPUT_BUFFER_RAM    (24 * 1024)
// Podcasts are direct MP3 downloads whose server can stall for longer than a
// live HLS segment. They get a larger PSRAM input buffer when the heap has
// room; radio keeps its calibrated live-stream size.
#define PODCAST_INPUT_BUFFER_PSRAM (1024 * 1024)
#define PODCAST_INPUT_BUFFER_RAM   (32 * 1024)
#define TX_SLOT_BYTES             5120
#define TX_SLOT_COUNT             4

// ---- Playback jitter buffer ----
// The speaker starts after a small reserve, then grows the reserve only when
// a turn actually underruns. This keeps latency low on good Wi-Fi and rides
// out multi-second stalls on a slow link.
#define PLAYBACK_PREBUFFER_MIN_MS   500
#define PLAYBACK_PREBUFFER_MAX_MS   2000
#define PLAYBACK_PREBUFFER_STEP_MS  250
#define PLAYBACK_PREBUFFER_DECAY_MS 100
// Start even below target after this long, so a trickling stream still plays.
#define PLAYBACK_PREBUFFER_MAX_WAIT_MS 2500
// Never reserve more than this fraction of the actual PSRAM PCM ring.
#define PLAYBACK_PREBUFFER_RING_DIV 4
#define PLAYBACK_PREBUFFER_BYTES(ms) \
    ((size_t)SPK_SAMPLE_RATE * 2 * (size_t)(ms) / 1000)
#define SPEAK_TAIL_MS               300

// ---- Clock / timezone ----
#define NTP_TZ          "ICT-7"
#define NTP_SERVER_1    "pool.ntp.org"
#define NTP_SERVER_2    "time.google.com"
#define NTP_VALID_EPOCH 1735689600L
#define NTP_BOOT_WAIT_MS 1000
#define TIME_PROMPT_FORMAT "%A, %d/%m/%Y %H:%M:%S %z"

// ---- Display / UI ----
// After two minutes without a conversation, stop the Gemini session and show
// the RoboEyes idle animation. Resume with a short GP1 press.
#define UI_IDLE_TIMEOUT_MS 120000
// Keep the paused display alive for this long, then enter deep sleep. Touch
// GP1 to wake. Set to 0 to disable deep sleep (stay in the paused state).
// The sleep-manager app can replace this with an explicit countdown timer.
#define SLEEP_AFTER_PAUSE_MS (5UL * 60UL * 1000UL)
#define SLEEP_TIMER_MAX_MINUTES 720
#define UI_VOICE_STATUS_MS 3000
#define UI_EYES_FPS        30
// Voice-opened calendar/lunar screens return to the clock after this long.
// A short GP1 press closes them immediately.
#define APP_SCREEN_HOLD_MS 60000UL

// ---- Event reminder app ----
// Dated events ("lịch hẹn khám bệnh", "sự kiện", "nhắc nhở") are one-shot and
// ring twice: EVENT_REMIND_BEFORE_MIN minutes before, then at the event time.
// The assistant's confirmation sentence is saved as a 12 kHz mono clip in
// SPIFFS so it can be replayed when the reminder fires.
#define EVENT_MAX_COUNT           5
#define EVENT_TITLE_BYTES         48
#define EVENT_REMIND_BEFORE_MIN   60
#define EVENT_CLIP_SECONDS        6
#define EVENT_CLIP_RATE           12000
#define EVENT_CLIP_BYTES          (EVENT_CLIP_SECONDS * EVENT_CLIP_RATE * 2)
#define EVENT_MISSED_GRACE_SECONDS (15LL * 60LL)
// If the user says "dừng"/"tạm biệt", let Gemini finish its short goodbye but
// never wait longer than this before pausing the microphone.
#define VOICE_STOP_TIMEOUT_MS 8000
// Scaled with MIC_GAIN_FACTOR so the local "Đang nghe" indicator does not
// trigger on amplified room noise.
#define VOICE_RMS_THRESHOLD 1600.0f

// ---- Gemini Live ----
#define GEMINI_HOST   "generativelanguage.googleapis.com"
#define GEMINI_PORT   443
#define GEMINI_PATH   "/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent"
// Gemini Live model ids. 3.1 is a preview endpoint: verify it against the
// Gemini API changelog when updating this firmware, or the session setup will
// be rejected after Google retires it.
#define GEMINI_MODEL_31 "models/gemini-3.1-flash-live-preview"
#define GEMINI_MODEL_38 "models/gemini-3.8-live"
#define GEMINI_VOICE  "Zephyr"

#define VAD_START_SENSITIVITY   "START_SENSITIVITY_LOW"
#define VAD_END_SENSITIVITY     "END_SENSITIVITY_LOW"
#define VAD_PREFIX_PADDING_MS   300
#define VAD_SILENCE_DURATION_MS 700

// Google's Live sessions are limited; recycle at a turn boundary.
#define SESSION_RECYCLE_MS (8UL * 60UL * 1000UL)

// ---- Debugging ----
// 0 = silent build. 1 = print Gemini/WebSocket diagnostics to USB serial.
#ifndef NET_DEBUG
#define NET_DEBUG 0
#endif

#endif  // GEMINI_ESP32_CONFIG_H
