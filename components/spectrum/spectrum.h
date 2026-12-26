// The ZX Spectrum 48K and 128K around our Z80: memory, contention, ULA picture and border, keyboard,
// interrupt, sound.
// No ESP32 code: it also runs on the PC (test/spectrum/).
#pragma once
#include <stdint.h>
#include "ay.h"
#include "tape.h"
#include "z80.h"

#define BANK_SIZE           0x4000
// The memory in banks of 16 KB, from the ones that are used most. The first three are the 48K's 4000h-ffffh
#define BANK_ORDER          { 5, 2, 0, 7, 1, 3, 4, 6 }

typedef struct {
    const uint8_t *rom_48, *rom_128[2]; // the 48K's, the 128K's editor and its BASIC
    uint8_t *rom_copy;                  // 16 KB for a copy of the BASIC in use, if that is quicker, or NULL
    uint8_t *bank[8];                   // the 48K uses 5, 2 and 0
} spectrum_memory_t;

// The picture: 256 x 192 with 72 pixels of border left and right and 24 above and below, which is
// 800 x 480 at 2x. 4 bits a pixel, the left one of the two in the low half of a byte; colours are
// 0-7 (bits G R B) + 8 for BRIGHT.
#define SCREEN_W            400
#define SCREEN_H            240
#define SCREEN_LINE_WORDS   (SCREEN_W / 8)
#define SCREEN_WORDS        (SCREEN_LINE_WORDS * SCREEN_H)

// The sound: a frame has 958.464 samples (of the 48K, one is 3500000 / 48000 = 875 / 12 T-states).
// So has one of the 128K, though that would be 959.6: the LCD keeps it at the 48K's 50.080 frames a
// second, 0.12% more than its own 50.021
#define SOUND_RATE          48000
#define SOUND_MAX           960         // in one frame

typedef struct {
    z80_t cpu;                          // first: the CPU's hooks get from it to the rest
    uint8_t *map[4];                    // for each 16 KB of addresses: what is there, less the address
    uint8_t slow;                       // the ones where the ULA holds up the CPU: bits 0-3
    const uint8_t *shown;               // the bank with the picture
    spectrum_memory_t memory;
    bool is_128;
    uint8_t page;                       // the last byte sent to 7ffdh
    int32_t line_t, frame_t, picture_t, int_t;          // the model's times (spectrum.c)
    int32_t t_units, sample_units;
    ay_t ay;                            // of the 128K
    int32_t ay_t;                       // how far that has run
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
    // The sound of the last frame (left and right in turn), and how far it has been made
    int16_t sound[2 * SOUND_MAX];
    int sound_n;                        // pairs
    int32_t sound_at;                   // time, t_units to a T-state
    int32_t sound_left;                 // of the present sample, the same
    int32_t sound_sum[2];               // level x time in it so far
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
    int32_t sound_in[2], sound_out[2];  // filter: the last sample before and after it
} spectrum_t;

void spectrum_init(spectrum_t *s, const spectrum_memory_t *memory);     // a 48K, cleared and reset
void spectrum_set_model(spectrum_t *s, bool is_128);        // and reset
void spectrum_reset(spectrum_t *s);                         // the tape is rewound
void spectrum_page(spectrum_t *s, uint8_t v);               // as OUT (7ffdh); of a 48K nothing changes
static inline uint8_t spectrum_peek(const spectrum_t *s, uint16_t a) { return s->map[a >> 14][a]; }
void spectrum_poke(spectrum_t *s, uint16_t a, uint8_t v);   // not into the ROM
// Put a tape in (tape stays the caller's, and must stay), reset, and type LOAD "" (128K: Tape Loader)
void spectrum_load_tape(spectrum_t *s, tape_t *tape);
// One frame, from one interrupt to the next. Draws it into screen (SCREEN_WORDS long), and leaves
// sound_n samples of sound in sound. screen NULL: nothing is drawn, which is quicker
void spectrum_frame(spectrum_t *s, uint32_t *screen);
