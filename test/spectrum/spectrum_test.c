// Tests the 48K and 128K Spectrum (components/spectrum) on the PC. Built and run by run.py. Writes pictures of the
// screen into the folder it runs in, as .ppm
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "snapshot.h"
#include "../machine.h"

void test_step(spectrum_t *);         // one instruction (spectrum.c)

static spectrum_t s;
static uint32_t screen[SCREEN_WORDS];
static int count, failed;

static void check(const char *what, int got, int want)
{
    count++;
    if (got == want) return;
    failed++;
    printf("  %s: %d not %d\n", what, got, want);
}

static int pixel(int x, int y) { return screen[y * SCREEN_LINE_WORDS + x / 8] >> (x % 8 * 4) & 15; }

static void save(const char *name)
{
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 %d %d 255\n", SCREEN_W, SCREEN_H);
    for (int y = 0; y < SCREEN_H; y++)
        for (int x = 0; x < SCREEN_W; x++) {
            int c = pixel(x, y), v = c & 8 ? 0xff : 0xd7;
            fputc(c & 2 ? v : 0, f);
            fputc(c & 4 ? v : 0, f);
            fputc(c & 1 ? v : 0, f);
        }
    fclose(f);
}

static int16_t heard[SOUND_RATE * 4], heard_right[SOUND_RATE * 4];      // the sound of the frames since heard_n was made 0
static int heard_n;

static void frames(int n)
{
    while (n--) {
        spectrum_frame(&s, screen);
        for (int i = 0; i < s.sound_n && heard_n < SOUND_RATE * 4; i++) {
            heard[heard_n] = s.sound[2 * i];
            heard_right[heard_n++] = s.sound[2 * i + 1];
        }
    }
}

static void save_wav(const char *name)
{
    const uint32_t bytes = heard_n * 2, riff = bytes + 36, sixteen = 16, rate = SOUND_RATE, byte_rate = SOUND_RATE * 2;
    const uint16_t format[2] = { 1, 1 }, align[2] = { 2, 16 };
    FILE *f = fopen(name, "wb");
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sixteen, 4, 1, f);
    fwrite(format, 2, 2, f); fwrite(&rate, 4, 1, f); fwrite(&byte_rate, 4, 1, f); fwrite(align, 2, 2, f);
    fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f); fwrite(heard, 2, heard_n, f);
    fclose(f);
}

// The last tone in the heard sound (after any silence of 1000 samples), by its rising edges
typedef struct { int first, last, cycles, peak; } tone_t;
static tone_t tone(void)
{
    tone_t r = { 0, 0, 0, 0 };
    for (int i = 2; i < heard_n; i++) {
        if (heard[i] - heard[i - 2] < 4000 || (r.cycles && i - r.last < 4)) continue;
        if (!r.cycles || i - r.last > 1000) { r.first = i; r.cycles = 0; }
        r.last = i;
        r.cycles++;
    }
    for (int i = r.last - 4800 > 0 ? r.last - 4800 : 0; i < r.last; i++)
        if (abs(heard[i]) > r.peak) r.peak = abs(heard[i]);
    return r;
}

// A line of text off the drawn picture, by the ROM's own characters
static const char *text(int row)
{
    static char out[33];
    for (int col = 0; col < 32; col++) {
        uint8_t cell[8];
        int back = pixel(72 + col * 8, 24 + row * 8);           // the top left pixel is always paper
        for (int y = 0; y < 8; y++) {
            cell[y] = 0;
            for (int x = 0; x < 8; x++) cell[y] = cell[y] << 1 | (pixel(72 + col * 8 + x, 24 + row * 8 + y) != back);
        }
        out[col] = '?';
        for (int c = 32; c < 128; c++)
            if (!memcmp(cell, ROM48 + 0x3d00 + (c - 32) * 8, 8)) { out[col] = c; break; }
    }
    for (int i = 31; i >= 0 && out[i] == ' '; i--) out[i] = 0;
    return out;
}

static void check_text(int row, const char *want)
{
    count++;
    const char *got = text(row);
    if (!strcmp(got, want)) return;
    failed++;
    printf("  line %d: \"%s\" not \"%s\"\n", row, got, want);
}

static void key(int row, int bit, int shift_row, int shift_bit)
{
    if (shift_row >= 0) s.keys[shift_row] |= 1 << shift_bit;
    s.keys[row] |= 1 << bit;
    frames(5);
    memset(s.keys, 0, sizeof s.keys);
    frames(5);
}

// Machine code at address a, interrupts off, at time t in the frame
static void code(uint16_t a, const char *bytes, int n, int t)
{
    new_machine(&s, false);
    memcpy(ram + a - 0x4000, bytes, n);
    s.cpu.pc.w = a;
    s.cpu.sp.w = 0xff00;
    s.cpu.t = t;
}

// ---- Snapshots

static uint8_t file[200000];
static snapshot_t snap;
#define SNAPSHOT_48K (32 + 54 + 3 * 0x4003)

static void put(int at, int v) { file[at] = v; file[at + 1] = v >> 8; }

// As the format has it: 5 or more of the same, or 2 or more EDs; not right after a single ED
static int pack(uint8_t *to, const uint8_t *from, int size)
{
    int o = 0;
    for (int i = 0; i < size;) {
        int n = 1;
        while (i + n < size && n < 255 && from[i + n] == from[i]) n++;
        if (n >= 5 || (n >= 2 && from[i] == 0xed)) {
            to[o++] = 0xed; to[o++] = 0xed; to[o++] = n; to[o++] = from[i];
            i += n;
        } else {
            to[o++] = from[i++];
            if (from[i - 1] == 0xed && i < size) to[o++] = from[i++];
        }
    }
    return o;
}

static int make_sna(void)
{
    const z80_t *z = &s.cpu;
    file[0] = z->i;
    put(1, z->hl2.w); put(3, z->de2.w); put(5, z->bc2.w); put(7, z->af2.w);
    put(9, z->hl.w); put(11, z->de.w); put(13, z->bc.w); put(15, z->iy.w); put(17, z->ix.w);
    file[19] = z->iff2 ? 4 : 0;
    file[20] = z80_get_r(z);
    put(21, z->af.w); put(23, z->sp.w - 2);
    file[25] = z->im;
    file[26] = s.border;
    memcpy(file + 27, ram, 0xc000);
    put(27 + z->sp.w - 2 - 0x4000, z->pc.w);
    return 27 + 0xc000;
}

