// zx-touch7 - a ZX Spectrum 48K on the LCD, with a touch keyboard
#include <string.h>
#include "audio.h"
#include "board.h"
#include "display.h"
#include "expander.h"
#include "roms/rom_images.h"
#include "spectrum.h"
#include "ui.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "main";
static uint32_t *screens[2];

static void *internal_ram(size_t size)
{
    void *p = heap_caps_calloc(1, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!p) {
        ESP_LOGE(TAG, "no internal RAM for %u bytes", (unsigned)size);
        abort();
    }
    return p;
}

// The Spectrum, on core 1: a frame, then wait for the LCD to take it
static void spectrum_task(void *arg)
{
    uint8_t *rom = internal_ram(ROM_SIZE);      // quicker there than in flash
    memcpy(rom, rom_48, ROM_SIZE);
    spectrum_t *s = internal_ram(sizeof *s);
    spectrum_init(s, rom);
    ESP_LOGI(TAG, "internal RAM left: %u bytes, largest block %u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));

    display_stats_t was, now;
    display_show(screens[1]);                   // count from a refresh, not from power on
    display_get_stats(&was);
    uint32_t total_us = 0, max_us = 0, frames = 0;
    for (int back = 0;; back ^= 1) {
        ui_get_keys(s->keys);
        int64_t start = esp_timer_get_time();
        spectrum_frame(s, screens[back]);
        uint32_t us = esp_timer_get_time() - start;
        total_us += us;
        if (us > max_us) max_us = us;
        frames++;
        display_show(screens[back]);            // first: it keeps the time for the sound as well
        audio_write(s->sound, s->sound_n);

        if (frames == 250) {                    // 5 seconds
            display_get_stats(&now);
            uint32_t lcd_frames = now.frames - was.frames;
            double hz = lcd_frames * 1e6 / (double)(now.last_us - was.last_us);
            ESP_LOGI(TAG, "LCD %.3f Hz (aim %.3f), frame %lu-%lu us, drawing %lu us; "
                     "Spectrum %lu us a frame, longest %lu, %ld late; %lu sound gaps",
                     hz, display_nominal_hz(), (unsigned long)now.min_us, (unsigned long)now.max_us,
                     (unsigned long)(now.draw_us / lcd_frames), (unsigned long)(total_us / frames),
                     (unsigned long)max_us, (long)(lcd_frames - frames), (unsigned long)audio_gaps());
            was = now;
            total_us = max_us = frames = 0;
        }
    }
}

void app_main(void)
{
    const i2c_master_bus_config_t bus_cfg = {
        .i2c_port = 0,
        .sda_io_num = PIN_I2C_SDA,
        .scl_io_num = PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));
    ESP_ERROR_CHECK(expander_init(bus));

    for (int i = 0; i < 2; i++) screens[i] = internal_ram(SCREEN_WORDS * sizeof(uint32_t));
    ESP_ERROR_CHECK(display_init(screens[0]));      // its interrupt: on this core, 0
    ESP_ERROR_CHECK(expander_write(EXIO_BACKLIGHT, 0));
    if (audio_init() != ESP_OK) ESP_LOGE(TAG, "no sound");
    // Without touch the Spectrum still runs
    if (ui_init(bus) != ESP_OK) ESP_LOGE(TAG, "no touch keyboard");
    xTaskCreatePinnedToCore(spectrum_task, "spectrum", 4096, NULL, 5, NULL, 1);
}
