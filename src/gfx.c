#include "gfx.h"
#include <stdbool.h>
#include <string.h>

// font.bin: for each font its height, ascent and bitmap size (2 bytes), 128 glyphs, then the bitmaps:
// 4 bits of darkness a pixel, rows starting on whole bytes; padded to 4 bytes
typedef struct { uint16_t offset; uint8_t w, h; int8_t x, y; uint8_t advance, spare; } glyph_t;
typedef struct { uint8_t height, ascent; uint16_t size; glyph_t glyphs[128]; uint8_t bits[]; } font_data_t;
static const font_data_t *fonts[3];

void gfx_init(const uint8_t *font_bin)
{
    for (int i = 0; i < 3; i++) {
        fonts[i] = (const font_data_t *)font_bin;
        font_bin += sizeof(font_data_t) + ((fonts[i]->size + 3) & ~3);
    }
}

static uint16_t rgb565(colour_t c) { return (c >> 8 & 0xf800) | (c >> 5 & 0x07e0) | (c >> 3 & 0x001f); }

static uint16_t mix(uint16_t under, uint16_t over, int a)       // a: 0-16
{
    uint32_t u = (under | (uint32_t)under << 16) & 0x07e0f81f, o = (over | (uint32_t)over << 16) & 0x07e0f81f;
    u = ((u * (16 - a) + o * a) >> 4) & 0x07e0f81f;
    return u | u >> 16;
}

static void blend(gfx_t *g, int x, int y, uint16_t colour, int a)
{
    if (x < 0 || y < 0 || x >= g->w || y >= g->h || !a) return;
    uint16_t *p = &g->px[y * g->w + x];
    *p = mix(*p, colour, a);
}

static rect_t clip(const gfx_t *g, rect_t r)
{
    int x1 = r.x + r.w, y1 = r.y + r.h;
    if (r.x < 0) r.x = 0;
    if (r.y < 0) r.y = 0;
    if (x1 > g->w) x1 = g->w;
    if (y1 > g->h) y1 = g->h;
    return (rect_t){ r.x, r.y, x1 > r.x ? x1 - r.x : 0, y1 > r.y ? y1 - r.y : 0 };
}

void gfx_fill(gfx_t *g, rect_t r, colour_t colour)
{
    uint16_t c = rgb565(colour);
    r = clip(g, r);
    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++) g->px[y * g->w + x] = c;
}

