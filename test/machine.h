// A Spectrum for the tests: its memory in one piece, in BANK_ORDER, so that ram[a - 0x4000] is a 48K's address a
#pragma once
#include <string.h>
#include "spectrum.h"
#include "../src/roms/roms.h"

static uint8_t ram[8 * BANK_SIZE], rom_copy[0x4000];

static void new_machine(spectrum_t *s, bool is_128)
{
    static const uint8_t order[8] = BANK_ORDER;
    spectrum_memory_t memory = { ROM48, { ROM128_0, ROM128_1 }, rom_copy, { 0 } };
    for (int i = 0; i < 8; i++) memory.bank[order[i]] = ram + i * BANK_SIZE;
    spectrum_init(s, &memory);
    if (is_128) spectrum_set_model(s, true);
}
