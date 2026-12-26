#include "settings.h"
#include "gfx.h"
#include "keyboard.h"
#include <stdio.h>
#include <string.h>

#define CHOICES(...) (const char *const[]){ __VA_ARGS__ }, sizeof((const char *const[]){ __VA_ARGS__ }) / sizeof(char *)

const setting_info_t settings_info[SETTINGS_COUNT] = {
    [SET_VOLUME] = { "volume", "Volume", ICON_SPEAKER, NULL, 11, 7, false },
    [SET_WHITE] = { "white", "White level", ICON_SUN, CHOICES("Normal", "Lighter", "Lightest"), 0, false },
    [SET_SPEED] = { "speed", "Speed readout", ICON_GAUGE, CHOICES("Off", "On"), 0, false },
    [SET_MACHINE] = { "machine", "Machine", ICON_CHIP, CHOICES("48K", "128K"), 0, false },
    [SET_STEREO] = { "stereo", "128K stereo", ICON_NOTES, CHOICES("A - B - C", "A - C - B", "Mono"), 0, false },
    [SET_TAPE_SPEED] = { "tape_speed", "Tape speed", ICON_TAPE, CHOICES("Fast", "Real"), 0, false },
    [SET_AUTO_FIRE] = { "auto_fire", "Auto fire", ICON_REPEAT,
                        CHOICES("Off", "5 a second", "8 a second", "12 a second", "25 a second"), 0, false },
    [SET_JOYSTICK_TYPE] = { "joystick_type", "Joystick type", ICON_JOYSTICK,
                            CHOICES("Kempston", "Sinclair 1 (6-0)", "Sinclair 2 (1-5)", "Cursor", "Own keys"), 0, false },
    [SET_STICK_SIDE] = { "stick_side", "Stick side", ICON_JOYSTICK, CHOICES("Left", "Right"), 0, false },
    [SET_KEY_UP] = { "key_up", "Own keys: up", ICON_UP, NULL, 40, 10, true },           // Q
    [SET_KEY_DOWN] = { "key_down", "Own keys: down", ICON_DOWN, NULL, 40, 20, true },   // A
    [SET_KEY_LEFT] = { "key_left", "Own keys: left", ICON_LEFT, NULL, 40, 18, true },   // O
    [SET_KEY_RIGHT] = { "key_right", "Own keys: right", ICON_RIGHT, NULL, 40, 19, true },   // P
    [SET_KEY_FIRE] = { "key_fire", "Own keys: fire", ICON_SUN, NULL, 40, 39, true },    // SPACE
    [SET_JOYSTICK] = { "joystick", "Joystick", ICON_JOYSTICK, CHOICES("Off", "On"), 0, false },
};

static volatile int values[SETTINGS_COUNT];
static volatile unsigned changes;

int setting(setting_id_t id) { return values[id]; }

void setting_set(setting_id_t id, int value)
{
    if (value < 0) value = 0;
    if (value >= settings_info[id].count) value = settings_info[id].count - 1;
    if (value == values[id]) return;
    values[id] = value;
    changes++;
}

void settings_defaults(void)
{
    for (int i = 0; i < SETTINGS_SHOWN; i++) setting_set(i, settings_info[i].normal);
}

void setting_text(setting_id_t id, char *out, int size)
{
    const setting_info_t *s = &settings_info[id];
    if (s->is_key) snprintf(out, size, "%s", keyboard_name(values[id]));
    else if (s->choices) snprintf(out, size, "%s", s->choices[values[id]]);
    else snprintf(out, size, "%d", values[id]);
}

int setting_white(void)
{
    static const uint8_t levels[] = { 0xd7, 0xe3, 0xef };
    return levels[values[SET_WHITE]];
}

bool settings_load(const char *path)
{
    char line[80], key[32];
    int value;
    FILE *f = fopen(path, "r");
    if (!f) return false;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " %31[^= ] = %d", key, &value) != 2) continue;
        for (int i = 0; i < SETTINGS_COUNT; i++)
            if (!strcmp(key, settings_info[i].key)) setting_set(i, value);
    }
    fclose(f);
    return true;
}

bool settings_save(const char *path)
{
    FILE *f = fopen(path, "w");
    if (!f) return false;
    bool good = true;
    for (int i = 0; i < SETTINGS_COUNT; i++) good &= fprintf(f, "%s=%d\n", settings_info[i].key, values[i]) > 0;
    return !fclose(f) && good;
}

unsigned settings_changes(void) { return changes; }
