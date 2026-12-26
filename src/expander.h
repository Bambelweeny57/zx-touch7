// CH422G I/O expander: LCD power, reset and backlight, touch reset, SD card select
#pragma once
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

// Outputs on, all in their idle state: LCD powered but in reset, backlight off, USB_SEL low.
esp_err_t expander_init(i2c_master_bus_handle_t bus);
// Set and clear EXIO_ bits. EXIO_USB_SEL is always kept low.
esp_err_t expander_write(uint8_t set, uint8_t clear);
