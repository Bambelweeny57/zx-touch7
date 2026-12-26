// Z80 CPU: the code. A template: a machine's .c file defines the hooks below and then includes this,
// so that memory, ports and contention are compiled into the instructions, with no calls.
//
//   Z80_READ(z, a)         the byte at a. No side effects: it may be read more than once
//   Z80_WRITE(z, a, v)     z->t is already at the end of the write
//   Z80_CONTEND(z, a)      a memory access to a starts at z->t: add the ULA's delay to z->t
//   Z80_IDLE(z, a, n)      n T-states with a on the address bus: for each, the delay, then + 1
//   Z80_IN(z, a)           a whole I/O cycle: must add its 4 T-states, and any delay
//   Z80_OUT(z, a, v)       the same
//   Z80_TRACE_READ(z, a, v) optional, for the tests: a byte has been read
//   Z80_FN                 optional: attributes for the functions (IRAM_ATTR)
//
// It gives the machine:
//   z80_step(z)            one instruction (a prefix and its opcode together)
//   z80_run(z, until)      instructions until z->t >= until
//   z80_interrupt(z)       INT is low: true if the CPU took it
//   z80_nmi(z)
//   z80_init_tables()      once, first
#pragma once
#include "z80.h"

#ifndef Z80_TRACE_READ
#define Z80_TRACE_READ(z, a, v) ((void)0)
#endif
#ifndef Z80_FN
#define Z80_FN
#endif

#define FLAG_C  0x01
#define FLAG_N  0x02
#define FLAG_P  0x04
#define FLAG_X  0x08
#define FLAG_H  0x10
#define FLAG_Y  0x20
#define FLAG_Z  0x40
#define FLAG_S  0x80
#define FLAG_XY (FLAG_X | FLAG_Y)

static uint8_t z80_sz[256];         // S, Z, Y, X of a result
static uint8_t z80_szp[256];        // and its parity (set = even)

static void z80_init_tables(void)
{
    for (int v = 0; v < 256; v++) {
        int p = v ^ (v >> 4);
        p ^= p >> 2;
        p ^= p >> 1;
        z80_sz[v] = (v & (FLAG_S | FLAG_XY)) | (v ? 0 : FLAG_Z);
        z80_szp[v] = z80_sz[v] | (p & 1 ? 0 : FLAG_P);
    }
}

#define zA  z->af.b.h
#define zF  z->af.b.l
#define zB  z->bc.b.h
#define zC  z->bc.b.l
#define zD  z->de.b.h
#define zE  z->de.b.l
#define zH  z->hl.b.h
#define zL  z->hl.b.l
#define zPC z->pc.w
#define zSP z->sp.w
#define zWZ z->wz.w
#define zIR ((uint16_t)(z->i << 8 | (z->r & 0x7f) | (z->r7 & 0x80)))
#define SETF(v) (z->q = zF = (v))

// ---- Bus cycles

static inline uint8_t z80_rd(z80_t *z, uint16_t a)
{
    Z80_CONTEND(z, a);
    z->t += 3;
    uint8_t v = Z80_READ(z, a);
    Z80_TRACE_READ(z, a, v);
    return v;
}

static inline void z80_wr(z80_t *z, uint16_t a, uint8_t v)
{
    Z80_CONTEND(z, a);
    z->t += 3;
    Z80_WRITE(z, a, v);
}

static inline uint8_t z80_fetch(z80_t *z)
{
    uint16_t a = zPC++;
    Z80_CONTEND(z, a);
    z->t += 4;
    z->r++;
    uint8_t v = Z80_READ(z, a);
    Z80_TRACE_READ(z, a, v);
    return v;
}

static inline uint8_t z80_imm8(z80_t *z) { return z80_rd(z, zPC++); }

static inline uint16_t z80_imm16(z80_t *z)
{
    uint8_t lo = z80_imm8(z);
    return lo | z80_imm8(z) << 8;
}

static inline uint16_t z80_rd16(z80_t *z, uint16_t a)
{
    uint8_t lo = z80_rd(z, a);
    return lo | z80_rd(z, a + 1) << 8;
}

static inline void z80_wr16(z80_t *z, uint16_t a, uint16_t v)
{
    z80_wr(z, a, v);
    z80_wr(z, a + 1, v >> 8);
}

static inline void z80_push(z80_t *z, uint16_t v)
{
    z80_wr(z, --zSP, v >> 8);
    z80_wr(z, --zSP, v);
}

static inline uint16_t z80_pop(z80_t *z)
{
    uint8_t lo = z80_rd(z, zSP++);
    return lo | z80_rd(z, zSP++) << 8;
}

// ---- Arithmetic

static inline void z80_add(z80_t *z, uint8_t v, int carry)
{
    int r = zA + v + carry;
    SETF(z80_sz[r & 0xff] | (r >> 8) | ((zA ^ v ^ r) & FLAG_H) | (((zA ^ r) & (v ^ r) & 0x80) >> 5));
    zA = r;
}

