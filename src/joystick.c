#include "joystick.h"
#include "settings.h"
#include <stdlib.h>

#define CENTRE      (PAD_SIZE / 2)
#define RADIUS      68
#define DEAD        16              // this near the centre there is no direction

uint8_t pad_span[PAD_SIZE][2];

void joystick_init(void)
{
    for (int y = 0; y < PAD_SIZE; y++) {
        const int dy = 2 * (y - CENTRE) + 1;        // in half pixels, from the pixels' middles
        int x = 0;
        while (x < CENTRE && (2 * (x - CENTRE) + 1) * (2 * (x - CENTRE) + 1) + dy * dy > 4 * RADIUS * RADIUS) x++;
        pad_span[y][0] = x;
        pad_span[y][1] = PAD_SIZE - x;
    }
}

bool joystick_wants(const touch_point_t *p)
{
    return p->y >= PAD_ZONE_Y && (p->x < PAD_ZONE || p->x >= 800 - PAD_ZONE);
}

static int direction(int dx, int dy)
{
    const int ax = abs(dx), ay = abs(dy);
    if (ax * ax + ay * ay < DEAD * DEAD) return 0;
    int bits = 0;                                   // diagonals are narrower than the rest: 37 degrees
    if (2 * ax > ay) bits |= dx < 0 ? JOY_LEFT : JOY_RIGHT;
    if (2 * ay > ax) bits |= dy < 0 ? JOY_UP : JOY_DOWN;
    return bits;
}

void joystick_update(joystick_t *j, const touch_point_t *points, int n, bool stick_right)
{
    const joystick_t was = *j;
    j->bits = 0;
    j->fingers = n;
    for (int i = 0; i < n; i++) {
        const touch_point_t *p = &points[i];
        int old = 0;
        while (old < was.fingers && was.finger[old].id != p->id) old++;
        j->finger[i].id = p->id;
        if (old < was.fingers) j->finger[i].pad = was.finger[old].pad;
        else if (!joystick_wants(p)) j->finger[i].pad = PAD_NONE;
        else j->finger[i].pad = (p->x >= 400) == stick_right ? PAD_STICK : PAD_FIRE;
        if (j->finger[i].pad == PAD_FIRE) j->bits |= JOY_FIRE;
        if (j->finger[i].pad == PAD_STICK)
            j->bits |= direction(p->x - (stick_right ? 800 - CENTRE : CENTRE), p->y - PAD_Y - CENTRE);
    }
}

int joystick_auto_fire(int bits, int *count)
{
    static const uint8_t frames[] = { 0, 5, 3, 2, 1 };      // on for so many and off for as many: 25 / n a second
    const int n = frames[setting(SET_AUTO_FIRE)];
    if (!n || !(bits & JOY_FIRE)) {
        *count = 0;                                         // the next press fires at once
        return bits;
    }
    if (*count >= n) bits &= ~JOY_FIRE;
    if (++*count == 2 * n) *count = 0;
    return bits;
}

int joystick_keys(int bits, uint8_t matrix[8])
{
    // Keys for right, left, down, up and fire, as keyboard_name() numbers them: 0 is the "1" key, 9 the "0"
    static const uint8_t keys[][5] = {
        [SINCLAIR_1] = { 6, 5, 7, 8, 9 },           // 7 6 8 9 0
        [SINCLAIR_2] = { 1, 0, 2, 3, 4 },           // 2 1 3 4 5
        [CURSOR] = { 7, 4, 5, 6, 9 },               // 8 5 6 7 0
    };
    static const setting_id_t own[5] = { SET_KEY_RIGHT, SET_KEY_LEFT, SET_KEY_DOWN, SET_KEY_UP, SET_KEY_FIRE };
    const int type = setting(SET_JOYSTICK_TYPE);
    if (type == KEMPSTON) return bits;
    for (int i = 0; i < 5; i++)
        if (bits >> i & 1) keyboard_press(matrix, type == OWN_KEYS ? setting(own[i]) : keys[type][i]);
    return -1;
}

static void disc(gfx_t *g, int x, int y, int radius, const glass_t *look)
{
    gfx_glass(g, (rect_t){ x - radius, y - radius, 2 * radius, 2 * radius }, radius, look);
}

static const glass_t shadow = { 0x04070e, 0x04070e, 0x04070e, 0 };

void joystick_draw_stick(gfx_t *g, int bits)
{
    static const glass_t base = { 0x0e1628, 0x223352, 0xa8c4ff, 6 };        // darker above: hollow
    static const glass_t knob = { 0x5a7098, 0x1f2c47, 0xffffff, 9 }, knob_on = { 0x3a8ef0, 0x1d4fa8, 0xffffff, 10 };
    static const struct { int bit, x, y; const char *icon; } arrows[] = {
        { JOY_UP, 0, -52, ICON_UP }, { JOY_DOWN, 0, 52, ICON_DOWN }, { JOY_LEFT, -52, 0, ICON_LEFT }, { JOY_RIGHT, 52, 0, ICON_RIGHT },
    };
    gfx_fill(g, (rect_t){ 0, 0, PAD_SIZE, PAD_SIZE }, 0);
    disc(g, CENTRE, CENTRE, RADIUS, &base);
    for (int i = 0; i < 4; i++)
        gfx_text(g, (rect_t){ CENTRE + arrows[i].x - 16, CENTRE + arrows[i].y - 16, 32, 32 }, FONT_ICONS, ALIGN_CENTRE,
                 bits & arrows[i].bit ? 0xffffff : 0x5a6a88, arrows[i].icon);
    int x = !!(bits & JOY_RIGHT) - !!(bits & JOY_LEFT), y = !!(bits & JOY_DOWN) - !!(bits & JOY_UP);
    const int move = x && y ? 13 : 18;
    x = CENTRE + x * move;
    y = CENTRE + y * move;
    disc(g, x, y + 3, 34, &shadow);
    disc(g, x, y, 34, bits & (JOY_UP | JOY_DOWN | JOY_LEFT | JOY_RIGHT) ? &knob_on : &knob);
}

void joystick_draw_fire(gfx_t *g, int bits)
{
    static const glass_t base = { 0x0e1628, 0x223352, 0xa8c4ff, 6 };
    static const glass_t up = { 0xf05a50, 0x8c1c18, 0xffffff, 9 }, down = { 0xa82420, 0xff8a70, 0xffffff, 11 };
    const bool on = bits & JOY_FIRE;
    gfx_fill(g, (rect_t){ 0, 0, PAD_SIZE, PAD_SIZE }, 0);
    disc(g, CENTRE, CENTRE, RADIUS, &base);
    if (!on) disc(g, CENTRE, CENTRE + 4, 54, &shadow);
    const int y = CENTRE + (on ? 3 : 0);
    disc(g, CENTRE, y, 54, on ? &down : &up);
    gfx_text(g, (rect_t){ 0, y - 20, PAD_SIZE, 40 }, FONT_BIG, ALIGN_CENTRE, 0xffffff, "FIRE");
}
