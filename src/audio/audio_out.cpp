#include "audio_out.h"
#include "config.h"

#include <driver/i2s.h>
#include <math.h>
#include <atomic>

static bool installed = false;
static int16_t silence[512];
static std::atomic<float> outputGain(1.0f);

void audioOutSetGain(float gain) {
    if (gain < 0.0f) {
        gain = 0.0f;
    }
    outputGain.store(gain);
}

float audioOutGetGain() {
    return outputGain.load();
}

bool audioOutBegin() {
    if (installed) {
        return true;
    }

    i2s_config_t cfg = {};
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
    cfg.sample_rate = SPK_SAMPLE_RATE;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    cfg.communication_format = (i2s_comm_format_t)I2S_COMM_FORMAT_STAND_I2S;
    cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    cfg.dma_buf_count = 4;
    cfg.dma_buf_len = 360;
    cfg.use_apll = false;
    cfg.tx_desc_auto_clear = true;
    cfg.fixed_mclk = 0;

    i2s_pin_config_t pins = {};
    pins.bck_io_num = I2S_SPK_BCLK_PIN;
    pins.ws_io_num = I2S_SPK_LRC_PIN;
    pins.data_out_num = I2S_SPK_DIN_PIN;
    pins.data_in_num = I2S_PIN_NO_CHANGE;

    esp_err_t err = i2s_driver_install(I2S_NUM_1, &cfg, 0, nullptr);
    if (err != ESP_OK) {
        return false;
    }
    err = i2s_set_pin(I2S_NUM_1, &pins);
    if (err != ESP_OK) {
        i2s_driver_uninstall(I2S_NUM_1);
        return false;
    }
    i2s_zero_dma_buffer(I2S_NUM_1);
    installed = true;

    return true;
}

// MAX98357A SD is tied to 3V3 on this board, so the amplifier is always on.

size_t audioOutWriteMono(const int16_t* mono, size_t samples, uint32_t timeoutMs) {
    if (mono == nullptr || samples == 0 || !installed) {
        return 0;
    }

    const float gain = outputGain.load();
    int16_t scaled[512];

    size_t done = 0;
    while (done < samples) {
        size_t n = samples - done;
        if (n > 512) {
            n = 512;
        }
        const int16_t* data = mono + done;
        if (gain != 1.0f) {
            for (size_t i = 0; i < n; ++i) {
                int32_t v = (int32_t)lrintf((float)data[i] * gain);
                if (v > 32767) {
                    v = 32767;
                } else if (v < -32768) {
                    v = -32768;
                }
                scaled[i] = (int16_t)v;
            }
            data = scaled;
        }

        size_t written = 0;
        esp_err_t err = i2s_write(I2S_NUM_1, data, n * sizeof(int16_t),
                                  &written, pdMS_TO_TICKS(timeoutMs));
        if (err != ESP_OK) {
            break;
        }
        const size_t monoWritten = written / sizeof(int16_t);
        done += monoWritten;
        if (monoWritten < n) {
            break;
        }
    }
    return done;
}

void audioOutWriteSilence(uint32_t ms) {
    if (!installed || ms == 0) {
        return;
    }
    size_t total = (size_t)((uint64_t)SPK_SAMPLE_RATE * ms / 1000);
    memset(silence, 0, sizeof(silence));
    while (total > 0) {
        size_t n = total > 512 ? 512 : total;
        size_t w = audioOutWriteMono(silence, n, 500);
        if (w == 0) {
            break;
        }
        total -= w;
    }
}

void audioOutTestTone(uint32_t freqHz, uint32_t ms) {
    if (!installed) {
        return;
    }
    const size_t total = (size_t)((uint64_t)SPK_SAMPLE_RATE * ms / 1000);
    int16_t buf[512];
    size_t emitted = 0;
    while (emitted < total) {
        size_t n = total - emitted;
        if (n > 512) n = 512;
        for (size_t i = 0; i < n; ++i) {
            double t = (double)(emitted + i) / (double)SPK_SAMPLE_RATE;
            buf[i] = (int16_t)(8000.0 * sin(2.0 * M_PI * (double)freqHz * t));
        }
        if (audioOutWriteMono(buf, n, 1000) == 0) {
            break;
        }
        emitted += n;
    }
}

void audioOutPlayChime() {
    // Two short, clean notes: a useful "connected" cue without being intrusive.
    audioOutTestTone(880, 120);
    delay(40);
    audioOutTestTone(1320, 160);
}

void audioOutPlayAlarm() {
    // Repeating three-tone pattern, about 5 seconds.
    for (int i = 0; i < 6; ++i) {
        audioOutTestTone(880, 180);
        delay(60);
        audioOutTestTone(660, 180);
        delay(60);
        audioOutTestTone(880, 180);
        delay(400);
    }
}

void audioOutPlayCountdownEnd() {
    // Three rising two-note chimes: clearly "time is up" without the length of
    // the alarm pattern.
    for (int i = 0; i < 3; ++i) {
        audioOutTestTone(1046, 160);
        delay(70);
        audioOutTestTone(1318, 220);
        delay(120);
    }
}

void audioOutEnd() {
    if (installed) {
        i2s_driver_uninstall(I2S_NUM_1);
        installed = false;
    }
}
