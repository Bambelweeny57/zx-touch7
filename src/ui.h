// The touch screen: reads the panel, runs the menu and the keyboard and shows them, and puts the
// settings to work
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "snapshot.h"

esp_err_t ui_init(i2c_master_bus_handle_t bus);     // after display_init; runs on core 0
// The Spectrum's keys and Kempston joystick (spectrum_t): what is down now, and any that went down since
// the last call
void ui_get_keys(uint8_t keys[8], int *kempston);
bool ui_paused(void);       // a menu page is open: the Spectrum waits
bool ui_take_beep(void);    // true once after a change of volume: let it be heard
tape_t *ui_take_tape(void);     // the same for a tape; it stays until the next one is taken
// Give the Spectrum a tape. file: from heap_caps_malloc, and ours from now on. Says what is wrong, or NULL
const char *ui_insert_tape(uint8_t *file, size_t size, bool tzx);
const snapshot_t *ui_take_snapshot(void);   // once after a snapshot was loaded, otherwise NULL
// Load a file from the card, as if it was chosen on the Games page. Says what is wrong, or NULL
const char *ui_load(const char *path);
void ui_tap(int x, int y, int ms);     // as if a finger touched the LCD there
void ui_set_machine(bool is_128);      // which it is now: a 128K gets the +2's keyboard
bool ui_take_reset(void);   // true once after Reset
