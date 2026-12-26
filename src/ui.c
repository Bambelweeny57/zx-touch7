#include "ui.h"
#include "display.h"
#include "keyboard.h"
#include "touch.h"
#include <string.h>
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define POLL_MS     5
#define SLIDE_STEP  16      // LCD lines each 5 ms: up in 80 ms

// keyboard.bin (tools/keyboard.py): 256 colours, then the picture, a byte a pixel
extern const uint8_t keyboard_bin[] asm("_binary_keyboard_bin_start");
#define PALETTE ((const uint16_t *)keyboard_bin)
#define PIXELS  (keyboard_bin + 512)

static const char *TAG = "ui";
static uint16_t *image;             // the keyboard as shown, in PSRAM
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t keys_now[8], keys_since[8];

static uint16_t lit(uint16_t c)     // half way to light blue
{
    return ((c >> 1) & 0x7bef) + ((0x5dff >> 1) & 0x7bef);
}

static void draw_key(int key, bool down)
{
    int x0 = key % KEYBOARD_COLS * KEY_W, y0 = key / KEYBOARD_COLS * KEY_H;
    for (int y = y0; y < y0 + KEY_H; y++) {
        bool body = down && y - y0 >= 13 && y - y0 <= 51;       // not the words above and below it
        for (int x = x0; x < x0 + KEY_W; x++) {
            uint16_t c = PALETTE[PIXELS[y * KEYBOARD_W + x]];
            image[y * KEYBOARD_W + x] = body && x - x0 >= 3 && x - x0 < KEY_W - 3 ? lit(c) : c;
        }
    }
}

static void ui_task(void *arg)
{
    keyboard_t k = { 0 };
    uint64_t drawn = 0;
    int height = 0;
    for (;;) {
        touch_point_t points[TOUCH_MAX];
        int n = touch_read(points);
        if (n >= 0) {
            keyboard_update(&k, points, n);
            portENTER_CRITICAL(&lock);
            for (int i = 0; i < 8; i++) keys_since[i] |= keys_now[i] = k.matrix[i];
            portEXIT_CRITICAL(&lock);
            for (uint64_t changed = drawn ^ k.lit; changed; changed &= changed - 1) {
                int key = __builtin_ctzll(changed);
                draw_key(key, k.lit >> key & 1);
            }
            drawn = k.lit;
        }
        int want = k.shown ? KEYBOARD_H : 0;
        if (height != want) {
            height += height < want ? SLIDE_STEP : -SLIDE_STEP;
            display_slide(height);
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void ui_get_keys(uint8_t keys[8])
{
    portENTER_CRITICAL(&lock);
    memcpy(keys, keys_since, 8);
    memcpy(keys_since, keys_now, 8);
    portEXIT_CRITICAL(&lock);
}

esp_err_t ui_init(i2c_master_bus_handle_t bus)
{
    ESP_RETURN_ON_ERROR(touch_init(bus), TAG, "touch");
    image = heap_caps_aligned_alloc(64, KEYBOARD_W * KEYBOARD_H * 2, MALLOC_CAP_SPIRAM);
    ESP_RETURN_ON_FALSE(image, ESP_ERR_NO_MEM, TAG, "no PSRAM for the keyboard");
    for (int key = 0; key < KEYBOARD_ROWS * KEYBOARD_COLS; key++) draw_key(key, false);
    display_set_slider(image, KEYBOARD_H);
    xTaskCreatePinnedToCore(ui_task, "ui", 4096, NULL, 4, NULL, 0);
    return ESP_OK;
}
