#!/usr/bin/env python3
"""Make the menu's fonts from DejaVu Sans Bold, and its icons (drawn here) -> src/font.bin
(layout: see src/gfx.c)

    PYTHONPATH=<folder with Pillow> ~/.platformio/penv/Scripts/python.exe tools/font.py
"""
import math
import os
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

FONT = os.environ.get("FONT", "C:/Program Files/FreeCAD 1.0/bin/Lib/site-packages/matplotlib/mpl-data/fonts/ttf/DejaVuSans-Bold.ttf")
SIZES = (19, 28)
EXTRA = {1: "\u25c0", 2: "\u25b6", 3: "\u25b2", 4: "\u25bc", 5: "\u2713", 6: "\u00d7", 127: "\u00a9"}


ICON = 32                               # pixels square
U = 8                                   # drawn this much larger, then reduced


def icon(draw):
    img = Image.new("L", (ICON * U, ICON * U))
    d = ImageDraw.Draw(img)

    def s(*v):
        return [x * U for x in v]
    draw(d, s)
    return img.resize((ICON, ICON), Image.LANCZOS)


def cassette(d, s):
    d.rounded_rectangle(s(1, 5, 31, 27), 3 * U, fill=255)
    d.rounded_rectangle(s(5, 9, 27, 19), 2 * U, fill=0)
    for x in (10.5, 21.5):
        d.ellipse(s(x - 3.6, 10.4, x + 3.6, 17.6), fill=255)
        d.ellipse(s(x - 1.4, 12.6, x + 1.4, 15.4), fill=0)
    d.polygon(s(9, 27, 11, 22, 21, 22, 23, 27), fill=0)
    d.polygon(s(10.8, 27, 12.2, 23.5, 19.8, 23.5, 21.2, 27), fill=255)


