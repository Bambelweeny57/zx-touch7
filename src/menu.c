#include "menu.h"
#include "settings.h"
#include <stdio.h>
#include <string.h>

// TouchDuino's colours
#define BACK_TOP    0x0a1020
#define BACK_BOTTOM 0x1a2740
#define TEXT        0xffffff
#define DIM         0x5a6475
#define SOFT        0x9aa8c0
#define WARN        0xffc864
static const glass_t PANEL = { 0x223352, 0x0e1628, 0xa8c4ff, 5 };
static const glass_t BUTTON = { 0x46597f, 0x1a253c, 0xffffff, 6 };
static const glass_t PRESSED = { 0x1d4fa8, 0x3a8ef0, 0xffffff, 9 };     // lit from below: pushed in
static const glass_t CLOSING = { 0x3a8ef0, 0x1d4fa8, 0xffffff, 8 };
static const glass_t DANGER = { 0xf05a50, 0x8c1c18, 0xffffff, 8 };
static const glass_t OFF = { 0x2a3040, 0x1b202b, 0xffffff, 2 };

// ---- The bar

enum { GAMES, KEYBOARD, JOYSTICK, SETTINGS, RESET, BAR_BUTTONS };
static const char *const bar_names[BAR_BUTTONS] = { "Games", "Keyboard", "Joystick", "Settings", "Reset" };
static const bool bar_ready[BAR_BUTTONS] = { [GAMES] = true, [KEYBOARD] = true, [JOYSTICK] = true, [SETTINGS] = true, [RESET] = true };

static const char *const bar_icons[BAR_BUTTONS] = { ICON_TAPE, ICON_KEYBOARD, ICON_JOYSTICK, ICON_GEAR, ICON_RESET };

static rect_t bar_rect(int b) { return (rect_t){ 10 + b * 137, 8, 129, MENU_BAR_H - 20 }; }

// ---- The Settings page

#define HEAD_H      64
#define ROW_H       68
#define ROWS        5
#define PAGES       ((SETTINGS_SHOWN + ROWS - 1) / ROWS)
// Buttons: < and > for each row, then these
enum { CLOSE = 2 * ROWS, DEFAULTS, PREVIOUS, NEXT, PAGE_BUTTONS };

static rect_t row_rect(int row) { return (rect_t){ 12, HEAD_H + 4 + row * ROW_H, MENU_W - 24, ROW_H - 8 }; }

static rect_t page_rect(int b)
{
    const int foot = MENU_PAGE_H - 60;
    if (b < 2 * ROWS) {
        rect_t r = row_rect(b / 2);
        return (rect_t){ b & 1 ? r.x + r.w - 92 : r.x + r.w - 372, r.y + 4, 88, r.h - 8 };
    }
    switch (b) {
    case CLOSE: return (rect_t){ MENU_W - 268, 8, 140, HEAD_H - 14 };
    case DEFAULTS: return (rect_t){ 12, foot, 180, 50 };
    case PREVIOUS: return (rect_t){ MENU_W - 292, foot, 130, 50 };
    default: return (rect_t){ MENU_W - 142, foot, 130, 50 };
    }
}

static int setting_of(const menu_t *m, int row) { return m->page_n * ROWS + row; }

static bool key_row(const menu_t *m, int row)        // one wide button instead of < and >
{
    int s = setting_of(m, row);
    return s < SETTINGS_SHOWN && settings_info[s].is_key;
}

static rect_t button_rect(const menu_t *m, int b)
{
    rect_t r = page_rect(b);
    if (b < 2 * ROWS && key_row(m, b / 2)) r.w = 368;
    return r;
}

static bool page_has(const menu_t *m, int b)
{
    if (b < 2 * ROWS) return setting_of(m, b / 2) < SETTINGS_SHOWN && !(b & 1 && key_row(m, b / 2));
    if (b == PREVIOUS) return m->page_n > 0;
    if (b == NEXT) return m->page_n < PAGES - 1;
    return true;
}

static bool can_step(const menu_t *m, int b)        // < and >: not at the end already
{
    int s = setting_of(m, b / 2);
    if (settings_info[s].is_key) return true;
    return b & 1 ? setting(s) < settings_info[s].count - 1 : setting(s) > 0;
}

// ---- Drawing