static int make_sna_128(void)                       // of snap, and s for the rest
{
    static const uint8_t order[8] = BANK_ORDER;
    make_sna();
    int where[8], n = 27, paged = s.page & 7;
    for (int i = 0; i < 8; i++) where[order[i]] = i;
    put(23, s.cpu.sp.w);
#define BANK(n) (snap.ram + where[n] * BANK_SIZE)
    memcpy(file + n, BANK(5), BANK_SIZE); n += BANK_SIZE;
    memcpy(file + n, BANK(2), BANK_SIZE); n += BANK_SIZE;
    memcpy(file + n, BANK(paged), BANK_SIZE); n += BANK_SIZE;
    put(n, s.cpu.pc.w); file[n + 2] = s.page; file[n + 3] = 0; n += 4;
    for (int i = 0; i < 8; i++)
        if (i != 5 && i != 2 && i != paged) { memcpy(file + n, BANK(i), BANK_SIZE); n += BANK_SIZE; }
    return n;
}

static int make_z80(int version, int packed)
{
    static const uint8_t pages[3] = { 4, 8, 5 }, banks[3] = { 1, 0, 2 };
    const z80_t *z = &s.cpu;
    const uint8_t r = z80_get_r(z);
    memset(file, 0, 100);
    file[0] = z->af.b.h; file[1] = z->af.b.l;
    put(2, z->bc.w); put(4, z->hl.w); put(6, version == 1 ? z->pc.w : 0); put(8, z->sp.w);
    file[10] = z->i; file[11] = r & 0x7f;
    file[12] = r >> 7 | s.border << 1 | (version == 1 && packed ? 0x20 : 0);
    put(13, z->de.w); put(15, z->bc2.w); put(17, z->de2.w); put(19, z->hl2.w);
    file[21] = z->af2.b.h; file[22] = z->af2.b.l;
    put(23, z->iy.w); put(25, z->ix.w);
    file[27] = z->iff1; file[28] = z->iff2; file[29] = z->im;
    int n = 30;
    if (version == 1) {
        if (!packed) { memcpy(file + n, ram, 0xc000); return n + 0xc000; }
        n += pack(file + n, ram, 0xc000);
        memcpy(file + n, "\0\xed\xed\0", 4);
        return n + 4;
    }
    int extra = version == 2 ? 23 : 54;
    put(30, extra);
    put(32, z->pc.w);
    n = 32 + extra;
    for (int i = 0; i < 3; i++) {
        int size = 0x4000;
        if (packed) size = pack(file + n + 3, ram + banks[i] * 0x4000, 0x4000);
        else memcpy(file + n + 3, ram + banks[i] * 0x4000, 0x4000);
        put(n, packed ? size : 0xffff);
        file[n + 2] = pages[i];
        n += 3 + size;
    }
    return n;
}

static void check_snapshot(const char *what, int size, bool z80_format)
{
    const char *problem = snapshot_read(&snap, file, size, z80_format);
    const z80_t *a = &s.cpu, *b = &snap.cpu;
    if (problem) printf("  %s: %s\n", what, problem);
    count++;
    int same = !problem && a->af.w == b->af.w && a->bc.w == b->bc.w && a->de.w == b->de.w && a->hl.w == b->hl.w
        && a->ix.w == b->ix.w && a->iy.w == b->iy.w && a->sp.w == b->sp.w && a->pc.w == b->pc.w && a->af2.w == b->af2.w
        && a->bc2.w == b->bc2.w && a->de2.w == b->de2.w && a->hl2.w == b->hl2.w && a->i == b->i && a->im == b->im
        && z80_get_r(a) == z80_get_r(b) && a->iff1 == b->iff1 && a->iff2 == b->iff2 && s.border == snap.border;
    if (!z80_format) put(0, 0), memcpy(file, ram + s.cpu.sp.w - 2 - 0x4000, 2), memcpy(snap.ram + s.cpu.sp.w - 2 - 0x4000, file, 2);
    same = same && !memcmp(ram, snap.ram, 0xc000);
    if (same) return;
    failed++;
    printf("  %s: not the same\n", what);
}

static void snapshots(const char *games)
{
    // A machine that has booted, with something in every register
    new_machine(&s, false);
    frames(200);
    for (int i = 0x4000; i < 0xb000; i++) ram[i] = i % 7 < 3 ? 0xed : i % 700 < 300 ? 0 : i >> 3;
    s.cpu.ix.w = 0x1234; s.cpu.af2.w = 0x5678; s.cpu.bc2.w = 0x9abc; s.cpu.de2.w = 0xdef1;
    z80_set_r(&s.cpu, 0xa5);
    s.border = 3;
    check_snapshot(".sna", make_sna(), false);
    for (int v = 1; v <= 3; v++)
        for (int packed = 0; packed < 2; packed++) {
            char what[40];
            sprintf(what, ".z80 version %d%s", v, packed ? ", packed" : "");
            check_snapshot(what, make_z80(v, packed), true);
        }

    static snapshot_t now;
    snapshot_take(&now, &s);
    snapshot_write_z80(file, &now);
    check_snapshot("our own .z80", SNAPSHOT_48K, true);
    s.cpu.halted = true;                                      // it must come back to the HALT itself
    snapshot_take(&now, &s);
    snapshot_write_z80(file, &now);
    s.cpu.halted = false;
    s.cpu.pc.w--;
    check_snapshot("our own .z80, in a HALT", SNAPSHOT_48K, true);
    s.cpu.pc.w++;

    // It goes on from there
    static spectrum_t was;
    static uint8_t was_ram[sizeof ram];
    was = s;
    memcpy(was_ram, ram, sizeof ram);
    int size = make_z80(3, 1);
    snapshot_read(&snap, file, size, true);
    new_machine(&s, false);
    snapshot_restore(&s, &snap);
    frames(20);
    check_text(23, "\x7f 1982 Sinclair Research Ltd");
    check("its border", pixel(0, 0), 3);
    key(5, 0, -1, 0);                                         // P: PRINT
    check("and takes keys", !strncmp(text(23), "PRINT", 5) || !strncmp(text(22), "PRINT", 5), 1);

    // Files cut short, at every length, and with bytes changed: refused or loaded, never a crash
    int taken = 0;
    s = was;
    memcpy(ram, was_ram, sizeof ram);
    for (int v = 1; v <= 3; v++) {
        size = make_z80(v, 1);
        for (int n = 0; n < size; n += n < 200 ? 1 : 97) taken += !snapshot_read(&snap, file, n, true);
    }
    size = make_sna();
    for (int n = 0; n < size; n += 97) taken += !snapshot_read(&snap, file, n, false);
    check("files cut short that were taken", taken, 0);
    srand(1);
    size = make_z80(3, 1);
    for (int i = 0; i < 3000; i++) {
        int at = i & 1 ? rand() % 100 : rand() % size, old = file[at];
        file[at] = rand();
        snapshot_read(&snap, file, size, true);
        file[at] = old;
    }
    make_z80(2, 1);
    file[34] = 3;
    check("a 128K .z80 without all its banks", snapshot_read(&snap, file, size, true) != NULL, 1);

    // The user's own, if they are here (not in git)
    for (int z = 0; z < 2; z++) {
        char path[600];
        snprintf(path, sizeof path, "%s/MANIC.%s", games, z ? "Z80" : "SNA");
        FILE *f = fopen(path, "rb");
        if (!f) { printf("no %s: not tested\n", path); continue; }
        size = fread(file, 1, sizeof file, f);
        fclose(f);
        check(path, snapshot_read(&snap, file, size, z) == NULL, 1);
        new_machine(&s, false);
        snapshot_restore(&s, &snap);
        frames(100);
        save(z ? "manic_z80.ppm" : "manic_sna.ppm");
        s.keys[6] = 1;                                        // ENTER starts the game
        frames(10);
        s.keys[6] = 0;
        frames(150);
        save(z ? "manic_z80_game.ppm" : "manic_sna_game.ppm");
    }
}

