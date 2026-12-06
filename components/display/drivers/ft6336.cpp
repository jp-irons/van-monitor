#include "ft6336.hpp"

#include "esp_log.h"

static const char* TAG = "ft6336";

static constexpr uint8_t  FT6336_ADDR         = 0x38;
static constexpr uint8_t  FT6336_REG_TDSTATUS = 0x02;
static constexpr uint32_t FT6336_I2C_HZ       = 400000;
static constexpr int      I2C_TIMEOUT_MS      = 20;

namespace display {

static i2c_master_dev_handle_t s_dev = nullptr;

esp_err_t ft6336_init(i2c_master_bus_handle_t bus)
{
    ESP_LOGI(TAG, "Initialising FT6336U");

    i2c_device_config_t dev_cfg = {};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address  = FT6336_ADDR;
    dev_cfg.scl_speed_hz    = FT6336_I2C_HZ;
    esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add I2C device: %s", esp_err_to_name(err));
        return err;
    }

    // Probe so a wiring/reset problem shows up in the boot log rather than
    // as a silently dead touchscreen.
    if (i2c_master_probe(bus, FT6336_ADDR, I2C_TIMEOUT_MS) != ESP_OK) {
        ESP_LOGW(TAG, "FT6336U did not ACK at 0x%02X", FT6336_ADDR);
    } else {
        ESP_LOGI(TAG, "FT6336U ready");
    }
    return ESP_OK;
}

TouchPoint ft6336_read()
{
    if (!s_dev) {
        return {0, 0, false};
    }

    uint8_t reg = FT6336_REG_TDSTATUS;
    uint8_t buf[5] = {};
    esp_err_t err = i2c_master_transmit_receive(s_dev, &reg, sizeof(reg),
                                                buf, sizeof(buf), I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        return {0, 0, false};
    }

    uint8_t count = buf[0] & 0x0F;
    if (count == 0 || count > 2) {
        return {0, 0, false};
    }

    uint16_t x = static_cast<uint16_t>(((buf[1] & 0x0F) << 8) | buf[2]);
    uint16_t y = static_cast<uint16_t>(((buf[3] & 0x0F) << 8) | buf[4]);
    return {x, y, true};
}

} // namespace display
