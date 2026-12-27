#include "keyboard.h"
#include <string.h>

#define NONE        (-1)
#define STRAY       16      // pixels a finger may slip off its key before it counts as another

// Key number (row * 10 + column) -> half-row and bit of the Spectrum's matrix
#define K(row, bit) ((row) << 4 | (bit))
static const uint8_t wiring[KEYBOARD_ROWS * KEYBOARD_COLS] = {
    K(3, 0), K(3, 1), K(3, 2), K(3, 3), K(3, 4), K(4, 4), K(4, 3), K(4, 2), K(4, 1), K(4, 0),   // 1-0
    K(2, 0), K(2, 1), K(2, 2), K(2, 3), K(2, 4), K(5, 4), K(5, 3), K(5, 2), K(5, 1), K(5, 0),   // Q-P
    K(1, 0), K(1, 1), K(1, 2), K(1, 3), K(1, 4), K(6, 4), K(6, 3), K(6, 2), K(6, 1), K(6, 0),   // A-ENTER
    K(0, 0), K(0, 1), K(0, 2), K(0, 3), K(0, 4), K(7, 4), K(7, 3), K(7, 2), K(7, 1), K(7, 0),   // CAPS-SPACE
};

const char *keyboard_name(int key)
{
    static const char *const names[KEYBOARD_ROWS * KEYBOARD_COLS] = {
        "1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
        "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P",
        "A", "S", "D", "F", "G", "H", "J", "K", "L", "Enter",
        "Caps", "Z", "X", "C", "V", "B", "N", "M", "Sym", "Space",
    };
    return names[key];
}

void keyboard_press(uint8_t matrix[8], int key) { matrix[wiring[key] >> 4] |= 1 << (wiring[key] & 15); }

// The +2's keys: x, row, width, and the one or two of the 48K's keys that each presses, as its own
// membrane does. tools/keyboard.py reads this table too
enum { KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_0, KEY_Q, KEY_W_, KEY_E, KEY_R, KEY_T, KEY_Y, KEY_U,
       KEY_I, KEY_O, KEY_P, KEY_A, KEY_S, KEY_D, KEY_F, KEY_G, KEY_H_, KEY_J, KEY_K, KEY_L, KEY_ENTER, KEY_CAPS, KEY_Z, KEY_X,
       KEY_C, KEY_V, KEY_B, KEY_N, KEY_M, KEY_SYM, KEY_SPACE };
