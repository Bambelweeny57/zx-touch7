// Tests the menu (src/menu.c, gfx.c, settings.c) on the PC, and saves pictures of it as .ppm
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
#define FILE_X(c)   (12 + (c) * 392 + 190)
#define FILE_Y(r)   (68 + (r) * 50 + 23)
#define ROW_Y(r)    (68 + (r) * 50 + 22)

int main(int argc, char **argv)
{
    static _Alignas(4) uint8_t font[200000];
    FILE *f = fopen(argc > 1 ? argv[1] : "font.bin", "rb");
    if (!f || !fread(font, 1, sizeof font, f)) return 2;
    fclose(f);
    gfx_init(font);
    settings_defaults();
    static files_t files;
    menu_init(&m, bar, page, &files);
    save("bar.ppm", &m.bar);

    check("closed at first", m.view, MENU_CLOSED);
    tap(400, 300);
    check("a tap opens the bar", m.view, MENU_BAR);
    check("the Spectrum goes on", menu_pauses(&m), 0);
    tap(400, 300);
    check("a tap on the picture closes it", m.view, MENU_CLOSED);
    tap(BAR_X(1), 40);
    check("where the buttons will be: only opens it", m.view, MENU_BAR);
    tap(BAR_X(2), 40);
    check("Joystick on", setting(SET_JOYSTICK) && m.view == MENU_CLOSED, 1);
    tap(400, 300);
    save("bar_joystick.ppm", &m.bar);
    tap(BAR_X(2), 40);
    check("Joystick off", setting(SET_JOYSTICK), 0);
    tap(400, 300);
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
    check("its preview", m.page.px[140 * 800 + 305], 0xe3 >> 3 << 11 | 0xe3 >> 2 << 5 | 0xe3 >> 3);
    tap(MORE_X, ROW_Y(2));
    check("speed readout", setting(SET_SPEED), 1);
    tap(MORE_X, ROW_Y(3));
    check("machine", setting(SET_MACHINE), 1);
    for (int i = 0; i < 9; i++) tap(MORE_X, ROW_Y(6));
    check("auto fire", setting(SET_AUTO_FIRE), 4);
    save("settings_most.ppm", &m.page);
    tap(700, 445);
    check("second page", m.page_n, 1);
    save("settings_2.ppm", &m.page);
    tap(600, ROW_Y(6));
    check("the key for fire", m.view == MENU_KEY && m.key_for == SET_KEY_FIRE, 1);
    save("key.ppm", &m.page);
    tap(600, 30);
    check("Cancel", m.view == MENU_SETTINGS && setting(SET_KEY_FIRE) == 39, 1);
    tap(600, ROW_Y(6));
    tap(12 + 7 * 78 + 30, 100 + 3 * 84 + 30);
    check("M", m.view == MENU_SETTINGS && setting(SET_KEY_FIRE) == 37, 1);
    tap(700, 445);
    check("Back, where More was", m.page_n, 0);
    down(MORE_X, ROW_Y(1));
    save("settings_changed.ppm", &m.page);
    up();
    tap(100, 445);
    check("Defaults", setting(SET_VOLUME) == 7 && !setting(SET_WHITE) && !setting(SET_SPEED), 1);
    check("the preview too", m.page.px[140 * 800 + 305], 0xd7 >> 3 << 11 | 0xd7 >> 2 << 5 | 0xd7 >> 3);
    tap(600, 30);
    check("Close", m.view, MENU_CLOSED);

    // ---- The settings file
    setting_set(SET_VOLUME, 3);
    setting_set(SET_WHITE, 2);
    check("save", settings_save("test.cfg"), 1);
    settings_defaults();
    check("load", settings_load("test.cfg"), 1);
    check("volume from the file", setting(SET_VOLUME), 3);
    check("white level from the file", setting(SET_WHITE), 2);
    f = fopen("test.cfg", "w");
    fputs("rubbish\n=\nvolume=\nwhite=99\nnew=1\r\nspeed = 1\r\n", f);
    fclose(f);
    settings_load("test.cfg");
    check("no number: stays", setting(SET_VOLUME), 3);
    check("too much: the last choice", setting(SET_WHITE), 2);
    check("spaces and CR LF", setting(SET_SPEED), 1);
    check("no file", settings_load("none.cfg"), 0);

    // ---- The Games page
    char path[300];
    tap(400, 300);
    check("Games", tap(BAR_X(0), 40), MENU_OPEN_GAMES);
    menu_games(&m, "card", "card/games", "No SD card");
    check("no card: the page opens", m.view, MENU_GAMES);
    save("games_no_card.ppm", &m.page);
    tap(600, 30);
    check("and closes", m.view, MENU_CLOSED);
    menu_games(&m, "card", "card/games", NULL);
    check("folders and files", files.count, 22);
    check("folders first", !strcmp(files.name[0], "01 FAV") && files_kind(&files, 0) == FILE_FOLDER, 1);
    save("games.ppm", &m.page);
    tap(700, 445);
    check("More", m.files_page, 1);
    check("a file on the second page", tap(FILE_X(0), FILE_Y(0)), MENU_LOAD);
    check("its path", menu_path(&m, path, sizeof path) && !strcmp(path, "card/games/Game 12 with a rather long name, the 48K version.z80"), 1);
    menu_loaded(&m, "Needs a 128K Spectrum");
    check("not loaded: the page stays", m.view, MENU_GAMES);
    save("games_problem.ppm", &m.page);
    menu_loaded(&m, NULL);
    check("loaded: it closes", m.view, MENU_CLOSED);
    menu_games(&m, "card", "card/games", NULL);
    check("opens where it was", m.files_page, 1);
    tap(560, 445);
    check("Back", m.files_page, 0);
    tap(FILE_X(0), FILE_Y(0));
    check("into a folder: only what we know", files.count, 3);
    check("sorted, capitals or not", !strcmp(files.name[2], "manic.z80") && files_kind(&files, 2) == FILE_Z80, 1);
    save("games_folder.ppm", &m.page);
    check("a tape", tap(FILE_X(0), FILE_Y(1)) == MENU_LOAD && files_kind(&files, m.chosen) == FILE_TAP, 1);
    check("a snapshot", tap(FILE_X(0), FILE_Y(0)), MENU_LOAD);
    tap(100, 445);
    check("Up", !strcmp(m.folder, "card/games"), 1);
    tap(FILE_X(0), FILE_Y(1));
    check("an empty folder", files.count, 0);
    save("games_empty.ppm", &m.page);
    tap(100, 445);
    tap(100, 445);
    check("Up to the card itself", !strcmp(m.folder, "card") && files.count == 1, 1);
    tap(100, 445);
    check("and no further", strcmp(m.folder, "card"), 0);
    menu_games(&m, "card", "card/nothing", NULL);
    check("no games folder: the card itself", !strcmp(m.folder, "card") && files.count == 1, 1);
    menu_games(&m, "gone", "gone/games", NULL);
    check("a card that cannot be read", m.message && !files.count, 1);

    printf("menu: %d checks, %d failed\n", count, failed);
    return failed != 0;
}
