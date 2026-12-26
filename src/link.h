// A PC on the USB socket (the console): it can load snapshots, read the machine back, press keys and
// touch the screen. The other end is tools/link.py.
#pragma once
#include <stdint.h>
#include "esp_err.h"
#include "spectrum.h"

esp_err_t link_init(void);
// The Spectrum's task calls this between two frames, also while a menu page is open: does what the PC
// asked for. screen: the last picture
void link_serve(spectrum_t *s, const uint32_t *screen);
