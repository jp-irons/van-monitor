#pragma once

/**
 * Board.hpp — pin map and hardware facts for each supported board.
 *
 * Exactly one board is selected at build time via menuconfig
 * (Van Monitor → Target board), which sets one of:
 *   CONFIG_VAN_MONITOR_BOARD_LCD_2    Waveshare ESP32-S3-Touch-LCD-2
 *   CONFIG_VAN_MONITOR_BOARD_LCD_3_5  Waveshare ESP32-S3-Touch-LCD-3.5
 *
 * Code that differs between boards should read its constants from here
 * rather than hard-coding pins.
 */

#include "sdkconfig.h"
#include "driver/gpio.h"
#include "hal/adc_types.h"

#include <cstdint>

namespace board {

#if CONFIG_VAN_MONITOR_BOARD_LCD_3_5

// ── Waveshare ESP32-S3-Touch-LCD-3.5 ─────────────────────────────────────────
// Source: Waveshare schematic ESP32-S3-Touch-LCD-3.5 Rev2.0 (docs/), net table
// at the bottom of the sheet, cross-checked against Waveshare's ESP-IDF demo
// (examples/esp-idf/02_lvgl_example). V1 and Rev2.0 share these pins.
static constexpr const char* NAME = "ESP32-S3-Touch-LCD-3.5";

// Release asset this board pulls for OTA updates (see .github/workflows/release.yml).
static constexpr const char* OTA_FIRMWARE_FILE = "firmware-lcd35.bin";

// LCD — ST7796S, 320 × 480, SPI.  CS is not wired to a GPIO; RST is on the
// TCA9554 I/O expander (EXIO1), so the esp_lcd driver gets GPIO_NUM_NC.
static constexpr int        LCD_W      = 320;
static constexpr int        LCD_H      = 480;
static constexpr gpio_num_t LCD_MOSI   = GPIO_NUM_1;
static constexpr gpio_num_t LCD_MISO   = GPIO_NUM_NC;  // GPIO2 is wired to LCD SDO, unused (write-only)
static constexpr gpio_num_t LCD_SCLK   = GPIO_NUM_5;
static constexpr gpio_num_t LCD_CS     = GPIO_NUM_NC;
static constexpr gpio_num_t LCD_DC     = GPIO_NUM_3;
static constexpr gpio_num_t LCD_RST    = GPIO_NUM_NC;  // via EXPANDER_PIN_LCD_RST
static constexpr gpio_num_t LCD_BL     = GPIO_NUM_6;
static constexpr int        LCD_SPI_HZ = 80'000'000;   // Waveshare demo value
// Espressif's esp_lcd_st7796 scans opposite to Waveshare's own driver copy,
// so the image comes out mirrored left-right unless X is flipped.
static constexpr bool       LCD_MIRROR_X = true;

// Shared I2C bus — touch, TCA9554, AXP2101, QMI8658, PCF85063, ES8311.
static constexpr gpio_num_t I2C_SDA = GPIO_NUM_8;
static constexpr gpio_num_t I2C_SCL = GPIO_NUM_7;

// TCA9554 I/O expander (A2..A0 = 000 → 0x20).
static constexpr uint8_t EXPANDER_ADDR        = 0x20;
static constexpr int     EXPANDER_PIN_LCD_RST = 1;  // EXIO1 — LCD_RST, also wired to touch RST
static constexpr int     EXPANDER_PIN_TP_INT  = 2;  // EXIO2 — touch INT (not used; touch is polled)

// Touch — FT6336U, I2C 0x38.  INT and RST are on the expander, not GPIOs.
static constexpr gpio_num_t TP_INT = GPIO_NUM_NC;

// QMI8658 IMU — mounted rotated 180° in the board plane relative to the
// LCD-2 (per silkscreen), so raw X and Y acceleration are negated.
static constexpr bool IMU_ROTATED_180 = true;

// Water-level sensor — no ADC1 pin is free on this board, so it uses IO17
// (ADC2 channel 6) on header J8 pin 15.  ADC2 is shared with Wi-Fi, so
// individual reads can return ESP_ERR_TIMEOUT; WaterLevelSensor retries.
static constexpr adc_unit_t    WATER_ADC_UNIT    = ADC_UNIT_2;
static constexpr adc_channel_t WATER_ADC_CHANNEL = ADC_CHANNEL_6;  // GPIO17

#elif CONFIG_VAN_MONITOR_BOARD_LCD_2

// ── Waveshare ESP32-S3-Touch-LCD-2 ───────────────────────────────────────────
// Source: Waveshare schematic (verified 2026-05-22), docs/ESP32-S3-Touch-LCD-2-SchDoc.pdf.
static constexpr const char* NAME = "ESP32-S3-Touch-LCD-2";

// Release asset this board pulls for OTA updates (see .github/workflows/release.yml).
static constexpr const char* OTA_FIRMWARE_FILE = "firmware-lcd20.bin";

// LCD — ST7789T3, 240 × 320, SPI.  RST (GPIO0) is also the CST816D touch
// reset; the esp_lcd driver's reset pulse resets both chips.
static constexpr int        LCD_W      = 240;
static constexpr int        LCD_H      = 320;
static constexpr gpio_num_t LCD_MOSI   = GPIO_NUM_38;
static constexpr gpio_num_t LCD_MISO   = GPIO_NUM_NC;
static constexpr gpio_num_t LCD_SCLK   = GPIO_NUM_39;
static constexpr gpio_num_t LCD_CS     = GPIO_NUM_45;
static constexpr gpio_num_t LCD_DC     = GPIO_NUM_42;
static constexpr gpio_num_t LCD_RST    = GPIO_NUM_0;
static constexpr gpio_num_t LCD_BL     = GPIO_NUM_1;
static constexpr int        LCD_SPI_HZ = 40'000'000;
static constexpr bool       LCD_MIRROR_X = false;

// I2C bus — CST816D touch, QMI8658 IMU.
static constexpr gpio_num_t I2C_SDA = GPIO_NUM_48;
static constexpr gpio_num_t I2C_SCL = GPIO_NUM_47;

// Touch — CST816D, I2C 0x15.  RST shared with LCD_RST (see above).
static constexpr gpio_num_t TP_INT = GPIO_NUM_46;
static constexpr gpio_num_t TP_RST = GPIO_NUM_0;

// QMI8658 IMU — reference orientation for the tilt maths.
static constexpr bool IMU_ROTATED_180 = false;

// Water-level sensor — GPIO10, ADC1 channel 9.
static constexpr adc_unit_t    WATER_ADC_UNIT    = ADC_UNIT_1;
static constexpr adc_channel_t WATER_ADC_CHANNEL = ADC_CHANNEL_9;  // GPIO10

#else
#error "No target board selected — set Van Monitor → Target board in menuconfig"
#endif

} // namespace board
