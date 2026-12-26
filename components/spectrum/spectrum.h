// The ZX Spectrum 48K around our Z80: memory, contention, ULA picture and border, keyboard, interrupt.
// No ESP32 code: it also runs on the PC (test/spectrum/).
#pragma once
#include <stdint.h>
#include "z80.h"

#define SPECTRUM_FRAME_T    69888       // T-states in a frame, at 3.5 MHz: 50.080 Hz

// The picture: 256 x 192 with 72 pixels of border left and right and 24 above and below, which is
// 800 x 480 at 2x. 4 bits a pixel, the left one of the two in the low half of a byte; colours are
// 0-7 (bits G R B) + 8 for BRIGHT.
#define SCREEN_W            400
#define SCREEN_H            240
#define SCREEN_LINE_WORDS   (SCREEN_W / 8)
#define SCREEN_WORDS        (SCREEN_LINE_WORDS * SCREEN_H)

typedef struct {
    z80_t cpu;                          // first: the CPU's hooks get from it to the rest
    const uint8_t *rom;                 // 16 KB
    uint8_t ram[0xc000];                // 4000h-ffffh
    // Keys down, as bits 0-4 of each half-row: 0 = CAPS SHIFT Z X C V, 1 = A-G, 2 = Q-T, 3 = 1-5,
    // 4 = 0-6, 5 = P-Y, 6 = ENTER L K J H, 7 = SPACE SYMBOL-SHIFT M N B
    uint8_t keys[8];
    uint8_t border;
    uint8_t out_fe;                     // the last byte sent to the ULA: bit 4 loudspeaker, bit 3 MIC
    uint8_t flash_frames;
    // How far the ULA has drawn: the next 8 pixels, and when it reads them
    uint32_t *screen;
    int draw_line, draw_col;
    int32_t draw_t;
} spectrum_t;

void spectrum_init(spectrum_t *s, const uint8_t *rom);      // clears everything, and resets
void spectrum_reset(spectrum_t *s);
// One frame, from one interrupt to the next. Draws it into screen (SCREEN_WORDS long)
void spectrum_frame(spectrum_t *s, uint32_t *screen);
