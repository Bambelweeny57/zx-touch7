#include "ui.h"
#include "audio.h"
#include "board.h"
#include "display.h"
#include "joystick.h"
#include "keyboard.h"
#include "menu.h"
#include "settings.h"
#include "storage.h"
#include "touch.h"
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define POLL_MS     5
#define SLIDE_STEP  16      // LCD lines each 5 ms: the keyboard is up in 80 ms
#define PAGE_STEP   40      // and for the big pages
#define SETTINGS_FILE STORAGE_ROOT "/zx-touch7.cfg"
#define GAMES_FOLDER STORAGE_ROOT "/games"
#define SNAPSHOT_LIMIT 200000       // bytes: more than any there are
#define TAPE_LIMIT  3000000
#define HIDDEN_LINES 108    // of the Spectrum's picture, at the top, with the keyboard all the way up

// keyboard.bin and keyboard_plus2.bin (tools/keyboard.py): 256 colours, then the picture, a byte a pixel
extern const uint8_t keyboard_bin[] asm("_binary_keyboard_bin_start");
extern const uint8_t keyboard_plus2_bin[] asm("_binary_keyboard_plus2_bin_start");
extern const uint8_t font_bin[] asm("_binary_font_bin_start");

static const char *TAG = "ui";
static uint16_t *image;             // the keyboard as shown, in PSRAM
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t keys_now[8], keys_since[8];
static int joystick_now, joystick_since;       // JOY_ bits
static gfx_t stick, fire;           // the joystick's pads, in PSRAM
static menu_t menu;
static volatile bool machine_128;
static volatile bool paused, reset, beep;
static snapshot_t *snapshot;        // in PSRAM
static volatile bool loaded;        // it is there for the Spectrum to take
static touch_point_t tap;           // from ui_tap
static volatile int tap_polls;      // for so many more polls
static tape_t tapes[2];             // the one in use, and the next
static int tape_next_up;            // which is the next
static volatile bool tape_ready;    // for the Spectrum to take
static const char *volatile wanted; // from ui_load, and what came of it
static const char *volatile wanted_problem;
static unsigned saved;              // settings_changes() when the settings were as on the card

static uint16_t lit(uint16_t c)     // half way to light blue
{
    return ((c >> 1) & 0x7bef) + ((0x5dff >> 1) & 0x7bef);
}

static void draw_key(int style, int key, bool down)
{
    const uint8_t *file = style == KEYBOARD_PLUS2 ? keyboard_plus2_bin : keyboard_bin, *pixels = file + 512;
    const uint16_t *palette = (const uint16_t *)file;
    const key_area_t a = keyboard_area(style, key);
    for (int y = a.y; y < a.y + a.h; y++) {
        // Light the key itself: on the 48K's not the words above and below it, on the +2's not the gaps
        const bool body = down && (style == KEYBOARD_PLUS2 || (y - a.y >= 13 && y - a.y <= 51));
        for (int x = a.x; x < a.x + a.w; x++) {
            const uint8_t p = pixels[y * KEYBOARD_W + x];
            const bool on = style == KEYBOARD_PLUS2 ? p != pixels[0] : x - a.x >= 3 && x - a.x < a.w - 3;
            image[y * KEYBOARD_W + x] = body && on ? lit(palette[p]) : palette[p];
        }
    }
}

static void draw_keyboard(int style)
{
    for (int key = 0; key < keyboard_keys(style); key++) draw_key(style, key, false);
}

static void use_settings(void)
{
    static int volume = -1;
    beep |= volume >= 0 && volume != setting(SET_VOLUME);
    volume = setting(SET_VOLUME);
    audio_set_volume(volume);
    display_set_white(setting_white());
}

// See to the card; the first time there is one, its settings come into use
static const char *check_card(void)
{
    bool fresh;
    const char *problem = storage_ready(&fresh);
    if (fresh) {
        settings_load(SETTINGS_FILE);
        use_settings();
        beep = false;
        saved = settings_changes();
    }
    menu.no_card = problem;
    return problem;
}

static void save_settings(void)
{
    if (saved == settings_changes()) return;
    if (settings_save(SETTINGS_FILE)) saved = settings_changes();
    else ESP_LOGW(TAG, "settings not saved");
}

const char *ui_insert_tape(uint8_t *file, size_t size, bool tzx)
{
    tape_t new;
    const char *problem = tape_open(&new, file, size, tzx);
    if (problem) {
        free(file);
        return problem;
    }
    tape_ready = false;
    tape_t *t = &tapes[tape_next_up];           // not the one in use
    free((void *)t->file);
    *t = new;
    tape_ready = true;
    return NULL;
}

