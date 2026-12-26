#include "display.h"
#include "board.h"
#include "expander.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_timer.h"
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

#define BOUNCE_LINES 10             // must divide LCD_H; two such buffers in internal RAM

static const char *TAG = "display";
static uint16_t *fb;
static TaskHandle_t waiter;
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
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(waiter, &woken);
    return woken == pdTRUE;
}

esp_err_t display_init(void)
{
    waiter = xTaskGetCurrentTaskHandle();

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
        .num_fbs = 1,
        .bounce_buffer_size_px = LCD_W * BOUNCE_LINES,
        .psram_trans_align = 64,
        .hsync_gpio_num = PIN_LCD_HSYNC,
        .vsync_gpio_num = PIN_LCD_VSYNC,
        .de_gpio_num = PIN_LCD_DE,
        .pclk_gpio_num = PIN_LCD_PCLK,
        .disp_gpio_num = -1,
        .data_gpio_nums = PINS_LCD_DATA,
        .flags.fb_in_psram = 1,
    };
    esp_lcd_panel_handle_t panel;
    ESP_RETURN_ON_ERROR(esp_lcd_new_rgb_panel(&cfg, &panel), TAG, "new panel");
    const esp_lcd_rgb_panel_event_callbacks_t cbs = { .on_vsync = on_vsync };
    ESP_RETURN_ON_ERROR(esp_lcd_rgb_panel_register_event_callbacks(panel, &cbs, NULL), TAG, "callbacks");
    ESP_RETURN_ON_ERROR(esp_lcd_rgb_panel_get_frame_buffer(panel, 1, (void **)&fb), TAG, "frame buffer");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "panel reset");
    return esp_lcd_panel_init(panel);
}

uint16_t *display_fb(void) { return fb; }

void display_wait_vsync(void) { ulTaskNotifyTake(pdTRUE, portMAX_DELAY); }

float display_nominal_hz(void) { return (float)PCLK_HZ / (H_TOTAL * V_TOTAL); }

void display_get_stats(display_stats_t *s)
{
    portENTER_CRITICAL(&lock);
    *s = stats;
    stats.min_us = UINT32_MAX;
    stats.max_us = 0;
    portEXIT_CRITICAL(&lock);
}