def keyboard(d, s):
    d.rounded_rectangle(s(1, 7, 31, 26), 3 * U, fill=255)
    for y in (10.5, 15):
        for i in range(6):
            d.rounded_rectangle(s(4.2 + i * 4.1, y, 7.2 + i * 4.1, y + 3), U // 2, fill=0)
    d.rounded_rectangle(s(8.3, 19.5, 23.6, 22.5), U // 2, fill=0)
    for x in (4.2, 24.7):
        d.rounded_rectangle(s(x, 19.5, x + 3, 22.5), U // 2, fill=0)


def joystick(d, s):
    d.rounded_rectangle(s(3, 20, 29, 29), 3 * U, fill=255)
    d.line(s(16, 21, 16, 9), fill=255, width=int(3.4 * U))
    d.ellipse(s(10.5, 1.5, 21.5, 12.5), fill=255)
    d.ellipse(s(5.5, 15.5, 11.5, 21.5), fill=255)
    d.rectangle(s(3, 21.6, 29, 22.6), fill=0)


def gear(d, s):
    for i in range(8):
        a = math.radians(i * 45)
        c, n = math.cos(a), math.sin(a)
        pts = [(8, -3.6), (14.6, -2.5), (14.6, 2.5), (8, 3.6)]
        d.polygon([v for x, y in pts for v in s(16 + x * c - y * n, 16 + x * n + y * c)], fill=255)
    d.ellipse(s(5.2, 5.2, 26.8, 26.8), fill=255)
    d.ellipse(s(11, 11, 21, 21), fill=0)


def reset(d, s):
    d.arc(s(4, 4, 28, 28), -40, 250, fill=255, width=4 * U)
    d.polygon(s(3.2, 3.4, 16.6, 1.4, 11.4, 13.4), fill=255)


def speaker(d, s):
    d.polygon(s(2, 12, 8, 12, 15, 5, 15, 27, 8, 20, 2, 20), fill=255)
    for r in (6.5, 12):
        d.arc(s(15 - r, 16 - r, 15 + r, 16 + r), -48, 48, fill=255, width=int(2.6 * U))


def sun(d, s):
    d.ellipse(s(9.5, 9.5, 22.5, 22.5), fill=255)
    for i in range(8):
        a = math.radians(i * 45)
        d.line(s(16 + 9.5 * math.cos(a), 16 + 9.5 * math.sin(a), 16 + 14 * math.cos(a), 16 + 14 * math.sin(a)),
               fill=255, width=3 * U)


def gauge(d, s):
    d.ellipse(s(2, 2, 30, 30), fill=255)
    d.ellipse(s(5, 5, 27, 27), fill=0)
    d.polygon(s(14.4, 14.6, 23.5, 8.5, 17.6, 17.4), fill=255)
    d.ellipse(s(13.2, 13.2, 18.8, 18.8), fill=255)
    d.rounded_rectangle(s(11.5, 21.3, 20.5, 23.7), U, fill=255)


def tick(d, s):
    d.line(s(5, 17, 12.5, 25, 27, 8), fill=255, width=int(4.6 * U), joint="curve")


def left(d, s):
    d.line(s(20, 6, 10, 16, 20, 26), fill=255, width=int(4.4 * U), joint="curve")


def right(d, s):
    d.line(s(12, 6, 22, 16, 12, 26), fill=255, width=int(4.4 * U), joint="curve")


def folder(d, s):
    d.rounded_rectangle(s(2, 5, 14, 14), 2 * U, fill=255)
    d.rounded_rectangle(s(2, 8.5, 30, 27), int(2.5 * U), fill=255)
    d.rectangle(s(2, 11.6, 30, 12.8), fill=0)


def play(d, s):
    d.polygon(s(8, 4, 27, 16, 8, 28), fill=255)


def up(d, s):
    d.line(s(6, 21, 16, 11, 26, 21), fill=255, width=int(4.4 * U), joint="curve")


def down(d, s):
    d.line(s(6, 11, 16, 21, 26, 11), fill=255, width=int(4.4 * U), joint="curve")


def chip(d, s):
    for i in range(4):
        d.rectangle(s(1.5, 6.4 + i * 5.4, 30.5, 9.4 + i * 5.4), fill=255)
    d.rectangle(s(6, 0, 26, 32), fill=0)
    d.rounded_rectangle(s(7.6, 2, 24.4, 30), 2 * U, fill=255)
    d.ellipse(s(13, -1, 19, 5), fill=0)


def notes(d, s):
    d.polygon(s(10, 6, 28, 2, 28, 8, 10, 12), fill=255)
    d.rectangle(s(10, 6, 12.8, 25), fill=255)
    d.rectangle(s(25.2, 3, 28, 21), fill=255)
    d.ellipse(s(3, 20.5, 12.8, 29), fill=255)
    d.ellipse(s(18.2, 16.5, 28, 25), fill=255)


def repeat(d, s):                       # shots: a dot, and two more behind it
    for x, r in ((23, 7), (11, 4.6), (3.6, 2.8)):
        d.ellipse(s(x - r, 16 - r, x + r, 16 + r), fill=255)


ICONS = [cassette, keyboard, joystick, gear, reset, speaker, sun, gauge, tick, left, right,
         folder, play, up, down, chip, notes, repeat]   # 1, 2...: src/gfx.h


def pack(img):                          # 4 bits a pixel, the left one in the high half
    w, h = img.size
    px = img.tobytes()
    out = b""
    for y in range(h):
        row = [px[y * w + x] >> 4 for x in range(w)] + [0]
        out += bytes(row[x] << 4 | row[x + 1] for x in range(0, w, 2))
    return out


def finish(height, ascent, table, bits):
    assert len(bits) < 65536
    return struct.pack("<BBH", height, ascent, len(bits)) + table + bits + b"\0" * (-len(bits) % 4)


def make_icons():
    table, bits = b"", b""
    for code in range(128):
        if 1 <= code <= len(ICONS):
            table += struct.pack("<HBBbbBB", len(bits), ICON, ICON, 0, 0, ICON, 0)
            bits += pack(icon(ICONS[code - 1]))
        else:
            table += bytes(8)
    return finish(ICON, ICON, table, bits)


def make(size):
    font = ImageFont.truetype(FONT, size)
    ascent, descent = font.getmetrics()
    table, bits = b"", b""
    for code in range(128):
        ch = EXTRA.get(code, chr(code) if 32 <= code < 127 else None)
        if ch is None:
            table += struct.pack("<HBBbbBB", 0, 0, 0, 0, 0, 0, 0)
            continue
        x0, y0, x1, y1 = font.getbbox(ch)
        w, h = max(0, x1 - x0), max(0, y1 - y0)
        table += struct.pack("<HBBbbBB", len(bits), w, h, x0, y0, round(font.getlength(ch)), 0)
        if not w or not h:
            continue
        img = Image.new("L", (w, h))
        ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255)
        bits += pack(img)
    return finish(ascent + descent, ascent, table, bits)


out = Path(__file__).resolve().parents[1] / "src" / "font.bin"
out.write_bytes(b"".join([make(s) for s in SIZES] + [make_icons()]))
print(out, out.stat().st_size, "bytes")
