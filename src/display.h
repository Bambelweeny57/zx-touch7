// 800 x 480 RGB LCD, refreshed at the Spectrum's own frame rate. It shows a Spectrum screen
// (SCREEN_W x SCREEN_H, 4 bits a pixel: spectrum.h) at 2x, made straight into the LCD's DMA buffers.
#pragma once
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    uint32_t frames;            // since the start
    int64_t last_us;            // time of the last VSYNC
    uint32_t min_us, max_us;    // shortest and longest frame since the last call
    uint32_t draw_us;           // time spent making the picture since the last call
} display_stats_t;

// Reset and start the panel (needs expander_init first), showing screen; the backlight stays off.
// The LCD's interrupt runs on the core that calls this. Screens must be in internal RAM.
esp_err_t display_init(const uint32_t *screen);
// Show this screen from the next refresh. Waits until then: after that the one shown before is
// free to draw in, and calling this for every frame keeps time with the LCD. From one task only.
void display_show(const uint32_t *screen);
// A picture (LCD_W pixels wide, RGB565, 64-byte aligned, may be in PSRAM) that slides up over the
// bottom of the screen; the Spectrum's picture moves up with it, to keep its last lines in view
void display_set_slider(const uint16_t *image, int height);
void display_slide(int lines);  // how many of its lines to show, from its top: even; 0 = none
float display_nominal_hz(void);
void display_get_stats(display_stats_t *s);
