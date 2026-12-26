#include "spectrum.h"
#include <string.h>

// Times in T-states from the interrupt
#define LINE_T_48       224
#define LINE_T_128      228
static const struct { int32_t line_t, frame_t, picture_t, int_t, t_units, sample_units; } models[2] = {
    // picture_t: the ULA reads the first byte of the picture; it can hold up accesses from one before that.
    // int_t: INT stays low this long. A sample has sample_units / t_units T-states: exact for the 48K, and
    // for the 128K so near that it takes days to add up to a frame
    { LINE_T_48, 312 * LINE_T_48, 14336, 32, 12, 875 },
    { LINE_T_128, 311 * LINE_T_128, 14362, 36, 575, 42539 },
};
#define BORDER_COLS     9               // columns of 8 pixels, 4 T-states each
#define BORDER_LINES    24
#define COLS            SCREEN_LINE_WORDS
#define NEVER           INT32_MAX

static uint32_t pixel_mask[256];        // a byte of the picture as 8 pixels of 4 bits, set = f

static inline spectrum_t *machine(z80_t *z) { return (spectrum_t *)z; }

// ---- Picture

static inline int32_t line_start(const spectrum_t *s, int line) { return s->picture_t + (line - BORDER_LINES) * s->line_t - BORDER_COLS * 4; }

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
            const uint8_t *bits = s->shown + ((y & 0xc0) << 5 | (y & 0x07) << 8 | (y & 0x38) << 2) - BORDER_COLS;
            const uint8_t *attrs = s->shown + 0x1800 + (y >> 3) * 32 - BORDER_COLS;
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
            s->draw_t = s->draw_line < SCREEN_H ? line_start(s, s->draw_line) : NEVER;
        }
    }
}

// ---- Sound

// The loudspeaker's level: bit 1 is the loudspeaker (bit 4 of port FEh), bit 0 MIC, which is faintly
// heard too. In proportion to an issue 3 board's voltages: 0.34, 0.66, 3.56, 3.70
static const int16_t levels[4] = { 0, 762, 7667, 8000 };

#define TAPE_LEVEL      1500            // how loud a tape is heard

static inline int16_t filter(spectrum_t *s, int side, int32_t in)
{
    // A high-pass filter (8 Hz) takes the constant part away, as the Spectrum's own circuit does
    s->sound_out[side] += (in - s->sound_in[side]) * 256 - (s->sound_out[side] >> 10);
    s->sound_in[side] = in;
    return s->sound_out[side] >> 8;
}

// Make the sound up to time t, at the level there has been since the last call. Each sample is the
// average over its whole length, so that edges between samples are not lost
static void constant_sound(spectrum_t *s, int32_t t)
{
    const int32_t both = levels[(s->out_fe >> 3) & 3] + (s->tape_on && s->tape->level ? TAPE_LEVEL : 0);
    const int32_t left = both + s->ay.left, right = both + s->ay.right;
    int32_t units = t * s->t_units - s->sound_at;
    if (units <= 0) return;
    s->sound_at += units;
    while (units >= s->sound_left) {
        units -= s->sound_left;
        const int16_t l = filter(s, 0, (s->sound_sum[0] + left * s->sound_left) / s->sample_units);
        const int16_t r = filter(s, 1, (s->sound_sum[1] + right * s->sound_left) / s->sample_units);
        if (s->sound_n < SOUND_MAX) {
            s->sound[2 * s->sound_n] = l;
            s->sound[2 * s->sound_n++ + 1] = r;
        }
        s->sound_sum[0] = s->sound_sum[1] = 0;
        s->sound_left = s->sample_units;
    }
    s->sound_sum[0] += left * units;
    s->sound_sum[1] += right * units;
    s->sound_left -= units;
}

static void sound(spectrum_t *s, int32_t t)
{
    if (s->is_128) {
        for (int ticks; (ticks = (t - s->ay_t) / AY_TICK_T) > 0;) {
            const int next = ay_next(&s->ay);
            if (ticks > next) ticks = next;
            s->ay_t += ticks * AY_TICK_T;
            if (ticks == next) constant_sound(s, s->ay_t);
            ay_run(&s->ay, ticks);
        }
    }
    constant_sound(s, t);
}

// ---- The tape

static void tape_start(spectrum_t *s, int32_t t)
{
    if (tape_at_end(s->tape)) tape_rewind(s->tape);
    s->listen_quiet = s->listen_busy = s->listen_counts = 0;
    s->tape_on = true;
    s->tape_t = t;
}

