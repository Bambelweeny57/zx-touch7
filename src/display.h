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
// Pictures over the Spectrum's, LCD_W pixels wide, RGB565, 64-byte aligned, PSRAM will do: lines of
// top from the top of the screen down, and lines of bottom at the bottom of it. Even numbers; 0 = none.
// The Spectrum's picture between them is moved up by picture_up of its own lines
typedef struct {
    const uint16_t *top, *bottom;
    int top_lines, bottom_lines, picture_up;
    const uint16_t *left, *right;       // the joystick's round pads (joystick.h) over the picture, or NULL
} display_panels_t;
void display_panels(const display_panels_t *p);
// The whole LCD as it is now, menus included: LCD_W x LCD_H of RGB565 into out
void display_picture(uint16_t *out);
void display_set_white(int level);      // of the 8 normal colours, 0-255. BRIGHT ones are 255
float display_nominal_hz(void);
void display_get_stats(display_stats_t *s);