static inline uint8_t z80_sub_flags(z80_t *z, uint8_t v, int carry)
{
    int r = zA - v - carry;
    SETF(z80_sz[r & 0xff] | ((r >> 8) & 1) | FLAG_N | ((zA ^ v ^ r) & FLAG_H) |
         (((zA ^ v) & (zA ^ r) & 0x80) >> 5));
    return r;
}

static inline void z80_cp(z80_t *z, uint8_t v)
{
    z80_sub_flags(z, v, 0);
    SETF((zF & ~FLAG_XY) | (v & FLAG_XY));  // from the operand, not the result
}

static inline void z80_alu(z80_t *z, int op, uint8_t v)
{
    switch (op & 7) {
    case 0: z80_add(z, v, 0); break;
    case 1: z80_add(z, v, zF & 1); break;
    case 2: zA = z80_sub_flags(z, v, 0); break;
    case 3: zA = z80_sub_flags(z, v, zF & 1); break;
    case 4: zA &= v; SETF(z80_szp[zA] | FLAG_H); break;
    case 5: zA ^= v; SETF(z80_szp[zA]); break;
    case 6: zA |= v; SETF(z80_szp[zA]); break;
    default: z80_cp(z, v); break;
    }
}

static inline uint8_t z80_inc8(z80_t *z, uint8_t v)
{
    v++;
    SETF((zF & FLAG_C) | z80_sz[v] | (v & 0x0f ? 0 : FLAG_H) | (v == 0x80 ? FLAG_P : 0));
    return v;
}

static inline uint8_t z80_dec8(z80_t *z, uint8_t v)
{
    v--;
    SETF((zF & FLAG_C) | FLAG_N | z80_sz[v] | ((v & 0x0f) == 0x0f ? FLAG_H : 0) | (v == 0x7f ? FLAG_P : 0));
    return v;
}

static inline void z80_add16(z80_t *z, uint16_t *d, uint16_t v)
{
    Z80_IDLE(z, zIR, 7);
    uint32_t r = *d + v;
    zWZ = *d + 1;
    SETF((zF & (FLAG_S | FLAG_Z | FLAG_P)) | (r >> 16) | ((r >> 8) & FLAG_XY) | (((*d ^ v ^ r) >> 8) & FLAG_H));
    *d = r;
}

static inline void z80_adc16(z80_t *z, uint16_t v)
{
    Z80_IDLE(z, zIR, 7);
    uint32_t hl = z->hl.w, r = hl + v + (zF & 1);
    zWZ = hl + 1;
    SETF(((r >> 8) & (FLAG_S | FLAG_XY)) | (r & 0xffff ? 0 : FLAG_Z) | (r >> 16) |
         (((hl ^ v ^ r) >> 8) & FLAG_H) | (((hl ^ r) & (v ^ r) & 0x8000) >> 13));
    z->hl.w = r;
}

static inline void z80_sbc16(z80_t *z, uint16_t v)
{
    Z80_IDLE(z, zIR, 7);
    uint32_t hl = z->hl.w, r = hl - v - (zF & 1);
    zWZ = hl + 1;
    SETF(((r >> 8) & (FLAG_S | FLAG_XY)) | (r & 0xffff ? 0 : FLAG_Z) | ((r >> 16) & 1) | FLAG_N |
         (((hl ^ v ^ r) >> 8) & FLAG_H) | (((hl ^ v) & (hl ^ r) & 0x8000) >> 13));
    z->hl.w = r;
}

static inline void z80_daa(z80_t *z)
{
    uint8_t add = 0, carry = zF & FLAG_C, old = zA;
    if ((zF & FLAG_H) || (zA & 0x0f) > 9) add = 6;
    if (carry || zA > 0x99) { add |= 0x60; carry = FLAG_C; }
    zA = zF & FLAG_N ? zA - add : zA + add;
    SETF(z80_szp[zA] | carry | (zF & FLAG_N) | ((old ^ zA) & FLAG_H));
}

// The CB instructions other than BIT, on a value
static inline uint8_t z80_cb(z80_t *z, uint8_t op, uint8_t v)
{
    uint8_t c, bit = 1 << ((op >> 3) & 7);
    if (op >= 0xc0) return v | bit;
    if (op >= 0x80) return v & ~bit;
    switch ((op >> 3) & 7) {
    case 0: c = v >> 7; v = v << 1 | c; break;                  // RLC
    case 1: c = v & 1; v = v >> 1 | c << 7; break;              // RRC
    case 2: c = v >> 7; v = v << 1 | (zF & 1); break;           // RL
    case 3: c = v & 1; v = v >> 1 | (zF & 1) << 7; break;       // RR
    case 4: c = v >> 7; v = v << 1; break;                      // SLA
    case 5: c = v & 1; v = v >> 1 | (v & 0x80); break;          // SRA
    case 6: c = v >> 7; v = v << 1 | 1; break;                  // SLL
    default: c = v & 1; v = v >> 1; break;                      // SRL
    }
    SETF(z80_szp[v] | c);
    return v;
}

