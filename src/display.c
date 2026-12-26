#include "display.h"
#include "board.h"
#include "expander.h"
#include "joystick.h"
#include "spectrum.h"
#include <string.h>
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_cpu.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_timer.h"
#include "esp32s3/rom/cache.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Frame rate = PCLK / (H_TOTAL * V_TOTAL). A 48K Spectrum's is 3.5 MHz / 69888 = 50.080 Hz, and
// 24 MHz / (936 * 512) is exactly that (a 128K's, 3.5469 MHz / 70908 = 50.021 Hz, is nearly
// 24 MHz / (937 * 512)). Waveshare's demo: 16 MHz / (820 * 500) = 39 Hz.
#define PCLK_HZ     24000000        // 240 MHz PLL / 10, no fractional divider
#define H_TOTAL     936
#define V_TOTAL     512
#define H_PULSE     4
#define H_BACK      8
#define V_PULSE     4
#define V_BACK      8
#define H_FRONT     (H_TOTAL - LCD_W - H_PULSE - H_BACK)
#define V_FRONT     (V_TOTAL - LCD_H - V_PULSE - V_BACK)

#define BOUNCE_LINES 10             // even, and must divide LCD_H; two such buffers in internal RAM

static const char *TAG = "display";
static const uint32_t *volatile next_screen;    // to show from the next refresh
static const uint32_t *shown;                   // being shown
static TaskHandle_t volatile waiter;            // in display_show
static uint32_t two_pixels[256][2];             // a byte of screen (2 pixels) as 4 LCD pixels
static uint32_t draw_cycles;
static display_panels_t next_panels, panels;    // from the next refresh, and in this one
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static display_stats_t stats = { .min_us = UINT32_MAX };

static bool IRAM_ATTR on_vsync(esp_lcd_panel_handle_t panel, const esp_lcd_rgb_panel_event_data_t *e, void *ctx)
{
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL_ISR(&lock);
    if (stats.frames) {
        uint32_t d = now - stats.last_us;
        if (d < stats.min_us) stats.min_us = d;
        if (d > stats.max_us) stats.max_us = d;
    }
    stats.last_us = now;
    stats.frames++;
    portEXIT_CRITICAL_ISR(&lock);
    return false;
}

// The panel at LCD line y, and in *end the line after its last one; NULL: the Spectrum's picture
static inline const uint16_t *panel_at(int y, int *end)
{
    if (y < panels.top_lines) {
        *end = panels.top_lines;
        return panels.top + y * LCD_W;
    }
    int bottom = LCD_H - panels.bottom_lines;
    *end = y < bottom ? bottom : LCD_H;
    return y < bottom ? NULL : panels.bottom + (y - bottom) * LCD_W;
}

// Put line y of the joystick's pads over a line of picture
static inline __attribute__((always_inline)) void add_pads(uint16_t *line, int y, const display_panels_t *p)
{
    y -= PAD_Y;
    if (!p->left || y < 0 || y >= PAD_SIZE) return;
    const int from = pad_span[y][0], bytes = (pad_span[y][1] - from) * 2;
    if (bytes <= 0) return;
    memcpy(line + from, p->left + y * PAD_SIZE + from, bytes);
    memcpy(line + LCD_W - PAD_SIZE + from, p->right + y * PAD_SIZE + from, bytes);
}

// The driver wants the next BOUNCE_LINES lines, from pixel pos on
static bool IRAM_ATTR on_bounce_empty(esp_lcd_panel_handle_t panel, void *buf, int pos, int bytes, void *ctx)
{
    uint32_t start = esp_cpu_get_cycle_count();
    BaseType_t woken = pdFALSE;
    if (pos == 0) {
        if (shown != next_screen) {
            shown = next_screen;
            if (waiter) vTaskNotifyGiveFromISR(waiter, &woken);
        }
        portENTER_CRITICAL_ISR(&lock);
        panels = next_panels;
        portEXIT_CRITICAL_ISR(&lock);
    }
    int y = pos / LCD_W, part_end;
    const int end = y + bytes / (LCD_W * 2);
    uint32_t *out = buf;
    while (y < end) {
        const uint16_t *from = panel_at(y, &part_end);
        if (part_end > end) part_end = end;
        if (from) {
            memcpy(out, from, (part_end - y) * LCD_W * 2);
            out += (part_end - y) * LCD_W / 2;
            y = part_end;
            continue;
        }
        const uint8_t *in = (const uint8_t *)(shown + (y / 2 + panels.picture_up) * SCREEN_LINE_WORDS);
        for (; y < part_end; y += 2) {
            for (int i = 0; i < SCREEN_W / 2; i++) {
                const uint32_t *p = two_pixels[*in++];
                *out++ = p[0];
                *out++ = p[1];
            }
            memcpy(out, out - LCD_W / 2, LCD_W * 2);
            out += LCD_W / 2;
            add_pads((uint16_t *)(out - LCD_W), y, &panels);
            add_pads((uint16_t *)(out - LCD_W / 2), y + 1, &panels);
        }
    }
    if (end < LCD_H) {                          // have the cache fetch the next lines from PSRAM meanwhile
        const uint16_t *from = panel_at(end, &part_end);
        if (!from && part_end < end + BOUNCE_LINES) from = panel_at(y = part_end, &part_end);
        int to = end + BOUNCE_LINES < part_end ? end + BOUNCE_LINES : part_end;
        if (from) Cache_Start_DCache_Preload((uint32_t)from, (to - y) * LCD_W * 2, 0);
    }
    draw_cycles += esp_cpu_get_cycle_count() - start;
    return woken == pdTRUE;
}