// The background inside r: buttons have soft corners, so it has to be put back before each is drawn
static void back(gfx_t *g, rect_t r) { gfx_gradient(g, r, 0, g->h, BACK_TOP, BACK_BOTTOM); }

// A button's face: a shadow under it, or, pressed, moved down onto that. Returns where its text goes
static rect_t face(gfx_t *g, rect_t r, const glass_t *look)
{
    static const glass_t shadow = { 0x04070e, 0x04070e, 0x04070e, 0 };
    if (look == &PRESSED) {
        r.y += 2;
    } else {
        gfx_glass(g, (rect_t){ r.x, r.y + 3, r.w, r.h }, 12, &shadow);
    }
    gfx_glass(g, r, 12, look);
    return r;
}

static void icon_and_text(gfx_t *g, rect_t r, colour_t colour, const char *icon, const char *s)
{
    int w = gfx_text_width(FONT_ICONS, icon) + 6 + gfx_text_width(FONT_SMALL, s), x = r.x + (r.w - w) / 2;
    gfx_text(g, (rect_t){ x, r.y, 40, r.h }, FONT_ICONS, ALIGN_LEFT, colour, icon);
    gfx_text(g, (rect_t){ x, r.y, w, r.h }, FONT_SMALL, ALIGN_RIGHT, colour, s);
}

static void draw_bar_button(menu_t *m, int b)
{
    gfx_t *g = &m->bar;
    rect_t r = bar_rect(b);
    bool pressed = m->view == MENU_BAR && m->down == b && m->inside, sure = b == RESET && m->sure;
    bool on = b == JOYSTICK && setting(SET_JOYSTICK);
    colour_t text = bar_ready[b] ? TEXT : DIM;
    back(g, (rect_t){ r.x, r.y, r.w, r.h + 3 });
    r = face(g, r, pressed ? &PRESSED : sure ? &DANGER : on ? &CLOSING : bar_ready[b] ? &BUTTON : &OFF);
    gfx_text(g, (rect_t){ r.x, r.y + 6, r.w, 36 }, FONT_ICONS, ALIGN_CENTRE, text, bar_icons[b]);
    gfx_text(g, (rect_t){ r.x, r.y + 42, r.w, 26 }, FONT_SMALL, ALIGN_CENTRE, text, sure ? "Sure?" : bar_names[b]);
}

static void draw_bar(menu_t *m)
{
    gfx_t *g = &m->bar;
    back(g, (rect_t){ 0, 0, MENU_W, MENU_BAR_H });
    gfx_stripes(g, (rect_t){ 0, 0, MENU_W, MENU_BAR_H - 2 }, 748, 14);
    gfx_fill(g, (rect_t){ 0, MENU_BAR_H - 2, MENU_W, 1 }, 0x5f7299);       // its lower edge catches the light
    gfx_fill(g, (rect_t){ 0, MENU_BAR_H - 1, MENU_W, 1 }, 0x04070e);
    for (int b = 0; b < BAR_BUTTONS; b++) draw_bar_button(m, b);
}

static void draw_page_button(menu_t *m, int b)
{
    if (!page_has(m, b)) return;
    gfx_t *g = &m->page;
    rect_t r = button_rect(m, b), under = { r.x, r.y, r.w, r.h + 3 };
    const glass_t *pressed = m->down == b && m->inside ? &PRESSED : NULL;
    if (b < 2 * ROWS) {
        rect_t row = row_rect(b / 2);
        bool can = can_step(m, b);
        gfx_gradient(g, under, row.y, row.h, PANEL.top, PANEL.bottom);
        r = face(g, r, !can ? &OFF : pressed ? pressed : &BUTTON);
        if (key_row(m, b / 2)) gfx_text(g, r, FONT_SMALL, ALIGN_CENTRE, TEXT, keyboard_name(setting(setting_of(m, b / 2))));
        else gfx_text(g, r, FONT_ICONS, ALIGN_CENTRE, can ? TEXT : DIM, b & 1 ? ICON_RIGHT : ICON_LEFT);
        return;
    }
    back(g, under);
    r = face(g, r, pressed ? pressed : b == CLOSE ? &CLOSING : &BUTTON);
    switch (b) {
    case CLOSE: icon_and_text(g, r, TEXT, ICON_TICK, "Done"); break;
    case DEFAULTS: icon_and_text(g, r, TEXT, ICON_RESET, "Defaults"); break;
    case PREVIOUS: icon_and_text(g, r, TEXT, ICON_LEFT, "Back"); break;
    case NEXT: icon_and_text(g, r, TEXT, ICON_RIGHT, "More"); break;
    }
}

