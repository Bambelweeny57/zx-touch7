// zx-touch7 - a ZX Spectrum 48K on the LCD, with a menu and a touch keyboard
#include <stdio.h>
#include <string.h>
#include "audio.h"
#include "board.h"
#include "display.h"
#include "expander.h"
#include "link.h"
#include "roms/rom_images.h"
#include "settings.h"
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

// Text over the Spectrum's picture, in its own letters: white on black, col and row in characters
static void screen_text(uint32_t *screen, const uint8_t *rom, int col, int row, const char *s)
{
    for (; *s && col < SCREEN_LINE_WORDS; s++, col++)
        for (int y = 0; y < 8; y++) {
            uint8_t bits = rom[0x3d00 + ((*s & 0x7f) - 32) * 8 + y];
            uint32_t word = 0;
            for (int x = 0; x < 8; x++)
                if (bits & (0x80 >> x)) word |= 0xfu << (x * 4);
            screen[(row * 8 + y) * SCREEN_LINE_WORDS + col] = word;
        }
}

// A tape that has to be played, and is wanted quickly: as many frames as fit in four refreshes of the
// LCD, before one that is shown
static void skip_frames(spectrum_t *s)
{
    enum { TIME_US = 4 * 19967 - 11000 };           // the rest is for the last one
    uint8_t keys[8];
    memcpy(keys, s->keys, 8);
    const int64_t start = esp_timer_get_time();
    for (int n = 1;; n++) {
        spectrum_frame(s, NULL);
        memcpy(s->keys, keys, 8);
        int took = esp_timer_get_time() - start;
        if (took + took / n > TIME_US) return;
    }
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
    char speed[40] = "";                        // the speed readout: made once a second
    uint32_t speed_us = 0, speed_frames = 0;
    int64_t speed_start = esp_timer_get_time();
    for (int back = 0;; back ^= 1) {
        if (ui_paused()) {
            audio_pause();
            while (ui_paused()) {
                if (ui_take_beep()) {
                    audio_tone(440, 150);
                    audio_pause();
                }
                link_serve(s, screens[back ^ 1]);
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            ui_take_beep();                     // too late for that one
            display_get_stats(&was);
            total_us = max_us = frames = speed_us = speed_frames = 0;
            speed_start = esp_timer_get_time();
        }
        if (ui_take_reset()) spectrum_reset(s);
        const snapshot_t *snapshot = ui_take_snapshot();
        if (snapshot) snapshot_restore(s, snapshot);
        tape_t *tape = ui_take_tape();
        if (tape) spectrum_load_tape(s, tape);
        s->tape_fast = !setting(SET_TAPE_SPEED);
        ui_get_keys(s->keys, &s->kempston);
        link_serve(s, screens[back ^ 1]);
        static bool tape_was_on;
        if (s->tape_on != tape_was_on) ESP_LOGI(TAG, "tape %s", s->tape_on ? "plays" : "stops");
        tape_was_on = s->tape_on;
        const bool hurry = s->tape_fast && (s->typing || (s->tape_on && s->listen_quiet < 2));
        if (hurry) skip_frames(s);
        int64_t start = esp_timer_get_time();
        spectrum_frame(s, screens[back]);
        uint32_t us = esp_timer_get_time() - start;
        total_us += us;
        if (us > max_us) max_us = us;
        frames++;
        speed_us += us;
        if (++speed_frames == 50) {
            int64_t took = esp_timer_get_time() - speed_start;
            snprintf(speed, sizeof speed, " %.2f Hz, CPU %d%% ", 50e6 / took, (int)(speed_us * 100ll / took));
            speed_start += took;
            speed_us = speed_frames = 0;
        }
        if (setting(SET_SPEED)) screen_text(screens[back], rom, 1, 28, speed);
        display_show(screens[back]);            // first: it keeps the time for the sound as well
        if (hurry) {                            // no sound, and nothing to measure
            audio_pause();
            display_get_stats(&was);
            total_us = max_us = frames = 0;
            continue;
        }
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
    if (link_init() != ESP_OK) ESP_LOGE(TAG, "no link to a PC");
}
