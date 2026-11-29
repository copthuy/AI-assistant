#include "display_canvas.h"

#include <driver/gpio.h>
#include <esp_rom_sys.h>
#include <SPI.h>

namespace display {
namespace {

constexpr uint32_t kDisplaySpiHz = 8000000;

void PinInit() {
    // SCK/MOSI are owned by the SPI peripheral; only the control pins are
    // configured as plain GPIO here.
    gpio_config_t cfg = {};
    cfg.pin_bit_mask = (1ULL << DISPLAY_DC_PIN) | (1ULL << DISPLAY_CS_PIN) |
                       (1ULL << DISPLAY_RESET_PIN);
    cfg.mode = GPIO_MODE_OUTPUT;
    cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    cfg.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&cfg));
    gpio_set_level(DISPLAY_CS_PIN, 1);
    gpio_set_level(DISPLAY_DC_PIN, 0);

    SPI.begin(DISPLAY_SCK_PIN, -1, DISPLAY_MOSI_PIN, -1);
    // No other device shares this bus, so keep the transaction open.
    SPI.beginTransaction(SPISettings(kDisplaySpiHz, MSBFIRST, SPI_MODE0));
}

void ResetPanel() {
    gpio_set_level(DISPLAY_RESET_PIN, 1);
    esp_rom_delay_us(10000);
    gpio_set_level(DISPLAY_RESET_PIN, 0);
    esp_rom_delay_us(50000);
    gpio_set_level(DISPLAY_RESET_PIN, 1);
    esp_rom_delay_us(150000);
}

}  // namespace

void WriteCommand(uint8_t cmd, const uint8_t* params, size_t len) {
    gpio_set_level(DISPLAY_CS_PIN, 0);
    gpio_set_level(DISPLAY_DC_PIN, 0);
    SPI.transfer(cmd);
    if (len > 0) {
        SPI.writeBytes(params, len);
    }
    gpio_set_level(DISPLAY_CS_PIN, 1);
}

void WriteData(const uint8_t* data, size_t len) {
    gpio_set_level(DISPLAY_CS_PIN, 0);
    gpio_set_level(DISPLAY_DC_PIN, 1);
    SPI.writeBytes(data, len);
    gpio_set_level(DISPLAY_CS_PIN, 1);
}

void InitPanel() {
    PinInit();
    ResetPanel();

    WriteCommand(0xAE);  // display off
    // Max oscillator frequency (0xF0) gives the highest frame rate and avoids
    // the visible flicker/banding that the default 0x80 shows on bright
    // screens (large QR blocks especially).
    uint8_t clock_div = 0xF0;
    WriteCommand(0xD5, &clock_div, 1);
    uint8_t multiplex = 0x3F;
    WriteCommand(0xA8, &multiplex, 1);
    uint8_t offset = 0x00;
    WriteCommand(0xD3, &offset, 1);
    WriteCommand(0x40);
    uint8_t charge_pump = 0x14;
    WriteCommand(0x8D, &charge_pump, 1);
    uint8_t memory_mode = 0x00;
    WriteCommand(0x20, &memory_mode, 1);
    WriteCommand(DISPLAY_MIRROR_X ? 0xA1 : 0xA0);
    WriteCommand(DISPLAY_MIRROR_Y ? 0xC8 : 0xC0);
    uint8_t com_pins = 0x12;
    WriteCommand(0xDA, &com_pins, 1);
    uint8_t contrast = 0xCF;
    WriteCommand(0x81, &contrast, 1);
    uint8_t precharge = 0xF1;
    WriteCommand(0xD9, &precharge, 1);
    uint8_t vcom = 0x40;
    WriteCommand(0xDB, &vcom, 1);
    WriteCommand(0xA4);
    WriteCommand(0xA6);
    WriteCommand(0x2E);
    WriteCommand(0xAF);
}

}  // namespace display
