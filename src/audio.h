// PCM5102 DAC on I2S. The Spectrum's frames, the LCD and the DAC all run from the same crystal, at
// rates that fit exactly (958.464 samples a frame), so what is queued stays level by itself.
#pragma once
#include <stdint.h>
#include "esp_err.h"

#define AUDIO_RATE  48000

// Its interrupt runs on the core that calls this
esp_err_t audio_init(void);
// Queue n mono samples, for both sides. Does not wait. If the queue has run dry (a frame was late),
// some silence goes in first, so that it does not run dry again at once
void audio_write(const int16_t *samples, int n);
uint32_t audio_gaps(void);      // how often that has happened, the start not counted