// ---- Tapes

static tape_t tape;
static uint8_t image[200000], other[2000000];

static int block(uint8_t *to, int flag, const uint8_t *data, int size)      // as in a .tap
{
    const int n = size + 2;
    uint8_t parity = flag;
    to[0] = n; to[1] = n >> 8; to[2] = flag;
    for (int i = 0; i < size; i++) parity ^= to[3 + i] = data[i];
    to[3 + size] = parity;
    return 2 + n;
}

// A BASIC program that loads CODE to 8000h, which then waits with a border of its own
static int make_tap(uint8_t *to)
{
    static const uint8_t basic[] =                          // 10 LOAD "" CODE: RANDOMIZE USR 32768
        "\x00\x0a\x16\x00\xef\"\"\xaf:\xf9\xc0" "32768\x0e\x00\x00\x00\x80\x00\x0d";
    enum { BASIC = 24 };
    uint8_t head[17] = { 0 }, code[3000];
    memset(head + 1, ' ', 10);
    memcpy(head + 1, "test", 4);
    head[11] = BASIC; head[13] = 10; head[15] = BASIC;      // length, autostart line, program length
    uint8_t line[BASIC];
    memcpy(line, basic, BASIC);
    line[2] = BASIC - 4;
    int n = block(to, 0, head, 17);
    n += block(to + n, 255, line, BASIC);
    head[0] = 3;
    head[11] = sizeof code & 255; head[12] = sizeof code >> 8; head[13] = 0; head[14] = 0x80; head[15] = 0; head[16] = 0x80;
    n += block(to + n, 0, head, 17);
    for (unsigned i = 0; i < sizeof code; i++) code[i] = i * 7;
    memcpy(code, "\xf3\x3e\x05\xd3\xfe\x18\xfe", 7);     // DI; LD A,5; OUT (FEh),A; JR $
    return n + block(to + n, 255, code, sizeof code);
}

static bool machine_is_128;
static int loads(const uint8_t *file, int size, bool tzx, bool fast, int most)     // frames it took; 0: not
{
    const char *problem = tape_open(&tape, file, size, tzx);
    if (problem) { printf("  %s\n", problem); return 0; }
    new_machine(&s, machine_is_128);
    s.tape_fast = fast;
    spectrum_load_tape(&s, &tape);
    for (int i = 1; i <= most; i++) {
        memset(s.keys, 0, sizeof s.keys);
        spectrum_frame(&s, i % 50 ? NULL : screen);
        if (s.cpu.pc.w >= 0x8005 && s.cpu.pc.w <= 0x8007 && s.border == 5) {
            for (int j = 7; j < 3000; j++) if (spectrum_peek(&s, 0x8000 + j) != (uint8_t)(j * 7)) return 0;
            return i;
        }
    }
    frames(1);
    save("not_loaded.ppm");
    return 0;
}

static int tzx_head(uint8_t *to) { memcpy(to, "ZXTape!\x1a\x01\x14", 10); return 10; }

// The .tap at image, each block as TZX block "kind"
static int make_tzx(int kind, int size)
{
    int n = tzx_head(other);
    memcpy(other + n, "\x30\x02hi\x32\x03\x00\x01\x00\x00", 10);          // texts, to be skipped
    n += 10;
    for (int at = 0; at < size;) {
        const int len = image[at] | image[at + 1] << 8, flag = image[at + 2], pilots = flag ? 3223 : 8063;
#define W(v) do { other[n++] = (v) & 255; other[n++] = (v) >> 8 & 255; } while (0)
        if (kind == 0x10) {
            other[n++] = 0x10; W(1000); W(len);
        } else if (kind == 0x11) {                          // a tenth quicker than the ROM's: it must be played
            other[n++] = 0x11; W(1900); W(600); W(660); W(750); W(1500); W(pilots); other[n++] = 8; W(1000); W(len); other[n++] = 0;
        } else {                                            // 14: tone, pulses and data on their own, the tone in a loop
            other[n++] = 0x24; W(pilots / 31);
            other[n++] = 0x12; W(2168); W(31);
            other[n++] = 0x25;
            other[n++] = 0x13; other[n++] = 2; W(667); W(735);
            other[n++] = 0x14; W(855); W(1710); other[n++] = 8; W(1000); W(len); other[n++] = 0;
        }
        memcpy(other + n, image + at + 2, len);
        n += len;
        at += 2 + len;
    }
    return n;
}