// xy: where bits 5 and 3 of F come from
static inline void z80_bit(z80_t *z, uint8_t op, uint8_t v, uint8_t xy)
{
    uint8_t r = v & (1 << ((op >> 3) & 7));
    SETF((zF & FLAG_C) | FLAG_H | (r & FLAG_S) | (r ? 0 : FLAG_Z | FLAG_P) | (xy & FLAG_XY));
}

static inline bool z80_cc(const z80_t *z, int cc)
{
    static const uint8_t mask[4] = { FLAG_Z, FLAG_C, FLAG_P, FLAG_S };
    return !(zF & mask[(cc >> 1) & 3]) == !(cc & 1);
}

// Registers by their number in the opcode (6 is (HL): not here)
static inline uint8_t *z80_reg(z80_t *z, int n)
{
    static const uint8_t offset[8] = {
        offsetof(z80_t, bc) + 1, offsetof(z80_t, bc), offsetof(z80_t, de) + 1, offsetof(z80_t, de),
        offsetof(z80_t, hl) + 1, offsetof(z80_t, hl), 0, offsetof(z80_t, af) + 1,
    };
    return (uint8_t *)z + offset[n & 7];
}

// ---- Jumps

static inline void z80_jr(z80_t *z, bool taken)
{
    int8_t d = z80_imm8(z);
    if (taken) {
        Z80_IDLE(z, (uint16_t)(zPC - 1), 5);
        zWZ = zPC += d;
    }
}

static inline void z80_jp(z80_t *z, bool taken)
{
    zWZ = z80_imm16(z);
    if (taken) zPC = zWZ;
}

static inline void z80_call(z80_t *z, bool taken)
{
    zWZ = z80_imm16(z);
    if (taken) {
        Z80_IDLE(z, (uint16_t)(zPC - 1), 1);
        z80_push(z, zPC);
        zPC = zWZ;
    }
}

static inline void z80_ret_cc(z80_t *z, bool taken)
{
    Z80_IDLE(z, zIR, 1);
    if (taken) zWZ = zPC = z80_pop(z);
}

static inline void z80_rst(z80_t *z, uint16_t a)
{
    Z80_IDLE(z, zIR, 1);
    z80_push(z, zPC);
    zWZ = zPC = a;
}

static inline void z80_ex_sp(z80_t *z, uint16_t *r)
{
    uint16_t v = z80_rd16(z, zSP);
    Z80_IDLE(z, (uint16_t)(zSP + 1), 1);
    z80_wr(z, zSP + 1, *r >> 8);
    z80_wr(z, zSP, *r);
    Z80_IDLE(z, zSP, 2);
    zWZ = *r = v;
}

// ---- CB

static Z80_FN void z80_exec_cb(z80_t *z)
{
    uint8_t op = z80_fetch(z);
    if ((op & 7) != 6) {
        uint8_t *r = z80_reg(z, op);
        if ((op & 0xc0) == 0x40) z80_bit(z, op, *r, *r);
        else *r = z80_cb(z, op, *r);
        return;
    }
    uint8_t v = z80_rd(z, z->hl.w);
    Z80_IDLE(z, z->hl.w, 1);
    if ((op & 0xc0) == 0x40) z80_bit(z, op, v, z->wz.b.h);
    else z80_wr(z, z->hl.w, z80_cb(z, op, v));
}

// ---- ED

// An interrupted LDIR and the like: back to the instruction. F's bits 5 and 3 come from PC
static inline void z80_repeat(z80_t *z, uint16_t bus)
{
    Z80_IDLE(z, bus, 5);
    zPC -= 2;
    zWZ = zPC + 1;
    SETF((zF & ~FLAG_XY) | (z->pc.b.h & FLAG_XY));
}

static inline void z80_ldi(z80_t *z, int step, bool repeat)
{
    uint16_t to = z->de.w;
    uint8_t v = z80_rd(z, z->hl.w);
    z80_wr(z, to, v);
    Z80_IDLE(z, to, 2);
    z->hl.w += step;
    z->de.w += step;
    z->bc.w--;
    v += zA;
    SETF((zF & (FLAG_S | FLAG_Z | FLAG_C)) | (z->bc.w ? FLAG_P : 0) | (v & FLAG_X) | ((v << 4) & FLAG_Y));
    if (repeat && z->bc.w) z80_repeat(z, to);
}

static inline void z80_cpi(z80_t *z, int step, bool repeat)
{
    uint16_t from = z->hl.w;
    uint8_t v = z80_rd(z, from), r = zA - v, h = (zA ^ v ^ r) & FLAG_H;
    Z80_IDLE(z, from, 5);
    z->hl.w += step;
    z->bc.w--;
    zWZ += step;
    uint8_t n = r - (h ? 1 : 0);
    SETF((zF & FLAG_C) | FLAG_N | (r & FLAG_S) | (r ? 0 : FLAG_Z) | h | (z->bc.w ? FLAG_P : 0) |
         (n & FLAG_X) | ((n << 4) & FLAG_Y));
    if (repeat && z->bc.w && r) z80_repeat(z, from);
}

