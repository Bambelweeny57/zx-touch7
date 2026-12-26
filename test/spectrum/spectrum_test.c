// Tests the 48K Spectrum (components/spectrum) on the PC. Built and run by run.py. Writes pictures of the
// screen into the folder it runs in, as .ppm
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "snapshot.h"
#include "../../src/roms/roms.h"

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

static int16_t heard[SOUND_RATE * 4];       // the sound of the frames since heard_n was made 0
static int heard_n;

static void frames(int n)
{
    while (n--) {
        spectrum_frame(&s, screen);
        for (int i = 0; i < s.sound_n && heard_n < SOUND_RATE * 4; i++) heard[heard_n++] = s.sound[i];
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
    spectrum_init(&s, ROM48);
    memcpy(s.ram + a - 0x4000, bytes, n);
    s.cpu.pc.w = a;
    s.cpu.sp.w = 0xff00;
    s.cpu.t = t;
}

// ---- Snapshots

static uint8_t file[60000];
static snapshot_t snap;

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
    memcpy(file + 27, s.ram, 0xc000);
    put(27 + z->sp.w - 2 - 0x4000, z->pc.w);
    return 27 + 0xc000;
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
        if (!packed) { memcpy(file + n, s.ram, 0xc000); return n + 0xc000; }
        n += pack(file + n, s.ram, 0xc000);
        memcpy(file + n, "\0\xed\xed\0", 4);
        return n + 4;
    }
    int extra = version == 2 ? 23 : 54;
    put(30, extra);
    put(32, z->pc.w);
    n = 32 + extra;
    for (int i = 0; i < 3; i++) {
        int size = 0x4000;
        if (packed) size = pack(file + n + 3, s.ram + banks[i] * 0x4000, 0x4000);
        else memcpy(file + n + 3, s.ram + banks[i] * 0x4000, 0x4000);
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
    if (!z80_format) put(0, 0), memcpy(file, s.ram + s.cpu.sp.w - 2 - 0x4000, 2), memcpy(snap.ram + s.cpu.sp.w - 2 - 0x4000, file, 2);
    same = same && !memcmp(s.ram, snap.ram, 0xc000);
    if (same) return;
    failed++;
    printf("  %s: not the same\n", what);
}

static void snapshots(const char *games)
{
    // A machine that has booted, with something in every register
    spectrum_init(&s, ROM48);
    frames(200);
    for (int i = 0x4000; i < 0xb000; i++) s.ram[i] = i % 7 < 3 ? 0xed : i % 700 < 300 ? 0 : i >> 3;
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
    check_snapshot("our own .z80", SNAPSHOT_Z80_SIZE, true);
    s.cpu.halted = true;                                      // it must come back to the HALT itself
    snapshot_take(&now, &s);
    snapshot_write_z80(file, &now);
    s.cpu.halted = false;
    s.cpu.pc.w--;
    check_snapshot("our own .z80, in a HALT", SNAPSHOT_Z80_SIZE, true);
    s.cpu.pc.w++;

    // It goes on from there
    static spectrum_t was;
    was = s;
    int size = make_z80(3, 1);
    snapshot_read(&snap, file, size, true);
    spectrum_init(&s, ROM48);
    snapshot_restore(&s, &snap);
    frames(20);
    check_text(23, "\x7f 1982 Sinclair Research Ltd");
    check("its border", pixel(0, 0), 3);
    key(5, 0, -1, 0);                                         // P: PRINT
    check("and takes keys", !strncmp(text(23), "PRINT", 5) || !strncmp(text(22), "PRINT", 5), 1);

    // Files cut short, at every length, and with bytes changed: refused or loaded, never a crash
    int taken = 0;
    s = was;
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
    check("128K .z80", strstr(snapshot_read(&snap, file, size, true), "128K") != NULL, 1);
    check("128K .sna", strstr(snapshot_read(&snap, file, 131103, false), "128K") != NULL, 1);

    // The user's own, if they are here (not in git)
    for (int z = 0; z < 2; z++) {
        char path[600];
        snprintf(path, sizeof path, "%s/MANIC.%s", games, z ? "Z80" : "SNA");
        FILE *f = fopen(path, "rb");
        if (!f) { printf("no %s: not tested\n", path); continue; }
        size = fread(file, 1, sizeof file, f);
        fclose(f);
        check(path, snapshot_read(&snap, file, size, z) == NULL, 1);
        spectrum_init(&s, ROM48);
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

static int loads(const uint8_t *file, int size, bool tzx, bool fast, int most)     // frames it took; 0: not
{
    const char *problem = tape_open(&tape, file, size, tzx);
    if (problem) { printf("  %s\n", problem); return 0; }
    spectrum_init(&s, ROM48);
    s.tape_fast = fast;
    spectrum_load_tape(&s, &tape);
    for (int i = 1; i <= most; i++) {
        memset(s.keys, 0, sizeof s.keys);
        spectrum_frame(&s, i % 50 ? NULL : screen);
        if (s.cpu.pc.w >= 0x8005 && s.cpu.pc.w <= 0x8007 && s.border == 5) {
            for (int j = 7; j < 3000; j++) if (s.ram[0x4000 + j] != (uint8_t)(j * 7)) return 0;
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
        spectrum_init(&s, ROM48);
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

int main(int argc, char **argv)
{
    // ---- BASIC
    spectrum_init(&s, ROM48);
    clock_t start = clock();
    frames(200);
    printf("200 frames in %.0f ms\n", (clock() - start) * 1000.0 / CLOCKS_PER_SEC);
    save("boot.ppm");
    check_text(23, "\x7f 1982 Sinclair Research Ltd");      // 7f is the copyright sign
    check("paper", pixel(72, 24), 7);
    check("border", pixel(0, 0), 7);
    int f0 = s.ram[23672 - 0x4000];
    frames(50);
    check("an interrupt every frame", (s.ram[23672 - 0x4000] - f0) & 0xff, 50);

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
    spectrum_init(&s, ROM48);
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
    spectrum_init(&s, ROM48);
    memcpy(s.ram + 0x4000, "\xf3\x18\xfe", 3);                // DI; JR $
    s.cpu.pc.w = 0x8000;
    s.ram[0x1800] = 0x80 | 0x02;                              // black paper, red ink, flashing
    int changes = 0, last = -1;
    for (int i = 0; i < 64; i++) {
        frames(1);
        changes += last >= 0 && pixel(72, 24) != last;
        last = pixel(72, 24);
    }
    check("FLASH changes in 64 frames", changes, 3);

    // ---- Border stripes: OUT (FEh) in a loop of exactly one line, so the edges must be straight
    spectrum_init(&s, ROM48);
    static const char stripes[] =
        "\xf3"                          // DI
        "\x3e\x02\xd3\xfe"              // loop: LD A,2; OUT (FEh),A             18
        "\x06\x06\x10\xfe"              // LD B,6; DJNZ $                        7 + 5 * 13 + 8 = 80
        "\x3e\x05\xd3\xfe"              // LD A,5; OUT (FEh),A                   18
        "\x06\x06\x10\xfe"              // LD B,6; DJNZ $                        80
        "\x00\x00\x00\x00"              // NOP x4                                16
        "\x18\xea";                     // JR loop                               12: 224 in all
    memcpy(s.ram + 0x4000, stripes, sizeof stripes);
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

    printf("Spectrum: %d checks, %d failed\n", count, failed);
    return failed != 0;
}
