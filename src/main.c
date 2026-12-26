// zx-touch7 - bring-up: a Spectrum-shaped test picture, a test tone on the DAC, and the frame rate
// on the console
#include <math.h>
#include "audio.h"
#include "board.h"
#include "display.h"
#include "expander.h"
#include "esp_attr.h"
#include "esp_cpu.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "main";

// The Spectrum's 256 x 192 at 2x, in the middle
#define PIC_W   512
#define PIC_H   384
#define PIC_X   ((LCD_W - PIC_W) / 2)
#define PIC_Y   ((LCD_H - PIC_H) / 2)

#define SWEEP_Y (LCD_H - 24)        // the moving block, in the bottom border
#define SWEEP_W 8
#define SWEEP_H 12

static uint16_t *fb;

static uint16_t zx_colour(int c)    // 0-7, +8 for BRIGHT; bits are G R B
{
    int v = c & 8 ? 0xff : 0xd7;
    return RGB565(c & 2 ? v : 0, c & 4 ? v : 0, c & 1 ? v : 0);
}

static void rect(int x, int y, int w, int h, uint16_t colour)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) fb[j * LCD_W + i] = colour;
}

static void test_picture(void)
{
    const uint16_t white = zx_colour(15), black = 0;

    rect(0, 0, LCD_W, LCD_H, zx_colour(1));
    // One-pixel outline: all four sides must show, or the porches are wrong
    rect(0, 0, LCD_W, 1, white);
    rect(0, LCD_H - 1, LCD_W, 1, white);
    rect(0, 0, 1, LCD_H, white);
    rect(LCD_W - 1, 0, 1, LCD_H, white);

    // The 8 colours, normal over BRIGHT
    for (int c = 0; c < 16; c++)
        rect(PIC_X + (c & 7) * 64, PIC_Y + (c >> 3) * 64, 64, 64, zx_colour(c));
    // Red, green and blue ramps: a swapped or dead data line shows as a step out of order
    for (int x = 0; x < PIC_W; x++) {
        int v = x / 2;
        rect(PIC_X + x, PIC_Y + 128, 1, 32, RGB565(v, 0, 0));
        rect(PIC_X + x, PIC_Y + 160, 1, 32, RGB565(0, v, 0));
        rect(PIC_X + x, PIC_Y + 192, 1, 32, RGB565(0, 0, v));
    }
    // Checkerboards of Spectrum pixels (2 x 2) and of LCD pixels
    for (int y = 0; y < 160; y++)
        for (int x = 0; x < PIC_W; x++) {
            int on = x < PIC_W / 2 ? ((x >> 1) ^ (y >> 1)) & 1 : (x ^ y) & 1;
            fb[(PIC_Y + 224 + y) * LCD_W + PIC_X + x] = on ? white : black;
        }
}

// Time taken from this core by interrupts: watch the cycle counter for 0.5 s and add up the jumps
#define CPU_MHZ     CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ
typedef struct {
    uint32_t load;                  // tenths of a percent
    uint32_t longest_us;
} stolen_t;

static void IRAM_ATTR measure_stolen(stolen_t *r)
{
    const uint32_t total = CPU_MHZ * 500000;
    uint32_t start = esp_cpu_get_cycle_count(), last = start, stolen = 0, longest = 0;
    while (last - start < total) {
        uint32_t now = esp_cpu_get_cycle_count(), gap = now - last;
        if (gap > 100) {            // the loop itself takes far less
            stolen += gap;
            if (gap > longest) longest = gap;
        }
        last = now;
    }
    r->load = stolen / (total / 1000);
    r->longest_us = longest / CPU_MHZ;
}

static void stolen_task(void *arg)
{
    stolen_t *r = arg;
    measure_stolen(r);
    vTaskDelete(NULL);
}

static void report_stolen(const char *when)
{
    for (int core = 0; core < 2; core++) {
        stolen_t r = { 0 };
        // Above this task and the tone's, so that only interrupts count
        xTaskCreatePinnedToCore(stolen_task, "stolen", 3072, &r, 10, NULL, core);
        vTaskDelay(pdMS_TO_TICKS(600)); // it takes 500 ms
        ESP_LOGI(TAG, "%s: interrupts take %lu.%lu%% of core %d, longest %lu us", when,
                 (unsigned long)r.load / 10, (unsigned long)r.load % 10, core, (unsigned long)r.longest_us);
    }
}

// Test tone: left 440 Hz, right 880 Hz, both 440 Hz, silence; a second each
#define TONE_LEVEL  4000            // of 32767: about -18 dB
#define TONE_FADE   480             // 10 ms, so the steps do not click
static volatile int tone_sides;     // now playing: bit 0 left, bit 1 right

static void tone_task(void *arg)
{
    static const struct { int sides, hz; } steps[] = { { 1, 440 }, { 2, 880 }, { 3, 440 }, { 0, 440 } };
    static int16_t buf[240 * 2];
    for (int s = 0;; s = (s + 1) % 4) {
        tone_sides = steps[s].sides;
        for (int n = 0; n < AUDIO_RATE;) {
            for (int i = 0; i < 240; i++, n++) {
                int edge = n < AUDIO_RATE - n ? n : AUDIO_RATE - n;
                float level = edge < TONE_FADE ? (float)TONE_LEVEL * edge / TONE_FADE : TONE_LEVEL;
                // whole cycles in a second, so n restarting at 0 keeps the phase
                int16_t v = level * sinf(2 * (float)M_PI * ((n * steps[s].hz) % AUDIO_RATE) / AUDIO_RATE);
                buf[2 * i] = steps[s].sides & 1 ? v : 0;
                buf[2 * i + 1] = steps[s].sides & 2 ? v : 0;
            }
            ESP_ERROR_CHECK(audio_write(buf, 240));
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

    report_stolen("LCD off");
    ESP_ERROR_CHECK(display_init());
    fb = display_fb();
    test_picture();
    ESP_ERROR_CHECK(expander_write(EXIO_BACKLIGHT, 0));
    report_stolen("LCD on");

    ESP_ERROR_CHECK(audio_init());
    xTaskCreatePinnedToCore(tone_task, "tone", 4096, NULL, 5, NULL, 1);

    display_stats_t was, now;
    display_get_stats(&was);
    int x = 1, shown = 0;
    for (;;) {
        // A block moving 2 pixels a frame along the bottom border: smooth, or frames are lost
        display_wait_vsync();
        rect(x, SWEEP_Y, SWEEP_W, SWEEP_H, zx_colour(1));
        x = x + 2 + SWEEP_W < LCD_W ? x + 2 : 1;
        rect(x, SWEEP_Y, SWEEP_W, SWEEP_H, zx_colour(14));

        // A white square in the border on each side that is sounding
        int sides = tone_sides;
        if (sides != shown) {
            rect(PIC_X / 2 - 32, LCD_H / 2 - 32, 64, 64, zx_colour(sides & 1 ? 15 : 1));
            rect(LCD_W - PIC_X / 2 - 32, LCD_H / 2 - 32, 64, 64, zx_colour(sides & 2 ? 15 : 1));
            shown = sides;
        }

        if (esp_timer_get_time() - was.last_us >= 5000000) {
            display_get_stats(&now);
            double hz = (now.frames - was.frames) * 1e6 / (double)(now.last_us - was.last_us);
            ESP_LOGI(TAG, "%.3f Hz (aim %.3f), frame %lu-%lu us",
                     hz, display_nominal_hz(), (unsigned long)now.min_us, (unsigned long)now.max_us);
            was = now;
        }
    }
}
