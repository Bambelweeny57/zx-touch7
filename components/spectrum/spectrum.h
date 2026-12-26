// The ZX Spectrum 48K around our Z80: memory, contention, ULA picture and border, keyboard, interrupt.
// No ESP32 code: it also runs on the PC (test/spectrum/).
#pragma once
#include <stdint.h>
#include "tape.h"
#include "z80.h"

#define SPECTRUM_FRAME_T    69888       // T-states in a frame, at 3.5 MHz: 50.080 Hz

// The picture: 256 x 192 with 72 pixels of border left and right and 24 above and below, which is
// 800 x 480 at 2x. 4 bits a pixel, the left one of the two in the low half of a byte; colours are
// 0-7 (bits G R B) + 8 for BRIGHT.
#define SCREEN_W            400
#define SCREEN_H            240
#define SCREEN_LINE_WORDS   (SCREEN_W / 8)
#define SCREEN_WORDS        (SCREEN_LINE_WORDS * SCREEN_H)

// The sound: one sample is 3500000 / 48000 = 875 / 12 T-states, so a frame has 958.464 of them
#define SOUND_RATE          48000
#define SOUND_MAX           960         // in one frame

typedef struct {
    z80_t cpu;                          // first: the CPU's hooks get from it to the rest
    const uint8_t *rom;                 // 16 KB
    uint8_t ram[0xc000];                // 4000h-ffffh
    // Keys down, as bits 0-4 of each half-row: 0 = CAPS SHIFT Z X C V, 1 = A-G, 2 = Q-T, 3 = 1-5,
    // 4 = 0-6, 5 = P-Y, 6 = ENTER L K J H, 7 = SPACE SYMBOL-SHIFT M N B
    uint8_t keys[8];
    int kempston;                       // what its interface shows, 000FUDLR; -1: none is plugged in
    uint8_t border;
    uint8_t out_fe;                     // the last byte sent to the ULA: bit 4 loudspeaker, bit 3 MIC
    uint8_t flash_frames;
    // How far the ULA has drawn: the next 8 pixels, and when it reads them
    uint32_t *screen;
    int draw_line, draw_col;
    int32_t draw_t;
    // The sound of the last frame (mono), and how far it has been made
    int16_t sound[SOUND_MAX];
    int sound_n;
    int32_t sound_at;                   // time, in 1/12 T-states
    int32_t sound_left;                 // of the present sample, the same
    int32_t sound_sum;                  // level x time in it so far
    // The tape recorder. It starts when something listens for a tape, and stops when nothing does
    tape_t *tape;                       // NULL: empty
    bool tape_fast;                     // what the ROM loads is there at once
    bool tape_on;
    int32_t tape_t;                     // when the signal's present stretch ends
    int32_t listen_t;                   // the last read of the ULA's port, and B then
    uint8_t listen_b;
    uint16_t listen_pc;                 // and what follows it in the program
    int listen_reads, listen_hits;      // reads in this frame, and those that count in B like a loader
    int listen_quiet, listen_busy, listen_counts;   // frames in a row with few reads, many, and many that count
    int typing;                         // frames since a reset that LOAD "" is to be typed after; 0: no
    int32_t sound_in, sound_out;        // filter: the last sample before and after it
} spectrum_t;

void spectrum_init(spectrum_t *s, const uint8_t *rom);      // clears everything, and resets
void spectrum_reset(spectrum_t *s);                         // the tape is rewound
// Put a tape in (tape stays the caller's, and must stay), reset, and type LOAD ""
void spectrum_load_tape(spectrum_t *s, tape_t *tape);
// One frame, from one interrupt to the next. Draws it into screen (SCREEN_WORDS long), and leaves
// sound_n samples of sound in sound. screen NULL: nothing is drawn, which is quicker
void spectrum_frame(spectrum_t *s, uint32_t *screen);