static void draw_value(menu_t *m, int row)
{
    if (key_row(m, row)) {
        draw_page_button(m, 2 * row);
        return;
    }
    char s[32];
    rect_t l = page_rect(2 * row), r = page_rect(2 * row + 1), p = row_rect(row);
    rect_t v = { l.x + l.w + 4, l.y, r.x - l.x - l.w - 8, l.h };
    setting_text(setting_of(m, row), s, sizeof s);
    gfx_gradient(&m->page, v, p.y, p.h, PANEL.top, PANEL.bottom);
    gfx_text(&m->page, v, FONT_SMALL, ALIGN_CENTRE, TEXT, s);
    if (setting_of(m, row) == SET_WHITE) {          // what it looks like: Spectrum paper and ink
        rect_t box = { l.x - 116, p.y + 10, 96, p.h - 20 };
        gfx_fill(&m->page, (rect_t){ box.x - 1, box.y - 1, box.w + 2, box.h + 2 }, 0x04070e);
        gfx_fill(&m->page, box, setting_white() * 0x010101u);
        gfx_text(&m->page, box, FONT_SMALL, ALIGN_CENTRE, 0x000000, "White");
    }
    draw_page_button(m, 2 * row);
    draw_page_button(m, 2 * row + 1);
}

static void draw_settings(menu_t *m)
{
    gfx_t *g = &m->page;
    back(g, (rect_t){ 0, 0, MENU_W, MENU_PAGE_H });
    gfx_stripes(g, (rect_t){ 0, 0, MENU_W, HEAD_H }, 734, 14);
    gfx_text(g, (rect_t){ 20, 0, 40, HEAD_H }, FONT_ICONS, ALIGN_LEFT, TEXT, ICON_GEAR);
    gfx_text(g, (rect_t){ 64, 0, 400, HEAD_H }, FONT_BIG, ALIGN_LEFT, TEXT, "Settings");
    for (int row = 0; row < ROWS && setting_of(m, row) < SETTINGS_SHOWN; row++) {
        const setting_info_t *s = &settings_info[setting_of(m, row)];
        rect_t r = row_rect(row);
        gfx_glass(g, r, 12, &PANEL);
        gfx_text(g, (rect_t){ r.x + 16, r.y, 40, r.h }, FONT_ICONS, ALIGN_LEFT, SOFT, s->icon);
        gfx_text(g, (rect_t){ r.x + 62, r.y, 330, r.h }, FONT_SMALL, ALIGN_LEFT, TEXT, s->name);
        draw_value(m, row);
    }
    for (int b = CLOSE; b < PAGE_BUTTONS; b++) draw_page_button(m, b);
    if (m->no_card) {
        gfx_text(g, (rect_t){ 200, MENU_PAGE_H - 60, 580, 50 }, FONT_SMALL, ALIGN_CENTRE, WARN, "No SD card: these will not be kept");
    } else if (PAGES > 1) {
        char s[32];
        snprintf(s, sizeof s, "Page %d of %d", m->page_n + 1, PAGES);
        gfx_text(g, (rect_t){ 200, MENU_PAGE_H - 60, 290, 50 }, FONT_SMALL, ALIGN_CENTRE, SOFT, s);
    }
}

// ---- Choosing a key, on a page like the keyboard

enum { KEY_CANCEL = KEYBOARD_ROWS * KEYBOARD_COLS, KEY_BUTTONS };

static rect_t key_rect(int b)
{
    if (b == KEY_CANCEL) return page_rect(CLOSE);
    return (rect_t){ 12 + b % KEYBOARD_COLS * 78, 100 + b / KEYBOARD_COLS * 84, 74, 74 };
}

