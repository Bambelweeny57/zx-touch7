#include "snapshot.h"
#include <string.h>

#define NEEDS_128K  "Needs a 128K Spectrum"
#define DAMAGED     "That file is damaged"
#define UNKNOWN     "Not a 48K snapshot"

static uint16_t word(const uint8_t *p) { return p[0] | p[1] << 8; }

static const char *read_sna(snapshot_t *out, const uint8_t *f, size_t size)
{
    enum { HEAD = 27, SIZE_48K = HEAD + 0xc000 };
    if (size == 131103 || size == 147487) return NEEDS_128K;
    if (size != SIZE_48K) return size < SIZE_48K ? DAMAGED : UNKNOWN;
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
    const int model = f[34];                        // 3 is a 128K in version 2, a 48K + MGT in version 3
    if (model > 1 && !(model == 3 && extra > 23)) return model >= 3 && model <= 13 ? NEEDS_128K : UNKNOWN;

    int pages = 0;
    for (size_t at = 32 + extra; at < size;) {
        if (size - at < 3) return DAMAGED;
        size_t n = word(f + at);
        const int page = f[at + 2];
        const bool packed = n != 0xffff;
        if (!packed) n = 0x4000;
        at += 3;
        if (n > size - at) return DAMAGED;
        int bank = page == 8 ? 0 : page == 4 ? 1 : page == 5 ? 2 : -1;     // the others are ROMs
        if (bank >= 0) {
            uint8_t *to = out->ram + bank * 0x4000;
            if (!packed) memcpy(to, f + at, 0x4000);
            else if (!unpack(to, 0x4000, f + at, n)) return DAMAGED;
            pages |= 1 << bank;
        }
        at += n;
    }
    const bool is_16k = f[37] & 0x80;
    return pages == 7 || (is_16k && pages & 1) ? NULL : DAMAGED;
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
    s->cpu = from->cpu;
    s->tape_on = false;
    s->typing = 0;
    memcpy(s->ram, from->ram, sizeof s->ram);
    s->border = s->out_fe = from->border;
}

void snapshot_take(snapshot_t *out, const spectrum_t *s)
{
    out->cpu = s->cpu;
    out->border = s->border;
    memcpy(out->ram, s->ram, sizeof s->ram);
}

static uint8_t *put(uint8_t *to, uint16_t v)
{
    to[0] = v;
    to[1] = v >> 8;
    return to + 2;
}

void snapshot_write_z80(uint8_t file[SNAPSHOT_Z80_SIZE], const snapshot_t *from)
{
    static const uint8_t pages[3] = { 8, 4, 5 };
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
    put(file + 55, 17471);                          // the time: the start of a frame
    file[57] = 3;
    f = file + 32 + 54;
    for (int i = 0; i < 3; i++) {
        f = put(f, 0xffff);                         // not packed
        *f++ = pages[i];
        memcpy(f, from->ram + i * 0x4000, 0x4000);
        f += 0x4000;
    }
}
