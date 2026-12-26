#include "settings.h"
#include "gfx.h"
#include <stdio.h>

#define CHOICES(...) (const char *const[]){ __VA_ARGS__ }, sizeof((const char *const[]){ __VA_ARGS__ }) / sizeof(char *)

const setting_info_t settings_info[SETTINGS_COUNT] = {
    [SET_VOLUME] = { "volume", "Volume", ICON_SPEAKER, NULL, 11, 7 },
    [SET_WHITE] = { "white", "White level", ICON_SUN, CHOICES("Normal", "Lighter", "Lightest"), 0 },
    [SET_SPEED] = { "speed", "Speed readout", ICON_GAUGE, CHOICES("Off", "On"), 0 },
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
    for (int i = 0; i < SETTINGS_COUNT; i++) setting_set(i, settings_info[i].normal);
}

void setting_text(setting_id_t id, char *out, int size)
{
    const setting_info_t *s = &settings_info[id];
    if (s->choices) snprintf(out, size, "%s", s->choices[values[id]]);
    else snprintf(out, size, "%d", values[id]);
}

int setting_white(void)
{
    static const uint8_t levels[] = { 0xd7, 0xe3, 0xef };
    return levels[values[SET_WHITE]];
}

unsigned settings_changes(void) { return changes; }