static void draw_key_button(menu_t *m, int b)
{
    gfx_t *g = &m->page;
    rect_t r = key_rect(b);
    back(g, (rect_t){ r.x, r.y, r.w, r.h + 3 });
    r = face(g, r, m->down == b && m->inside ? &PRESSED : b == setting(m->key_for) ? &CLOSING : &BUTTON);
    if (b == KEY_CANCEL) icon_and_text(g, r, TEXT, ICON_LEFT, "Cancel");
    else gfx_text(g, r, keyboard_name(b)[1] ? FONT_SMALL : FONT_BIG, ALIGN_CENTRE, TEXT, keyboard_name(b));
}

static void draw_key_page(menu_t *m)
{
    gfx_t *g = &m->page;
    back(g, (rect_t){ 0, 0, MENU_W, MENU_PAGE_H });
    gfx_stripes(g, (rect_t){ 0, 0, MENU_W, HEAD_H }, 734, 14);
    gfx_text(g, (rect_t){ 20, 0, 40, HEAD_H }, FONT_ICONS, ALIGN_LEFT, TEXT, ICON_KEYBOARD);
    gfx_text(g, (rect_t){ 64, 0, 450, HEAD_H }, FONT_BIG, ALIGN_LEFT, TEXT, settings_info[m->key_for].name);
    for (int b = 0; b < KEY_BUTTONS; b++) draw_key_button(m, b);
}

// ---- The Games page: two columns of files, then these buttons

#define FILE_ROWS   7
#define FILES_SHOWN (2 * FILE_ROWS)
enum { G_CLOSE = FILES_SHOWN, G_UP, G_PREVIOUS, G_NEXT, GAMES_BUTTONS };

static rect_t games_rect(int b)
{
    if (b < FILES_SHOWN) return (rect_t){ 12 + b / FILE_ROWS * 392, HEAD_H + 4 + b % FILE_ROWS * 50, 384, 46 };
    return page_rect(b == G_CLOSE ? CLOSE : b == G_UP ? DEFAULTS : b == G_PREVIOUS ? PREVIOUS : NEXT);
}

static int files_pages(const menu_t *m) { return m->files->count ? (m->files->count + FILES_SHOWN - 1) / FILES_SHOWN : 1; }

static bool games_has(const menu_t *m, int b)
{
    if (b < FILES_SHOWN) return m->files_page * FILES_SHOWN + b < m->files->count;
    if (b == G_UP) return m->folder[m->root];
    if (b == G_PREVIOUS) return m->files_page > 0;
    if (b == G_NEXT) return m->files_page < files_pages(m) - 1;
    return true;
}

static bool games_ready(const menu_t *m, int b)     // tapes are shown, but there is no tape loading yet
{
    return games_has(m, b) && (b >= FILES_SHOWN || files_kind(m->files, m->files_page * FILES_SHOWN + b) != FILE_TAPE);
}

static void draw_games_button(menu_t *m, int b)
{
    if (!games_has(m, b)) return;
    gfx_t *g = &m->page;
    rect_t r = games_rect(b);
    bool ready = games_ready(m, b);
    back(g, (rect_t){ r.x, r.y, r.w, r.h + 3 });
    r = face(g, r, !ready ? &OFF : m->down == b && m->inside ? &PRESSED : b == G_CLOSE ? &CLOSING : &BUTTON);
    if (b < FILES_SHOWN) {
        int i = m->files_page * FILES_SHOWN + b;
        file_kind_t kind = files_kind(m->files, i);
        gfx_text(g, (rect_t){ r.x + 12, r.y, 40, r.h }, FONT_ICONS, ALIGN_LEFT, !ready ? DIM : kind == FILE_FOLDER ? 0xf2c500 : SOFT,
                 kind == FILE_FOLDER ? ICON_FOLDER : kind == FILE_TAPE ? ICON_TAPE : ICON_PLAY);
        gfx_text(g, (rect_t){ r.x + 54, r.y, r.w - 64, r.h }, FONT_SMALL, ALIGN_LEFT, ready ? TEXT : DIM, m->files->name[i]);
        return;
    }
    switch (b) {
    case G_CLOSE: icon_and_text(g, r, TEXT, ICON_TICK, "Close"); break;
    case G_UP: icon_and_text(g, r, TEXT, ICON_UP, "Up"); break;
    case G_PREVIOUS: icon_and_text(g, r, TEXT, ICON_LEFT, "Back"); break;
    case G_NEXT: icon_and_text(g, r, TEXT, ICON_RIGHT, "More"); break;
    }
}

