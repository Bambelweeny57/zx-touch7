#!/usr/bin/env python3
"""Draw the touch keyboard: 40 keys with the 48K Spectrum's legends -> src/keyboard.bin

    PYTHONPATH=<folder with Pillow> ~/.platformio/penv/Scripts/python.exe tools/keyboard.py [preview.png]

keyboard.bin: 256 colours (RGB565, little-endian), then KEYBOARD_W x KEYBOARD_H colour numbers.
The font is DejaVu Sans Bold (free licence), from FreeCAD's matplotlib; $FONT for another place.
The key grid must match src/keyboard.h.
"""
import os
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


def main():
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

    img = img.resize((W, H), Image.LANCZOS)
    if len(sys.argv) > 1:
        img.save(sys.argv[1])
    p = img.quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = (p.getpalette() + [0] * 768)[:768]
    colours = [(pal[i] >> 3) << 11 | (pal[i + 1] >> 2) << 5 | pal[i + 2] >> 3 for i in range(0, 768, 3)]
    out = Path(__file__).resolve().parents[1] / "src" / "keyboard.bin"
    out.write_bytes(struct.pack("<256H", *colours) + p.tobytes())
    print(out, out.stat().st_size, "bytes")


main()
