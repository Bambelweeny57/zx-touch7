// Tapes: .tap and .tzx files as the signal that comes out of the recorder. No ESP32 code.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t pilot, pilot_count, sync1, sync2, zero, one;
    uint8_t last_bits;                  // used of the last byte
    uint32_t pause_ms;
    const uint8_t *data;
    uint32_t size;
} tape_block_t;

typedef struct {
    const uint8_t *file;                // stays where it is while the tape is in use
    uint32_t size;
    bool tzx;
    bool on_128;                        // the machine is a 128K: "stop if this is a 48K" is not for it
    uint32_t at;                        // the next block in the file
    // The block being played
    enum { TAPE_IDLE, TAPE_PILOT, TAPE_SYNC1, TAPE_SYNC2, TAPE_DATA, TAPE_PULSES, TAPE_SAMPLES, TAPE_PAUSE, TAPE_SILENCE } phase;
    tape_block_t b;
    uint32_t left;                      // pulses of the phase still to come
    uint32_t byte;
    int bit;                            // of the byte, 7 first; for DATA two pulses each
    bool second;
    uint32_t loop_at;
    int loops;
    uint32_t call_at;                   // the block after the CALL, and which call of it is next
    int calls;
    bool level;                         // the signal now
    bool rested;                        // there was a pause, and nothing has been played since
} tape_t;

// NULL if the whole file makes sense, otherwise what is wrong, to show the user
const char *tape_open(tape_t *t, const uint8_t *file, size_t size, bool tzx);
void tape_rewind(tape_t *t);
bool tape_at_end(const tape_t *t);
// The next stretch of constant level: sets level, returns its T-states. 0: the tape stops here (at
// the end, or where it asks to be stopped)
int32_t tape_next(tape_t *t);
// If what comes next, or its pilot tone is now, is a block as the ROM saves them: the block, and the
// tape goes on to after it. Otherwise false
bool tape_take_standard(tape_t *t, const uint8_t **data, uint32_t *size);