// Play it up to time t
static void tape_run(spectrum_t *s, int32_t t)
{
    while (s->tape_on && s->tape_t <= t) {
        sound(s, s->tape_t);                        // so far at the level it had
        // A .tap cannot say where to stop: do so after a pause, if nothing is waiting for the next block
        if (s->tape->rested && s->tape->phase == TAPE_IDLE && s->listen_quiet > 10) {
            s->tape_on = false;
            return;
        }
        int32_t length = tape_next(s->tape);
        if (length) s->tape_t += length;
        else s->tape_on = false;
    }
}

// Is this read of the ULA's port, at time t, by a loader? They read it in a tight loop and count in B.
// Games do that too, to wait for a key: but they look at the row of that key. A loader has no use for the
// keys, or only for SPACE (row 7fh), to stop
static void listen(spectrum_t *s, uint16_t a, int32_t t)
{
    const uint8_t rows = ~(a >> 8), step = s->cpu.bc.b.h - s->listen_b;
    if (rows && !(rows & (rows - 1)) && rows != 0x80) return;
    s->listen_reads++;
    s->listen_hits += t - s->listen_t < 500 && (step == 1 || step == 0xff);
    s->listen_t = t;
    s->listen_b = s->cpu.bc.b.h;
    s->listen_pc = s->cpu.pc.w;
}

// ---- Memory

static inline uint8_t peek(const spectrum_t *s, uint16_t a) { return s->map[a >> 14][a]; }

void spectrum_poke(spectrum_t *s, uint16_t a, uint8_t v)
{
    if (a >= 0x4000) s->map[a >> 14][a] = v;
}

static void set_rom(spectrum_t *s, const uint8_t *rom) { s->map[0] = (uint8_t *)rom; }

// The ROM that has 48K BASIC in it, and LD-BYTES
static const uint8_t *basic_rom(const spectrum_t *s)
{
    return s->memory.rom_copy ? s->memory.rom_copy : s->is_128 ? s->memory.rom_128[1] : s->memory.rom_48;
}

static void set_page(spectrum_t *s, uint8_t v)
{
    const int bank = v & 7;
    s->page = v;
    s->map[3] = s->memory.bank[bank] - 0xc000;
    s->slow = 2 | (s->is_128 && bank & 1 ? 8 : 0);      // the odd banks share the ULA's memory chips
    s->shown = s->memory.bank[v & 8 ? 7 : 5];
    set_rom(s, v & 16 || !s->is_128 ? basic_rom(s) : s->memory.rom_128[0]);
}

void spectrum_page(spectrum_t *s, uint8_t v)
{
    if (s->is_128) set_page(s, v);
}

// Does the program at a, just after a read, look at bit 6, the tape's? Keys are in bits 0-4
static bool tests_ear(const spectrum_t *s, uint16_t a)
{
    int turns = 0;
    for (int i = 0; i < 8; i++, a++) {
        const uint16_t next = a + 1;
        const uint8_t op = peek(s, a), arg = peek(s, next);
        if (op == 0xe6) return (arg & 0x60) && !(arg & 0x0f);       // AND 40h, or 20h after RRA
        if (op == 0xcb) return arg == 0x77 || arg == 0x6f;          // BIT 6,A, or BIT 5,A
        if (op == 0x07 || op == 0x17 || op == 0x87) turns++;        // RLCA, RLA, ADD A,A: into the carry
        if (turns == 2) return true;
    }
    return false;
}

// At the end of a frame
static void listen_frame(spectrum_t *s)
{
    const bool ear = tests_ear(s, s->listen_pc);
    s->listen_quiet = s->listen_reads < 250 || (s->listen_hits < 50 && !ear) ? s->listen_quiet + 1 : 0;
    s->listen_busy = s->listen_reads > 600 ? s->listen_busy + 1 : 0;
    s->listen_counts = s->listen_hits > 400 ? s->listen_counts + 1 : 0;
    s->listen_reads = s->listen_hits = 0;
    // Longer than the ROM's own wait of a second after the first edge
    if (s->tape_on && s->listen_quiet > 60) s->tape_on = false;
    // It goes on for frames, unlike a look at the keys. Loaders that do not count in B take longer to tell
    else if (!s->tape_on && (s->listen_counts >= 3 || (s->listen_busy > 25 && ear))) tape_start(s, s->frame_t);
}