// Flags of INI, OUTI and the like: v the byte, k the sum the CPU makes on the way
static inline void z80_io_flags(z80_t *z, uint8_t v, unsigned k)
{
    SETF(z80_sz[zB] | (v & 0x80 ? FLAG_N : 0) | (k > 255 ? FLAG_H | FLAG_C : 0) |
         (z80_szp[(k & 7) ^ zB] & FLAG_P));
}

static inline void z80_io_repeat(z80_t *z, uint16_t bus)
{
    z80_repeat(z, bus);
    uint8_t f = zF, b = zB;
    if (f & FLAG_C) {
        f &= ~FLAG_H;
        if (f & FLAG_N) {
            if (!(b & 0x0f)) f |= FLAG_H;
            b--;
        } else {
            if ((b & 0x0f) == 0x0f) f |= FLAG_H;
            b++;
        }
    }
    if (!(z80_szp[b & 7] & FLAG_P)) f ^= FLAG_P;
    SETF(f);
}

static inline void z80_ini(z80_t *z, int step, bool repeat)
{
    Z80_IDLE(z, zIR, 1);
    uint16_t to = z->hl.w;
    zWZ = z->bc.w + step;
    uint8_t v = Z80_IN(z, z->bc.w);
    z80_wr(z, to, v);
    zB--;
    z->hl.w += step;
    z80_io_flags(z, v, v + (uint8_t)(zC + step));
    if (repeat && zB) z80_io_repeat(z, to);
}

static inline void z80_outi(z80_t *z, int step, bool repeat)
{
    Z80_IDLE(z, zIR, 1);
    uint8_t v = z80_rd(z, z->hl.w);
    zB--;
    zWZ = z->bc.w + step;
    Z80_OUT(z, z->bc.w, v);
    z->hl.w += step;
    z80_io_flags(z, v, v + zL);
    if (repeat && zB) z80_io_repeat(z, z->bc.w);
}

static inline void z80_ld_a_ir(z80_t *z, uint8_t v)
{
    zA = v;
    SETF((zF & FLAG_C) | z80_sz[v] | (z->iff2 ? FLAG_P : 0));
    z->ldair_t = z->t;
}

static Z80_FN void z80_exec_ed(z80_t *z)
{
    static const uint8_t im[4] = { 0, 0, 1, 2 };
    uint8_t op = z80_fetch(z), v;
    z80_pair_t *rp;

    if (op >= 0x40 && op < 0x80) {
        switch ((op >> 4) & 3) {
        case 0: rp = &z->bc; break;
        case 1: rp = &z->de; break;
        case 2: rp = &z->hl; break;
        default: rp = &z->sp; break;
        }
        switch (op & 0x0f) {
        case 0x0: case 0x8:                             // IN r,(C)
            zWZ = z->bc.w + 1;
            v = Z80_IN(z, z->bc.w);
            if (op != 0x70) *z80_reg(z, op >> 3) = v;
            SETF((zF & FLAG_C) | z80_szp[v]);
            break;
        case 0x1: case 0x9:                             // OUT (C),r
            zWZ = z->bc.w + 1;
            Z80_OUT(z, z->bc.w, op == 0x71 ? 0 : *z80_reg(z, op >> 3));
            break;
        case 0x2: z80_sbc16(z, rp->w); break;
        case 0xa: z80_adc16(z, rp->w); break;
        case 0x3:                                       // LD (nn),rr
            zWZ = z80_imm16(z);
            z80_wr16(z, zWZ++, rp->w);
            break;
        case 0xb:                                       // LD rr,(nn)
            zWZ = z80_imm16(z);
            rp->w = z80_rd16(z, zWZ++);
            break;
        case 0x4: case 0xc:                             // NEG
            v = zA;
            zA = 0;
            zA = z80_sub_flags(z, v, 0);
            break;
        case 0x5: case 0xd:                             // RETN, RETI
            z->iff1 = z->iff2;
            zWZ = zPC = z80_pop(z);
            break;
        case 0x6: case 0xe: z->im = im[(op >> 3) & 3]; break;
        default:
            switch (op) {
            case 0x47: Z80_IDLE(z, zIR, 1); z->i = zA; break;
            case 0x4f: Z80_IDLE(z, zIR, 1); z80_set_r(z, zA); break;
            case 0x57: Z80_IDLE(z, zIR, 1); z80_ld_a_ir(z, z->i); break;
            case 0x5f: Z80_IDLE(z, zIR, 1); z80_ld_a_ir(z, z80_get_r(z)); break;
            case 0x67: case 0x6f:                       // RRD, RLD
                v = z80_rd(z, z->hl.w);
                Z80_IDLE(z, z->hl.w, 4);
                zWZ = z->hl.w + 1;
                if (op == 0x67) {
                    z80_wr(z, z->hl.w, zA << 4 | v >> 4);
                    zA = (zA & 0xf0) | (v & 0x0f);
                } else {
                    z80_wr(z, z->hl.w, v << 4 | (zA & 0x0f));
                    zA = (zA & 0xf0) | v >> 4;
                }
                SETF((zF & FLAG_C) | z80_szp[zA]);
                break;
            }
        }
        return;
    }
    switch (op) {                                       // the rest do nothing
    case 0xa0: z80_ldi(z, 1, false); break;
    case 0xa8: z80_ldi(z, -1, false); break;
    case 0xb0: z80_ldi(z, 1, true); break;
    case 0xb8: z80_ldi(z, -1, true); break;
    case 0xa1: z80_cpi(z, 1, false); break;
    case 0xa9: z80_cpi(z, -1, false); break;
    case 0xb1: z80_cpi(z, 1, true); break;
    case 0xb9: z80_cpi(z, -1, true); break;
    case 0xa2: z80_ini(z, 1, false); break;
    case 0xaa: z80_ini(z, -1, false); break;
    case 0xb2: z80_ini(z, 1, true); break;
    case 0xba: z80_ini(z, -1, true); break;
    case 0xa3: z80_outi(z, 1, false); break;
    case 0xab: z80_outi(z, -1, false); break;
    case 0xb3: z80_outi(z, 1, true); break;
    case 0xbb: z80_outi(z, -1, true); break;
    }
}