static void tapes(const char *games)
{
    int size = make_tap(image), n;
    n = loads(image, size, false, true, 600);
    printf("tape: .tap fast in %d frames", n);
    check("a .tap, fast", n > 0 && n < 250, 1);
    n = loads(image, size, false, false, 3000);
    printf(", at real speed in %d", n);
    check("a .tap, at real speed", n > 900 && n < 2000, 1);      // 2 x 5 s + 2 x 2 s of pilot tones, and pauses
    frames(200);
    check("the recorder stops by itself", s.tape_on, 0);
    n = loads(other, make_tzx(0x10, size), true, true, 600);
    check("a .tzx, fast", n > 0 && n < 250, 1);
    check("a .tzx, at real speed", loads(other, make_tzx(0x10, size), true, false, 3000) > 900, 1);
    check("its own speed (11h)", loads(other, make_tzx(0x11, size), true, true, 3000) > 0, 1);
    check("tone, pulses, data (12h-14h), a loop", loads(other, make_tzx(0x14, size), true, true, 3000) > 0, 1);

    // The same tape as samples (15h), of 79 T-states
    tape_open(&tape, image, size, false);
    int out = tzx_head(other), body = out + 9;
    int64_t t = 0, sample = 0;
    memset(other + body, 0, sizeof other - body);
    for (int32_t len; (len = tape_next(&tape));)
        for (t += len; sample * 79 < t; sample++)
            if (tape.level) other[body + sample / 8] |= 0x80 >> (sample & 7);
    const int bytes = (sample + 7) / 8;
    other[out] = 0x15; other[out + 1] = 79; other[out + 2] = 0; other[out + 3] = 0; other[out + 4] = 0;
    other[out + 5] = sample % 8 ? sample % 8 : 8;
    other[out + 6] = bytes; other[out + 7] = bytes >> 8; other[out + 8] = bytes >> 16;
    printf(", as samples (%d KB) in %d\n", bytes / 1024, n = loads(other, body + bytes, true, true, 3000));
    check("samples (15h)", n > 0, 1);

    // Another part after it, as for a game's next level: not a sound of that until it is asked for
    memcpy(image + size, image, size);
    check("two parts, at real speed", loads(image, 2 * size, false, false, 3000) > 900, 1);
    heard_n = 0;
    frames(199);
    int loudest = 0;
    for (int i = 4800; i < heard_n; i++) if (abs(heard[i]) > loudest) loudest = abs(heard[i]);
    check("  quiet after the first", loudest < 400, 1);     // a tone would be 750
    check("  stopped", s.tape_on, 0);
    check("  right before the second", tape.phase == TAPE_IDLE && tape.at == (uint32_t)size, 1);
    spectrum_reset(&s);
    tape.at = size;                                           // reset has rewound it
    s.typing = 1;
    int i = 0;
    while (++i < 3000 && !(s.cpu.pc.w >= 0x8005 && s.cpu.pc.w <= 0x8007)) { memset(s.keys, 0, 8); spectrum_frame(&s, NULL); }
    check("  the second loads too", i < 3000 && tape.at == 2 * (uint32_t)size, 1);

    // Who starts the tape: loaders of their own, and not games that wait for a key
    static const struct { const char *what; const char *code; int n, starts; } readers[] = {
        // loop: LD A,row; IN A,(FEh); INC B; JR loop
        { "a loader that counts in B", "\xf3\x3e\x7f\xdb\xfe\x04\x18\xf9", 8, 1 },
        { "one with all rows", "\xf3\x3e\xff\xdb\xfe\x04\x18\xf9", 8, 1 },
        { "one that does not count", "\xf3\x3e\x7f\xdb\xfe\xe6\x40\x18\xf8", 9, 1 },
        { "one that turns the bit into the carry", "\xf3\x3e\x7f\xdb\xfe\x07\x07\x18\xf8", 9, 1 },
        { "waiting for N, always looking", "\xf3\x3e\x7f\xdb\xfe\xcb\x5f\x18\xf8", 9, 0 },
        { "waiting for 1-5", "\xf3\x3e\xf7\xdb\xfe\x04\x18\xf9", 8, 0 },
        // Daley Thompson's Decathlon: 150 looks in a row at 1-5, then something else for some frames
        { "Decathlon's menu", "\xfb\x06\x96\x3e\xf7\xdb\xfe\xe6\x1f\x10\xf8\x76\x76\x76\x18\xf1", 16, 0 },
        { "the same with SPACE", "\xfb\x06\x96\x3e\x7f\xdb\xfe\xe6\x1f\x10\xf8\x76\x76\x76\x18\xf1", 16, 0 },
    };
    tape_open(&tape, image, size, false);
    for (unsigned i = 0; i < sizeof readers / sizeof *readers; i++) {
        code(0x8000, readers[i].code, readers[i].n, 0);
        s.cpu.im = 1;
        s.cpu.iy.w = 0x5c3a;
        tape_rewind(&tape);
        s.tape = &tape;
        frames(100);
        check(readers[i].what, s.tape_on, readers[i].starts);
        s.tape_on = true;                                     // and if it is on already
        frames(100);
        check("  still on", s.tape_on, readers[i].starts);
    }

    // Errors: the ROM must find them itself
    image[size - 100] ^= 1;
    check("a wrong byte, fast", loads(image, size, false, true, 400), 0);
    check("  \"R Tape loading error\"", !strncmp(text(23), "R Tape loading error", 20), 1);
    image[size - 100] ^= 1;
    frames(400);
    check("nothing is typed or played after that", s.typing || s.tape_on, 0);

    // Files that make no sense
    int taken = 0;
    for (int i = 1; i < size; i++) if (i != 21 && i != 49 && i != 70) taken += !tape_open(&tape, image, i, false);
    check("a .tap cut short", taken, 0);
    n = make_tzx(0x14, size);
    check("not a .tzx", tape_open(&tape, image, size, true) != NULL, 1);
    srand(2);
    for (int i = 0; i < 3000; i++) {                        // changed bytes: refused or played, but no crash and an end
        const int at = 10 + rand() % 120, old = other[at];
        other[at] = rand();
        if (!tape_open(&tape, other, rand() & 1 ? n : 200 + rand() % 300, true))
            for (int j = 0; j < 20000 && tape_next(&tape); j++) { }
        other[at] = old;
    }

    // The user's own, if it is here (not in git)
    char path[600];
    snprintf(path, sizeof path, "%s/MANIC.TAP", games);
    FILE *f = fopen(path, "rb");
    if (!f) { printf("no %s: not tested\n", path); return; }
    size = fread(image, 1, sizeof image, f);
    fclose(f);
    for (int fast = 0; fast < 2; fast++) {
        check("MANIC.TAP opens", tape_open(&tape, image, size, false) == NULL, 1);
        new_machine(&s, false);
        s.tape_fast = fast;
        spectrum_load_tape(&s, &tape);
        int i = 0;
        while (++i < 20000 && s.cpu.pc.w < 0x8400) { memset(s.keys, 0, 8); spectrum_frame(&s, NULL); }
        frames(300);
        printf("MANIC.TAP %s: running after %d frames\n", fast ? "fast" : "at real speed", i);
        check("it runs", i < 20000, 1);
        save(fast ? "manic_tap_fast.ppm" : "manic_tap.ppm");
    }
}