static void draw_games(menu_t *m)
{
    gfx_t *g = &m->page;
    back(g, (rect_t){ 0, 0, MENU_W, MENU_PAGE_H });
    gfx_stripes(g, (rect_t){ 0, 0, MENU_W, HEAD_H }, 734, 14);
    gfx_text(g, (rect_t){ 20, 0, 40, HEAD_H }, FONT_ICONS, ALIGN_LEFT, TEXT, ICON_TAPE);
    gfx_text(g, (rect_t){ 64, 0, 450, HEAD_H }, FONT_BIG, ALIGN_LEFT, TEXT,
             m->folder[m->root] ? strrchr(m->folder, '/') + 1 : "SD card");
    for (int b = 0; b < GAMES_BUTTONS; b++) draw_games_button(m, b);
    if (!m->files->count)
        gfx_text(g, (rect_t){ 0, 180, MENU_W, 60 }, FONT_BIG, ALIGN_CENTRE, SOFT, m->message ? m->message : "No games in here");
    char s[48];
    rect_t foot = { 200, MENU_PAGE_H - 60, 300, 50 };
    if (m->message && m->files->count) {
        gfx_text(g, foot, FONT_SMALL, ALIGN_CENTRE, WARN, m->message);
    } else if (files_pages(m) > 1) {
        snprintf(s, sizeof s, "Page %d of %d%s", m->files_page + 1, files_pages(m), m->files->more ? " (not all)" : "");
        gfx_text(g, foot, FONT_SMALL, ALIGN_CENTRE, SOFT, s);
    }
}

static void open_folder(menu_t *m)      // m->folder has changed
{
    m->files_page = 0;
    m->message = files_read(m->files, m->folder) ? NULL : "Cannot read the SD card";
}

void menu_games(menu_t *m, const char *root, const char *start, const char *problem)
{
    m->view = MENU_GAMES;
    m->message = problem;
    m->root = strlen(root);
    if (problem) {
        m->files->count = 0;
        m->folder[0] = 0;                                   // the next card may be another one
        snprintf(m->folder, sizeof m->folder, "%s", root);
    } else {
        int page = m->files_page;
        bool been = m->folder[0] && m->folder[m->root] && files_read(m->files, m->folder);
        if (!been) {
            snprintf(m->folder, sizeof m->folder, "%s", start);
            open_folder(m);
            if (m->message) {                               // there is no such folder on this card
                snprintf(m->folder, sizeof m->folder, "%s", root);
                open_folder(m);
            }
        } else {
            m->files_page = page < files_pages(m) ? page : 0;
        }
    }
    draw_games(m);
}

bool menu_path(const menu_t *m, char *out, int size)
{
    return snprintf(out, size, "%s/%s", m->folder, m->files->name[m->chosen]) < size;
}

void menu_loaded(menu_t *m, const char *problem)
{
    m->message = problem;
    if (problem) draw_games(m);
    else m->view = MENU_CLOSED;
}

static menu_action_t games_tap(menu_t *m, int b)
{
    m->message = NULL;
    if (b < FILES_SHOWN) {
        m->chosen = m->files_page * FILES_SHOWN + b;
        if (files_kind(m->files, m->chosen) != FILE_FOLDER) return MENU_LOAD;
        int n = strlen(m->folder);
        if (snprintf(m->folder + n, sizeof m->folder - n, "/%s", m->files->name[m->chosen]) >= (int)sizeof m->folder - n) {
            m->folder[n] = 0;
            m->message = "That name is too long";
        } else {
            open_folder(m);
        }
    }
    switch (b) {
    case G_CLOSE: m->view = MENU_CLOSED; return MENU_NOTHING;
    case G_UP:
        *strrchr(m->folder, '/') = 0;
        open_folder(m);
        break;
    case G_PREVIOUS: m->files_page--; break;
    case G_NEXT: m->files_page++; break;
    }
    draw_games(m);
    return MENU_NOTHING;
}

// ---- Touch