// ---- The unprefixed instructions

#define LD_ROW(base, reg) \
    case base + 0: reg = zB; break; \
    case base + 1: reg = zC; break; \
    case base + 2: reg = zD; break; \
    case base + 3: reg = zE; break; \
    case base + 4: reg = zH; break; \
    case base + 5: reg = zL; break; \
    case base + 6: reg = z80_rd(z, z->hl.w); break; \
    case base + 7: reg = zA; break;
#define ALU_ROW(base, n) \
    case base + 0: z80_alu(z, n, zB); break; \
    case base + 1: z80_alu(z, n, zC); break; \
    case base + 2: z80_alu(z, n, zD); break; \
    case base + 3: z80_alu(z, n, zE); break; \
    case base + 4: z80_alu(z, n, zH); break; \
    case base + 5: z80_alu(z, n, zL); break; \
    case base + 6: z80_alu(z, n, z80_rd(z, z->hl.w)); break; \
    case base + 7: z80_alu(z, n, zA); break;
#define INC_DEC_LD(base, reg) \
    case base + 0: reg = z80_inc8(z, reg); break; \
    case base + 1: reg = z80_dec8(z, reg); break; \
    case base + 2: reg = z80_imm8(z); break;

static Z80_FN void z80_exec_xy(z80_t *z, z80_pair_t *xy);

