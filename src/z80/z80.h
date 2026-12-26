// Z80 CPU (NMOS), our own: all documented and undocumented instructions and flags, MEMPTR (WZ),
// Q, and the T-state of every bus access. State only: the code is in z80_core.h.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef union {
    uint16_t w;
    struct { uint8_t l, h; } b;     // little-endian hosts only (ESP32, PC)
} z80_pair_t;

typedef struct {
    int32_t t;                      // T-states since the start of the frame
    z80_pair_t af, bc, de, hl, ix, iy, sp, pc, wz;
    z80_pair_t af2, bc2, de2, hl2;
    uint8_t i;
    uint8_t r, r7;                  // R counts in all 8 bits of r; bit 7 really stays as in r7
    uint8_t q;                      // F if the last instruction set the flags, otherwise 0
    uint8_t im;
    bool iff1, iff2, halted;
    int32_t ei_t;                   // t after an EI (or a stacked DD / FD): no interrupt then
    int32_t ldair_t;                // t after LD A,I or LD A,R: an interrupt then clears P/V
} z80_t;

#define Z80_NEVER   INT32_MIN

static inline uint8_t z80_get_r(const z80_t *z) { return (z->r & 0x7f) | (z->r7 & 0x80); }
static inline void z80_set_r(z80_t *z, uint8_t v) { z->r = z->r7 = v; }

static inline void z80_reset(z80_t *z)
{
    *z = (z80_t){ .ei_t = Z80_NEVER, .ldair_t = Z80_NEVER };
    z->af.w = z->sp.w = 0xffff;
}

// Start a new frame: take its length off the clock
static inline void z80_rebase(z80_t *z, int32_t frame)
{
    z->t -= frame;
    z->ei_t = z->ei_t == Z80_NEVER ? Z80_NEVER : z->ei_t - frame;
    z->ldair_t = z->ldair_t == Z80_NEVER ? Z80_NEVER : z->ldair_t - frame;
}
