#include "tca9554.hpp"

#include "esp_log.h"

static const char* TAG = "tca9554";

static constexpr uint8_t  REG_OUTPUT = 0x01;
static constexpr uint8_t  REG_CONFIG = 0x03;  // 1 = input, 0 = output
static constexpr uint32_t I2C_HZ     = 400000;
static constexpr int      TIMEOUT_MS = 20;

namespace display {

static i2c_master_dev_handle_t s_dev    = nullptr;
static uint8_t                 s_output = 0xFF;  // power-on default
static uint8_t                 s_config = 0xFF;  // power-on default: all inputs

static esp_err_t writeReg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(s_dev, buf, sizeof(buf), TIMEOUT_MS);
}

esp_err_t tca9554_init(i2c_master_bus_handle_t bus, uint8_t addr)
{
    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address  = addr;
    dev_cfg.scl_speed_hz    = I2C_HZ;
    esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add I2C device 0x%02X: %s", addr, esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "TCA9554 at 0x%02X", addr);
    return ESP_OK;
}

esp_err_t tca9554_set_output(int pin, bool level)
{
    if (!s_dev || pin < 0 || pin > 7) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t bit = static_cast<uint8_t>(1u << pin);
    s_output = level ? (s_output | bit) : (s_output & ~bit);
    s_config = s_config & ~bit;

    // Set the output latch before switching the pin to output, so it never
    // glitches to the wrong level.
    esp_err_t err = writeReg(REG_OUTPUT, s_output);
    if (err == ESP_OK) {
        err = writeReg(REG_CONFIG, s_config);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "write failed: %s", esp_err_to_name(err));
    }
    return err;
}

} // namespace display
