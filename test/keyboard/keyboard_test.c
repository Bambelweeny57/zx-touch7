// Tests the touch keyboard (src/keyboard.c) on the PC, and types into the 48K Spectrum with it
#include <stdio.h>
#include <string.h>
#include "keyboard.h"
#include "spectrum.h"
#include "../../src/roms/roms.h"

static keyboard_t k;
static int count, failed, next_id;

static void check(const char *what, int got, int want)
{
    count++;
    if (got == want) return;
    failed++;
    printf("  %s: %x not %x\n", what, got, want);
}

static touch_point_t at(int id, int key) { return (touch_point_t){ id, key % 10 * 80 + 40, KEYBOARD_TOP + key / 10 * 64 + 32 }; }
static void touch1(touch_point_t a) { keyboard_update(&k, &a, 1); }
static void touch2(touch_point_t a, touch_point_t b) { keyboard_update(&k, (touch_point_t[]){ a, b }, 2); }
static void none(void) { keyboard_update(&k, NULL, 0); }
static int keys_down(void)
{
    int n = 0;
    for (int r = 0; r < 8; r++)
        for (int b = 0; b < 5; b++) n += k.matrix[r] >> b & 1;
    return n;
}

enum { CAPS = 30, SYM = 38, ENTER = 29, Q = 10, P = 19, Z = 31, B = 35, H = 25, I = 17, R = 13, ONE = 0, ZERO = 9 };

static spectrum_t s;
static uint32_t screen[SCREEN_WORDS];

static void frames(int n)
{
    while (n--) {
        memcpy(s.keys, k.matrix, 8);
        spectrum_frame(&s, screen);
    }
}

static void tap(int key)
{
    touch1(at(next_id++, key));
    frames(5);
    none();
    frames(5);
}

int main(void)
{
    // Show and hide
    touch1((touch_point_t){ 0, 40, 400 });
    check("a tap shows it", k.shown, 1);
    check("and presses nothing", keys_down(), 0);
    touch1((touch_point_t){ 0, 45, 400 });
    check("still nothing", keys_down(), 0);
    none();
    check("stays shown", k.shown, 1);
    touch1((touch_point_t){ 0, 400, 100 });
    check("a tap above hides it", k.shown, 0);
    touch1((touch_point_t){ 0, 400, 100 });
    check("holding does not bring it back", k.shown, 0);
    none();
    touch1((touch_point_t){ 0, 400, 100 });
    none();

    // Every key reaches its own place in the matrix
    uint64_t seen = 0;
    for (int key = 0; key < 40; key++) {
        touch1(at(1, key));
        check("one key down", keys_down(), 1);
        for (int r = 0; r < 8; r++)
            for (int b = 0; b < 5; b++)
                if (k.matrix[r] >> b & 1) seen |= 1ull << (r * 5 + b);
        none();
        if (key == CAPS || key == SYM) { touch1(at(1, key)); none(); }     // unlatch
        check("up again", keys_down(), 0);
    }
    check("40 different keys", __builtin_popcountll(seen), 40);

    // Fingers
    touch2(at(1, Q), at(2, P));
    check("two keys at once", keys_down(), 2);
    touch1(at(2, P));
    check("one let go: P stays", k.matrix[5], 1);
    none();
    touch1((touch_point_t){ 1, 78, KEYBOARD_TOP + 90 });
    touch1((touch_point_t){ 1, 88, KEYBOARD_TOP + 90 });
    check("a small slip keeps the key", k.matrix[2], 1);
    touch1((touch_point_t){ 1, 120, KEYBOARD_TOP + 90 });
    check("a real slide changes it", k.matrix[2], 2);
    none();

    // Shifts
    touch1(at(1, CAPS));
    check("held shift is down", k.matrix[0], 1);
    touch2(at(1, CAPS), at(2, Q));
    check("shift and Q", k.matrix[0] | k.matrix[2] << 4, 0x11);
    touch1(at(1, CAPS));
    none();
    check("a used shift does not latch", k.latched != 0, 0);
    touch1(at(1, SYM));
    none();
    check("a tapped shift latches", k.lit >> SYM & 1, 1);
    check("but is not down yet", keys_down(), 0);
    touch1(at(1, P));
    check("down with the next key", k.matrix[7] << 4 | k.matrix[5], 0x21);
    none();
    check("and then off", k.lit != 0, 0);
    touch1(at(1, SYM)); none();
    touch1(at(1, SYM)); none();
    check("a second tap unlatches", k.lit != 0, 0);
    touch1(at(1, CAPS)); none();
    touch1(at(1, SYM));
    check("CAPS then SYMBOL: both down", k.matrix[7] << 4 | k.matrix[0], 0x21);
    none();
    check("then both off", k.lit != 0, 0);

    // Type 10 BORDER 1: PRINT "HI", RUN it, all by single taps
    spectrum_init(&s, ROM48);
    frames(120);
    static const int typing[] = { ONE, ZERO, B, ONE, SYM, Z, P, SYM, P, CAPS, H, CAPS, I, SYM, P, ENTER, R, ENTER };
    for (unsigned i = 0; i < sizeof typing / sizeof *typing; i++) tap(typing[i]);
    frames(20);
    check("BORDER 1 typed and run", s.border, 1);
    check("H printed", !memcmp((uint8_t[]){ s.ram[0], s.ram[0x100], s.ram[0x200], s.ram[0x300] }, ROM48 + 0x3d00 + ('H' - 32) * 8, 4), 1);
    // E mode by single taps: CAPS, SYMBOL, then SYMBOL + X... seen in MODE (5C41h)
    tap(CAPS);
    tap(SYM);
    check("E mode", s.ram[0x5c41 - 0x4000], 1);

    printf("keyboard: %d checks, %d failed\n", count, failed);
    return failed != 0;
}