static inline void z80_exec(z80_t *z, uint8_t op, uint8_t last_q)
{
    uint8_t v;
    uint16_t w;

    switch (op) {
    case 0x00: break;
    case 0x01: z->bc.w = z80_imm16(z); break;
    case 0x11: z->de.w = z80_imm16(z); break;
    case 0x21: z->hl.w = z80_imm16(z); break;
    case 0x31: zSP = z80_imm16(z); break;
    case 0x02: z80_wr(z, z->bc.w, zA); z->wz.b.l = zC + 1; z->wz.b.h = zA; break;
    case 0x12: z80_wr(z, z->de.w, zA); z->wz.b.l = zE + 1; z->wz.b.h = zA; break;
    case 0x0a: zA = z80_rd(z, z->bc.w); zWZ = z->bc.w + 1; break;
    case 0x1a: zA = z80_rd(z, z->de.w); zWZ = z->de.w + 1; break;
    case 0x22: zWZ = z80_imm16(z); z80_wr16(z, zWZ++, z->hl.w); break;
    case 0x2a: zWZ = z80_imm16(z); z->hl.w = z80_rd16(z, zWZ++); break;
    case 0x32: w = z80_imm16(z); z80_wr(z, w, zA); z->wz.b.l = w + 1; z->wz.b.h = zA; break;
    case 0x3a: zWZ = z80_imm16(z); zA = z80_rd(z, zWZ++); break;
    case 0x03: Z80_IDLE(z, zIR, 2); z->bc.w++; break;
    case 0x13: Z80_IDLE(z, zIR, 2); z->de.w++; break;
    case 0x23: Z80_IDLE(z, zIR, 2); z->hl.w++; break;
    case 0x33: Z80_IDLE(z, zIR, 2); zSP++; break;
    case 0x0b: Z80_IDLE(z, zIR, 2); z->bc.w--; break;
    case 0x1b: Z80_IDLE(z, zIR, 2); z->de.w--; break;
    case 0x2b: Z80_IDLE(z, zIR, 2); z->hl.w--; break;
    case 0x3b: Z80_IDLE(z, zIR, 2); zSP--; break;
    case 0x09: z80_add16(z, &z->hl.w, z->bc.w); break;
    case 0x19: z80_add16(z, &z->hl.w, z->de.w); break;
    case 0x29: z80_add16(z, &z->hl.w, z->hl.w); break;
    case 0x39: z80_add16(z, &z->hl.w, zSP); break;
    INC_DEC_LD(0x04, zB)
    INC_DEC_LD(0x0c, zC)
    INC_DEC_LD(0x14, zD)
    INC_DEC_LD(0x1c, zE)
    INC_DEC_LD(0x24, zH)
    INC_DEC_LD(0x2c, zL)
    INC_DEC_LD(0x3c, zA)
    case 0x34: v = z80_rd(z, z->hl.w); Z80_IDLE(z, z->hl.w, 1); z80_wr(z, z->hl.w, z80_inc8(z, v)); break;
    case 0x35: v = z80_rd(z, z->hl.w); Z80_IDLE(z, z->hl.w, 1); z80_wr(z, z->hl.w, z80_dec8(z, v)); break;
    case 0x36: v = z80_imm8(z); z80_wr(z, z->hl.w, v); break;

    case 0x07:                                          // RLCA
        zA = zA << 1 | zA >> 7;
        SETF((zF & (FLAG_S | FLAG_Z | FLAG_P)) | (zA & (FLAG_XY | FLAG_C)));
        break;
    case 0x0f:                                          // RRCA
        v = zA & 1;
        zA = zA >> 1 | v << 7;
        SETF((zF & (FLAG_S | FLAG_Z | FLAG_P)) | (zA & FLAG_XY) | v);
        break;
    case 0x17:                                          // RLA
        v = zA >> 7;
        zA = zA << 1 | (zF & 1);
        SETF((zF & (FLAG_S | FLAG_Z | FLAG_P)) | (zA & FLAG_XY) | v);
        break;
    case 0x1f:                                          // RRA
        v = zA & 1;
        zA = zA >> 1 | (zF & 1) << 7;
        SETF((zF & (FLAG_S | FLAG_Z | FLAG_P)) | (zA & FLAG_XY) | v);
        break;
    case 0x27: z80_daa(z); break;
    case 0x2f:                                          // CPL
        zA = ~zA;
        SETF((zF & (FLAG_S | FLAG_Z | FLAG_P | FLAG_C)) | FLAG_H | FLAG_N | (zA & FLAG_XY));
        break;
    case 0x37:                                          // SCF
        SETF((zF & (FLAG_S | FLAG_Z | FLAG_P)) | FLAG_C | (((last_q ^ zF) | zA) & FLAG_XY));
        break;
    case 0x3f:                                          // CCF
        SETF((zF & (FLAG_S | FLAG_Z | FLAG_P)) | (zF & FLAG_C ? FLAG_H : FLAG_C) |
             (((last_q ^ zF) | zA) & FLAG_XY));
        break;

    case 0x08: w = z->af.w; z->af.w = z->af2.w; z->af2.w = w; break;
    case 0xd9:
        w = z->bc.w; z->bc.w = z->bc2.w; z->bc2.w = w;
        w = z->de.w; z->de.w = z->de2.w; z->de2.w = w;
        w = z->hl.w; z->hl.w = z->hl2.w; z->hl2.w = w;
        break;
    case 0xeb: w = z->de.w; z->de.w = z->hl.w; z->hl.w = w; break;
    case 0xe3: z80_ex_sp(z, &z->hl.w); break;
    case 0xf9: Z80_IDLE(z, zIR, 2); zSP = z->hl.w; break;

    case 0x10: Z80_IDLE(z, zIR, 1); zB--; z80_jr(z, zB != 0); break;
    case 0x18: z80_jr(z, true); break;
    case 0x20: z80_jr(z, !(zF & FLAG_Z)); break;
    case 0x28: z80_jr(z, zF & FLAG_Z); break;
    case 0x30: z80_jr(z, !(zF & FLAG_C)); break;
    case 0x38: z80_jr(z, zF & FLAG_C); break;

    LD_ROW(0x40, zB)
    LD_ROW(0x48, zC)
    LD_ROW(0x50, zD)
    LD_ROW(0x58, zE)
    LD_ROW(0x60, zH)
    LD_ROW(0x68, zL)
    LD_ROW(0x78, zA)
    case 0x70: z80_wr(z, z->hl.w, zB); break;
    case 0x71: z80_wr(z, z->hl.w, zC); break;
    case 0x72: z80_wr(z, z->hl.w, zD); break;
    case 0x73: z80_wr(z, z->hl.w, zE); break;
    case 0x74: z80_wr(z, z->hl.w, zH); break;
    case 0x75: z80_wr(z, z->hl.w, zL); break;
    case 0x77: z80_wr(z, z->hl.w, zA); break;
    case 0x76: z->halted = true; break;                 // PC stays after the HALT

    ALU_ROW(0x80, 0)
    ALU_ROW(0x88, 1)
    ALU_ROW(0x90, 2)
    ALU_ROW(0x98, 3)
    ALU_ROW(0xa0, 4)
    ALU_ROW(0xa8, 5)
    ALU_ROW(0xb0, 6)
    ALU_ROW(0xb8, 7)
    case 0xc6: z80_alu(z, 0, z80_imm8(z)); break;
    case 0xce: z80_alu(z, 1, z80_imm8(z)); break;
    case 0xd6: z80_alu(z, 2, z80_imm8(z)); break;
    case 0xde: z80_alu(z, 3, z80_imm8(z)); break;
    case 0xe6: z80_alu(z, 4, z80_imm8(z)); break;
    case 0xee: z80_alu(z, 5, z80_imm8(z)); break;
    case 0xf6: z80_alu(z, 6, z80_imm8(z)); break;
    case 0xfe: z80_alu(z, 7, z80_imm8(z)); break;

    case 0xc0: case 0xc8: case 0xd0: case 0xd8: case 0xe0: case 0xe8: case 0xf0: case 0xf8:
        z80_ret_cc(z, z80_cc(z, op >> 3)); break;
    case 0xc2: case 0xca: case 0xd2: case 0xda: case 0xe2: case 0xea: case 0xf2: case 0xfa:
        z80_jp(z, z80_cc(z, op >> 3)); break;
    case 0xc4: case 0xcc: case 0xd4: case 0xdc: case 0xe4: case 0xec: case 0xf4: case 0xfc:
        z80_call(z, z80_cc(z, op >> 3)); break;
    case 0xc7: case 0xcf: case 0xd7: case 0xdf: case 0xe7: case 0xef: case 0xf7: case 0xff:
        z80_rst(z, op & 0x38); break;
    case 0xc3: z80_jp(z, true); break;
    case 0xcd: z80_call(z, true); break;
    case 0xc9: zWZ = zPC = z80_pop(z); break;
    case 0xe9: zPC = z->hl.w; break;

    case 0xc1: z->bc.w = z80_pop(z); break;
    case 0xd1: z->de.w = z80_pop(z); break;
    case 0xe1: z->hl.w = z80_pop(z); break;
    case 0xf1: z->af.w = z80_pop(z); break;
    case 0xc5: Z80_IDLE(z, zIR, 1); z80_push(z, z->bc.w); break;
    case 0xd5: Z80_IDLE(z, zIR, 1); z80_push(z, z->de.w); break;
    case 0xe5: Z80_IDLE(z, zIR, 1); z80_push(z, z->hl.w); break;
    case 0xf5: Z80_IDLE(z, zIR, 1); z80_push(z, z->af.w); break;

    case 0xd3:                                          // OUT (n),A
        v = z80_imm8(z);
        z->wz.b.l = v + 1;
        z->wz.b.h = zA;
        Z80_OUT(z, (uint16_t)(zA << 8 | v), zA);
        break;
    case 0xdb:                                          // IN A,(n)
        w = zA << 8 | z80_imm8(z);
        zWZ = w + 1;
        zA = Z80_IN(z, w);
        break;
    case 0xf3: z->iff1 = z->iff2 = false; break;
    case 0xfb: z->iff1 = z->iff2 = true; z->ei_t = z->t; break;

    case 0xcb: z80_exec_cb(z); break;
    case 0xed: z80_exec_ed(z); break;
    case 0xdd: z80_exec_xy(z, &z->ix); break;
    case 0xfd: z80_exec_xy(z, &z->iy); break;
    }
}

