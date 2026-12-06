#pragma once

#include "driver/i2c_master.h" // IWYU pragma: keep — i2c_master_bus_handle_t used in ft6336_init signature
#include "esp_err.h"

#include "cst816d.hpp"  // TouchPoint

/**
 * FT6336U — capacitive touch controller driver (ESP32-S3-Touch-LCD-3.5).
 *
 * Lightweight polled I2C reader, deliberately mirroring cst816d so the
 * LVGL input callback can treat both the same way.  On the 3.5" board the
 * chip's INT and RST lines are on the TCA9554 expander, so this driver
 * neither resets the chip nor uses its interrupt: DisplayContext pulses the
 * shared LCD/touch reset through the expander before calling ft6336_init().
 *
 * I2C address : 0x38
 * Protocol    : Read 5 bytes from register 0x02 (TD_STATUS)
 *               byte[0] = touch count (low nibble, 0–2)
 *               byte[1] = P1 event[7:6] | X[11:8]
 *               byte[2] = X[7:0]
 *               byte[3] = P1 id[7:4]    | Y[11:8]
 *               byte[4] = Y[7:0]
 */

namespace display {

esp_err_t ft6336_init(i2c_master_bus_handle_t bus);

/** Read the first touch point.  Returns {0, 0, false} on no touch or I2C error. */
TouchPoint ft6336_read();

} // namespace display
