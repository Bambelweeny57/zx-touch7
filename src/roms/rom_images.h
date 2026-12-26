// The ROMs of roms.h (which defines the data itself), for any number of files to use
#pragma once
#include <stdint.h>

#define ROM_SIZE 16384
extern const uint8_t *const rom_48;
extern const uint8_t *const rom_128[2];         // the editor and menu, and 48K BASIC
