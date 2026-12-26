#include "snapshot.h"
#include <string.h>

#define DAMAGED     "That file is damaged"
#define UNKNOWN     "Not a 48K or 128K snapshot"

static const uint8_t order[8] = BANK_ORDER;

static uint8_t *bank_of(snapshot_t *s, int bank)
{
    int i = 0;
    while (order[i] != bank) i++;
    return s->ram + i * BANK_SIZE;
}

static uint16_t word(const uint8_t *p) { return p[0] | p[1] << 8; }

static const char *read_sna(snapshot_t *out, const uint8_t *f, size_t size)
{
    enum { HEAD = 27, SIZE_48K = HEAD + 0xc000, SIZE_128K = SIZE_48K + 4 + 5 * BANK_SIZE };
    // For a 128K: banks 5, 2 and the one paged in, then PC, port 7ffdh and the rest in order. With 5 or 2
    // paged in, that is there twice
    out->is_128 = size == SIZE_128K || size == SIZE_128K + BANK_SIZE;
    if (size != SIZE_48K && !out->is_128) return size < SIZE_128K ? DAMAGED : UNKNOWN;
    z80_t *z = &out->cpu;
    z->i = f[0];
    z->hl2.w = word(f + 1);
    z->de2.w = word(f + 3);
    z->bc2.w = word(f + 5);
    z->af2.w = word(f + 7);
    z->hl.w = word(f + 9);
    z->de.w = word(f + 11);
    z->bc.w = word(f + 13);
    z->iy.w = word(f + 15);
    z->ix.w = word(f + 17);
    z->iff1 = z->iff2 = f[19] & 4;
    z80_set_r(z, f[20]);
    z->af.w = word(f + 21);
    z->sp.w = word(f + 23);
    z->im = f[25];
    out->border = f[26];
    if (out->is_128) {
        const uint8_t *rest = f + SIZE_48K + 4;
        const int paged = f[SIZE_48K + 2] & 7;
        if (size != SIZE_128K + (paged == 5 || paged == 2 ? BANK_SIZE : 0)) return DAMAGED;
        z->pc.w = word(f + SIZE_48K);
        out->page = f[SIZE_48K + 2];
        memcpy(bank_of(out, 5), f + HEAD, BANK_SIZE);
        memcpy(bank_of(out, 2), f + HEAD + BANK_SIZE, BANK_SIZE);
        memcpy(bank_of(out, paged), f + HEAD + 2 * BANK_SIZE, BANK_SIZE);
        for (int bank = 0; bank < 8; bank++) {
            if (bank == 5 || bank == 2 || bank == paged) continue;
            memcpy(bank_of(out, bank), rest, BANK_SIZE);
            rest += BANK_SIZE;
        }
        return NULL;
    }
    memcpy(out->ram, f + HEAD, 0xc000);
    // PC is on the stack
    if (z->sp.w < 0x4000 || z->sp.w == 0xffff) return DAMAGED;
    z->pc.w = word(out->ram + z->sp.w - 0x4000);
    z->sp.w += 2;
    return NULL;
}

// ED ED n b stands for n times b. All of the input must make exactly the wanted amount
static bool unpack(uint8_t *out, size_t want, const uint8_t *in, size_t size)
{
    size_t o = 0, i = 0;
    while (i < size) {
        if (size - i >= 4 && in[i] == 0xed && in[i + 1] == 0xed) {
            size_t n = in[i + 2];
            if (n > want - o) return false;
            memset(out + o, in[i + 3], n);
            o += n;
            i += 4;
        } else {
            if (o == want) return false;
            out[o++] = in[i++];
        }
    }
    return o == want;
}

static const char *read_z80(snapshot_t *out, const uint8_t *f, size_t size)
{
    if (size < 30) return DAMAGED;
    z80_t *z = &out->cpu;
    const uint8_t flags = f[12] == 0xff ? 1 : f[12];
    z->af.w = f[0] << 8 | f[1];
    z->bc.w = word(f + 2);
    z->hl.w = word(f + 4);
    z->pc.w = word(f + 6);
    z->sp.w = word(f + 8);
    z->i = f[10];
    z80_set_r(z, (f[11] & 0x7f) | flags << 7);
    out->border = flags >> 1 & 7;
    z->de.w = word(f + 13);
    z->bc2.w = word(f + 15);
    z->de2.w = word(f + 17);
    z->hl2.w = word(f + 19);
    z->af2.w = f[21] << 8 | f[22];
    z->iy.w = word(f + 23);
    z->ix.w = word(f + 25);
    z->iff1 = f[27];
    z->iff2 = f[28];
    z->im = f[29] & 3;

    if (z->pc.w) {                                  // version 1: 48K, all in one piece
        const uint8_t *data = f + 30;
        size -= 30;
        if (flags & 0x20) {                         // packed, with an end mark
            if (size < 4 || memcmp(data + size - 4, "\0\xed\xed\0", 4)) return DAMAGED;
            return unpack(out->ram, 0xc000, data, size - 4) ? NULL : DAMAGED;
        }
        if (size != 0xc000) return DAMAGED;
        memcpy(out->ram, data, 0xc000);
        return NULL;
    }

    if (size < 32) return DAMAGED;
    const size_t extra = word(f + 30);
    if (extra != 23 && extra != 54 && extra != 55) return UNKNOWN;
    if (size < 32 + extra) return DAMAGED;
    z->pc.w = word(f + 32);
    // 3 is a 128K in version 2, a 48K + MGT in version 3. The +2, +3 and Pentagon are taken for a 128K
    const int model = f[34];
    const bool is_48k = model <= 1 || (model == 3 && extra > 23);
    out->is_128 = !is_48k && ((model >= 3 && model <= 9) || model == 12 || model == 13);
    if (!is_48k && !out->is_128) return UNKNOWN;
    if (out->is_128) {
        out->page = f[35];
        out->ay_selected = f[38];
        memcpy(out->ay_reg, f + 39, 16);
    }

    int pages = 0;
    for (size_t at = 32 + extra; at < size;) {
        if (size - at < 3) return DAMAGED;
        size_t n = word(f + at);
        const int page = f[at + 2];
        const bool packed = n != 0xffff;
        if (!packed) n = 0x4000;
        at += 3;
        if (n > size - at) return DAMAGED;
        // The others are ROMs
        int bank = out->is_128 ? (page >= 3 && page <= 10 ? page - 3 : -1) : page == 8 ? 5 : page == 4 ? 2 : page == 5 ? 0 : -1;
        if (bank >= 0) {
            uint8_t *to = bank_of(out, bank);
            if (!packed) memcpy(to, f + at, 0x4000);
            else if (!unpack(to, 0x4000, f + at, n)) return DAMAGED;
            pages |= 1 << bank;
        }
        at += n;
    }
    if (out->is_128) return pages == 0xff ? NULL : DAMAGED;
    const bool is_16k = f[37] & 0x80;
    return pages == (1 << 5 | 1 << 2 | 1 << 0) || (is_16k && pages & 1 << 5) ? NULL : DAMAGED;
}