static uint32_t lcd_pixel_twice(int c, int white)   // 0-7 + 8 for BRIGHT; bits are G R B
{
    int v = c & 8 ? 0xff : white;
    uint32_t p = (c & 2 ? v >> 3 << 11 : 0) | (c & 4 ? v >> 2 << 5 : 0) | (c & 1 ? v >> 3 : 0);
    return p | p << 16;
}

esp_err_t display_init(const uint32_t *screen)
{
    shown = next_screen = screen;
    display_set_white(0xd7);

    ESP_RETURN_ON_ERROR(expander_write(0, EXIO_LCD_RST | EXIO_BACKLIGHT), TAG, "reset");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(expander_write(EXIO_LCD_RST, 0), TAG, "reset");
    vTaskDelay(pdMS_TO_TICKS(100));

    const esp_lcd_rgb_panel_config_t cfg = {
        .clk_src = LCD_CLK_SRC_PLL240M,
        .timings = {
            .pclk_hz = PCLK_HZ,
            .h_res = LCD_W,
            .v_res = LCD_H,
            .hsync_pulse_width = H_PULSE,
            .hsync_back_porch = H_BACK,
            .hsync_front_porch = H_FRONT,
            .vsync_pulse_width = V_PULSE,
            .vsync_back_porch = V_BACK,
            .vsync_front_porch = V_FRONT,
            .flags.pclk_active_neg = 1,
        },
        .data_width = 16,
        .bits_per_pixel = 16,
        .bounce_buffer_size_px = LCD_W * BOUNCE_LINES,
        .hsync_gpio_num = PIN_LCD_HSYNC,
        .vsync_gpio_num = PIN_LCD_VSYNC,
        .de_gpio_num = PIN_LCD_DE,
        .pclk_gpio_num = PIN_LCD_PCLK,
        .disp_gpio_num = -1,
        .data_gpio_nums = PINS_LCD_DATA,
        .flags.no_fb = 1,
    };
    esp_lcd_panel_handle_t panel;
    ESP_RETURN_ON_ERROR(esp_lcd_new_rgb_panel(&cfg, &panel), TAG, "new panel");
    const esp_lcd_rgb_panel_event_callbacks_t cbs = { .on_vsync = on_vsync, .on_bounce_empty = on_bounce_empty };
    ESP_RETURN_ON_ERROR(esp_lcd_rgb_panel_register_event_callbacks(panel, &cbs, NULL), TAG, "callbacks");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "panel reset");
    return esp_lcd_panel_init(panel);
}

void display_show(const uint32_t *screen)
{
    waiter = xTaskGetCurrentTaskHandle();
    next_screen = screen;
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}

void display_panels(const display_panels_t *p)
{
    portENTER_CRITICAL(&lock);
    next_panels = *p;
    portEXIT_CRITICAL(&lock);
}

void display_picture(uint16_t *out)
{
    portENTER_CRITICAL(&lock);
    const display_panels_t p = panels;
    portEXIT_CRITICAL(&lock);
    for (int y = 0; y < LCD_H; y++, out += LCD_W) {
        const int below = y - (LCD_H - p.bottom_lines);
        if (y < p.top_lines) {
            memcpy(out, p.top + y * LCD_W, LCD_W * 2);
        } else if (below >= 0) {
            memcpy(out, p.bottom + below * LCD_W, LCD_W * 2);
        } else {
            const uint8_t *in = (const uint8_t *)(shown + (y / 2 + p.picture_up) * SCREEN_LINE_WORDS);
            for (int i = 0; i < SCREEN_W / 2; i++) memcpy(out + 4 * i, two_pixels[in[i]], 8);
            add_pads(out, y, &p);
        }
    }
}

void display_set_white(int level)
{
    for (int v = 0; v < 256; v++) {
        two_pixels[v][0] = lcd_pixel_twice(v & 15, level);
        two_pixels[v][1] = lcd_pixel_twice(v >> 4, level);
    }
}

float display_nominal_hz(void) { return (float)PCLK_HZ / (H_TOTAL * V_TOTAL); }

void display_get_stats(display_stats_t *s)
{
    portENTER_CRITICAL(&lock);
    *s = stats;
    stats.min_us = UINT32_MAX;
    stats.max_us = 0;
    s->draw_us = draw_cycles / CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    draw_cycles = 0;
    portEXIT_CRITICAL(&lock);
}
