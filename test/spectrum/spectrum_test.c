// Tests the 48K Spectrum (components/spectrum) on the PC. Built and run by run.py. Writes pictures of the
// screen into the folder it runs in, as .ppm
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "spectrum.h"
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

int main(void)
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

    printf("Spectrum: %d checks, %d failed\n", count, failed);
    return failed != 0;
}
