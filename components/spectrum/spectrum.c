#include "spectrum.h"
#include <string.h>

// Times in T-states from the interrupt
#define LINE_T          224
#define PICTURE_T       14336           // the ULA reads the first byte of the picture
#define CONTENTION_T    14335           // the first access it can hold up
#define INT_T           32              // INT stays low this long
#define BORDER_COLS     9               // columns of 8 pixels, 4 T-states each
#define BORDER_LINES    24
#define COLS            SCREEN_LINE_WORDS
#define NEVER           INT32_MAX

static uint32_t pixel_mask[256];        // a byte of the picture as 8 pixels of 4 bits, set = f

static inline spectrum_t *machine(z80_t *z) { return (spectrum_t *)z; }

// ---- Picture

static inline int32_t line_start(int line) { return PICTURE_T + (line - BORDER_LINES) * LINE_T - BORDER_COLS * 4; }

// Draw everything the ULA reads before time t
static void draw(spectrum_t *s, int32_t t)
{
    const uint32_t border = s->border * 0x11111111u;
    while (s->draw_t < t) {
        int col = s->draw_col, y = s->draw_line - BORDER_LINES;
        int end = col + (int)((uint32_t)(t - s->draw_t + 3) / 4);
        if (end > COLS) end = COLS;
        uint32_t *out = s->screen + s->draw_line * COLS;
        s->draw_t += (end - col) * 4;

        if (y < 0 || y >= 192) {
            while (col < end) out[col++] = border;
        } else {
            const uint8_t *bits = s->ram + ((y & 0xc0) << 5 | (y & 0x07) << 8 | (y & 0x38) << 2) - BORDER_COLS;
            const uint8_t *attrs = s->ram + 0x1800 + (y >> 3) * 32 - BORDER_COLS;
            const bool flash = s->flash_frames & 16;
            for (; col < end && col < BORDER_COLS; col++) out[col] = border;
            for (; col < end && col < BORDER_COLS + 32; col++) {
                unsigned attr = attrs[col], bright = (attr >> 3) & 8;
                uint32_t mask = pixel_mask[bits[col]];
                uint32_t ink = ((attr & 7) | bright) * 0x11111111u, paper = (((attr >> 3) & 7) | bright) * 0x11111111u;
                if ((attr & 0x80) && flash) mask = ~mask;
                out[col] = (ink & mask) | (paper & ~mask);
            }
            while (col < end) out[col++] = border;
        }

        s->draw_col = end;
        if (end == COLS) {
            s->draw_col = 0;
            s->draw_line++;
            s->draw_t = s->draw_line < SCREEN_H ? line_start(s->draw_line) : NEVER;
        }
    }
}

// ---- Sound

#define T_UNITS         12              // sound_at and sound_left count these in a T-state
#define SAMPLE_UNITS    875             // and these in a sample

// The loudspeaker's level: bit 1 is the loudspeaker (bit 4 of port FEh), bit 0 MIC, which is faintly
// heard too. In proportion to an issue 3 board's voltages: 0.34, 0.66, 3.56, 3.70
static const int16_t levels[4] = { 0, 762, 7667, 8000 };

static void sample(spectrum_t *s, int32_t in)
{
    // A high-pass filter (8 Hz) takes the constant part away, as the Spectrum's own circuit does
    s->sound_out = s->sound_out - (s->sound_out >> 10) + ((in - s->sound_in) << 8);
    s->sound_in = in;
    if (s->sound_n < SOUND_MAX) s->sound[s->sound_n++] = s->sound_out >> 8;
}

// Make the sound up to time t, at the level there has been since the last call. Each sample is the
// average over its whole length, so that edges between samples are not lost
static void sound(spectrum_t *s, int32_t t)
{
    const int32_t level = levels[(s->out_fe >> 3) & 3];
    int32_t units = t * T_UNITS - s->sound_at;
    if (units <= 0) return;
    s->sound_at += units;
    while (units >= s->sound_left) {
        units -= s->sound_left;
        sample(s, (s->sound_sum + level * s->sound_left) / SAMPLE_UNITS);
        s->sound_sum = 0;
        s->sound_left = SAMPLE_UNITS;
    }
    s->sound_sum += level * units;
    s->sound_left -= units;
}

// ---- Contention: while it draws, the ULA holds up the CPU's accesses to 4000h-7fffh and to its port

static inline bool contended(uint16_t a) { return a >> 14 == 1; }

static inline int delay(int32_t t)
{
    uint32_t x = t - CONTENTION_T;
    if (x >= 192 * LINE_T || x % LINE_T >= 128) return 0;
    int d = 6 - (x & 7);                // 6 5 4 3 2 1 0 0 (a line is a multiple of 8)
    return d > 0 ? d : 0;
}

static inline void contend(z80_t *z, uint16_t a)
{
    if (contended(a)) z->t += delay(z->t);
}

