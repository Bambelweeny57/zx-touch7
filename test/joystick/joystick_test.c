// Tests the on-screen joystick (src/joystick.c) on the PC
#include <stdio.h>
#include <string.h>
#include "joystick.h"
#include "settings.h"

static joystick_t j;
static int count, failed;

static void check(const char *what, int got, int want)
{
    count++;
    if (got == want) return;
    failed++;
    printf("  %s: %x not %x\n", what, got, want);
}

static int one(int id, int x, int y) { joystick_update(&j, &(touch_point_t){ id, x, y }, 1, false); return j.bits; }
static int up(void) { joystick_update(&j, NULL, 0, false); return j.bits; }

static int keys(int type, int bits, int row)        // what it does to a half-row; -1: a key in another one
{
    uint8_t m[8] = { 0 };
    setting_set(SET_JOYSTICK_TYPE, type);
    check("no Kempston", joystick_keys(bits, m), -1);
    int got = m[row];
    m[row] = 0;
    for (int i = 0; i < 8; i++) if (m[i]) return -1;
    return got;
}

int main(int argc, char **argv)
{
    static _Alignas(4) uint8_t font[200000];
    FILE *f = fopen(argc > 1 ? argv[1] : "font.bin", "rb");
    if (!f || !fread(font, 1, sizeof font, f)) return 2;
    fclose(f);
    gfx_init(font);
    settings_defaults();
    joystick_init();
    enum { X = 72, Y = PAD_Y + 72 };

    check("centre", one(1, X + 5, Y - 5), 0);
    check("right", one(1, X + 50, Y + 10), JOY_RIGHT);
    check("left", one(1, X - 50, Y - 20), JOY_LEFT);
    check("up", one(1, X + 15, Y - 50), JOY_UP);
    check("down", one(1, X, Y + 50), JOY_DOWN);
    check("up and right", one(1, X + 40, Y - 40), JOY_UP | JOY_RIGHT);
    check("down and left", one(1, X - 40, Y + 30), JOY_DOWN | JOY_LEFT);
    check("slid far away: still the stick", one(1, 500, Y), JOY_RIGHT);
    joystick_update(&j, (touch_point_t[]){ { 1, X - 50, Y }, { 2, 740, 300 } }, 2, false);
    check("and fire", j.bits, JOY_LEFT | JOY_FIRE);
    joystick_update(&j, (touch_point_t[]){ { 2, 740, 300 }, { 1, X + 50, Y } }, 2, false);
    check("in another order", j.bits, JOY_RIGHT | JOY_FIRE);
    check("only fire is left", one(2, 740, 300), JOY_FIRE);
    check("lifted", up(), 0);
    check("a finger in the middle", one(3, 400, 300), 0);
    check("does nothing at the side either", one(3, 740, 300), 0);
    up();
    joystick_update(&j, &(touch_point_t){ 4, 728 - 50, Y }, 1, true);
    check("stick on the right", j.bits, JOY_LEFT);
    joystick_update(&j, &(touch_point_t){ 5, 60, Y }, 1, true);
    check("fire on the left", j.bits, JOY_FIRE);
    check("the top corners are the menu's", joystick_wants(&(touch_point_t){ 0, 20, 50 }), 0);
    check("so is the middle", joystick_wants(&(touch_point_t){ 0, 400, 300 }), 0);

    uint8_t m[8] = { 0 };
    check("Kempston", joystick_keys(JOY_UP | JOY_FIRE, m), 0x18);
    // Auto fire, held for a second: 50 frames
    static const int shots[5] = { 1, 5, 9, 13, 25 };       // 3 + 3 frames: 8.3, and the ninth has begun
    for (int speed = 0; speed < 5; speed++) {
        setting_set(SET_AUTO_FIRE, speed);
        int count = 0, n = 0, was = 0;
        joystick_auto_fire(0, &count);
        for (int i = 0; i < 50; i++) {
            const int now = joystick_auto_fire(JOY_LEFT | JOY_FIRE, &count);
            check("the stick is left alone", now & JOY_LEFT, JOY_LEFT);
            n += !was && now & JOY_FIRE;
            was = now & JOY_FIRE;
        }
        check("shots in a second", n, shots[speed]);
        joystick_auto_fire(0, &count);
        check("a tap fires at once", joystick_auto_fire(JOY_FIRE, &count), JOY_FIRE);
        check("and only then", joystick_auto_fire(0, &count), 0);
    }
    setting_set(SET_AUTO_FIRE, 0);
    for (int i = 0; i < 8; i++) check("and no keys", m[i], 0);
    // Half-row 3 is 1 2 3 4 5 (bits 0-4), half-row 4 is 0 9 8 7 6
    check("Sinclair 1 left: 6", keys(SINCLAIR_1, JOY_LEFT, 4), 16);
    check("Sinclair 1 right: 7", keys(SINCLAIR_1, JOY_RIGHT, 4), 8);
    check("Sinclair 1 down: 8", keys(SINCLAIR_1, JOY_DOWN, 4), 4);
    check("Sinclair 1 up: 9", keys(SINCLAIR_1, JOY_UP, 4), 2);
    check("Sinclair 1 fire: 0", keys(SINCLAIR_1, JOY_FIRE, 4), 1);
    check("Sinclair 2 left: 1", keys(SINCLAIR_2, JOY_LEFT, 3), 1);
    check("Sinclair 2 right: 2", keys(SINCLAIR_2, JOY_RIGHT, 3), 2);
    check("Sinclair 2 down: 3", keys(SINCLAIR_2, JOY_DOWN, 3), 4);
    check("Sinclair 2 up: 4", keys(SINCLAIR_2, JOY_UP, 3), 8);
    check("Sinclair 2 fire: 5", keys(SINCLAIR_2, JOY_FIRE, 3), 16);
    check("Cursor left: 5", keys(CURSOR, JOY_LEFT, 3), 16);
    check("Cursor down: 6", keys(CURSOR, JOY_DOWN, 4), 16);
    check("Cursor up: 7", keys(CURSOR, JOY_UP, 4), 8);
    check("Cursor right: 8", keys(CURSOR, JOY_RIGHT, 4), 4);
    check("Cursor fire: 0", keys(CURSOR, JOY_FIRE, 4), 1);
    check("Own keys left and right: O P", keys(OWN_KEYS, JOY_LEFT | JOY_RIGHT, 5), 3);
    check("Own keys up: Q", keys(OWN_KEYS, JOY_UP, 2), 1);
    check("Own keys down: A", keys(OWN_KEYS, JOY_DOWN, 1), 1);
    check("Own keys fire: SPACE", keys(OWN_KEYS, JOY_FIRE, 7), 1);

    // Pictures: at rest and pressed, over a red border
    static uint16_t px[2][PAD_SIZE * PAD_SIZE];
    gfx_t stick = { px[0], PAD_SIZE, PAD_SIZE }, fire = { px[1], PAD_SIZE, PAD_SIZE };
    static const int shown[4] = { 0, JOY_LEFT | JOY_FIRE, JOY_UP | JOY_RIGHT, JOY_DOWN };
    f = fopen("pads.ppm", "wb");
    fprintf(f, "P6 %d %d 255\n", PAD_SIZE * 2, PAD_SIZE * 4);
    for (int i = 0; i < 4; i++) {
        joystick_draw_stick(&stick, shown[i]);
        joystick_draw_fire(&fire, shown[i]);
        for (int y = 0; y < PAD_SIZE; y++)
            for (int x = 0; x < PAD_SIZE * 2; x++) {
                int at = x % PAD_SIZE, c = at >= pad_span[y][0] && at < pad_span[y][1] ? px[x / PAD_SIZE][y * PAD_SIZE + at] : 0xd000;
                fputc((c >> 11) * 255 / 31, f);
                fputc((c >> 5 & 63) * 255 / 63, f);
                fputc((c & 31) * 255 / 31, f);
            }
    }
    fclose(f);
    printf("joystick: %d checks, %d failed\n", count, failed);
    return failed != 0;
}