// One line of a gradient, as 4 pixels to repeat: RGB565 has few shades, so the ones between are
// made by dotting two of them (ordered dither)
static void shades(uint16_t out[4], int y, int from, int h, colour_t top, colour_t bottom)
{
    static const uint8_t dots[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    int at = y - from, span = h > 1 ? h - 1 : 1;
    if (at < 0) at = 0;
    if (at > span) at = span;
    int c[3];
    for (int i = 0; i < 3; i++) {
        int t = top >> (16 - 8 * i) & 255, b = bottom >> (16 - 8 * i) & 255;
        c[i] = (t * 16 * (span - at) + b * 16 * at) / span;     // in 16ths
    }
    for (int x = 0; x < 4; x++) {
        int d = dots[y & 3][x], red = (c[0] + d * 8) >> 7, green = (c[1] + d * 4) >> 6, blue = (c[2] + d * 8) >> 7;
        out[x] = (red > 31 ? 31 : red) << 11 | (green > 63 ? 63 : green) << 5 | (blue > 31 ? 31 : blue);
    }
}

void gfx_gradient(gfx_t *g, rect_t r, int from, int h, colour_t top, colour_t bottom)
{
    uint16_t s[4];
    r = clip(g, r);
    for (int y = r.y; y < r.y + r.h; y++) {
        shades(s, y, from, h, top, bottom);
        for (int x = r.x; x < r.x + r.w; x++) g->px[y * g->w + x] = s[x & 3];
    }
}

// How much of pixel x, y is inside a rounded rectangle: 0-16
static int cover(rect_t r, int radius, int x, int y)
{
    x -= r.x;
    y -= r.y;
    if (x < 0 || y < 0 || x >= r.w || y >= r.h) return 0;
    if (x >= r.w - radius) x = r.w - 1 - x;
    if (y >= r.h - radius) y = r.h - 1 - y;
    if (x >= radius || y >= radius) return 16;
    int n = 0;                              // 4 x 4 points of the pixel: how many are in the circle
    for (int i = 0; i < 16; i++) {
        int dx = 8 * (radius - x) - 2 * (i & 3) - 1, dy = 8 * (radius - y) - 2 * (i >> 2) - 1;
        n += dx * dx + dy * dy <= 64 * radius * radius;
    }
    return n;
}

void gfx_glass(gfx_t *g, rect_t r, int radius, const glass_t *look)
{
    const rect_t inner = { r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, c = clip(g, r);
    const uint16_t rim = rgb565(look->rim);
    uint16_t s[4];
    for (int y = c.y; y < c.y + c.h; y++) {
        shades(s, y, r.y, r.h, look->top, look->bottom);
        bool plain = y >= r.y + radius && y < r.y + r.h - radius;       // no corners on this line
        for (int x = c.x; x < c.x + c.w; x++) {
            if (plain && x > r.x && x < r.x + r.w - 1) {
                g->px[y * g->w + x] = s[x & 3];
                continue;
            }
            int edge = 16 - cover(inner, radius - 1, x, y);
            // the rim is lit from above: fainter towards the bottom
            int strength = look->rim_strength * (2 * r.h - (y - r.y)) / (2 * r.h);
            blend(g, x, y, mix(s[x & 3], rim, edge * strength / 16), cover(r, radius, x, y));
        }
    }
}

void gfx_stripes(gfx_t *g, rect_t r, int x0, int w)
{
    static const colour_t colours[4] = { 0xd81e1e, 0xf2c500, 0x2fb84a, 0x1ea7e1 };
    const rect_t c = clip(g, r);
    for (int y = c.y; y < c.y + c.h; y++) {
        int left = x0 * 16 - (y - r.y) * 9;             // in 16ths of a pixel: leaning "/"
        for (int i = 0; i < 4; i++, left += w * 16) {
            uint16_t colour = rgb565(colours[i]);
            for (int x = left >> 4; x <= (left + w * 16) >> 4; x++) {
                int from = x * 16 > left ? x * 16 : left, to = x * 16 + 16 < left + w * 16 ? x * 16 + 16 : left + w * 16;
                if (x >= c.x && x < c.x + c.w && to > from) blend(g, x, y, colour, to - from);
            }
        }
    }
}

static const glyph_t *glyph(font_t font, char c)
{
    unsigned char u = c;
    const glyph_t *gl = &fonts[font]->glyphs[u < 128 ? u : '?'];
    return gl->advance ? gl : &fonts[font]->glyphs['?'];
}

int gfx_text_width(font_t font, const char *s)
{
    int w = 0;
    while (*s) w += glyph(font, *s++)->advance;
    return w;
}

static int draw(gfx_t *g, int x, int y, font_t font, uint16_t colour, const char *s, int n)
{
    for (; n-- && *s; s++) {
        const glyph_t *gl = glyph(font, *s);
        const uint8_t *row = fonts[font]->bits + gl->offset;
        for (int j = 0; j < gl->h; j++, row += (gl->w + 1) / 2)
            for (int i = 0; i < gl->w; i++) {
                int a = i & 1 ? row[i / 2] & 15 : row[i / 2] >> 4;
                blend(g, x + gl->x + i, y + gl->y + j, colour, a + (a >> 3));
            }
        x += gl->advance;
    }
    return x;
}

void gfx_text(gfx_t *g, rect_t r, font_t font, align_t align, colour_t rgb, const char *s)
{
    const uint16_t colour = rgb565(rgb);
    int w = gfx_text_width(font, s), y = r.y + (r.h - fonts[font]->height) / 2;
    if (w > r.w) {
        int n = 0, room = r.w - gfx_text_width(font, "...");
        while (s[n] && (room -= glyph(font, s[n])->advance) >= 0) n++;
        draw(g, draw(g, r.x, y, font, colour, s, n), y, font, colour, "...", 3);
        return;
    }
    int x = align == ALIGN_LEFT ? r.x : align == ALIGN_RIGHT ? r.x + r.w - w : r.x + (r.w - w) / 2;
    draw(g, x, y, font, colour, s, strlen(s));
}
