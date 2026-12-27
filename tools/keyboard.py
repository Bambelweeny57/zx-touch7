#!/usr/bin/env python3
"""Draw the touch keyboards: 40 keys with the 48K Spectrum's legends -> src/keyboard.bin, and those of
the grey Spectrum +2 -> src/keyboard_plus2.bin

    PYTHONPATH=<folder with Pillow> ~/.platformio/penv/Scripts/python.exe tools/keyboard.py [preview.png preview_plus2.png]

The files: 256 colours (RGB565, little-endian), then KEYBOARD_W x KEYBOARD_H colour numbers.
The font is DejaVu Sans Bold (free licence), from FreeCAD's matplotlib; $FONT for another place.
The 48K's key grid must match src/keyboard.h; the +2's is read from src/keyboard.c.
"""
import os
import re
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

FONT = os.environ.get("FONT", "C:/Program Files/FreeCAD 1.0/bin/Lib/site-packages/matplotlib/mpl-data/fonts/ttf/DejaVuSans-Bold.ttf")
KEY_W, KEY_H, COLS, ROWS = 80, 64, 10, 4
W, H = KEY_W * COLS, KEY_H * ROWS
SCALE = 4                               # drawn large, then reduced: smooth edges

CASE, KEY, EDGE = "#17181b", "#4a4f57", "#6c727c"
WHITE, RED, GREEN = "#f4f4f4", "#ff6a5e", "#5fe07a"
BLUE_, RED_, MAGENTA_, GREEN_, CYAN_, YELLOW_ = "#7f9dff", "#ff6a5e", "#ff7cff", "#5fe07a", "#55e6e6", "#f2e94e"

# main, symbol shift (red), keyword on the key, its colour, above the key, its colour, below (red)
DIGITS = [
    ("1", "!", "BLUE", BLUE_, "EDIT", "DEF FN"), ("2", "@", "RED", RED_, "CAPS LOCK", "FN"),
    ("3", "#", "MAGENTA", MAGENTA_, "TRUE VIDEO", "LINE"), ("4", "$", "GREEN", GREEN_, "INV. VIDEO", "OPEN #"),
    ("5", "%", "CYAN", CYAN_, "\u25c0", "CLOSE #"), ("6", "&", "YELLOW", YELLOW_, "\u25bc", "MOVE"),
    ("7", "'", "WHITE", WHITE, "\u25b2", "ERASE"), ("8", "(", "", WHITE, "\u25b6", "POINT"),
    ("9", ")", "", WHITE, "GRAPHICS", "CAT"), ("0", "_", "BLACK", "#b9bec7", "DELETE", "FORMAT"),
]
LETTERS = {
    "Q": ("<=", "PLOT", "SIN", "ASN"), "W": ("<>", "DRAW", "COS", "ACS"), "E": (">=", "REM", "TAN", "ATN"),
    "R": ("<", "RUN", "INT", "VERIFY"), "T": (">", "RAND", "RND", "MERGE"), "Y": ("AND", "RETURN", "STR$", "["),
    "U": ("OR", "IF", "CHR$", "]"), "I": ("AT", "INPUT", "CODE", "IN"), "O": (";", "POKE", "PEEK", "OUT"),
    "P": ('"', "PRINT", "TAB", "\u00a9"),
    "A": ("STOP", "NEW", "READ", "~"), "S": ("NOT", "SAVE", "RESTORE", "|"), "D": ("STEP", "DIM", "DATA", "\\"),
    "F": ("TO", "FOR", "SGN", "{"), "G": ("THEN", "GOTO", "ABS", "}"), "H": ("\u2191", "GOSUB", "SQR", "CIRCLE"),
    "J": ("-", "LOAD", "VAL", "VAL$"), "K": ("+", "LIST", "LEN", "SCREEN$"), "L": ("=", "LET", "USR", "ATTR"),
    "Z": (":", "COPY", "LN", "BEEP"), "X": ("\u00a3", "CLEAR", "EXP", "INK"), "C": ("?", "CONT", "LPRINT", "PAPER"),
    "V": ("/", "CLS", "LLIST", "FLASH"), "B": ("*", "BORDER", "BIN", "BRIGHT"), "N": (",", "NEXT", "INKEY$", "OVER"),
    "M": (".", "PAUSE", "PI", "INVERSE"),
}
ROW_KEYS = [None, "QWERTYUIOP", "ASDFGHJKL\n", "^ZXCVBNM_ "]


