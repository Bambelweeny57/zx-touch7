// The on-screen joystick: a stick and a fire button, each a round picture over the border at the
// side of the Spectrum's. No ESP32 code: tested on the PC (test/joystick/).
//
// Whatever finger goes down on a side works the pad there until it is lifted, wherever it slides.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "gfx.h"
#include "keyboard.h"

#define PAD_SIZE    144             // the border's width on the LCD
#define PAD_Y       218             // its top line, on both sides; out of the keyboard's way
#define PAD_ZONE    200             // fingers this far from the side are for the pad
#define PAD_ZONE_Y  120             // and from here down: above it a tap opens the menu

// In the Kempston interface's own order
enum { JOY_RIGHT = 1, JOY_LEFT = 2, JOY_DOWN = 4, JOY_UP = 8, JOY_FIRE = 16 };
// The choices of SET_JOYSTICK_TYPE
enum { KEMPSTON, SINCLAIR_1, SINCLAIR_2, CURSOR, OWN_KEYS };

typedef struct {
    int bits;                       // what is pressed: JOY_...
    struct { int id; enum { PAD_NONE, PAD_STICK, PAD_FIRE } pad; } finger[TOUCH_MAX];
    int fingers;
} joystick_t;

extern uint8_t pad_span[PAD_SIZE][2];       // the pads are round: the first pixel of each line, and the end

void joystick_init(void);
bool joystick_wants(const touch_point_t *p);        // is it on a pad's side?
void joystick_update(joystick_t *j, const touch_point_t *points, int n, bool stick_right);
// With auto fire set, FIRE held down goes on and off by itself. Call it once for each of the Spectrum's
// frames, always with the same count; returns the bits as the Spectrum should have them
int joystick_auto_fire(int bits, int *count);
// Add what is pressed to the Spectrum's keys. Returns what the Kempston interface shows, -1: there is none
int joystick_keys(int bits, uint8_t matrix[8]);
void joystick_draw_stick(gfx_t *g, int bits);       // PAD_SIZE x PAD_SIZE
void joystick_draw_fire(gfx_t *g, int bits);
