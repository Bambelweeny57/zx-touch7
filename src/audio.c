#include "audio.h"
#include "board.h"
#include "driver/i2s_std.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"

#define BUFFERS         12
#define BUFFER_FRAMES   240         // 5 ms each: 60 ms in all
#define SPARE           960         // queued ahead at the start: a frame, 20 ms
#define LOW             480         // less than this left (2 buffers): run dry, or about to

static const char *TAG = "audio";
static i2s_chan_handle_t tx;
static volatile uint32_t sent;      // samples the DAC has taken
static uint32_t written;            // and those queued, on the same count
static uint32_t dry;
static bool playing;
static volatile int gain = 256;    // 256 = 1

static bool IRAM_ATTR on_sent(i2s_chan_handle_t handle, i2s_event_data_t *event, void *ctx)
{
    sent += BUFFER_FRAMES;
    return false;
}

esp_err_t audio_init(void)
{
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.dma_desc_num = BUFFERS;
    chan.dma_frame_num = BUFFER_FRAMES;
    chan.auto_clear = true;         // silence, not a repeating buffer, if we are late
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan, &tx, NULL), TAG, "channel");
    const i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,    // the PCM5102 makes its own (SCK tied to GND)
            .bclk = PIN_I2S_BCK,
            .ws = PIN_I2S_LCK,
            .dout = PIN_I2S_DIN,
            .din = I2S_GPIO_UNUSED,
        },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(tx, &std), TAG, "std mode");
    const i2s_event_callbacks_t cbs = { .on_sent = on_sent };
    ESP_RETURN_ON_ERROR(i2s_channel_register_event_callback(tx, &cbs, NULL), TAG, "callback");
    return i2s_channel_enable(tx);
}

static inline int16_t louder(int sample)
{
    const int v = sample * gain >> 8;
    return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}

static void queue(const int16_t *samples, int n)    // samples NULL: silence
{
    int16_t out[2 * 120];
    while (n > 0) {
        int now = n < 120 ? n : 120;
        for (int i = 0; i < 2 * now; i++) out[i] = samples ? louder(samples[i]) : 0;
        size_t done = 0;
        // For the Spectrum there is always room: the queue holds a good deal more than SPARE and a frame
        i2s_channel_write(tx, out, now * 4, &done, 20);
        written += now;
        if (samples) samples += 2 * now;
        n -= now;
    }
}

void audio_write(const int16_t *samples, int n)
{
    if (!tx) return;
    if ((int32_t)(written - sent) < LOW) {
        written = sent;
        if (playing) dry++;
        playing = true;
        queue(NULL, SPARE);
    }
    queue(samples, n);
}

void audio_tone(int hz, int ms)
{
    int16_t block[2 * BUFFER_FRAMES];
    const int half = AUDIO_RATE / hz / 2;
    for (int n = 0, end = ms * (AUDIO_RATE / 1000); n < end;) {
        for (int i = 0; i < BUFFER_FRAMES; i++, n++) block[2 * i] = block[2 * i + 1] = n >= end ? 0 : n / half & 1 ? -4000 : 4000;
        audio_write(block, BUFFER_FRAMES);
    }
}

// By squares, since ears hear it so. At 10 the beeper comes to about 16000 of 32767
void audio_set_volume(int v) { gain = v * v * 256 / 49; }

void audio_pause(void) { playing = false; }

uint32_t audio_gaps(void) { return dry; }
