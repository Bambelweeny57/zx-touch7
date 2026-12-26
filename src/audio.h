// PCM5102 DAC on I2S
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define AUDIO_RATE  48000

esp_err_t audio_init(void);
// Interleaved left, right samples; waits until they are all queued
esp_err_t audio_write(const int16_t *samples, size_t frames);
