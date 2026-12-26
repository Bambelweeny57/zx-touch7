#include "ui.h"
#include "audio.h"
#include "board.h"
#include "display.h"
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
#define FILE_LIMIT  200000  // bytes: more than any snapshot
#define HIDDEN_LINES 108    // of the Spectrum's picture, at the top, with the keyboard all the way up

// keyboard.bin (tools/keyboard.py): 256 colours, then the picture, a byte a pixel
extern const uint8_t keyboard_bin[] asm("_binary_keyboard_bin_start");
extern const uint8_t font_bin[] asm("_binary_font_bin_start");
#define PALETTE ((const uint16_t *)keyboard_bin)
#define PIXELS  (keyboard_bin + 512)

static const char *TAG = "ui";
static uint16_t *image;             // the keyboard as shown, in PSRAM
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t keys_now[8], keys_since[8];
static menu_t menu;
static volatile bool paused, reset, beep;
static snapshot_t *snapshot;        // in PSRAM
static volatile bool loaded;        // it is there for the Spectrum to take
static touch_point_t tap;           // from ui_tap
static volatile int tap_polls;      // for so many more polls
static unsigned saved;              // settings_changes() when the settings were as on the card

static uint16_t lit(uint16_t c)     // half way to light blue
{
    return ((c >> 1) & 0x7bef) + ((0x5dff >> 1) & 0x7bef);
}

static void draw_key(int key, bool down)
{
    int x0 = key % KEYBOARD_COLS * KEY_W, y0 = key / KEYBOARD_COLS * KEY_H;
    for (int y = y0; y < y0 + KEY_H; y++) {
        bool body = down && y - y0 >= 13 && y - y0 <= 51;       // not the words above and below it
        for (int x = x0; x < x0 + KEY_W; x++) {
            uint16_t c = PALETTE[PIXELS[y * KEYBOARD_W + x]];
            image[y * KEYBOARD_W + x] = body && x - x0 >= 3 && x - x0 < KEY_W - 3 ? lit(c) : c;
        }
    }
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

static const char *load(const char *path, bool z80_format)      // what went wrong, or NULL
{
    int64_t start = esp_timer_get_time();
    int f = open(path, O_RDONLY);
    if (f < 0) return "Cannot read that file";
    struct stat st;
    const char *problem = "Cannot read that file";
    uint8_t *file = NULL;
    if (fstat(f, &st) == 0 && st.st_size > FILE_LIMIT) problem = "That is not a snapshot";
    else if ((file = heap_caps_malloc(FILE_LIMIT, MALLOC_CAP_SPIRAM)) && read(f, file, st.st_size) == st.st_size)
        problem = snapshot_read(snapshot, file, st.st_size, z80_format);
    free(file);
    close(f);
    ESP_LOGI(TAG, "%s: %s, %d ms", path, problem ? problem : "loaded", (int)((esp_timer_get_time() - start) / 1000));
    return problem;
}

static void load_chosen(void)
{
    char path[512];
    const char *problem = "That name is too long";
    loaded = false;
    if (menu_path(&menu, path, sizeof path)) problem = load(path, files_kind(menu.files, menu.chosen) == FILE_Z80);
    loaded = !problem;
    menu_loaded(&menu, problem);
}

static void use_keys(const keyboard_t *k)
{
    static uint64_t drawn;
    portENTER_CRITICAL(&lock);
    for (int i = 0; i < 8; i++) keys_since[i] |= keys_now[i] = k->matrix[i];
    portEXIT_CRITICAL(&lock);
    for (uint64_t changed = drawn ^ k->lit; changed; changed &= changed - 1) {
        int key = __builtin_ctzll(changed);
        draw_key(key, k->lit >> key & 1);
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
    int was_up = up, was_down = down;
    const gfx_t *was_top = top;
    if (menu.view != MENU_CLOSED) top = menu.view == MENU_BAR ? &menu.bar : &menu.page;
    up = towards(up, k->shown ? KEYBOARD_H : 0, SLIDE_STEP);
    down = towards(down, menu.view != MENU_CLOSED ? top->h : 0, top->h > MENU_BAR_H ? PAGE_STEP : SLIDE_STEP);
    if (up == was_up && down == was_down && top == was_top) return;
    display_panels(&(display_panels_t){
        .top = top->px + (top->h - down) * LCD_W, .top_lines = down,
        .bottom = image, .bottom_lines = up, .picture_up = up * HIDDEN_LINES / KEYBOARD_H,
    });
}

static void ui_task(void *arg)
{
    keyboard_t k = { 0 };
    enum { NOBODY, TO_MENU, TO_KEYBOARD } touch = NOBODY;       // who has the fingers, until all are up
    unsigned changes = settings_changes();
    for (;;) {
        touch_point_t points[TOUCH_MAX];
        int n = touch_read(points);
        if (tap_polls > 0) {
            points[0] = tap;
            n = --tap_polls ? 1 : 0;
        }
        if (n > 0 && touch == NOBODY) touch = k.shown ? TO_KEYBOARD : TO_MENU;
        if (n >= 0 && touch == TO_KEYBOARD) {
            keyboard_update(&k, points, n);
            use_keys(&k);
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
        if (changes != settings_changes()) {
            changes = settings_changes();
            use_settings();
        }
        slide(&k);
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

void ui_tap(int x, int y)
{
    tap = (touch_point_t){ .id = 0, .x = x, .y = y };
    tap_polls = 20;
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
bool ui_take_reset(void) { return take(&reset); }

void ui_get_keys(uint8_t keys[8])
{
    portENTER_CRITICAL(&lock);
    memcpy(keys, keys_since, 8);
    memcpy(keys_since, keys_now, 8);
    portEXIT_CRITICAL(&lock);
}

static uint16_t *picture(int lines)
{
    return heap_caps_aligned_alloc(64, LCD_W * lines * 2, MALLOC_CAP_SPIRAM);
}

esp_err_t ui_init(i2c_master_bus_handle_t bus)
{
    settings_defaults();
    use_settings();
    ESP_RETURN_ON_ERROR(touch_init(bus), TAG, "touch");
    image = picture(KEYBOARD_H);
    uint16_t *bar = picture(MENU_BAR_H), *page = picture(MENU_PAGE_H);
    files_t *files = heap_caps_calloc(1, sizeof *files, MALLOC_CAP_SPIRAM);
    snapshot = heap_caps_malloc(sizeof *snapshot, MALLOC_CAP_SPIRAM);
    ESP_RETURN_ON_FALSE(image && bar && page && files && snapshot, ESP_ERR_NO_MEM, TAG, "no PSRAM for the menu");
    gfx_init(font_bin);
    menu_init(&menu, bar, page, files);
    check_card();
    for (int key = 0; key < KEYBOARD_ROWS * KEYBOARD_COLS; key++) draw_key(key, false);
    xTaskCreatePinnedToCore(ui_task, "ui", 8192, NULL, 4, NULL, 0);
    return ESP_OK;
}