static const struct { int16_t x; uint8_t row, half_w; int8_t key, with; } plus2[KEYBOARD_MAX] = {
    { 0, 0, 30, KEY_CAPS, KEY_3 }, { 60, 0, 30, KEY_CAPS, KEY_4 }, { 120, 0, 29, KEY_1, NONE },
    { 178, 0, 29, KEY_2, NONE }, { 236, 0, 29, KEY_3, NONE }, { 294, 0, 29, KEY_4, NONE },
    { 352, 0, 29, KEY_5, NONE }, { 410, 0, 29, KEY_6, NONE }, { 468, 0, 29, KEY_7, NONE },
    { 526, 0, 29, KEY_8, NONE }, { 584, 0, 29, KEY_9, NONE }, { 642, 0, 29, KEY_0, NONE },
    { 700, 0, 50, KEY_CAPS, KEY_SPACE },
    { 0, 1, 44, KEY_CAPS, KEY_0 }, { 88, 1, 30, KEY_CAPS, KEY_9 }, { 148, 1, 29, KEY_Q, NONE },
    { 206, 1, 29, KEY_W_, NONE }, { 264, 1, 29, KEY_E, NONE }, { 322, 1, 29, KEY_R, NONE },
    { 380, 1, 29, KEY_T, NONE }, { 438, 1, 29, KEY_Y, NONE }, { 496, 1, 29, KEY_U, NONE },
    { 554, 1, 29, KEY_I, NONE }, { 612, 1, 29, KEY_O, NONE }, { 670, 1, 29, KEY_P, NONE },
    { 728, 1, 36, KEY_ENTER, NONE },
    { 0, 2, 50, KEY_CAPS, KEY_SYM }, { 100, 2, 31, KEY_CAPS, KEY_1 }, { 162, 2, 29, KEY_A, NONE },
    { 220, 2, 29, KEY_S, NONE }, { 278, 2, 29, KEY_D, NONE }, { 336, 2, 29, KEY_F, NONE },
    { 394, 2, 29, KEY_G, NONE }, { 452, 2, 29, KEY_H_, NONE }, { 510, 2, 29, KEY_J, NONE },
    { 568, 2, 29, KEY_K, NONE }, { 626, 2, 29, KEY_L, NONE }, { 684, 2, 58, KEY_ENTER, NONE },
    { 0, 3, 64, KEY_CAPS, NONE }, { 128, 3, 31, KEY_CAPS, KEY_2 }, { 190, 3, 29, KEY_Z, NONE },
    { 248, 3, 29, KEY_X, NONE }, { 306, 3, 29, KEY_C, NONE }, { 364, 3, 29, KEY_V, NONE },
    { 422, 3, 29, KEY_B, NONE }, { 480, 3, 29, KEY_N, NONE }, { 538, 3, 29, KEY_M, NONE },
    { 596, 3, 29, KEY_SYM, KEY_M }, { 654, 3, 73, KEY_CAPS, NONE },
    { 0, 4, 31, KEY_SYM, NONE }, { 62, 4, 29, KEY_SYM, KEY_O }, { 120, 4, 29, KEY_SYM, KEY_P },
    { 178, 4, 29, KEY_CAPS, KEY_5 }, { 236, 4, 29, KEY_CAPS, KEY_8 }, { 294, 4, 135, KEY_SPACE, NONE },
    { 564, 4, 29, KEY_CAPS, KEY_7 }, { 622, 4, 29, KEY_CAPS, KEY_6 }, { 680, 4, 29, KEY_SYM, KEY_N },
    { 738, 4, 31, KEY_SYM, NONE },
};

#define PLUS2_H         (KEYBOARD_H / 5)

int keyboard_keys(int style) { return style == KEYBOARD_PLUS2 ? KEYBOARD_MAX : KEYBOARD_ROWS * KEYBOARD_COLS; }

key_area_t keyboard_area(int style, int key)
{
    if (style == KEYBOARD_48) return (key_area_t){ key % KEYBOARD_COLS * KEY_W, key / KEYBOARD_COLS * KEY_H, KEY_W, KEY_H };
    const int row = plus2[key].row, h = row < 4 ? PLUS2_H : KEYBOARD_H - 4 * PLUS2_H;
    return (key_area_t){ plus2[key].x, row * PLUS2_H, plus2[key].half_w * 2, h };
}

// The first key that does the same, for the ones there are two of
static int first_like(int style, int key)
{
    int i = 0;
    if (style == KEYBOARD_48) return key;
    while (plus2[i].key != plus2[key].key || plus2[i].with != plus2[key].with) i++;
    return i;
}

// The shift key of that name: KEY_CAPS or KEY_SYM
static int find_shift(int style, int name)
{
    int i = 0;
    while (style != KEYBOARD_48 && (plus2[i].key != name || plus2[i].with != NONE)) i++;
    return style == KEYBOARD_48 ? name : i;
}

static bool on_key(int style, int key, int x, int y, int stray)
{
    const key_area_t a = keyboard_area(style, key);
    y -= KEYBOARD_TOP;
    return x >= a.x - stray && x < a.x + a.w + stray && y >= a.y - stray && y < a.y + a.h + stray;
}

static int key_at(int style, int x, int y)
{
    for (int key = 0; key < keyboard_keys(style); key++)
        if (on_key(style, key, x, y, 0)) return first_like(style, key);
    return NONE;
}

