// Tests the menu (src/menu.c, gfx.c, settings.c) on the PC, and saves pictures of it as .ppm
#include <stdio.h>
#include <stdlib.h>
#include "menu.h"
#include "settings.h"

static menu_t m;
static uint16_t bar[MENU_W * MENU_BAR_H], page[MENU_W * MENU_PAGE_H];
static int count, failed;

static void check(const char *what, int got, int want)
{
    count++;
    if (got == want) return;
    failed++;
    printf("  %s: %d not %d\n", what, got, want);
}

static void save(const char *name, const gfx_t *g)
{
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 %d %d 255\n", g->w, g->h);
    for (int i = 0; i < g->w * g->h; i++) {
        int c = g->px[i];
        fputc((c >> 11) * 255 / 31, f);
        fputc((c >> 5 & 63) * 255 / 63, f);
        fputc((c & 31) * 255 / 31, f);
    }
    fclose(f);
}

static void down(int x, int y) { menu_update(&m, &(touch_point_t){ 0, x, y }, 1); }
static menu_action_t up(void) { return menu_update(&m, NULL, 0); }
static menu_action_t tap(int x, int y) { down(x, y); return up(); }

#define BAR_X(b)    (10 + (b) * 137 + 64)
#define LESS_X      460
#define MORE_X      740
#define ROW_Y(r)    (68 + (r) * 68 + 30)

int main(int argc, char **argv)
{
    static _Alignas(4) uint8_t font[200000];
    FILE *f = fopen(argc > 1 ? argv[1] : "font.bin", "rb");
    if (!f || !fread(font, 1, sizeof font, f)) return 2;
    fclose(f);
    gfx_init(font);
    settings_defaults();
    menu_init(&m, bar, page);
    save("bar.ppm", &m.bar);

    check("closed at first", m.view, MENU_CLOSED);
    tap(400, 300);
    check("a tap opens the bar", m.view, MENU_BAR);
    check("the Spectrum goes on", menu_pauses(&m), 0);
    tap(400, 300);
    check("a tap on the picture closes it", m.view, MENU_CLOSED);
    tap(BAR_X(1), 40);
    check("where the buttons will be: only opens it", m.view, MENU_BAR);
    check("Games is not ready", tap(BAR_X(0), 40) == MENU_NOTHING && m.view == MENU_BAR, 1);
    check("Keyboard", tap(BAR_X(1), 40), MENU_KEYBOARD);
    check("closes the bar", m.view, MENU_CLOSED);

    tap(400, 300);
    down(BAR_X(1), 40);
    save("bar_pressed.ppm", &m.bar);
    down(400, 300);
    check("sliding off a button cancels it", up(), MENU_NOTHING);
    check("and leaves the bar", m.view, MENU_BAR);
    check("Reset asks", tap(BAR_X(4), 40), MENU_NOTHING);
    save("bar_sure.ppm", &m.bar);
    check("then resets", tap(BAR_X(4), 40), MENU_RESET);
    tap(400, 300);
    tap(BAR_X(4), 40);
    tap(400, 300);
    tap(400, 300);
    check("closing it forgets the question", tap(BAR_X(4), 40), MENU_NOTHING);

    tap(BAR_X(3), 40);
    check("Settings", m.view, MENU_SETTINGS);
    check("the Spectrum waits", menu_pauses(&m), 1);
    save("settings.ppm", &m.page);
    tap(MORE_X, ROW_Y(0));
    check("volume up", setting(SET_VOLUME), 8);
    for (int i = 0; i < 20; i++) tap(MORE_X, ROW_Y(0));
    check("up to 10", setting(SET_VOLUME), 10);
    for (int i = 0; i < 20; i++) tap(LESS_X, ROW_Y(0));
    check("down to 0", setting(SET_VOLUME), 0);
    tap(MORE_X, ROW_Y(1));
    check("white level", setting(SET_WHITE), 1);
    check("its preview", m.page.px[150 * 800 + 305], 0xe3 >> 3 << 11 | 0xe3 >> 2 << 5 | 0xe3 >> 3);
    tap(MORE_X, ROW_Y(2));
    check("speed readout", setting(SET_SPEED), 1);
    down(MORE_X, ROW_Y(1));
    save("settings_changed.ppm", &m.page);
    up();
    tap(100, 445);
    check("Defaults", setting(SET_VOLUME) == 7 && !setting(SET_WHITE) && !setting(SET_SPEED), 1);
    check("the preview too", m.page.px[150 * 800 + 305], 0xd7 >> 3 << 11 | 0xd7 >> 2 << 5 | 0xd7 >> 3);
    tap(600, 30);
    check("Close", m.view, MENU_CLOSED);

    printf("menu: %d checks, %d failed\n", count, failed);
    return failed != 0;
}
