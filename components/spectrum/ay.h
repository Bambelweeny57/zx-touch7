// The AY-3-8912 sound chip of the 128K Spectrum. No ESP32 code.
//
// Time is counted in ticks of 8 of its clocks, 16 T-states of the CPU: nothing in it changes in between.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define AY_TICK_T   16

enum { AY_STEREO_ABC, AY_STEREO_ACB, AY_MONO };     // the channel in the middle is the second of the three

typedef struct {
    uint8_t reg[16];
    uint8_t selected;
    uint8_t stereo;                     // AY_...: whoever changes it calls ay_update
    uint8_t tone;                       // what the three square waves are at: bits 0-2
    uint32_t tone_count[3];             // ticks since they last changed
    uint32_t noise, noise_count;
    uint32_t env_count;
    int env_at;                         // steps of the envelope: 0-15 its first slope, 16-31 what follows
    int left, right;                    // the sound now, from 0
} ay_t;

void ay_reset(ay_t *a);                 // stereo stays
void ay_write(ay_t *a, uint8_t v);      // into the selected register
uint8_t ay_read(const ay_t *a);
void ay_update(ay_t *a);                // left and right from the rest
int ay_next(const ay_t *a);             // ticks until the sound may change by itself: 1 or more
void ay_run(ay_t *a, int ticks);        // no more than ay_next says
