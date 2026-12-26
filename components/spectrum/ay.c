#include "ay.h"
#include <string.h>

enum { NOISE_PERIOD = 6, MIXER = 7, VOLUME = 8, ENV_LOW = 11, ENV_HIGH = 12, ENV_SHAPE = 13 };

// Its volumes are steps of about 3 dB. As measured on a real AY-3-8910, 15 made 6000 (the beeper: 7667)
static const int16_t volumes[16] = { 0, 82, 123, 175, 254, 371, 508, 821, 1015, 1588, 2116, 2699, 3422, 4124, 5089, 6000 };

// How much of each channel goes to the left and the right, in 256ths
static const uint16_t pan[3][3][2] = {
    [AY_STEREO_ABC] = { { 256, 0 }, { 180, 180 }, { 0, 256 } },
    [AY_STEREO_ACB] = { { 256, 0 }, { 0, 256 }, { 180, 180 } },
    [AY_MONO] = { { 160, 160 }, { 160, 160 }, { 160, 160 } },
};

static inline uint32_t at_least_1(uint32_t v) { return v ? v : 1; }

// Ticks between two changes
static inline uint32_t tone_period(const ay_t *a, int c) { return at_least_1(a->reg[2 * c] | a->reg[2 * c + 1] << 8); }
// Above 22 kHz (games leave channels at 0, 110 kHz) only its average is heard, and going through all its
// waves would take longer than the rest of the machine
static inline bool too_high(const ay_t *a, int c) { return tone_period(a, c) < 5; }
static inline uint32_t noise_period(const ay_t *a) { return 2 * at_least_1(a->reg[NOISE_PERIOD]); }
static inline uint32_t env_period(const ay_t *a) { return 2 * at_least_1(a->reg[ENV_LOW] | a->reg[ENV_HIGH] << 8); }

// The shape's bits: 8 CONTINUE, 4 ATTACK, 2 ALTERNATE, 1 HOLD
static inline bool env_holds(const ay_t *a) { return !(a->reg[ENV_SHAPE] & 8) || a->reg[ENV_SHAPE] & 1; }

static int env_level(const ay_t *a)
{
    const int shape = a->reg[ENV_SHAPE], step = a->env_at & 15;
    bool rises = shape & 4;
    if (a->env_at >= 16) {
        if (!(shape & 8)) return 0;
        if (shape & 1) return rises != !!(shape & 2) ? 15 : 0;     // holds the end of the slope, or the opposite
        if (shape & 2) rises = !rises;
    }
    return rises ? step : 15 - step;
}

// Which channels can be heard, and whether one follows the envelope
static inline int loud(const ay_t *a) { return (a->reg[VOLUME] ? 1 : 0) | (a->reg[VOLUME + 1] ? 2 : 0) | (a->reg[VOLUME + 2] ? 4 : 0); }
static inline int with_env(const ay_t *a)
{
    return (a->reg[VOLUME] | a->reg[VOLUME + 1] | a->reg[VOLUME + 2]) & 16;
}

void ay_update(ay_t *a)
{
    // A tone or the noise that is switched off counts as 1
    int averaged = 0;
    for (int c = 0; c < 3; c++) averaged |= too_high(a, c) << c;
    averaged &= ~a->reg[MIXER];
    const int on = (a->tone | averaged | a->reg[MIXER]) & ((a->noise & 1 ? 7 : 0) | a->reg[MIXER] >> 3);
    int left = 0, right = 0;
    for (int c = 0; c < 3; c++) {
        const int v = a->reg[VOLUME + c];
        if (!v || !(on >> c & 1)) continue;
        const int level = volumes[v & 16 ? env_level(a) : v] >> (averaged >> c & 1);
        left += level * pan[a->stereo][c][0];
        right += level * pan[a->stereo][c][1];
    }
    a->left = left >> 8;
    a->right = right >> 8;
}

void ay_reset(ay_t *a)
{
    const uint8_t stereo = a->stereo;
    memset(a, 0, sizeof *a);
    a->stereo = stereo;
    a->noise = 1;
    ay_update(a);
}

static const uint8_t masks[16] = { 0xff, 0x0f, 0xff, 0x0f, 0xff, 0x0f, 0x1f, 0xff, 0x1f, 0x1f, 0x1f, 0xff, 0xff, 0x0f, 0xff, 0xff };

void ay_write(ay_t *a, uint8_t v)
{
    const int r = a->selected;
    if (r > 15) return;
    a->reg[r] = v & masks[r];
    // A counter that is past its new period starts again at once
    if (r < 6 && a->tone_count[r / 2] >= tone_period(a, r / 2)) a->tone_count[r / 2] = tone_period(a, r / 2) - 1;
    if (r == NOISE_PERIOD && a->noise_count >= noise_period(a)) a->noise_count = noise_period(a) - 1;
    if ((r == ENV_LOW || r == ENV_HIGH) && a->env_count >= env_period(a)) a->env_count = env_period(a) - 1;
    if (r == ENV_SHAPE) a->env_at = a->env_count = 0;
    ay_update(a);
}

uint8_t ay_read(const ay_t *a)
{
    const int r = a->selected;
    if (r > 15) return 0xff;
    if (r == 14 && !(a->reg[MIXER] & 0x40)) return 0xff;            // its port, as an input: nothing is connected
    return a->reg[r];
}

int ay_next(const ay_t *a)
{
    uint32_t next = 4096;
    const int heard = loud(a), tones = heard & ~a->reg[MIXER];
#define SOONER(left) do { const uint32_t l = left; if (l < next) next = l; } while (0)
    for (int c = 0; c < 3; c++)
        if (tones >> c & 1 && !too_high(a, c)) SOONER(tone_period(a, c) - a->tone_count[c]);
    if (heard & ~(a->reg[MIXER] >> 3)) SOONER(noise_period(a) - a->noise_count);
    if (with_env(a) && !(env_holds(a) && a->env_at >= 16)) SOONER(env_period(a) - a->env_count);
    return next;
}

// So many ticks on: how often a counter came round
static inline uint32_t rounds(uint32_t *count, uint32_t period, int ticks)
{
    *count += ticks;
    if (*count < period) return 0;
    const uint32_t n = *count / period;
    *count -= n * period;
    return n;
}

void ay_run(ay_t *a, int ticks)
{
    for (int c = 0; c < 3; c++) a->tone ^= (rounds(&a->tone_count[c], tone_period(a, c), ticks) & 1) << c;
    // 17 bits. When nobody hears it several rounds may pass at once: one step does for those
    if (rounds(&a->noise_count, noise_period(a), ticks)) a->noise = a->noise >> 1 | ((a->noise ^ a->noise >> 3) & 1) << 16;
    const uint32_t steps = rounds(&a->env_count, env_period(a), ticks);
    if (steps) {
        a->env_at += steps;
        if (!env_holds(a)) a->env_at &= 31;
        else if (a->env_at > 16) a->env_at = 16;
    }
    ay_update(a);
}
