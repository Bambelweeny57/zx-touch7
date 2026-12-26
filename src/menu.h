// The menu: a bar at the top of the screen, and full screen pages. Draws into its own pictures and
// says how much of them to show; ui.c does the showing. No ESP32 code: tested on the PC (test/menu/).
//
// A tap on the picture brings the bar down, another puts it away.
#pragma once
#include <stdbool.h>
#include "gfx.h"
#include "keyboard.h"

#define MENU_W          800
#define MENU_BAR_H      92
#define MENU_PAGE_H     480

typedef enum { MENU_CLOSED, MENU_BAR, MENU_SETTINGS } menu_view_t;
typedef enum { MENU_NOTHING, MENU_KEYBOARD, MENU_RESET } menu_action_t;

typedef struct {
    menu_view_t view;
    gfx_t bar, page;                // MENU_W x MENU_BAR_H and MENU_W x MENU_PAGE_H
    int page_n;                     // of the settings, if they need several
    bool sure;                      // RESET has been tapped once
    bool touching;
    int down;                       // the button under the finger since it went down, or -1
    bool inside;                    // and whether the finger is on it now
} menu_t;

void menu_init(menu_t *m, uint16_t *bar, uint16_t *page);
// The fingers now, as for keyboard_update. A button acts when the finger leaves the screen on it
menu_action_t menu_update(menu_t *m, const touch_point_t *points, int n);
static inline bool menu_pauses(const menu_t *m) { return m->view > MENU_BAR; }     // the Spectrum waits