static int button_at(const menu_t *m, int x, int y)
{
    if (m->view == MENU_BAR) {
        for (int b = 0; b < BAR_BUTTONS; b++)
            if (bar_ready[b] && in_rect(bar_rect(b), x, y)) return b;
    } else if (m->view == MENU_SETTINGS) {
        for (int b = 0; b < PAGE_BUTTONS; b++)
            if (page_has(m, b) && in_rect(button_rect(m, b), x, y)) return b;
    } else if (m->view == MENU_KEY) {
        for (int b = 0; b < KEY_BUTTONS; b++)
            if (in_rect(key_rect(b), x, y)) return b;
    } else if (m->view == MENU_GAMES) {
        for (int b = 0; b < GAMES_BUTTONS; b++)
            if (games_ready(m, b) && in_rect(games_rect(b), x, y)) return b;
    }
    return -1;
}

static void redraw(menu_t *m, int b)
{
    if (b < 0) return;
    if (m->view == MENU_BAR) draw_bar_button(m, b);
    else if (m->view == MENU_SETTINGS) draw_page_button(m, b);
    else if (m->view == MENU_KEY) draw_key_button(m, b);
    else if (m->view == MENU_GAMES) draw_games_button(m, b);
}

static menu_action_t bar_tap(menu_t *m, int b)
{
    bool was_sure = m->sure;
    if (b == JOYSTICK) setting_set(SET_JOYSTICK, !setting(SET_JOYSTICK));
    m->sure = b == RESET && !was_sure;
    if (m->sure || was_sure) draw_bar_button(m, RESET);
    if (m->sure) return MENU_NOTHING;               // it asks first
    m->view = MENU_CLOSED;
    if (b == SETTINGS) {
        m->view = MENU_SETTINGS;
        m->page_n = 0;
        draw_settings(m);
    }
    return b == GAMES ? MENU_OPEN_GAMES : b == KEYBOARD ? MENU_KEYBOARD : b == RESET ? MENU_RESET : MENU_NOTHING;
}

static void page_tap(menu_t *m, int b)
{
    if (b < 2 * ROWS) {
        int s = setting_of(m, b / 2);
        if (settings_info[s].is_key) {
            m->view = MENU_KEY;
            m->key_for = s;
            draw_key_page(m);
            return;
        }
        setting_set(s, setting(s) + (b & 1 ? 1 : -1));
        draw_value(m, b / 2);
        return;
    }
    switch (b) {
    case CLOSE: m->view = MENU_CLOSED; return;
    case DEFAULTS: settings_defaults(); break;
    case PREVIOUS: m->page_n--; break;
    case NEXT: m->page_n++; break;
    }
    draw_settings(m);
}

menu_action_t menu_update(menu_t *m, const touch_point_t *points, int n)
{
    if (n > 0 && !m->touching) {                    // a finger goes down
        m->touching = true;
        m->down = button_at(m, points[0].x, points[0].y);
        m->inside = m->down >= 0;
        if (m->view == MENU_CLOSED) {
            m->view = MENU_BAR;
            m->sure = false;
            draw_bar(m);
        } else if (m->view == MENU_BAR && points[0].y >= MENU_BAR_H) {
            m->view = MENU_CLOSED;
        } else {
            redraw(m, m->down);
        }
    } else if (n > 0 && m->down >= 0) {             // it moves
        bool inside = button_at(m, points[0].x, points[0].y) == m->down;
        if (inside != m->inside) {
            m->inside = inside;
            redraw(m, m->down);
        }
    } else if (n == 0 && m->touching) {             // it is lifted
        int b = m->inside ? m->down : -1, was = m->down;
        m->touching = m->inside = false;
        m->down = -1;
        redraw(m, was);
        if (b >= 0 && m->view == MENU_BAR) return bar_tap(m, b);
        if (b >= 0 && m->view == MENU_SETTINGS) page_tap(m, b);
        else if (b >= 0 && m->view == MENU_KEY) {
            if (b < KEY_CANCEL) setting_set(m->key_for, b);
            m->view = MENU_SETTINGS;
            draw_settings(m);
        } else if (b >= 0 && m->view == MENU_GAMES) return games_tap(m, b);
    }
    return MENU_NOTHING;
}

void menu_init(menu_t *m, uint16_t *bar, uint16_t *page, files_t *files)
{
    *m = (menu_t){ .bar = { bar, MENU_W, MENU_BAR_H }, .page = { page, MENU_W, MENU_PAGE_H }, .down = -1, .files = files };
    draw_bar(m);
    draw_settings(m);
}