// ---- The 128K

static const uint8_t bank_order[8] = BANK_ORDER;
static uint8_t *bank(int n)
{
    int i = 0;
    while (bank_order[i] != n) i++;
    return ram + i * BANK_SIZE;
}

static void code_128(uint16_t a, const char *bytes, int n, int t)
{
    new_machine(&s, true);
    spectrum_page(&s, 0x10);
    for (int i = 0; i < n; i++) spectrum_poke(&s, a + i, bytes[i]);
    s.cpu.pc.w = a;
    s.cpu.sp.w = 0xbf00;
    s.cpu.t = t;
}

static void out(uint16_t port, uint8_t v)                   // OUT (C),A, run at bf80h
{
    const uint16_t pc = s.cpu.pc.w, bc = s.cpu.bc.w, af = s.cpu.af.w;
    memcpy(bank(2) + 0x3f80, "\xed\x79", 2);
    s.cpu.pc.w = 0xbf80; s.cpu.bc.w = port; s.cpu.af.b.h = v;
    test_step(&s);
    s.cpu.pc.w = pc; s.cpu.bc.w = bc; s.cpu.af.w = af;
}

static int in(uint16_t port)                                // IN A,(C)
{
    const uint16_t pc = s.cpu.pc.w;
    memcpy(bank(2) + 0x3f80, "\xed\x78", 2);
    s.cpu.pc.w = 0xbf80; s.cpu.bc.w = port;
    test_step(&s);
    s.cpu.pc.w = pc;
    return s.cpu.af.b.h;
}

static void ay(int reg, int v) { out(0xfffd, reg); out(0xbffd, v); }

static int swing(const int16_t *side, int from)             // from its lowest to its highest
{
    int low = 32767, high = -32768;
    for (int i = from; i < heard_n; i++) {
        if (side[i] < low) low = side[i];
        if (side[i] > high) high = side[i];
    }
    return high - low;
}

// As a square wave of that height comes through the filter: a bit higher
static bool about(int got, int want) { return want ? got >= want * 0.99 && got < want * 1.07 : got < 60; }

static double rate(const int16_t *side, int from)           // Hz, by its rising edges through 0
{
    int first = 0, last = 0, n = 0;
    for (int i = from; i < heard_n; i++)
        if (side[i - 1] < 0 && side[i] >= 0) { if (!n) first = i; last = i; n++; }
    return n > 1 ? (n - 1) * (double)SOUND_RATE / (last - first) : 0;
}

static void quiet_loop(void)                                // DI; JR $ with the sound chip's channels off
{
    code_128(0x8000, "\xf3\x18\xfe", 3, 100);
    test_step(&s);
    ay(7, 0x3f);
}

static void listen_to(int n)
{
    frames(10);                                             // the filter settles
    heard_n = 0;
    frames(n);
}

static void ay_tests(void)
{
    quiet_loop();
    for (int i = 0; i < 16; i++) ay(i, 0xff);
    static const uint8_t want[16] = { 0xff, 0x0f, 0xff, 0x0f, 0xff, 0x0f, 0x1f, 0xff, 0x1f, 0x1f, 0x1f, 0xff, 0xff, 0x0f, 0xff, 0xff };
    for (int i = 0; i < 16; i++) { out(0xfffd, i); check("AY register", in(0xfffd), want[i]); }

    // Middle A: 1773450 / 16 / 252 = 439.8 Hz, x 50.080 / 50.021 for the LCD
    static const struct { int stereo, left[3], right[3]; } ears[3] = {
        { AY_STEREO_ABC, { 6000, 4218, 0 }, { 0, 4218, 6000 } }, { AY_STEREO_ACB, { 6000, 0, 4218 }, { 0, 6000, 4218 } },
        { AY_MONO, { 3750, 3750, 3750 }, { 3750, 3750, 3750 } } };
    for (int e = 0; e < 3; e++)
        for (int c = 0; c < 3; c++) {
            quiet_loop();
            s.ay.stereo = ears[e].stereo;
            ay(2 * c, 252);
            ay(7, 0x3f & ~(1 << c));
            ay(8 + c, 15);
            listen_to(50);
            check("AY tone, left", about(swing(heard, 1), ears[e].left[c]), 1);
            check("AY tone, right", about(swing(heard_right, 1), ears[e].right[c]), 1);
            const double hz = rate(ears[e].left[c] ? heard : heard_right, 1);
            check("AY tone 440.4 Hz", hz > 439.9 && hz < 440.9, 1);
            if (!e && !c) { printf("AY tone 252: %.2f Hz, height %d of 6000\n", hz, swing(heard, 1)); save_wav("ay_tone.wav"); }
        }
    s.ay.stereo = AY_STEREO_ABC;

    // The envelope as a tone: shape 8 or 12 with period 16: 1773450 / 256 / 16 = 433 Hz; 10 and 14 half that
    static const struct { int shape; double hz; } saws[] = { { 8, 433.5 }, { 12, 433.5 }, { 10, 216.7 }, { 14, 216.7 }, { 9, 0 }, { 13, 0 }, { 4, 0 }, { 0, 0 } };
    for (int i = 0; i < 8; i++) {
        quiet_loop();
        ay(8, 16); ay(11, 16); ay(12, 0); ay(13, saws[i].shape);
        s.ay.stereo = AY_STEREO_ABC;
        listen_to(50);
        const double hz = rate(heard, 1);
        check("envelope", saws[i].hz ? hz > saws[i].hz * 0.995 && hz < saws[i].hz * 1.005 : swing(heard, 1) < 400, 1);
        if (saws[i].hz) check("  its height", swing(heard, 1) > 5000 && swing(heard, 1) < 6100, 1);
    }
    // What each shape holds at the end
    static const uint8_t ends[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 15, 1, 15, 1, 0 };     // 1: it goes on
    for (int shape = 0; shape < 16; shape++) {
        if (ends[shape] == 1) continue;
        ay_t a = { 0 };
        ay_reset(&a);
        a.selected = 7; ay_write(&a, 0x3f);
        a.selected = 8; ay_write(&a, 16);
        a.selected = 13; ay_write(&a, shape);
        for (int i = 0; i < 100; i++) ay_run(&a, 1);
        check("an envelope's end", a.left, ends[shape] ? 6000 : 0);
    }
    // Tones nobody can hear: half as loud as a channel that is always on, and no work
    for (int period = 0; period < 6; period++) {
        ay_t a = { 0 };
        ay_reset(&a);
        a.selected = 0; ay_write(&a, period);
        a.selected = 7; ay_write(&a, 0x3e);
        a.selected = 8; ay_write(&a, 15);
        int sum = 0;
        for (int i = 0; i < 1000; i++) { sum += a.left; ay_run(&a, 1); }
        check("a very high tone: its average", abs(sum / 1000 - 3000) < 60, 1);
        check("  few events", ay_next(&a) > 1000, period < 5);
    }
    // Noise: as loud, and no tone
    quiet_loop();
    ay(6, 4); ay(7, 0x37); ay(8, 15);
    listen_to(50);
    int same = 0;
    for (int i = 201; i < heard_n; i++) same += (heard[i] > 0) == (heard[i - 200] > 0);
    check("noise is heard", swing(heard, 1) > 5500, 1);
    check("noise does not repeat", same > heard_n * 4 / 10 && same < heard_n * 6 / 10, 1);

    // In leaps from event to event, or tick by tick: the same sound
    ay_t a = { 0 }, b;
    ay_reset(&a);
    srand(3);
    int differs = 0, events = 0;
    for (int i = 0; i < 20000; i++) {
        a.selected = rand() % 14;
        ay_write(&a, a.selected % 2 && a.selected < 6 ? 0 : a.selected == 12 ? rand() % 2 : rand() & rand());
        b = a;
        for (int left = rand() % 300; left > 0;) {
            int n = ay_next(&a);
            if (n < 1) { differs++; break; }
            if (n > left) n = left;
            for (int j = 0; j < n; j++) {
                differs += a.left != b.left || a.right != b.right;
                ay_run(&b, 1);
            }
            ay_run(&a, n);
            left -= n;
            events++;
        }
        differs += a.env_at != b.env_at || a.tone != b.tone;
        b.noise = a.noise;
    }
    printf("AY: %d leaps\n", events);
    check("leaps and single ticks", differs, 0);
}