// ---- DD and FD: IX or IY in place of HL

static inline uint16_t z80_index(z80_t *z, z80_pair_t *xy)
{
    int8_t d = z80_imm8(z);
    Z80_IDLE(z, (uint16_t)(zPC - 1), 5);
    return zWZ = xy->w + d;
}

static inline void z80_exec_xycb(z80_t *z, z80_pair_t *xy)
{
    uint16_t a = zWZ = xy->w + (int8_t)z80_imm8(z);
    uint8_t op = z80_imm8(z);                           // not an opcode fetch: R stays
    Z80_IDLE(z, (uint16_t)(zPC - 1), 2);
    uint8_t v = z80_rd(z, a);
    Z80_IDLE(z, a, 1);
    if ((op & 0xc0) == 0x40) {
        z80_bit(z, op, v, a >> 8);
        return;
    }
    v = z80_cb(z, op, v);
    z80_wr(z, a, v);
    if ((op & 7) != 6) *z80_reg(z, op) = v;             // undocumented: a copy in a register
}

static Z80_FN void z80_exec_xy(z80_t *z, z80_pair_t *xy)
{
    uint8_t op = Z80_READ(z, zPC), last_q = 0, v;
    uint16_t a;

    if (op == 0xdd || op == 0xfd) {
        // Only the last of several prefixes counts. The others take 4 T-states each; no
        // interrupt can come between them
        z->ei_t = z->t;
        return;
    }
    z80_fetch(z);
#define XH xy->b.h
#define XL xy->b.l
    switch (op) {
    case 0x09: z80_add16(z, &xy->w, z->bc.w); break;
    case 0x19: z80_add16(z, &xy->w, z->de.w); break;
    case 0x29: z80_add16(z, &xy->w, xy->w); break;
    case 0x39: z80_add16(z, &xy->w, zSP); break;
    case 0x21: xy->w = z80_imm16(z); break;
    case 0x22: zWZ = z80_imm16(z); z80_wr16(z, zWZ++, xy->w); break;
    case 0x2a: zWZ = z80_imm16(z); xy->w = z80_rd16(z, zWZ++); break;
    case 0x23: Z80_IDLE(z, zIR, 2); xy->w++; break;
    case 0x2b: Z80_IDLE(z, zIR, 2); xy->w--; break;
    INC_DEC_LD(0x24, XH)
    INC_DEC_LD(0x2c, XL)
    case 0x34: case 0x35:
        a = z80_index(z, xy);
        v = z80_rd(z, a);
        Z80_IDLE(z, a, 1);
        z80_wr(z, a, op & 1 ? z80_dec8(z, v) : z80_inc8(z, v));
        break;
    case 0x36:                                          // LD (IX+d),n: n is read meanwhile
        a = zWZ = xy->w + (int8_t)z80_imm8(z);
        v = z80_imm8(z);
        Z80_IDLE(z, (uint16_t)(zPC - 1), 2);
        z80_wr(z, a, v);
        break;
    case 0x46: case 0x4e: case 0x56: case 0x5e: case 0x66: case 0x6e: case 0x7e:
        a = z80_index(z, xy);
        *z80_reg(z, op >> 3) = z80_rd(z, a);            // H and L themselves
        break;
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x77:
        a = z80_index(z, xy);
        z80_wr(z, a, *z80_reg(z, op));
        break;
    case 0x44: zB = XH; break;
    case 0x45: zB = XL; break;
    case 0x4c: zC = XH; break;
    case 0x4d: zC = XL; break;
    case 0x54: zD = XH; break;
    case 0x55: zD = XL; break;
    case 0x5c: zE = XH; break;
    case 0x5d: zE = XL; break;
    case 0x7c: zA = XH; break;
    case 0x7d: zA = XL; break;
    case 0x60: XH = zB; break;
    case 0x61: XH = zC; break;
    case 0x62: XH = zD; break;
    case 0x63: XH = zE; break;
    case 0x64: break;
    case 0x65: XH = XL; break;
    case 0x67: XH = zA; break;
    case 0x68: XL = zB; break;
    case 0x69: XL = zC; break;
    case 0x6a: XL = zD; break;
    case 0x6b: XL = zE; break;
    case 0x6c: XL = XH; break;
    case 0x6d: break;
    case 0x6f: XL = zA; break;
    case 0x84: case 0x8c: case 0x94: case 0x9c: case 0xa4: case 0xac: case 0xb4: case 0xbc:
        z80_alu(z, op >> 3, XH); break;
    case 0x85: case 0x8d: case 0x95: case 0x9d: case 0xa5: case 0xad: case 0xb5: case 0xbd:
        z80_alu(z, op >> 3, XL); break;
    case 0x86: case 0x8e: case 0x96: case 0x9e: case 0xa6: case 0xae: case 0xb6: case 0xbe:
        a = z80_index(z, xy);
        z80_alu(z, op >> 3, z80_rd(z, a));
        break;
    case 0xcb: z80_exec_xycb(z, xy); break;
    case 0xe1: xy->w = z80_pop(z); break;
    case 0xe3: z80_ex_sp(z, &xy->w); break;
    case 0xe5: Z80_IDLE(z, zIR, 1); z80_push(z, xy->w); break;
    case 0xe9: zPC = xy->w; break;
    case 0xf9: Z80_IDLE(z, zIR, 2); zSP = xy->w; break;
    default: z80_exec(z, op, last_q); break;            // no HL in it: the prefix does nothing
    }
#undef XH
#undef XL
}

