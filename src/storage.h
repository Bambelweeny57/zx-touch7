// The SD card (SPI, its chip select on the CH422G)
#pragma once

#define STORAGE_ROOT "/sd"          // where its files are, for fopen and so on

// Make sure there is a card that can be read, also after it was changed. NULL if so, otherwise what
// is wrong, to show the user. Uses the I2C bus. *fresh: it was not there before this call
#include <stdbool.h>
const char *storage_ready(bool *fresh);
