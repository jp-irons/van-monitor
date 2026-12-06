#pragma once

#include "driver/i2c_master.h" // IWYU pragma: keep
#include "esp_err.h"

#include <cstdint>

/**
 * TCA9554 — minimal 8-bit I2C I/O expander helper.
 *
 * Only what the 3.5" board needs: drive one pin as an output to pulse the
 * shared LCD/touch reset.  All other pins are left as inputs (power-on
 * default), so camera PWDN, SD detect, RTC/PMU interrupts and the amplifier
 * enable are untouched.
 */

namespace display {

esp_err_t tca9554_init(i2c_master_bus_handle_t bus, uint8_t addr);

/** Configure @p pin as an output and drive it to @p level. */
esp_err_t tca9554_set_output(int pin, bool level);

} // namespace display
