#include "audio_in.h"
#include "config.h"

#include <driver/i2s.h>
#include <math.h>

// The INMP441 path relies on arithmetic (sign-extending) right shift for the
// 24-bit-in-32-bit sample conversion below. All ESP32 toolchains provide it,
// but fail the build instead of silently shifting zero into the sign bit.
static_assert((-1 >> 1) == -1, "arithmetic right shift required");

static int32_t rx32[2048];
static bool installed = false;

bool audioInBegin() {
    if (installed) {
        return true;
    }

    i2s_config_t cfg = {};
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
    cfg.sample_rate = MIC_SAMPLE_RATE;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    cfg.communication_format = (i2s_comm_format_t)I2S_COMM_FORMAT_STAND_I2S;
    cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    cfg.dma_buf_count = 6;
    cfg.dma_buf_len = 256;
    cfg.use_apll = false;
    cfg.tx_desc_auto_clear = false;
    cfg.fixed_mclk = 0;

    i2s_pin_config_t pins = {};
    pins.bck_io_num = I2S_MIC_BCLK_PIN;
    pins.ws_io_num = I2S_MIC_WS_PIN;
    pins.data_out_num = I2S_PIN_NO_CHANGE;
    pins.data_in_num = I2S_MIC_DIN_PIN;

    esp_err_t err = i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);
    if (err != ESP_OK) {
        return false;
    }
    err = i2s_set_pin(I2S_NUM_0, &pins);
    if (err != ESP_OK) {
        i2s_driver_uninstall(I2S_NUM_0);
        return false;
    }
    i2s_zero_dma_buffer(I2S_NUM_0);

    delay(100);
    int32_t probe[64] = {};
    size_t bytes_read = 0;
    err = i2s_read(I2S_NUM_0, probe, sizeof(probe), &bytes_read, pdMS_TO_TICKS(500));
    if (err != ESP_OK || bytes_read == 0) {
        i2s_driver_uninstall(I2S_NUM_0);
        return false;
    }

    installed = true;
    return true;
}

size_t audioInRead(int16_t* dst, size_t maxSamples, uint32_t timeoutMs) {
    if (dst == nullptr || maxSamples == 0 || !installed) {
        return 0;
    }
    if (maxSamples > (sizeof(rx32) / sizeof(rx32[0]))) {
        maxSamples = sizeof(rx32) / sizeof(rx32[0]);
    }

    size_t bytes_read = 0;
    esp_err_t err = i2s_read(I2S_NUM_0, rx32, maxSamples * sizeof(int32_t),
                             &bytes_read, pdMS_TO_TICKS(timeoutMs));
    if (err != ESP_OK && err != ESP_ERR_TIMEOUT) {
        return 0;
    }

    const size_t samples = bytes_read / sizeof(int32_t);
    for (size_t i = 0; i < samples; ++i) {
        // Match the Xiaozhi INMP441 path: 24-bit data in a 32-bit slot.
        int32_t v = rx32[i] >> 12;
        if (v > INT16_MAX) v = INT16_MAX;
        if (v < -INT16_MAX) v = -INT16_MAX;
        dst[i] = (int16_t)v;
    }
    return samples;
}

void audioInDrain() {
    if (!installed) {
        return;
    }
    size_t bytes_read = 0;
    while (i2s_read(I2S_NUM_0, rx32, sizeof(rx32), &bytes_read, 0) == ESP_OK
           && bytes_read > 0) {
        bytes_read = 0;
    }
}

// Soft-knee limiter for the higher microphone gain. It compresses peaks
// above ~-1.4 dBFS instead of hard-clipping them, which keeps speech
// intelligible when the user speaks loudly close to the microphone.
static inline int16_t softLimit(int32_t v) {
    constexpr int32_t kKnee = 28000;
    constexpr int32_t kCeil = 32767;
    if (v > kKnee) {
        const int32_t excess = v - kKnee;
        return (int16_t)(kKnee +
                         (int32_t)((int64_t)excess * (kCeil - kKnee) /
                                   (excess + (kCeil - kKnee) / 2)));
    }
    if (v < -kKnee) {
        const int32_t excess = -v - kKnee;
        return (int16_t)(-(kKnee +
                           (int32_t)((int64_t)excess * (kCeil - kKnee) /
                                     (excess + (kCeil - kKnee) / 2))));
    }
    return (int16_t)v;
}

void audioApplyGain(int16_t* buf, size_t sampleCount, float gain) {
    if (buf == nullptr || gain == 1.0f) {
        return;
    }
    for (size_t i = 0; i < sampleCount; ++i) {
        int32_t v = (int32_t)((float)buf[i] * gain);
        buf[i] = softLimit(v);
    }
}

float audioRms(const int16_t* buf, size_t sampleCount) {
    if (buf == nullptr || sampleCount == 0) {
        return 0.0f;
    }
    double acc = 0.0;
    for (size_t i = 0; i < sampleCount; ++i) {
        double s = (double)buf[i];
        acc += s * s;
    }
    return (float)sqrt(acc / (double)sampleCount);
}

void audioInEnd() {
    if (installed) {
        i2s_driver_uninstall(I2S_NUM_0);
        installed = false;
    }
}