static const char *load(const char *path, file_kind_t kind)     // what went wrong, or NULL
{
    int64_t start = esp_timer_get_time();
    int f = open(path, O_RDONLY);
    if (f < 0) return "Cannot read that file";
    struct stat st;
    const char *problem = "Cannot read that file";
    uint8_t *file = NULL;
    const bool is_tape = kind == FILE_TAP || kind == FILE_TZX;
    if (fstat(f, &st) == 0 && st.st_size > (is_tape ? TAPE_LIMIT : SNAPSHOT_LIMIT)) {
        problem = "That file is too big";
    } else if ((file = heap_caps_malloc(st.st_size + 1, MALLOC_CAP_SPIRAM)) && read(f, file, st.st_size) == st.st_size) {
        if (is_tape) {
            problem = ui_insert_tape(file, st.st_size, kind == FILE_TZX);
            file = NULL;                        // it is not ours any more
        } else {
            loaded = false;
            problem = snapshot_read(snapshot, file, st.st_size, kind == FILE_Z80);
            loaded = !problem;
        }
    }
    free(file);
    close(f);
    ESP_LOGI(TAG, "%s: %s, %d ms", path, problem ? problem : "loaded", (int)((esp_timer_get_time() - start) / 1000));
    return problem;
}

const char *ui_load(const char *path)
{
    wanted = path;
    while (wanted) vTaskDelay(1);
    return wanted_problem;
}

static void load_chosen(void)
{
    char path[512];
    const char *problem = "That name is too long";
    if (menu_path(&menu, path, sizeof path)) problem = load(path, files_kind(menu.files, menu.chosen));
    menu_loaded(&menu, problem);
}

// Keyboard and joystick (JOY_ bits) to the Spectrum
static void press(const keyboard_t *k, int joystick)
{
    portENTER_CRITICAL(&lock);
    for (int i = 0; i < 8; i++) keys_since[i] |= keys_now[i] = k->matrix[i];
    joystick_now = joystick;
    joystick_since |= joystick;
    portEXIT_CRITICAL(&lock);
}

static void use_joystick(const keyboard_t *k, int bits)
{
    static int drawn = 0;
    press(k, bits);
    if ((bits ^ drawn) & ~JOY_FIRE) joystick_draw_stick(&stick, bits);
    if ((bits ^ drawn) & JOY_FIRE) joystick_draw_fire(&fire, bits);
    drawn = bits;
}

static void use_keys(const keyboard_t *k)
{
    static uint64_t drawn;
    press(k, 0);
    for (uint64_t changed = drawn ^ k->lit; changed; changed &= changed - 1) {
        int key = __builtin_ctzll(changed);
        draw_key(k->style, key, k->lit >> key & 1);
    }
    drawn = k->lit;
}

static int towards(int now, int want, int step)
{
    if (now < want) return now + step < want ? now + step : want;
    return now - step > want ? now - step : want;
}

// Slide the keyboard and the menu a step nearer to where they should be
static void slide(const keyboard_t *k)
{
    static int up, down;                        // LCD lines of the keyboard, and of the menu
    static const gfx_t *top = &menu.bar;        // the one that is out, or was last
    static bool pads, right;                    // the joystick is shown, and its stick on the right
    const bool was_pads = pads, was_right = right;
    int was_up = up, was_down = down;
    const gfx_t *was_top = top;
    if (menu.view != MENU_CLOSED) top = menu.view == MENU_BAR ? &menu.bar : &menu.page;
    up = towards(up, k->shown ? KEYBOARD_H : 0, SLIDE_STEP);
    down = towards(down, menu.view != MENU_CLOSED ? top->h : 0, top->h > MENU_BAR_H ? PAGE_STEP : SLIDE_STEP);
    pads = setting(SET_JOYSTICK) && !up;
    right = setting(SET_STICK_SIDE);
    if (up == was_up && down == was_down && top == was_top && pads == was_pads && right == was_right) return;
    display_panels(&(display_panels_t){
        .top = top->px + (top->h - down) * LCD_W, .top_lines = down,
        .bottom = image, .bottom_lines = up, .picture_up = up * HIDDEN_LINES / KEYBOARD_H,
        .left = !pads ? NULL : right ? fire.px : stick.px, .right = !pads ? NULL : right ? stick.px : fire.px,
    });
}

