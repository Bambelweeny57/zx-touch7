#include "tape.h"
#include <string.h>

#define MS          3500
#define DAMAGED     "That tape file is damaged"

static uint32_t word(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t word3(const uint8_t *p) { return word(p) | p[2] << 16; }
static uint32_t word4(const uint8_t *p) { return word(p) | word(p + 2) << 16; }

// How long the .tzx block at "at" is, its number included; 0: it goes past the end or is unknown
static uint32_t tzx_length(const tape_t *t, uint32_t at)
{
    const uint8_t *p = t->file + at + 1;
    const uint32_t have = t->size - at - 1;
    uint32_t head, body = 0;                // what holds the length, and what follows it
#define HEAD(n) do { head = (n); if (have < head) return 0; } while (0)
    switch (t->file[at]) {
    case 0x10: HEAD(4); body = word(p + 2); break;
    case 0x11: HEAD(18); body = word3(p + 15); break;
    case 0x12: HEAD(4); break;
    case 0x13: HEAD(1); body = p[0] * 2; break;
    case 0x14: HEAD(10); body = word3(p + 7); break;
    case 0x15: HEAD(8); body = word3(p + 5); break;
    case 0x20: case 0x23: case 0x24: HEAD(2); break;
    case 0x21: case 0x30: HEAD(1); body = p[0]; break;
    case 0x22: case 0x25: case 0x27: HEAD(0); break;
    case 0x26: HEAD(2); body = word(p) * 2; break;
    case 0x28: case 0x32: HEAD(2); body = word(p); break;
    case 0x31: HEAD(2); body = p[1]; break;
    case 0x33: HEAD(1); body = p[0] * 3; break;
    case 0x35: HEAD(20); body = word4(p + 16); break;
    case 0x5a: HEAD(9); break;
    default: HEAD(4); body = word4(p); break;       // 2A, 2B, 18, 19 and any later ones
    }
#undef HEAD
    return body <= have - head ? 1 + head + body : 0;
}

void tape_rewind(tape_t *t)
{
    t->at = t->tzx ? 10 : 0;
    t->phase = TAPE_IDLE;
    t->loops = 0;
    t->call_at = 0;
    t->level = t->rested = false;
}

bool tape_at_end(const tape_t *t) { return t->phase == TAPE_IDLE && t->at >= t->size; }

const char *tape_open(tape_t *t, const uint8_t *file, size_t size, bool tzx)
{
    *t = (tape_t){ .file = file, .size = size, .tzx = tzx };
    bool sound = false;                     // there is something to play
    if (tzx && (size < 10 || memcmp(file, "ZXTape!\x1a", 8))) return "Not a .tzx file";
    tape_rewind(t);
    for (uint32_t at = t->at, n; at < size; at += n) {
        if (tzx) {
            const uint8_t id = file[at];
            if (id == 0x18 || id == 0x19) return "That kind of tape is not supported";
            n = tzx_length(t, at);
            if (!n) return DAMAGED;
            if (id == 0x15 && word(file + at + 1) == 0) return DAMAGED;
            sound |= id >= 0x10 && id <= 0x15;
        } else {
            if (size - at < 2) return DAMAGED;
            n = 2 + word(file + at);
            if (n > size - at) return DAMAGED;
            sound |= n > 2;
        }
    }
    return sound ? NULL : "That tape is empty";
}

static void standard(tape_block_t *b, const uint8_t *data, uint32_t size, uint32_t pause)
{
    *b = (tape_block_t){ 2168, size && data[0] >= 128 ? 3223 : 8063, 667, 735, 855, 1710, 8, pause, data, size };
}

static uint32_t find_block(const tape_t *t, uint32_t from, int step)   // jumps count in blocks
{
    if (step >= 0) {
        while (step-- && from < t->size) from += tzx_length(t, from);
        return from;
    }
    int index = 0;
    for (uint32_t at = 10; at < from; at += tzx_length(t, at)) index++;
    if (index + step < 0) return t->size;
    return find_block(t, 10, index + step);
}

// Begin block t->b: a pilot tone, two syncs (14h has none of these), data
static bool begin(tape_t *t)
{
    if (!t->b.last_bits || t->b.last_bits > 8) t->b.last_bits = 8;
    t->byte = 0;
    t->bit = 7;
    t->second = false;
    t->left = t->b.pilot_count;
    t->phase = t->left ? TAPE_PILOT : t->b.sync1 ? TAPE_SYNC1 : t->b.size ? TAPE_DATA : TAPE_PAUSE;
    return true;
}

// Go to the next block that sounds, doing what those before it say. false: stop here
static bool next_block(tape_t *t)
{
    // a file may jump round in circles without a sound
    for (int patience = 0; t->at < t->size && patience < 10000; patience++) {
        const uint32_t here = t->at;
        const uint8_t *p = t->file + here + 1;
        if (!t->tzx) {
            const uint32_t n = word(p - 1);
            t->at += 2 + n;
            if (!n) continue;
            standard(&t->b, p + 1, n, 1000);
            return begin(t);
        }
        t->at += tzx_length(t, here);
        switch (t->file[here]) {
        case 0x10:
            standard(&t->b, p + 4, word(p + 2), word(p));
            break;
        case 0x11:
            t->b = (tape_block_t){ word(p), word(p + 10), word(p + 2), word(p + 4), word(p + 6), word(p + 8), p[12], word(p + 13), p + 18, word3(p + 15) };
            break;
        case 0x12:
            t->b = (tape_block_t){ .pilot = word(p) };
            t->left = word(p + 2);
            if (!t->left || !t->b.pilot) continue;
            t->phase = TAPE_PILOT;
            return true;
        case 0x13:
            t->b = (tape_block_t){ .data = p + 1, .size = p[0] };
            t->byte = 0;
            if (!p[0]) continue;
            t->phase = TAPE_PULSES;
            return true;
        case 0x14:
            t->b = (tape_block_t){ .zero = word(p), .one = word(p + 2), .last_bits = p[4], .pause_ms = word(p + 5), .data = p + 10, .size = word3(p + 7) };
            break;
        case 0x15:
            t->b = (tape_block_t){ .one = word(p), .pause_ms = word(p + 2), .last_bits = p[4], .data = p + 8, .size = word3(p + 5) };
            if (!t->b.last_bits || t->b.last_bits > 8) t->b.last_bits = 8;
            t->byte = 0;
            t->bit = 7;
            t->phase = t->b.size ? TAPE_SAMPLES : TAPE_PAUSE;
            return true;
        case 0x20:
            if (!word(p)) return false;             // "stop the tape"
            t->b = (tape_block_t){ .pause_ms = word(p) };
            t->phase = TAPE_PAUSE;
            return true;
        case 0x23: t->at = find_block(t, here, (int16_t)word(p) ? (int16_t)word(p) : 1); continue;
        case 0x24: t->loops = word(p); t->loop_at = t->at; continue;
        case 0x25: if (t->loops > 1) { t->loops--; t->at = t->loop_at; } continue;
        case 0x26:
            if (!word(p)) continue;
            t->call_at = here;
            t->calls = 0;
            t->at = find_block(t, here, (int16_t)word(p + 2));
            continue;
        case 0x27:
            if (!t->call_at) continue;
            p = t->file + t->call_at + 1;
            if (++t->calls < (int)word(p)) {
                t->at = find_block(t, t->call_at, (int16_t)word(p + 2 + 2 * t->calls));
            } else {
                t->at = t->call_at + tzx_length(t, t->call_at);
                t->call_at = 0;
            }
            continue;
        case 0x2a:                                  // "stop if this is a 48K"
            if (t->on_128) continue;
            return false;
        case 0x2b: if (t->at - here > 5) t->level = !p[4]; continue;    // the next edge brings it to p[4]
        default: continue;                          // texts and so on
        }
        return begin(t);
    }
    t->at = t->size;
    return false;
}

static bool past_bit(tape_t *t)             // go to the next bit; false: that was the last
{
    const int last = t->byte == t->b.size - 1 ? 8 - t->b.last_bits : 0;
    if (t->bit > last) { t->bit--; return true; }
    t->bit = 7;
    return ++t->byte < t->b.size;
}

int32_t tape_next(tape_t *t)
{
    for (;;) {
        int32_t length;
        switch (t->phase) {
        case TAPE_IDLE:
            if (!next_block(t)) return 0;
            continue;
        case TAPE_PILOT:
            length = t->b.pilot;
            if (!--t->left) t->phase = t->b.sync1 ? TAPE_SYNC1 : t->b.size ? TAPE_DATA : t->b.pause_ms ? TAPE_PAUSE : TAPE_IDLE;
            break;
        case TAPE_SYNC1:
            length = t->b.sync1;
            t->phase = TAPE_SYNC2;
            break;
        case TAPE_SYNC2:
            length = t->b.sync2;
            t->phase = t->b.size ? TAPE_DATA : TAPE_PAUSE;
            break;
        case TAPE_DATA:
            length = t->b.data[t->byte] >> t->bit & 1 ? t->b.one : t->b.zero;
            t->second = !t->second;
            if (!t->second && !past_bit(t)) t->phase = TAPE_PAUSE;
            break;
        case TAPE_PULSES:
            length = word(t->b.data + 2 * t->byte);
            if (++t->byte == t->b.size) t->phase = TAPE_IDLE;
            break;
        case TAPE_SAMPLES: {                // the level itself: put equal ones together
            const bool level = t->b.data[t->byte] >> t->bit & 1;
            length = 0;
            do {
                length += t->b.one;
                if (!past_bit(t)) { t->phase = TAPE_PAUSE; break; }
            } while ((t->b.data[t->byte] >> t->bit & 1) == level && length < 1000000);
            t->level = level;
            t->rested = false;
            return length;
        }
        case TAPE_PAUSE:                    // a last edge, and after a millisecond the signal goes low
            if (!t->b.pause_ms) { t->phase = TAPE_IDLE; continue; }
            length = MS;
            t->phase = TAPE_SILENCE;
            break;
        default:
            t->phase = TAPE_IDLE;
            t->level = false;
            if (t->b.pause_ms < 2) continue;
            t->rested = true;
            return (t->b.pause_ms - 1) * MS;
        }
        if (!length) continue;
        t->rested = false;
        t->level = !t->level;
        return length;
    }
}

static bool near(uint32_t is, uint32_t want) { return is > want * 9 / 10 && is < want * 11 / 10; }

bool tape_take_standard(tape_t *t, const uint8_t **data, uint32_t *size)
{
    if (t->phase == TAPE_PAUSE || t->phase == TAPE_SILENCE) t->phase = TAPE_IDLE;
    if (t->phase == TAPE_IDLE && !next_block(t)) return false;
    const tape_block_t *b = &t->b;
    if (t->phase != TAPE_PILOT || !b->size || !b->pilot_count || b->last_bits != 8 || !near(b->pilot, 2168) || !near(b->sync1, 667)
        || !near(b->sync2, 735) || !near(b->zero, 855) || !near(b->one, 1710)) return false;
    *data = b->data;
    *size = b->size;
    t->phase = TAPE_IDLE;
    return true;
}
