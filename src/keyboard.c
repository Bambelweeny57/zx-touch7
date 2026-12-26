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
#define CAPS_SHIFT      30
#define SYMBOL_SHIFT    38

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

static bool is_shift(int key) { return key == CAPS_SHIFT || key == SYMBOL_SHIFT; }

static int key_at(int x, int y)
{
    y -= KEYBOARD_TOP;
    if (x < 0 || x >= KEYBOARD_W || y < 0 || y >= KEYBOARD_H) return NONE;
    return y / KEY_H * KEYBOARD_COLS + x / KEY_W;
}

static bool still_on(int key, int x, int y)
{
    int left = key % KEYBOARD_COLS * KEY_W, top = KEYBOARD_TOP + key / KEYBOARD_COLS * KEY_H;
    return x >= left - STRAY && x < left + KEY_W + STRAY && y >= top - STRAY && y < top + KEY_H + STRAY;
}

void keyboard_update(keyboard_t *k, const touch_point_t *points, int n)
{
    keyboard_t was = *k;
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
            else k->finger[i].key = key_at(p->x, p->y);
        } else if (was.finger[old].key != NONE) {
            int key = was.finger[old].key;      // it may slide to another key
            if (!still_on(key, p->x, p->y)) key = key_at(p->x, p->y);
            k->finger[i].key = key;
            k->finger[i].used = was.finger[old].used && key == was.finger[old].key;
        }
        if (k->finger[i].key != NONE) {
            down |= 1ull << k->finger[i].key;
            other |= !is_shift(k->finger[i].key);
        }
    }
    if (!k->shown) {
        k->latched = 0;
        down = 0;
        for (int i = 0; i < n; i++) k->finger[i].key = NONE;
    }

    // A shift is used up if anything else goes down with it, before or after
    const uint64_t shifts = 1ull << CAPS_SHIFT | 1ull << SYMBOL_SHIFT;
    bool both = ((down | was.latched) & shifts) == shifts;
    for (int i = 0; i < n; i++)
        if (is_shift(k->finger[i].key) && (other || both)) k->finger[i].used = true;

    // Shifts let go of: on their own they latch, or unlatch if they were on already
    for (int i = 0; k->shown && i < was.fingers; i++) {
        int key = was.finger[i].key;
        if (key == NONE || !is_shift(key) || was.finger[i].used || down >> key & 1) continue;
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
    for (int key = 0; key < KEYBOARD_ROWS * KEYBOARD_COLS; key++)
        if (pressed >> key & 1) keyboard_press(k->matrix, key);
    k->lit = pressed | k->latched;
}
