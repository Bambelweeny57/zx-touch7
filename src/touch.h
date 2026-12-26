// GT911 touch panel
#pragma once
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "keyboard.h"

// Needs expander_init first
esp_err_t touch_init(i2c_master_bus_handle_t bus);
// The fingers down now, into points (TOUCH_MAX of them): how many, or -1 if there is no new reading
int touch_read(touch_point_t *points);
