// The touch keyboard: from fingers on the screen to the Spectrum's keys. No ESP32 code: tested on
// the PC (test/keyboard/). The pictures of it are keyboard.bin and keyboard_plus2.bin (tools/keyboard.py).
// There are two: the 48K's 40 keys, and for a 128K the +2's, with keys of their own for DELETE, cursors...
//
// It slides up over the bottom of the screen: the menu shows it (sets shown), a tap on the picture
// above it hides it. Several keys can be held at once. A shift tapped on its own stays on (lit) for the next
// key, so one finger is enough; CAPS SHIFT then SYMBOL SHIFT gives E mode.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define KEYBOARD_COLS   10
#define KEYBOARD_ROWS   4
#define KEY_W           80
#define KEY_H           64
#define KEYBOARD_W      (KEY_W * KEYBOARD_COLS)
#define KEYBOARD_H      (KEY_H * KEYBOARD_ROWS)
#define KEYBOARD_TOP    (480 - KEYBOARD_H)      // where it is on the screen, when shown

enum { KEYBOARD_48, KEYBOARD_PLUS2 };
#define KEYBOARD_MAX    59                      // keys; the +2's ENTER is two of them, for its shape

#define TOUCH_MAX       5
typedef struct {
    int id;                 // the same as long as the finger stays down
    int x, y;
} touch_point_t;

typedef struct {
    bool shown;
    int style;              // KEYBOARD_...; changing it: clear the rest
    uint8_t matrix[8];      // as spectrum_t.keys
    uint64_t lit;           // keys to show as down, by number
    uint64_t latched;       // shifts waiting for the next key
    struct { int id, key; bool used; } finger[TOUCH_MAX];   // key < 0: not on a key
    int fingers;
} keyboard_t;

typedef struct { int x, y, w, h; } key_area_t;          // y from the top of the keyboard
int keyboard_keys(int style);                           // how many: numbers 0 to n - 1
key_area_t keyboard_area(int style, int key);           // together they cover all of it

// The 48K's keys by number: row * 10 + column, so 0 is the "1" key and 39 is SPACE
const char *keyboard_name(int key);
void keyboard_press(uint8_t matrix[8], int key);       // add it to spectrum_t.keys

// n fingers are down now. Call it for every reading of the touch panel
void keyboard_update(keyboard_t *k, const touch_point_t *points, int n);
