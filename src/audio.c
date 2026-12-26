#include "audio.h"
#include "board.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "audio";
static i2s_chan_handle_t tx;

esp_err_t audio_init(void)
{
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.dma_desc_num = 4;
    chan.dma_frame_num = 240;       // 4 x 5 ms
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
    return i2s_channel_enable(tx);
}

esp_err_t audio_write(const int16_t *samples, size_t frames)
{
    size_t done;
    return i2s_channel_write(tx, samples, frames * 4, &done, portMAX_DELAY);
}