def font(size):
    return ImageFont.truetype(FONT, int(size * SCALE))


def keyboard_48():
    img = Image.new("RGB", (W * SCALE, H * SCALE), CASE)
    d = ImageDraw.Draw(img)
    big, small, mid = font(20), font(9.5), font(11)

    def text(x, y, s, f, colour, anchor="mm", room=KEY_W - 4):
        size = f.size
        while d.textlength(s, font=f) > room * SCALE:       # squeeze long words in
            size -= 1
            f = ImageFont.truetype(FONT, size)
        d.text((x * SCALE, y * SCALE), s, font=f, fill=colour, anchor=anchor)

    for row in range(ROWS):
        for col in range(COLS):
            x, y = col * KEY_W, row * KEY_H
            d.rounded_rectangle([(x + 3) * SCALE, (y + 13) * SCALE, (x + KEY_W - 3) * SCALE, (y + 51) * SCALE],
                                6 * SCALE, fill=KEY, outline=EDGE, width=SCALE)
            cx = x + KEY_W / 2
            name = None if row == 0 else ROW_KEYS[row][col]
            if name is None:
                main_, sym, word, colour, above, below = DIGITS[col]
                above_colour = WHITE
            elif name in LETTERS:
                main_, (sym, word, above, below) = name, LETTERS[name]
                colour, above_colour = WHITE, GREEN
            else:
                lines, c = {"\n": (["ENTER"], WHITE), "^": (["CAPS", "SHIFT"], WHITE),
                            "_": (["SYMBOL", "SHIFT"], RED), " ": (["BREAK", "SPACE"], WHITE)}[name]
                for i, s in enumerate(lines):
                    text(cx, y + 32 + (i - (len(lines) - 1) / 2) * 14, s, mid, c)
                continue
            text(x + 20, y + 26, main_, big, WHITE)
            text(x + 55, y + 26, sym, font(16) if len(sym) < 3 and not sym.isalpha() else mid, RED, room=36)
            text(cx, y + 43.5, word, small, colour, room=KEY_W - 12)
            text(cx, y + 6.5, above, small, above_colour)
            text(cx, y + 57, below, small, RED)

    return img


# The +2, after a photo of a real one: legends in the order of the table in src/keyboard.c. No keywords
# but the three needed to load a tape
PLUS2 = """TRUE|VIDEO INV|VIDEO !1 @2 #3 $4 %5 &6 '7 (8 )9 _0 BREAK DELETE GRAPH Q W E <R:RUN >T Y U I:CODE O P ENTER1
EXTEND~MODE EDIT A S D F G \u2191H -J:LOAD +K =L ENTER2 CAPS~SHIFT CAPS|LOCK :Z \u00a3X ?C /V *B N M . CAPS~SHIFT
SYMB|SHIFT ; " LEFT RIGHT SPACE UP DOWN , SYMB|SHIFT""".split()
GAP, SIDE, FACE_TOP, FACE_BOTTOM, SHINE, INK = "#141517", "#33353a", (92, 94, 100), (74, 76, 83), "#7d8089", "#f6f6f6"


