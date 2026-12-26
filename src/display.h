// 800 x 480 RGB LCD, refreshed at the Spectrum's own frame rate
#pragma once
#include <stdint.h>
#include "esp_err.h"

#define RGB565(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))

typedef struct {
    uint32_t frames;            // since the start
    int64_t last_us;            // time of the last VSYNC
    uint32_t min_us, max_us;    // shortest and longest frame since the last call
} display_stats_t;

// Reset and start the panel (needs expander_init first); the backlight stays off.
// The LCD's interrupt runs on the core that calls this.
esp_err_t display_init(void);
uint16_t *display_fb(void);         // LCD_W x LCD_H pixels, in PSRAM
void display_wait_vsync(void);      // from one task only: the one that called display_init
float display_nominal_hz(void);
void display_get_stats(display_stats_t *s);
