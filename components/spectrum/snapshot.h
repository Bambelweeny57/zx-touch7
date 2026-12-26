// 48K snapshots: .sna and .z80 (versions 1 to 3). No ESP32 code: tested on the PC (test/spectrum/).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "spectrum.h"

typedef struct {
    z80_t cpu;
    uint8_t ram[0xc000];
    uint8_t border;
} snapshot_t;

// Read a snapshot file that is in memory. NULL if all is well, otherwise what is wrong with it, to
// show the user (and *out is then rubbish)
const char *snapshot_read(snapshot_t *out, const uint8_t *file, size_t size, bool z80_format);
void snapshot_restore(spectrum_t *s, const snapshot_t *from);     // between two frames
void snapshot_take(snapshot_t *out, const spectrum_t *s);         // between two frames
// Write it as a .z80 file (version 3, not packed)
#define SNAPSHOT_Z80_SIZE   (32 + 54 + 3 * (3 + 0x4000))
void snapshot_write_z80(uint8_t file[SNAPSHOT_Z80_SIZE], const snapshot_t *from);
