// The PC sends lines of text: a command and its numbers in decimal, for some followed by "size"
// bytes of data. We answer with lines that begin with @, so that they stand out from the log:
//   hello                  @ok zx-touch7 1
//   load z80|sna|tap|tzx size crc  (data) a snapshot; or a tape, and LOAD ""
//   poke address size crc  (data) bytes into RAM
//   state | screen         @d base64... lines, then @ok size crc: a .z80 file | 400 x 240, 4 bits a pixel
//   lcd                    the same with the whole LCD: 800 x 480, RGB565
//   keys k0 ... k7 frames  hold these (spectrum_t.keys)
//   tap x y ms             a finger on the LCD
//   reset
// Anything wrong: @error why
#include "link.h"
#include "board.h"
#include "display.h"
#include "snapshot.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/usb_serial_jtag_ll.h"

#define BUFFER      (LCD_W * LCD_H * 2)
#define SCREEN_BYTES (SCREEN_WORDS * 4)

static const char *TAG = "link";
static uint8_t *buffer;                         // PSRAM, as is the snapshot
static snapshot_t *snapshot;
static TaskHandle_t task;

// The request to the Spectrum's task, which sets it back to NOTHING
static volatile enum { NOTHING, LOAD, POKE, STATE, SCREEN, KEYS, RESET } request;
static unsigned poke_at, poke_size;
static uint8_t keys[8];
static int key_frames;

void link_serve(spectrum_t *s, const uint32_t *screen)
{
    static int left;
    static uint8_t held[8];
    if (request != NOTHING) {
        switch (request) {
        case LOAD: snapshot_restore(s, snapshot); break;
        case POKE: memcpy(s->ram + poke_at - 0x4000, buffer, poke_size); break;
        case STATE: snapshot_take(snapshot, s); break;
        case SCREEN: memcpy(buffer, screen, SCREEN_BYTES); break;
        case KEYS: memcpy(held, keys, 8); left = key_frames; break;
        case RESET: spectrum_reset(s); break;
        case NOTHING: break;
        }
        request = NOTHING;
        xTaskNotifyGive(task);
    }
    if (left > 0) {
        left--;
        for (int i = 0; i < 8; i++) s->keys[i] |= held[i];
    }
}

static bool ask(int what)
{
    ulTaskNotifyTake(pdTRUE, 0);
    request = what;
    return ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
}

static void reply(const char *s)        // in one piece; the log can only come between lines
{
    char line[256];
    int n = snprintf(line, sizeof line, "\n%s\n", s);
    write(STDOUT_FILENO, line, n);
}

static bool receive(uint8_t *to, size_t size, unsigned crc)
{
    size_t got = 0;
    for (int idle = 0; got < size && idle < 1000;) {        // up to a second of nothing
        int n = usb_serial_jtag_ll_read_rxfifo(to + got, size - got < 64 ? size - got : 64);
        got += n;
        idle = n ? 0 : idle + 1;
        if (!n) vTaskDelay(1);
    }
    return got == size && esp_rom_crc32_le(0, to, size) == crc;
}

static void send(const uint8_t *data, size_t size)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char line[200];
    for (size_t at = 0; at < size;) {
        char *p = line + sprintf(line, "@d ");
        for (int i = 0; i < 45 && at < size; i++, at += 3) {
            int have = size - at < 3 ? size - at : 3;
            uint32_t v = data[at] << 16 | (have > 1 ? data[at + 1] << 8 : 0) | (have > 2 ? data[at + 2] : 0);
            *p++ = digits[v >> 18];
            *p++ = digits[v >> 12 & 63];
            *p++ = have > 1 ? digits[v >> 6 & 63] : '=';
            *p++ = have > 2 ? digits[v & 63] : '=';
        }
        *p = 0;
        reply(line);
    }
    sprintf(line, "@ok %u %lu", (unsigned)size, (unsigned long)esp_rom_crc32_le(0, data, size));
    reply(line);
}