const char *snapshot_read(snapshot_t *out, const uint8_t *file, size_t size, bool z80_format)
{
    memset(out, 0, sizeof *out);
    z80_reset(&out->cpu);
    const char *wrong = z80_format ? read_z80(out, file, size) : read_sna(out, file, size);
    if (!wrong && (out->cpu.im > 2 || out->border > 7)) wrong = DAMAGED;
    return wrong;
}

void snapshot_restore(spectrum_t *s, const snapshot_t *from)
{
    if (s->is_128 != from->is_128) spectrum_set_model(s, from->is_128);
    s->cpu = from->cpu;
    s->tape_on = false;
    s->typing = 0;
    for (int i = 0; i < (from->is_128 ? 8 : 3); i++) memcpy(s->memory.bank[order[i]], from->ram + i * BANK_SIZE, BANK_SIZE);
    spectrum_page(s, from->page);
    ay_reset(&s->ay);
    for (int i = 0; i < 16 && from->is_128; i++) {
        s->ay.selected = i;
        ay_write(&s->ay, from->ay_reg[i]);
    }
    s->ay.selected = from->ay_selected;
    s->border = s->out_fe = from->border;
}

void snapshot_take(snapshot_t *out, const spectrum_t *s)
{
    out->cpu = s->cpu;
    out->border = s->border;
    out->is_128 = s->is_128;
    out->page = s->page;
    out->ay_selected = s->ay.selected;
    memcpy(out->ay_reg, s->ay.reg, 16);
    for (int i = 0; i < (s->is_128 ? 8 : 3); i++) memcpy(out->ram + i * BANK_SIZE, s->memory.bank[order[i]], BANK_SIZE);
}

static uint8_t *put(uint8_t *to, uint16_t v)
{
    to[0] = v;
    to[1] = v >> 8;
    return to + 2;
}

size_t snapshot_write_z80(uint8_t file[SNAPSHOT_Z80_MAX], const snapshot_t *from)
{
    static const uint8_t pages_48[3] = { 8, 4, 5 };
    const z80_t *z = &from->cpu;
    const uint8_t r = z80_get_r(z);
    uint8_t *f = file;
    memset(f, 0, 32 + 54);
    *f++ = z->af.b.h;
    *f++ = z->af.b.l;
    f = put(f, z->bc.w);
    f = put(f, z->hl.w);
    f = put(f, 0);                                  // not version 1
    f = put(f, z->sp.w);
    *f++ = z->i;
    *f++ = r & 0x7f;
    *f++ = r >> 7 | from->border << 1;
    f = put(f, z->de.w);
    f = put(f, z->bc2.w);
    f = put(f, z->de2.w);
    f = put(f, z->hl2.w);
    *f++ = z->af2.b.h;
    *f++ = z->af2.b.l;
    f = put(f, z->iy.w);
    f = put(f, z->ix.w);
    *f++ = z->iff1;
    *f++ = z->iff2;
    *f++ = z->im;
    f = put(f, 54);
    put(f, z->pc.w - z->halted);                    // back on the HALT, to do it again
    if (from->is_128) {
        file[34] = 4;
        file[35] = from->page;
        file[38] = from->ay_selected;
        memcpy(file + 39, from->ay_reg, 16);
    }
    put(file + 55, from->is_128 ? 17726 : 17471);   // the time: the start of a frame
    file[57] = 3;
    f = file + 32 + 54;
    for (int i = 0; i < (from->is_128 ? 8 : 3); i++) {
        f = put(f, 0xffff);                         // not packed
        *f++ = from->is_128 ? order[i] + 3 : pages_48[i];
        memcpy(f, from->ram + i * BANK_SIZE, BANK_SIZE);
        f += BANK_SIZE;
    }
    return f - file;
}
