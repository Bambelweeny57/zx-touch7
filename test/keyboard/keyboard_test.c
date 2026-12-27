// Tests the touch keyboard (src/keyboard.c) on the PC, and types into the 48K Spectrum with it
#include <stdio.h>
#include <string.h>
#include "keyboard.h"
#include "spectrum.h"
#include "../machine.h"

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

// ---- The +2's keyboard

static touch_point_t middle(int id, int key)
{
    const key_area_t a = keyboard_area(KEYBOARD_PLUS2, key);
    return (touch_point_t){ id, a.x + a.w / 2, KEYBOARD_TOP + a.y + a.h / 2 };
}

static void tap2(int key)
{
    touch1(middle(next_id++, key));
    frames(5);
    none();
    frames(5);
}

// Its keys by number, in the order of the table in keyboard.c
enum { P_TRUE, P_INV, P_1, P_0 = 11, P_BREAK, P_DELETE, P_GRAPH, P_Q, P_E = 17, P_R, P_O = 23, P_P, P_ENTER_UP, P_EXTEND, P_EDIT, P_A,
       P_D = 30, P_L = 36, P_ENTER, P_CAPS, P_CAPS_LOCK, P_Z, P_B = 44, P_M = 46, P_STOP, P_CAPS_RIGHT, P_SYM, P_SEMICOLON, P_QUOTE,
       P_LEFT, P_RIGHT, P_SPACE, P_UP, P_DOWN, P_COMMA, P_SYM_RIGHT };

static void plus2(void)
{
    k = (keyboard_t){ .shown = true, .style = KEYBOARD_PLUS2 };
    int badly = 0;
    for (int y = 0; y < KEYBOARD_H; y++)
        for (int x = 0; x < KEYBOARD_W; x++) {
            int n = 0;
            for (int key = 0; key < keyboard_keys(KEYBOARD_PLUS2); key++) {
                const key_area_t a = keyboard_area(KEYBOARD_PLUS2, key);
                n += x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h;
            }
            badly += n != 1;
        }
    check("+2: one key everywhere", badly, 0);

    // What the extra keys press, as numbers of the 48K's
    static const struct { const char *what; int key, a, b; } extra[] = {
        { "TRUE VIDEO", P_TRUE, CAPS, 2 }, { "INV VIDEO", P_INV, CAPS, 3 }, { "1", P_1, 0, 0 }, { "0", P_0, 9, 9 }, { "BREAK", P_BREAK, CAPS, 39 },
        { "DELETE", P_DELETE, CAPS, 9 }, { "GRAPH", P_GRAPH, CAPS, 8 }, { "Q", P_Q, 10, 10 }, { "P", P_P, 19, 19 },
        { "ENTER, upper half", P_ENTER_UP, 29, 29 }, { "EXTEND MODE", P_EXTEND, CAPS, SYM }, { "EDIT", P_EDIT, CAPS, 0 },
        { "A", P_A, 20, 20 }, { "L", P_L, 28, 28 }, { "ENTER", P_ENTER, 29, 29 }, { "CAPS SHIFT", P_CAPS, CAPS, CAPS },
        { "CAPS LOCK", P_CAPS_LOCK, CAPS, 1 }, { "Z", P_Z, 31, 31 }, { "M", P_M, 37, 37 }, { ".", P_STOP, SYM, 37 },
        { "CAPS SHIFT, right", P_CAPS_RIGHT, CAPS, CAPS }, { "SYMB SHIFT", P_SYM, SYM, SYM }, { ";", P_SEMICOLON, SYM, 18 },
        { "quote", P_QUOTE, SYM, 19 }, { "left", P_LEFT, CAPS, 4 }, { "right", P_RIGHT, CAPS, 7 }, { "SPACE", P_SPACE, 39, 39 },
        { "up", P_UP, CAPS, 6 }, { "down", P_DOWN, CAPS, 5 }, { "comma", P_COMMA, SYM, 36 }, { "SYMB SHIFT, right", P_SYM_RIGHT, SYM, SYM },
    };
    for (unsigned i = 0; i < sizeof extra / sizeof *extra; i++) {
        uint8_t want[8] = { 0 };
        keyboard_press(want, extra[i].a);
        keyboard_press(want, extra[i].b);
        touch1(middle(1, extra[i].key));
        check(extra[i].what, memcmp(k.matrix, want, 8), 0);
        none();
        k.latched = 0;
        none();
        check("  up again", keys_down(), 0);
    }
    check("both halves of ENTER light", (touch1(middle(1, P_ENTER)), k.lit == (1ull << P_ENTER | 1ull << P_ENTER_UP)), 1);
    none();
    touch1(middle(1, P_CAPS_RIGHT));
    none();
    check("a tapped shift: both light", k.lit == (1ull << P_CAPS | 1ull << P_CAPS_RIGHT), 1);
    touch1(middle(1, P_A));
    check("and goes down with the next key", k.matrix[0] << 4 | k.matrix[1], 0x11);
    none();
    check("then off", k.lit != 0, 0);

    // 128K: down in the menu to 128 BASIC, and a program there, a letter at a time
    new_machine(&s, true);
    frames(120);
    tap2(P_DOWN);
    tap2(P_ENTER);
    frames(50);
    static const int program[] = { P_1, P_0, P_B, P_O, P_R, P_D, P_E, P_E, P_DELETE, P_R, P_SPACE, P_1, P_ENTER, P_R, P_Q + 6, P_M - 1, P_ENTER_UP };
    for (unsigned i = 0; i < sizeof program / sizeof *program; i++) {
        tap2(program[i]);
        frames(program[i] == P_ENTER ? 40 : 6);              // the editor is busy after a line
    }
    frames(50);
    check("128 BASIC: 10 border 1, run", s.border, 1);
}

int main(void)
{
    // Show and hide
    touch1((touch_point_t){ 0, 40, 400 });
    check("no keys while hidden", keys_down(), 0);
    k.shown = true;
    touch1((touch_point_t){ 0, 45, 400 });
    check("nor from a finger that was there before", keys_down(), 0);
    none();
    check("stays shown", k.shown, 1);
    touch1((touch_point_t){ 0, 400, 100 });
    check("a tap above hides it", k.shown, 0);
    touch1((touch_point_t){ 0, 400, 100 });
    check("holding does not bring it back", k.shown, 0);
    none();
    k.shown = true;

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
    new_machine(&s, false);
    frames(120);
    static const int typing[] = { ONE, ZERO, B, ONE, SYM, Z, P, SYM, P, CAPS, H, CAPS, I, SYM, P, ENTER, R, ENTER };
    for (unsigned i = 0; i < sizeof typing / sizeof *typing; i++) tap(typing[i]);
    frames(20);
    check("BORDER 1 typed and run", s.border, 1);
    check("H printed", !memcmp((uint8_t[]){ ram[0], ram[0x100], ram[0x200], ram[0x300] }, ROM48 + 0x3d00 + ('H' - 32) * 8, 4), 1);
    // E mode by single taps: CAPS, SYMBOL, then SYMBOL + X... seen in MODE (5C41h)
    tap(CAPS);
    tap(SYM);
    check("E mode", ram[0x5c41 - 0x4000], 1);

    plus2();
    printf("keyboard: %d checks, %d failed\n", count, failed);
    return failed != 0;
}