static bool still_on(int style, int key, int x, int y)
{
    for (int i = key; i < keyboard_keys(style); i++)
        if (first_like(style, i) == key && on_key(style, i, x, y, STRAY)) return true;
    return false;
}

void keyboard_update(keyboard_t *k, const touch_point_t *points, int n)
{
    keyboard_t was = *k;
    const int style = k->style, keys = keyboard_keys(style);
    const int caps = find_shift(style, KEY_CAPS), symbol = find_shift(style, KEY_SYM);
#define IS_SHIFT(key) ((key) == caps || (key) == symbol)
    uint64_t down = 0;
    bool other = false;                         // a key that is not a shift is down
    if (n > TOUCH_MAX) n = TOUCH_MAX;
    k->fingers = n;

    for (int i = 0; i < n; i++) {
        const touch_point_t *p = &points[i];
        int old = 0;
        while (old < was.fingers && was.finger[old].id != p->id) old++;
        k->finger[i].id = p->id;
        k->finger[i].key = NONE;
        k->finger[i].used = false;
        if (old == was.fingers) {               // a new finger
            if (!was.shown) continue;
            if (p->y < KEYBOARD_TOP) k->shown = false;
            else k->finger[i].key = key_at(style, p->x, p->y);
        } else if (was.finger[old].key != NONE) {
            int key = was.finger[old].key;      // it may slide to another key
            if (!still_on(style, key, p->x, p->y)) key = key_at(style, p->x, p->y);
            k->finger[i].key = key;
            k->finger[i].used = was.finger[old].used && key == was.finger[old].key;
        }
        if (k->finger[i].key != NONE) {
            down |= 1ull << k->finger[i].key;
            other |= !IS_SHIFT(k->finger[i].key);
        }
    }
    if (!k->shown) {
        k->latched = 0;
        down = 0;
        for (int i = 0; i < n; i++) k->finger[i].key = NONE;
    }

    // A shift is used up if anything else goes down with it, before or after
    const uint64_t shifts = 1ull << caps | 1ull << symbol;
    bool both = ((down | was.latched) & shifts) == shifts;
    for (int i = 0; i < n; i++)
        if (IS_SHIFT(k->finger[i].key) && (other || both)) k->finger[i].used = true;

    // Shifts let go of: on their own they latch, or unlatch if they were on already
    for (int i = 0; k->shown && i < was.fingers; i++) {
        int key = was.finger[i].key;
        if (key == NONE || !IS_SHIFT(key) || was.finger[i].used || down >> key & 1) continue;
        bool still_down = false;
        for (int j = 0; j < n; j++) still_down |= points[j].id == was.finger[i].id;
        if (!still_down) k->latched ^= 1ull << key;
    }

    // Latched shifts go down with the next key (or the other shift), and up again with it
    uint64_t pressed = down;
    if (other || both) pressed |= k->latched;
    bool was_in_use = false;
    for (int row = 0; row < 8; row++) was_in_use |= was.matrix[row] != 0;
    if (k->latched && was_in_use && !(other || both)) {
        // the key they were for has just gone up
        uint64_t before = 0;
        for (int i = 0; i < was.fingers; i++)
            if (was.finger[i].key != NONE) before |= 1ull << was.finger[i].key;
        bool before_other = before & ~shifts, before_both = ((before | was.latched) & shifts) == shifts;
        if (before_other || before_both) k->latched = 0;
    }

    memset(k->matrix, 0, sizeof k->matrix);
    k->lit = 0;
    for (int key = 0; key < keys; key++) {
        const int like = first_like(style, key);
        if ((pressed | k->latched) >> like & 1) k->lit |= 1ull << key;
        if (!(pressed >> key & 1)) continue;
        keyboard_press(k->matrix, style == KEYBOARD_48 ? key : plus2[key].key);
        if (style != KEYBOARD_48 && plus2[key].with != NONE) keyboard_press(k->matrix, plus2[key].with);
    }
}
