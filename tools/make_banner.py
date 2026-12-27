#!/usr/bin/env python3
"""Draw docs/banner.png (1280 x 440) for the README, around docs/keyboard-plus2.png.

    PYTHONPATH=<folder with Pillow> ~/.platformio/penv/Scripts/python.exe tools/make_banner.py

The pictures in docs/ are the board's own LCD: tools/link.py lcd FILE.
Uses the Windows fonts Segoe UI and Consolas.
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

DOCS = Path(__file__).resolve().parents[1] / "docs"
W, H = 1280, 440
SCALE = 2                               # drawn larger, then reduced: smooth edges
BACK, TITLE, SOFT = (16, 18, 27), (245, 245, 250), (170, 180, 200)
STRIPES = [(255, 26, 26), (255, 216, 0), (26, 216, 26), (0, 200, 232)]
FEATURES = [
    ("48K and 128K", "written from scratch, at the real 50 frames a second"),
    ("Touch", "Spectrum and +2 keyboards, joystick with auto fire"),
    ("Sound", "beeper and AY-3-8912 in stereo, through an I2S DAC"),
    ("SD card", ".tap and .tzx tapes, .sna and .z80 snapshots"),
]


def font(name, size):
    return ImageFont.truetype(f"C:/Windows/Fonts/{name}", size * SCALE)


def s(*v):
    return [round(x * SCALE) for x in v]


def main():
    img = Image.new("RGB", (W * SCALE, H * SCALE), BACK)
    d = ImageDraw.Draw(img)
    f = font("segoeuib.ttf", 84)
    d.text(s(40, 12), "zx-touch7", font=f, fill=TITLE)
    x = d.textbbox(s(40, 12), "zx-touch7", font=f)[2] / SCALE + 24
    for i, c in enumerate(STRIPES):
        d.polygon(s(x + i * 14, 100, x + i * 14 + 14, 100, x + i * 14 + 72, 42, x + i * 14 + 58, 42), fill=c)
    d.text(s(42, 116), "A ZX Spectrum 48K / 128K emulator", font=font("segoeui.ttf", 26), fill=SOFT)
    d.text(s(42, 150), 'on a 7" ESP32-S3 touch screen', font=font("segoeui.ttf", 26), fill=SOFT)
    for i, ((name, what), c) in enumerate(zip(FEATURES, STRIPES)):
        y = 204 + i * 56
        d.rectangle(s(40, y + 4, 46, y + 42), fill=c)
        d.text(s(60, y), name, font=font("segoeuib.ttf", 22), fill=TITLE)
        d.text(s(60, y + 29), what, font=font("consola.ttf", 17), fill=tuple(round(v + (255 - v) * 0.35) for v in c))
    shot = Image.open(DOCS / "keyboard-plus2.png").convert("RGB")
    w, h = 560, 336
    x, y = W - w - 40, (H - h) // 2
    d.rounded_rectangle(s(x - 14, y - 14, x + w + 14, y + h + 14), 16 * SCALE, fill=(36, 38, 48), outline=(70, 74, 90), width=2 * SCALE)
    img.paste(shot.resize(s(w, h), Image.LANCZOS), s(x, y))
    img.resize((W, H), Image.LANCZOS).save(DOCS / "banner.png", optimize=True)
    print(DOCS / "banner.png")


main()