static void ui_task(void *arg)
{
    keyboard_t k = { 0 };
    joystick_t j = { 0 };
    enum { NOBODY, TO_MENU, TO_KEYBOARD, TO_JOYSTICK } touch = NOBODY;       // who has the fingers, until all are up
    unsigned changes = settings_changes();
    for (;;) {
        const int style = machine_128 ? KEYBOARD_PLUS2 : KEYBOARD_48;
        if (k.style != style) {
            k = (keyboard_t){ .shown = k.shown, .style = style };
            use_keys(&k);                       // lets go of what was down
            draw_keyboard(style);
        }
        touch_point_t points[TOUCH_MAX];
        int n = touch_read(points);
        if (tap_polls > 0) {
            points[0] = tap;
            n = --tap_polls ? 1 : 0;
        }
        if (n > 0 && touch == NOBODY) {
            bool joystick = setting(SET_JOYSTICK) && menu.view == MENU_CLOSED && joystick_wants(&points[0]);
            touch = k.shown ? TO_KEYBOARD : joystick ? TO_JOYSTICK : TO_MENU;
        }
        if (n >= 0 && touch == TO_KEYBOARD) {
            keyboard_update(&k, points, n);
            use_keys(&k);
        } else if (n >= 0 && touch == TO_JOYSTICK) {
            joystick_update(&j, points, n, setting(SET_STICK_SIDE));
            use_joystick(&k, j.bits);
        } else if (n >= 0 && touch == TO_MENU) {
            menu_action_t action = menu_update(&menu, points, n);
            if (action == MENU_KEYBOARD) k.shown = true;
            if (action == MENU_RESET) reset = true;
            if (action == MENU_OPEN_GAMES) menu_games(&menu, STORAGE_ROOT, GAMES_FOLDER, check_card());
            if (action == MENU_LOAD) load_chosen();
            if (menu.view == MENU_CLOSED) save_settings();
            paused = menu_pauses(&menu);
        }
        if (n == 0) touch = NOBODY;
        if (wanted) {
            const int kind = files_kind_of(wanted);
            wanted_problem = kind < 0 ? "not a game" : load(wanted, kind);
            wanted = NULL;
        }
        if (changes != settings_changes()) {
            changes = settings_changes();
            use_settings();
            press(&k, 0);
        }
        slide(&k);
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void ui_tap(int x, int y, int ms)
{
    tap = (touch_point_t){ .id = 0, .x = x, .y = y };
    tap_polls = ms / POLL_MS + 1;
}

bool ui_paused(void) { return paused; }

static bool take(volatile bool *flag)
{
    bool was = *flag;
    if (was) *flag = false;
    return was;
}

bool ui_take_beep(void) { return take(&beep); }
const snapshot_t *ui_take_snapshot(void) { return take(&loaded) ? snapshot : NULL; }

tape_t *ui_take_tape(void)
{
    if (!take(&tape_ready)) return NULL;
    tape_t *t = &tapes[tape_next_up];
    tape_next_up ^= 1;
    return t;
}

void ui_set_machine(bool is_128) { machine_128 = is_128; }

bool ui_take_reset(void) { return take(&reset); }

void ui_get_keys(uint8_t keys[8], int *kempston)
{
    portENTER_CRITICAL(&lock);
    memcpy(keys, keys_since, 8);
    memcpy(keys_since, keys_now, 8);
    int joystick = joystick_since | joystick_now;
    joystick_since = 0;
    portEXIT_CRITICAL(&lock);
    static int fire_count;
    joystick = joystick_auto_fire(joystick, &fire_count);
    // Plugged in from power on: games look for a Kempston when they start
    *kempston = setting(SET_JOYSTICK) ? joystick_keys(joystick, keys) : -1;
}

static uint16_t *picture_of(int w, int h) { return heap_caps_aligned_alloc(64, w * h * 2, MALLOC_CAP_SPIRAM); }
static uint16_t *picture(int lines) { return picture_of(LCD_W, lines); }

esp_err_t ui_init(i2c_master_bus_handle_t bus)
{
    settings_defaults();
    use_settings();
    ESP_RETURN_ON_ERROR(touch_init(bus), TAG, "touch");
    image = picture(KEYBOARD_H);
    uint16_t *bar = picture(MENU_BAR_H), *page = picture(MENU_PAGE_H);
    files_t *files = heap_caps_calloc(1, sizeof *files, MALLOC_CAP_SPIRAM);
    snapshot = heap_caps_malloc(sizeof *snapshot, MALLOC_CAP_SPIRAM);
    stick = (gfx_t){ picture_of(PAD_SIZE, PAD_SIZE), PAD_SIZE, PAD_SIZE };
    fire = (gfx_t){ picture_of(PAD_SIZE, PAD_SIZE), PAD_SIZE, PAD_SIZE };
    ESP_RETURN_ON_FALSE(stick.px && fire.px && image && bar && page && files && snapshot, ESP_ERR_NO_MEM, TAG, "no PSRAM for the menu");
    gfx_init(font_bin);
    joystick_init();
    joystick_draw_stick(&stick, 0);
    menu_init(&menu, bar, page, files);
    check_card();
    joystick_draw_fire(&fire, 0);
    draw_keyboard(KEYBOARD_48);
    xTaskCreatePinnedToCore(ui_task, "ui", 8192, NULL, 4, NULL, 0);
    return ESP_OK;
}