def keyboard_plus2():
    table = (Path(__file__).resolve().parents[1] / "src" / "keyboard.c").read_text(encoding="utf-8")
    table = table[table.index("plus2[KEYBOARD_MAX] = {"):]
    keys = [tuple(map(int, m)) for m in re.findall(r"\{ (\d+), (\d+), (\d+), ", table[:table.index("};")])]
    assert len(keys) == len(PLUS2), (len(keys), len(PLUS2))
    img = Image.new("RGB", (W * SCALE, H * SCALE), GAP)
    d = ImageDraw.Draw(img)
    slanted = str(Path(FONT).with_name("DejaVuSans-BoldOblique.ttf"))

    def s(*v):
        return [round(x * SCALE) for x in v]

    def text(x, y, what, size, anchor="mm"):
        d.text((x * SCALE, y * SCALE), what, font=ImageFont.truetype(slanted, round(size * SCALE)), fill=INK, anchor=anchor)

    def face(x0, y0, x1, y1, top, bottom):          # lighter above, over the rows top to bottom
        mask = Image.new("L", img.size)
        ImageDraw.Draw(mask).rounded_rectangle(s(x0, y0, x1, y1), 4 * SCALE, fill=255)
        shade = Image.new("RGB", (1, H * SCALE))
        for y in range(H * SCALE):
            f = min(1, max(0, (y / SCALE - top) / (bottom - top)))
            shade.putpixel((0, y), tuple(round(a + (b - a) * f) for a, b in zip(FACE_TOP, FACE_BOTTOM)))
        img.paste(shade.resize(img.size), (0, 0), mask)

    row_h = H // 5
    for (x, row, half_w), name in zip(keys, PLUS2):
        w, y, h = half_w * 2, row * row_h, row_h if row < 4 else H - 4 * row_h
        if name == "ENTER1":                        # drawn with the other half
            upper = (x, y)
            continue
        d.rounded_rectangle(s(x + 1.5, y + 1.5, x + w - 1.5, y + h - 1.5), 4 * SCALE, fill=SIDE)
        top = y + 2.5
        if name == "ENTER2":
            top = upper[1] + 2.5
            d.rounded_rectangle(s(upper[0] + 1.5, upper[1] + 1.5, x + w - 1.5, y + h - 1.5), 4 * SCALE, fill=SIDE)
            face(upper[0] + 5, top, x + w - 5, y + h - 8, top, y + h - 8)
        face(x + 5, y + 2.5, x + w - 5, y + h - 8, top, y + h - 8)
        d.line(s(x + 9, y + h - 8, x + w - 9, y + h - 8), fill=SHINE, width=SCALE)      # the front edge
        cx, cy = x + w / 2, y + 23
        arrows = {"LEFT": (-1, 0), "RIGHT": (1, 0), "UP": (0, -1), "DOWN": (0, 1)}
        if name == "ENTER2":
            text(x + 14, cy + 2, "ENTER", 11, "lm")
            d.line(s(x + 62, cy + 3, x + w - 18, cy + 3, x + w - 18, y - 12), fill=INK, width=round(1.6 * SCALE))
        elif name == "SPACE":
            pass
        elif name in arrows:
            dx, dy = arrows[name]
            p = [(-6, 5), (0, -3), (6, 5)] if dy < 0 else [(-6, -4), (0, 4), (6, -4)] if dy else [(4 * -dx, -7), (4 * dx, 0), (4 * -dx, 7)]
            d.line([(round((cx + a) * SCALE), round((cy + b) * SCALE)) for a, b in p], fill=INK, width=round(2.6 * SCALE), joint="curve")
        elif len(name) == 1 and not name.isalnum():
            text(cx - 4, cy + 1, name, 19)
        elif len(name.split(":")[0]) <= 2 or name[1:2] == ":":
            main_, _, word = name.partition(":") if not name.startswith(":") else (name, "", "")
            main_, sym = main_[-1], main_[:-1]
            text(cx - 3, y + 29, main_, 18)
            if sym:
                text(cx - (13 if word else 4), y + 11, sym, 13)
            if word:
                text(cx + (8 if sym else 0), y + 11, word, 8.5)
        elif "|" in name:
            for i, line in enumerate(name.split("|")):
                text(cx, cy - 5 + i * 11, line, 9.5)
        else:
            text(x + 11, cy + 2, name.replace("~", " "), 11 if w > 110 else 9.5, "lm")
    return img


def save(img, name, preview):
    img = img.resize((W, H), Image.LANCZOS)
    if preview:
        img.save(preview)
    p = img.quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = (p.getpalette() + [0] * 768)[:768]
    colours = [(pal[i] >> 3) << 11 | (pal[i + 1] >> 2) << 5 | pal[i + 2] >> 3 for i in range(0, 768, 3)]
    out = Path(__file__).resolve().parents[1] / "src" / name
    out.write_bytes(struct.pack("<256H", *colours) + p.tobytes())
    print(out, out.stat().st_size, "bytes")


previews = sys.argv[1:] + [None, None]
save(keyboard_48(), "keyboard.bin", previews[0])
save(keyboard_plus2(), "keyboard_plus2.bin", previews[1])