static const char *command(const char *line)        // NULL: done, and answered with @ok
{
    static const char late[] = "the Spectrum does not answer", bad[] = "the data did not arrive";
    char kind[4];
    unsigned size, at, k[8];
    unsigned long crc;
    int x, y, n;
    if (sscanf(line, "load %3s %u %lu", kind, &size, &crc) == 3) {
        const bool tzx = !strcmp(kind, "tzx");
        if (tzx || !strcmp(kind, "tap")) {
            uint8_t *file = size <= 3000000 ? heap_caps_malloc(size + 1, MALLOC_CAP_SPIRAM) : NULL;
            if (!file) return "too big";
            if (!receive(file, size, crc)) {
                free(file);
                return bad;
            }
            const char *problem = ui_insert_tape(file, size, tzx);
            if (!problem) reply("@ok");
            return problem;
        }
        if (size > BUFFER) return "too big";
        if (!receive(buffer, size, crc)) return bad;
        const char *problem = snapshot_read(snapshot, buffer, size, !strcmp(kind, "z80"));
        if (problem) return problem;
        if (!ask(LOAD)) return late;
    } else if (sscanf(line, "poke %u %u %lu", &at, &size, &crc) == 3) {
        if (at < 0x4000 || at > 0xffff || size > 0x10000 - at) return "not in RAM";
        if (!receive(buffer, size, crc)) return bad;
        poke_at = at;
        poke_size = size;
        if (!ask(POKE)) return late;
    } else if (sscanf(line, "keys %u %u %u %u %u %u %u %u %d", k, k + 1, k + 2, k + 3, k + 4, k + 5, k + 6, k + 7, &n) == 9) {
        for (int i = 0; i < 8; i++) keys[i] = k[i] & 31;
        key_frames = n;
        if (!ask(KEYS)) return late;
    } else if (sscanf(line, "tap %d %d %d", &x, &y, &n) == 3) {
        ui_tap(x, y, n);
    } else if (!strcmp(line, "reset")) {
        if (!ask(RESET)) return late;
    } else if (!strcmp(line, "state")) {
        if (!ask(STATE)) return late;
        snapshot_write_z80(buffer, snapshot);
        send(buffer, SNAPSHOT_Z80_SIZE);
        return NULL;
    } else if (!strcmp(line, "screen")) {
        if (!ask(SCREEN)) return late;
        send(buffer, SCREEN_BYTES);
        return NULL;
    } else if (!strcmp(line, "lcd")) {
        display_picture((uint16_t *)buffer);
        send(buffer, LCD_W * LCD_H * 2);
        return NULL;
    } else if (strcmp(line, "hello")) {
        return "unknown command";
    }
    reply("@ok zx-touch7 1");
    return NULL;
}

static void link_task(void *arg)
{
    char line[100];
    int n = 0;
    for (;;) {
        // Straight from the hardware: the driver would make the log wait for a PC that is not there
        uint8_t c;
        if (!usb_serial_jtag_ll_read_rxfifo(&c, 1)) {
            vTaskDelay(pdMS_TO_TICKS(5));
        } else if (c != '\n') {
            if (n < (int)sizeof line - 1) line[n++] = c;
        } else {
            line[n] = 0;
            const char *problem = n ? command(line) : NULL;
            n = 0;
            if (problem) {
                snprintf(line, sizeof line, "@error %s", problem);
                reply(line);
            }
        }
    }
}

esp_err_t link_init(void)
{
    buffer = heap_caps_malloc(BUFFER, MALLOC_CAP_SPIRAM);
    snapshot = heap_caps_malloc(sizeof *snapshot, MALLOC_CAP_SPIRAM);
    ESP_RETURN_ON_FALSE(buffer && snapshot, ESP_ERR_NO_MEM, TAG, "no PSRAM");
    // Below ui and the Spectrum: it only gets the time they leave
    return xTaskCreatePinnedToCore(link_task, "link", 4096, NULL, 2, &task, 0) ? ESP_OK : ESP_ERR_NO_MEM;
}
