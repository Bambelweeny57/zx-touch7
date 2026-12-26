// Snapshots of the 48K and the 128K: .sna and .z80 (versions 1 to 3). No ESP32 code: tested on the PC (test/spectrum/).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "spectrum.h"

typedef struct {
    z80_t cpu;
    uint8_t ram[8 * BANK_SIZE];         // in BANK_ORDER: a 48K has the first three, 4000h-ffffh in one piece
    uint8_t border;
    bool is_128;
    uint8_t page;                       // its port 7ffdh
    uint8_t ay_reg[16], ay_selected;
} snapshot_t;

// Read a snapshot file that is in memory. NULL if all is well, otherwise what is wrong with it, to
// show the user (and *out is then rubbish)
const char *snapshot_read(snapshot_t *out, const uint8_t *file, size_t size, bool z80_format);
void snapshot_restore(spectrum_t *s, const snapshot_t *from);     // between two frames; may change the model
void snapshot_take(snapshot_t *out, const spectrum_t *s);         // between two frames
// Write it as a .z80 file (version 3, not packed); returns its size
#define SNAPSHOT_Z80_MAX    (32 + 54 + 8 * (3 + BANK_SIZE))
size_t snapshot_write_z80(uint8_t file[SNAPSHOT_Z80_MAX], const snapshot_t *from);