static void machine_128(void)
{
    new_machine(&s, true);
    int menu = 0;
    while (++menu < 400 && strncmp(text(8), "Tape Loader", 11) && !strstr(text(8), "Tape Loader")) frames(1);
    frames(20);
    save("menu_128.ppm");
    printf("128K: menu after %d frames\n", menu);
    check("  not before LOAD is typed", menu < 90, 1);
    check("  its last line", strstr(text(12), "Tape Tester") != NULL, 1);
    int samples = 0;
    for (int i = 0; i < 125; i++) { frames(1); samples += s.sound_n; }
    check("128K samples in 125 frames", abs(samples - 119808) <= 1, 1);

    // ---- Paging
    quiet_loop();
    for (int i = 0; i < 8; i++) { out(0x7ffd, i); spectrum_poke(&s, 0xc123, 0x40 + i); }
    for (int i = 0; i < 8; i++) {
        out(0x7ffd, i);
        check("a bank", spectrum_peek(&s, 0xc123), 0x40 + i);
        check("  the same memory", bank(i)[0x123], 0x40 + i);
        check("  not contended, contended", s.slow, i & 1 ? 10 : 2);
    }
    check("bank 5 is at 4000h", spectrum_peek(&s, 0x4123), 0x45);
    check("bank 2 is at 8000h", spectrum_peek(&s, 0x8123), 0x42);
    out(0x7ffd, 0);
    check("ROM 0", spectrum_peek(&s, 0x100), ROM128_0[0x100]);
    out(0x7ffd, 0x10);
    check("ROM 1", !memcmp(rom_copy, ROM128_1, 0x4000) && spectrum_peek(&s, 0x100) == ROM128_1[0x100], 1);
    spectrum_poke(&s, 0x100, 0x55);
    check("ROM is not written to", spectrum_peek(&s, 0x100), ROM128_1[0x100]);
    check("LD-BYTES is where the 48K has it", memcmp(ROM128_1 + 0x556, ROM48 + 0x556, 0x5e3 - 0x556), 0);
    out(0x7ffd, 0x33);
    out(0x7ffd, 0x04);
    check("locked", s.page, 0x33);
    spectrum_reset(&s);
    check("a reset unlocks it", s.page, 0);
    new_machine(&s, false);
    out(0x7ffd, 7);
    check("no paging on a 48K", spectrum_peek(&s, 0xc000) == ram[0x8000] && !s.page && s.slow == 2, 1);
    check("and no sound chip", in(0xfffd), 0xff);

    // ---- The second screen, and one written through c000h just before and after the beam
    quiet_loop();
    memset(bank(7) + 0x1800, 0x10, 768);                    // red paper
    out(0x7ffd, 0x18);
    frames(1);
    check("the screen in bank 7", pixel(100, 100), 2);
    out(0x7ffd, 0x10);
    frames(1);
    check("and in bank 5 again", pixel(100, 100), 0);
    for (int late = 0; late < 2; late++) {
        code_128(0x8000, "\x77\x18\xfe", 3, 0);
        spectrum_page(&s, 0x15);                            // bank 5 at c000h as well
        s.cpu.hl.w = 0xc000 + 0x1800 + 32 * 23 + 31;
        s.cpu.af.b.h = 0x38;
        s.cpu.t = 14362 + 191 * 228 + 31 * 4 - 7 + (late ? 8 : -12);
        spectrum_frame(&s, screen);
        check(late ? "128K: write after the beam" : "128K: write before the beam", pixel(72 + 255, 24 + 191), late ? 0 : 7);
    }

    // ---- Contention
    static const int want[8] = { 6, 5, 4, 3, 2, 1, 0, 0 };
    for (int i = 0; i < 8; i++) {
        code_128(0x6000, "\0", 1, 14361 + 228 + i);
        test_step(&s);
        check("128K: contended NOP", s.cpu.t - 14361 - 228 - i, 4 + want[i]);
    }
    for (int i = 0; i < 8; i++) {
        code_128(0x6000, "\0", 1, 14361);
        spectrum_page(&s, 0x10 | i);
        spectrum_poke(&s, 0xc000, 0);
        s.cpu.pc.w = 0xc000;
        test_step(&s);
        check("128K: a NOP at c000h", s.cpu.t - 14361, i & 1 ? 10 : 4);
    }

    // ---- An interrupt every frame: IM 1; EI; HALT; INC BC; JR back to the HALT
    code_128(0x8000, "\xed\x56\xfb\x76\x03\x18\xfc", 7, 100);
    s.cpu.iy.w = 0x5c3a;
    s.cpu.bc.w = 0;
    frames(50);
    check("128K: interrupts in 50 frames", s.cpu.bc.w >= 48 && s.cpu.bc.w <= 50, 1);

    ay_tests();

    // ---- Snapshots: every bank different, the sound chip playing
    static spectrum_t was;
    static uint8_t was_ram[sizeof ram];
    for (int paged = 0; paged < 8; paged++) {
        quiet_loop();
        srand(paged);
        for (unsigned i = 0; i < sizeof ram; i++) ram[i] = rand() >> 4;
        for (int i = 0; i < 14; i++) ay(i, 100 + i);
        out(0xfffd, 5);
        out(0x7ffd, 0x18 | paged);
        s.cpu.sp.w = 0xbf00;
        was = s;
        memcpy(was_ram, ram, sizeof ram);
        for (int z = 0; z < 2; z++) {
            int size;
            snapshot_take(&snap, &s);
            if (z) {
                size = snapshot_write_z80(file, &snap);
            } else {
                size = make_sna_128();
            }
            check("128K snapshot", snapshot_read(&snap, file, size, z) == NULL, 1);
            new_machine(&s, false);                          // it changes the machine by itself
            snapshot_restore(&s, &snap);
            check("  a 128K", s.is_128 && s.page == (0x18 | paged), 1);
            check("  its memory", memcmp(ram, was_ram, sizeof ram), 0);
            check("  PC and SP", s.cpu.pc.w == was.cpu.pc.w && s.cpu.sp.w == was.cpu.sp.w, 1);
            if (z) check("  its sound chip", !memcmp(s.ay.reg, was.ay.reg, 16) && s.ay.selected == 5, 1);
            int taken = 0;
            for (int n = 0; n < size; n += 997) taken += !snapshot_read(&snap, file, n, z);
            check("  not when cut short", taken, 0);
            s = was;
            memcpy(ram, was_ram, sizeof ram);
        }
    }
    new_machine(&s, false);
    snapshot_take(&snap, &s);
    spectrum_set_model(&s, true);
    snapshot_restore(&s, &snap);
    check("a 48K snapshot makes it a 48K again", !s.is_128 && !memcmp(rom_copy, ROM48, 0x4000), 1);

    // ---- A tape
    int size = make_tap(image);
    machine_is_128 = true;
    int n = loads(image, size, false, true, 900);
    printf("128K tape: fast in %d frames", n);
    check("128K: a .tap, fast", n > 0 && n < 500, 1);
    n = loads(image, size, false, false, 3000);
    printf(", at real speed in %d\n", n);
    check("128K: a .tap, at real speed", n > 900 && n < 2000, 1);
    // "Stop if this is a 48K" between the two parts of a .tzx
    n = make_tzx(0x10, size);
    const int halfway = tzx_head(other) + 10 + 5 + 19 + 5 + (image[21] | image[22] << 8);
    memmove(other + halfway + 5, other + halfway, n - halfway);
    memcpy(other + halfway, "\x2a\0\0\0\0", 5);
    check("128K: goes on past a 48K's stop", loads(other, n + 5, true, false, 3000) > 0, 1);
    machine_is_128 = false;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    // ---- BASIC
    new_machine(&s, false);
    clock_t start = clock();
    frames(200);
    printf("200 frames in %.0f ms\n", (clock() - start) * 1000.0 / CLOCKS_PER_SEC);
    save("boot.ppm");
    check_text(23, "\x7f 1982 Sinclair Research Ltd");      // 7f is the copyright sign
    check("paper", pixel(72, 24), 7);
    check("border", pixel(0, 0), 7);
    int f0 = ram[23672 - 0x4000];
    frames(50);
    check("an interrupt every frame", (ram[23672 - 0x4000] - f0) & 0xff, 50);

    // 10 BORDER 1: PRINT "HI" / RUN  (keys as on the Spectrum: B, P are keywords here)
    key(3, 0, -1, 0); key(4, 0, -1, 0);                       // 1 0
    key(7, 4, -1, 0); key(3, 0, -1, 0);                       // BORDER 1
    key(0, 1, 7, 1);                                          // : (symbol shift Z)
    key(5, 0, -1, 0); key(5, 0, 7, 1);                        // PRINT "
    key(6, 4, 0, 0); key(5, 2, 0, 0);                         // H I (caps shift)
    key(5, 0, 7, 1); key(6, 0, -1, 0);                        // " ENTER
    key(2, 3, -1, 0); key(6, 0, -1, 0);                       // RUN ENTER
    frames(20);
    save("basic.ppm");
    check_text(0, "HI");
    check_text(23, "0 OK, 10:2");
    check("BORDER 1", pixel(0, 100), 1);

    // ---- Sound
    new_machine(&s, false);
    int samples = 0;
    for (int i = 0; i < 125; i++) { frames(1); samples += s.sound_n; }
    check("samples in 125 frames", samples, 119808);           // 125 x 958.464 exactly
    heard_n = 0;
    frames(50);
    int loudest = 0;
    for (int i = 0; i < heard_n; i++) if (abs(heard[i]) > loudest) loudest = abs(heard[i]);
    check("silence", loudest, 0);

    // BEEP 1,0: E mode (both shifts), then symbol shift Z
    key(7, 1, 0, 0); key(0, 1, 7, 1);
    key(3, 0, -1, 0); key(7, 1, -1, 0);                       // 1, then symbol shift N for the comma
    key(7, 3, 7, 1); key(4, 0, -1, 0);
    heard_n = 0;
    key(6, 0, -1, 0);
    frames(70);
    save_wav("beep.wav");
    tone_t beep = tone();
    double hz = (beep.cycles - 1) * (double)SOUND_RATE / (beep.last - beep.first);
    printf("BEEP 1,0: %.2f Hz, %d cycles\n", hz, beep.cycles);
    check("middle C (261.63 Hz)", hz > 261.1 && hz < 262.1, 1);
    check("cycles in a second of it", beep.cycles, 262);         // the ROM rounds 261.63
    check("level, centred", beep.peak > 3500 && beep.peak < 4500, 1);

    // ---- Contention: a NOP (4 T-states) in contended memory at every point of the ULA's 8
    static const int want[8] = { 6, 5, 4, 3, 2, 1, 0, 0 };
    char what[64];
    for (int i = 0; i < 8; i++) {
        code(0x6000, "\0", 1, 14335 + i);
        z80_t *z = &s.cpu;
        test_step(&s);
        sprintf(what, "contended NOP at %d", 14335 + i);
        check(what, z->t - 14335 - i, 4 + want[i]);
    }
    static const struct { const char *what; uint16_t a; const char *bytes; int n, t, want; } timing[] = {
        { "NOP before the picture", 0x6000, "\0", 1, 14334, 4 },
        { "NOP in the right border", 0x6000, "\0", 1, 14335 + 128, 4 },
        { "NOP on the next line", 0x6000, "\0", 1, 14335 + 224, 10 },
        { "NOP after the picture", 0x6000, "\0", 1, 14335 + 192 * 224, 4 },
        { "NOP above 32K", 0x8000, "\0", 1, 14335, 4 },
        // LD A,(6000h) above 32K: 10 for the opcode and address, then the read at 14335
        { "LD A,(nn), contended data", 0x8000, "\x3a\x00\x60", 3, 14325, 13 + 6 },
        // IN A,(FEh), A = FFh: 7, then N:1, C:3 at 14335
        { "IN from the ULA", 0x8000, "\xdb\xfe", 2, 14327, 11 + 6 },
        // the same with A = 40h: C:1 at 14335 (+ 6), C:3 at 14342 (+ 0)
        { "IN from the ULA, contended high byte", 0x8000, "\x3e\x40\xdb\xfe", 4, 14321, 7 + 11 + 6 },
        // OUT (FFh),A, A = 40h: C:1 at 14335 (+ 6), 14342 (+ 0), 14343 (+ 6) and 14350 (+ 0)
        { "OUT to a contended odd port", 0x8000, "\x3e\x40\xd3\xff", 4, 14321, 7 + 11 + 6 + 6 },
    };
    for (unsigned i = 0; i < sizeof timing / sizeof *timing; i++) {
        code(timing[i].a, timing[i].bytes, timing[i].n, timing[i].t);
        while (s.cpu.pc.w < timing[i].a + timing[i].n) test_step(&s);
        check(timing[i].what, s.cpu.t - timing[i].t, timing[i].want);
    }

    // ---- Kempston: IN A,(1Fh), without and with the interface; and port FFh is still the bus
    for (int i = 0; i < 3; i++) {
        code(0x8000, i < 2 ? "\xdb\x1f" : "\xdb\xff", 2, 100);
        s.kempston = i ? 0x12 : -1;
        test_step(&s);
        check("Kempston port", s.cpu.af.b.h, i == 1 ? 0x12 : 0xff);
    }

    // ---- The beam: a write only shows if it comes before the ULA reads the byte
    // LD (HL),A from 8000h: 4 for the opcode, then the write at t + 7
    for (int late = 0; late < 2; late++) {
        code(0x8000, "\x77\x18\xfe", 3, 0);                   // LD (HL),A; JR $
        s.cpu.hl.w = 0x4000 + 0x1800 + 32 * 23 + 31;          // colours of the last cell
        s.cpu.af.b.h = 0x38;
        s.cpu.t = 14336 + 191 * 224 + 31 * 4 - 7 + (late ? 8 : -8);
        // spectrum_frame starts at any t: up to there the picture is drawn on the way
        spectrum_frame(&s, screen);
        check(late ? "write after the beam" : "write before the beam", pixel(72 + 255, 24 + 191), late ? 0 : 7);
    }

    // ---- FLASH: 16 frames each way
    new_machine(&s, false);
    memcpy(ram + 0x4000, "\xf3\x18\xfe", 3);                // DI; JR $
    s.cpu.pc.w = 0x8000;
    ram[0x1800] = 0x80 | 0x02;                              // black paper, red ink, flashing
    int changes = 0, last = -1;
    for (int i = 0; i < 64; i++) {
        frames(1);
        changes += last >= 0 && pixel(72, 24) != last;
        last = pixel(72, 24);
    }
    check("FLASH changes in 64 frames", changes, 3);

    // ---- Border stripes: OUT (FEh) in a loop of exactly one line, so the edges must be straight
    new_machine(&s, false);
    static const char stripes[] =
        "\xf3"                          // DI
        "\x3e\x02\xd3\xfe"              // loop: LD A,2; OUT (FEh),A             18
        "\x06\x06\x10\xfe"              // LD B,6; DJNZ $                        7 + 5 * 13 + 8 = 80
        "\x3e\x05\xd3\xfe"              // LD A,5; OUT (FEh),A                   18
        "\x06\x06\x10\xfe"              // LD B,6; DJNZ $                        80
        "\x00\x00\x00\x00"              // NOP x4                                16
        "\x18\xea";                     // JR loop                               12: 224 in all
    memcpy(ram + 0x4000, stripes, sizeof stripes);
    s.cpu.pc.w = 0x8000;
    frames(2);
    save("stripes.ppm");
    int edges = 0, crooked = 0;
    for (int x = 1; x < SCREEN_W; x++) edges += pixel(x, 0) != pixel(x - 1, 0);
    for (int y = 1; y < 24; y++)
        for (int x = 0; x < SCREEN_W; x++) crooked += pixel(x, y) != pixel(x, 0);
    check("stripe edges on a border line", edges, 2);
    check("crooked stripe pixels", crooked, 0);

    snapshots(argc > 1 ? argv[1] : ".");
    tapes(argc > 1 ? argv[1] : ".");
    machine_128();

    printf("Spectrum: %d checks, %d failed\n", count, failed);
    return failed != 0;
}