// The ROM's LD-BYTES has begun (its first IN is at 0562h): do all of it at once. IX is the address, DE
// the length, A' the flag byte wanted, and carry' is set for LOAD, clear for VERIFY
static void load_bytes(spectrum_t *s)
{
    z80_t *z = &s->cpu;
    const uint8_t *data;
    uint32_t size;
    if (tape_at_end(s->tape)) tape_rewind(s->tape);
    if (!tape_take_standard(s->tape, &data, &size)) return;     // then it has to be played
    s->tape_on = false;
    uint8_t parity = data[0];
    uint32_t at = 1;
    bool good = data[0] == z->af2.b.h;
    while (good && z->de.w) {
        good = at < size;
        if (!good) break;
        const uint8_t v = data[at++];
        parity ^= v;
        if (!(z->af2.b.l & 1)) good = v == peek(s, z->ix.w);
        else spectrum_poke(s, z->ix.w, v);
        if (!good) break;
        z->ix.w++;
        z->de.w--;
    }
    if (good && at < size) {
        z->hl.b.h = parity ^ data[at];
        z->pc.w = 0x05df;                           // LD A,H; CP 1; RET: carry if the parity is right
    } else {
        z->af.b.l &= ~1;
        z->pc.w = 0x05e2;                           // RET: no carry, an error
    }
}

// LOAD "" and ENTER, once the ROM has got to BASIC. The 128K's menu begins with Tape Loader: only ENTER
static void type_load(spectrum_t *s)
{
    enum { FROM = 110, FROM_128 = 100, EACH = 12, DOWN = 6 };
    static const uint8_t all[4][4] = {              // half-row and bits, twice
        { 6, 8 }, { 5, 1, 7, 2 }, { 5, 1, 7, 2 }, { 6, 1 },     // J, SYMBOL SHIFT + P, the same, ENTER
    };
    const uint8_t (*keys)[4] = all + (s->is_128 ? 3 : 0);
    const int n = s->typing++ - (s->is_128 ? FROM_128 : FROM), k = n / EACH;
    if (n < 0) return;
    if (k >= (s->is_128 ? 1 : 4)) {
        s->typing = 0;
        return;
    }
    if (n % EACH >= DOWN) return;
    s->keys[keys[k][0]] |= keys[k][1];
    s->keys[keys[k][2]] |= keys[k][3];
}

// ---- Contention: while it draws, the ULA holds up the CPU's accesses to 4000h-7fffh and to its port

static inline bool contended(const spectrum_t *s, uint16_t a) { return s->slow >> (a >> 14) & 1; }

static inline int delay(const spectrum_t *s, int32_t t)
{
    uint32_t x = t - (s->picture_t - 1);
    if (x >= 192u * s->line_t) return 0;
    x = s->is_128 ? x % LINE_T_128 : x % LINE_T_48;     // by constants: no division
    if (x >= 128) return 0;
    int d = 6 - (x & 7);                // 6 5 4 3 2 1 0 0
    return d > 0 ? d : 0;
}

static inline void contend(z80_t *z, uint16_t a)
{
    const spectrum_t *s = machine(z);
    if (contended(s, a)) z->t += delay(s, z->t);
}

static inline void idle(z80_t *z, uint16_t a, int n)
{
    const spectrum_t *s = machine(z);
    if (contended(s, a))
        while (n--) z->t += delay(s, z->t) + 1;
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
        z->t += delay(machine(z), z->t) + 3;
    } else {
        idle(z, a, 3);
    }
}

// ---- The CPU's memory and ports

static inline uint8_t read(z80_t *z, uint16_t a)
{
    return peek(machine(z), a);
}

static inline void write(z80_t *z, uint16_t a, uint8_t v)
{
    spectrum_t *s = machine(z);
    if (a < 0x4000) return;
    uint8_t *p = s->map[a >> 14] + a;
    if ((uintptr_t)p - (uintptr_t)s->shown < 0x1b00) draw(s, z->t);     // what the ULA has read already keeps its old look
    *p = v;
}

// What is on the data bus when nothing drives it: the ULA's own reads, two bytes of picture and two
// of colours every 8 T-states
static uint8_t floating_bus(const spectrum_t *s, int32_t t)
{
    uint32_t x = t - (s->picture_t + 2);
    if (x >= 192u * s->line_t) return 0xff;
    int y = x / s->line_t, c = x % s->line_t;
    if (c >= 128 || (c & 4)) return 0xff;
    int col = (c >> 3) * 2 + ((c >> 1) & 1);
    return c & 1 ? s->shown[0x1800 + (y >> 3) * 32 + col]
                 : s->shown[((y & 0xc0) << 5 | (y & 0x07) << 8 | (y & 0x38) << 2) + col];
}