static inline void idle(z80_t *z, uint16_t a, int n)
{
    if (contended(a))
        while (n--) z->t += delay(z->t) + 1;
    else
        z->t += n;
}

// The two halves of an I/O cycle; the ULA itself answers to all even addresses
static inline void io_start(z80_t *z, uint16_t a)
{
    contend(z, a);
    z->t++;
}

static inline void io_end(z80_t *z, uint16_t a)
{
    if (!(a & 1)) {
        z->t += delay(z->t) + 3;
    } else {
        idle(z, a, 3);
    }
}

// ---- Memory and ports

static inline uint8_t read(z80_t *z, uint16_t a)
{
    const spectrum_t *s = machine(z);
    return a < 0x4000 ? s->rom[a] : s->ram[a - 0x4000];
}

static inline void write(z80_t *z, uint16_t a, uint8_t v)
{
    spectrum_t *s = machine(z);
    if (a < 0x4000) return;
    if (a < 0x5b00) draw(s, z->t);      // what the ULA has read already keeps its old look
    s->ram[a - 0x4000] = v;
}

// What is on the data bus when nothing drives it: the ULA's own reads, two bytes of picture and two
// of colours every 8 T-states
static uint8_t floating_bus(const spectrum_t *s, int32_t t)
{
    uint32_t x = t - (PICTURE_T + 2);
    if (x >= 192 * LINE_T) return 0xff;
    int y = x / LINE_T, c = x % LINE_T;
    if (c >= 128 || (c & 4)) return 0xff;
    int col = (c >> 3) * 2 + ((c >> 1) & 1);
    return c & 1 ? s->ram[0x1800 + (y >> 3) * 32 + col]
                 : s->ram[((y & 0xc0) << 5 | (y & 0x07) << 8 | (y & 0x38) << 2) + col];
}

static uint8_t port_in(z80_t *z, uint16_t a)
{
    spectrum_t *s = machine(z);
    io_start(z, a);
    io_end(z, a);
    if (s->kempston >= 0 && !(a & 0xe0)) return s->kempston;
    if (a & 1) return floating_bus(s, z->t - 1);
    uint8_t v = 0xbf;
    if (s->out_fe & 0x10) v |= 0x40;    // no tape: EAR follows the loudspeaker (issue 3)
    for (int row = 0; row < 8; row++)
        if (!(a & (0x100 << row))) v &= ~s->keys[row];
    return v;
}

static void port_out(z80_t *z, uint16_t a, uint8_t v)
{
    spectrum_t *s = machine(z);
    io_start(z, a);
    if (!(a & 1)) {
        if ((v & 7) != s->border) {
            draw(s, z->t);
            s->border = v & 7;
        }
        if ((v ^ s->out_fe) & 0x18) sound(s, z->t);
        s->out_fe = v;
    }
    io_end(z, a);
}

#define Z80_READ(z, a)      read(z, a)
#define Z80_WRITE(z, a, v)  write(z, a, v)
#define Z80_CONTEND(z, a)   contend(z, a)
#define Z80_IDLE(z, a, n)   idle(z, a, n)
#define Z80_IN(z, a)        port_in(z, a)
#define Z80_OUT(z, a, v)    port_out(z, a, v)
#include "z80_core.h"

// ---- The machine

void spectrum_reset(spectrum_t *s)
{
    z80_reset(&s->cpu);
    s->border = 7;
    s->out_fe = 7;
}

void spectrum_init(spectrum_t *s, const uint8_t *rom)
{
    z80_init_tables();
    for (int v = 0; v < 256; v++) {
        pixel_mask[v] = 0;
        for (int x = 0; x < 8; x++)     // the leftmost pixel, bit 7, goes in the lowest 4 bits
            if (v & (0x80 >> x)) pixel_mask[v] |= 0xfu << (x * 4);
    }
    memset(s, 0, sizeof *s);
    s->rom = rom;
    s->kempston = -1;
    s->sound_left = SAMPLE_UNITS;
    spectrum_reset(s);
}

void spectrum_frame(spectrum_t *s, uint32_t *screen)
{
    z80_t *z = &s->cpu;
    s->screen = screen;
    s->draw_line = s->draw_col = 0;
    s->draw_t = line_start(0);
    s->sound_n = 0;

    // INT is only low for a moment: if interrupts are off all that time, this one is lost
    while (z->t < INT_T && !z80_interrupt(z)) z80_step(z);
    z80_run(z, SPECTRUM_FRAME_T);
    draw(s, SPECTRUM_FRAME_T);
    sound(s, SPECTRUM_FRAME_T);
    s->sound_at -= SPECTRUM_FRAME_T * T_UNITS;
    z80_rebase(z, SPECTRUM_FRAME_T);
    s->flash_frames++;
    (void)z80_nmi;
}

#ifdef SPECTRUM_TEST
void test_step(spectrum_t *s) { z80_step(&s->cpu); }
#endif