// ---- For the machine

static inline void z80_step(z80_t *z)
{
    if (z->halted) {                                    // NOPs, reading the byte after the HALT
        z80_fetch(z);
        zPC--;
        return;
    }
    uint8_t last_q = z->q;
    z->q = 0;
    z80_exec(z, z80_fetch(z), last_q);
}

static Z80_FN void z80_run(z80_t *z, int32_t until)
{
    while (z->t < until) z80_step(z);
}

// The data bus reads 0xff during the acknowledge, as on a Spectrum with nothing plugged in:
// RST 38h in IM 0, and the low byte of the vector in IM 2
static Z80_FN bool z80_interrupt(z80_t *z)
{
    if (!z->iff1 || z->ei_t == z->t) return false;
    if (z->ldair_t == z->t) zF &= ~FLAG_P;
    z->iff1 = z->iff2 = z->halted = false;
    z->q = 0;
    z->r++;
    z->t += 7;
    z80_push(z, zPC);
    zWZ = zPC = z->im == 2 ? z80_rd16(z, (uint16_t)(z->i << 8 | 0xff)) : 0x38;
    return true;
}

static Z80_FN void z80_nmi(z80_t *z)
{
    z->iff1 = z->halted = false;
    z->q = 0;
    z->r++;
    z->t += 5;
    z80_push(z, zPC);
    zWZ = zPC = 0x66;
}
