// The touch screen: reads the panel, runs the keyboard and shows it
#pragma once
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

esp_err_t ui_init(i2c_master_bus_handle_t bus);     // after display_init; runs on core 0
// The Spectrum's keys (spectrum_t.keys): those down now, and any that went down since the last call
void ui_get_keys(uint8_t keys[8]);