static uint8_t port_in(z80_t *z, uint16_t a)
{
    spectrum_t *s = machine(z);
    io_start(z, a);
    io_end(z, a);
    if (s->kempston >= 0 && !(a & 0xe0)) return s->kempston;
    if (s->is_128 && (a & 0xc003) == 0xc001) return ay_read(&s->ay);
    if (a & 1) return floating_bus(s, z->t - 1);
    uint8_t v = 0xbf;
    if (s->tape) {
        if (s->tape_fast && z->pc.w == 0x0564 && s->map[0] == basic_rom(s)) load_bytes(s);
        listen(s, a, z->t);
        tape_run(s, z->t);
    }
    if (s->tape_on ? s->tape->level : s->out_fe & 0x10) v |= 0x40;  // no tape: EAR follows the loudspeaker (issue 3)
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
        if ((v ^ s->out_fe) & 0x18) {
            tape_run(s, z->t);
            sound(s, z->t);
        }
        s->out_fe = v;
    }
    if (s->is_128 && !(a & 2)) {
        if (!(a & 0x8000)) {                        // 7ffdh: the banks, until bit 5 locks them
            if (!(s->page & 0x20)) {
                if ((v ^ s->page) & 8) draw(s, z->t);
                set_page(s, v);
            }
        } else if (a & 0x4000) {                    // fffdh
            s->ay.selected = v;
        } else {                                    // bffdh
            sound(s, z->t);
            ay_write(&s->ay, v);
        }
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
    s->tape_on = false;
    s->typing = 0;
    if (s->tape) tape_rewind(s->tape);
    z80_reset(&s->cpu);
    s->border = 7;
    s->out_fe = 7;
    set_page(s, 0);
    ay_reset(&s->ay);
}

void spectrum_set_model(spectrum_t *s, bool is_128)
{
    s->is_128 = is_128;
    s->line_t = models[is_128].line_t;
    s->frame_t = models[is_128].frame_t;
    s->picture_t = models[is_128].picture_t;
    s->int_t = models[is_128].int_t;
    s->t_units = models[is_128].t_units;
    s->sample_units = models[is_128].sample_units;
    s->sound_at = s->ay_t = 0;
    s->sound_left = s->sample_units;
    s->sound_sum[0] = s->sound_sum[1] = 0;
    if (s->tape) s->tape->on_128 = is_128;
    if (s->memory.rom_copy) memcpy(s->memory.rom_copy, is_128 ? s->memory.rom_128[1] : s->memory.rom_48, 0x4000);
    spectrum_reset(s);
}

void spectrum_load_tape(spectrum_t *s, tape_t *tape)
{
    s->tape_on = false;                             // the one before may be gone
    s->tape = tape;
    tape->on_128 = s->is_128;
    spectrum_reset(s);
    s->typing = 1;
}

void spectrum_init(spectrum_t *s, const spectrum_memory_t *memory)
{
    z80_init_tables();
    for (int v = 0; v < 256; v++) {
        pixel_mask[v] = 0;
        for (int x = 0; x < 8; x++)     // the leftmost pixel, bit 7, goes in the lowest 4 bits
            if (v & (0x80 >> x)) pixel_mask[v] |= 0xfu << (x * 4);
    }
    memset(s, 0, sizeof *s);
    s->memory = *memory;
    for (int i = 0; i < 8; i++) memset(s->memory.bank[i], 0, BANK_SIZE);
    s->map[1] = s->memory.bank[5] - 0x4000;
    s->map[2] = s->memory.bank[2] - 0x8000;
    s->kempston = -1;
    s->draw_t = NEVER;                  // no picture yet
    spectrum_set_model(s, false);
}

void spectrum_frame(spectrum_t *s, uint32_t *screen)
{
    z80_t *z = &s->cpu;
    s->screen = screen;
    s->draw_line = s->draw_col = 0;
    s->draw_t = screen ? line_start(s, 0) : NEVER;
    s->sound_n = 0;
    if (s->typing) type_load(s);

    // INT is only low for a moment: if interrupts are off all that time, this one is lost
    while (z->t < s->int_t && !z80_interrupt(z)) z80_step(z);
    const int32_t frame_t = s->frame_t;
    z80_run(z, frame_t);
    draw(s, frame_t);
    if (s->tape) {
        listen_frame(s);
        tape_run(s, frame_t);
        s->tape_t -= frame_t;
        s->listen_t -= frame_t;
        if (s->listen_t < -frame_t) s->listen_t = -frame_t;
    }
    sound(s, frame_t);
    s->sound_at -= frame_t * s->t_units;
    s->ay_t -= frame_t;
    z80_rebase(z, frame_t);
    s->flash_frames++;
    (void)z80_nmi;
}

#ifdef SPECTRUM_TEST
void test_step(spectrum_t *s) { z80_step(&s->cpu); }
#endif
