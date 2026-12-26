#!/usr/bin/env python3
"""Talk to the emulator over its USB socket (src/link.c). Any number of commands, done in order:

    ~/.platformio/penv/Scripts/python.exe tools/link.py load game.z80 key ENTER wait 2 screen game.png

    load FILE           a .sna or .z80 snapshot, and run it; or a .tap or .tzx tape: LOAD "" is typed
    save FILE           what the machine is doing now, as a .z80 snapshot
    regs                print the registers
    peek ADDRESS N      print memory
    poke ADDRESS B,B..  bytes into RAM
    put ADDRESS FILE    a file into RAM
    screen FILE         the Spectrum's picture, as .png
    lcd FILE            all of the LCD, menus included, as .png (some seconds)
    key KEYS            press them together: "ENTER", "CAPS+1", "SYM+P"
    type KEYS           one after another: "J SYM+P SYM+P ENTER"
    tap X Y             touch the LCD (800 x 480)
    hold X Y SECONDS    the same for longer; the next commands are done meanwhile
    ls FOLDER           what is on the SD card: ls /, ls d
    get PATH FILE       a file from the card
    run PATH            load one from the card: run "d/GAME.TAP"
    set NAME VALUE      a setting, as in zx-touch7.cfg: "set machine 1" is the 128K
    reset               reset the Spectrum
    wait SECONDS        and print the log meanwhile
    log SECONDS         the same

Numbers may be 0x8000 or 32768. The port is COM14, or PORT from the environment.
"""
import base64
import os
import struct
import sys
import time
import zlib
from pathlib import Path

import serial

ROWS = ["CAPS Z X C V", "A S D F G", "Q W E R T", "1 2 3 4 5", "0 9 8 7 6", "P O I U Y", "ENTER L K J H", "SPACE SYM M N B"]
KEYS = {name: (row, bit) for row, names in enumerate(ROWS) for bit, name in enumerate(names.split())}


class Link:
    def __init__(self, port):
        self.port = serial.Serial(baudrate=115200, timeout=0.1, write_timeout=30)
        self.port.port = port
        self.port.dtr = self.port.rts = False       # these can reset the ESP32
        self.port.open()
        self.rest = b""
        for _ in range(20):                         # it may be starting up
            try:
                self.ask("hello", timeout=0.5)
                return
            except TimeoutError:
                pass
        sys.exit(f"no answer on {port}")

    def lines(self, timeout):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            self.rest += self.port.read(self.port.in_waiting or 1)
            *lines, self.rest = self.rest.split(b"\n")
            for line in lines:
                line = line.decode("ascii", "replace").strip()
                if line:
                    yield line

    def log(self, seconds):
        for line in self.lines(seconds):
            if not line.startswith("@"):
                print(line)

    def ask(self, command, data=b"", timeout=5):
        if data:
            command += f" {len(data)} {zlib.crc32(data)}"
        self.port.write(command.encode() + b"\n" + data)
        got = []
        for line in self.lines(timeout):
            if line.startswith("@d "):
                got.append(line[3:])
            elif line.startswith("@error"):
                raise SystemExit(f"{command}: {line[7:]}")
            elif line.startswith("@ok"):
                if not got:
                    return line[4:]
                data = b"".join(base64.b64decode(x) for x in got)
                size, crc = map(int, line.split()[1:])
                if len(data) != size or zlib.crc32(data) != crc:
                    raise SystemExit(f"{command}: the answer was damaged")
                return data
            else:
                print(line)
        raise TimeoutError(command)

    def memory(self):
        state = self.ask("state", timeout=10)
        ram = bytearray(65536)
        at = 32 + struct.unpack_from("<H", state, 30)[0]
        # Which page is at 4000h, 8000h and c000h: for a 128K, 3 + the bank
        pages = [8, 5, 3 + (state[35] & 7)] if state[34] == 4 else [8, 4, 5]
        while at < len(state):
            for i, page in enumerate(pages, 1):
                if page == state[at + 2]:
                    ram[i * 0x4000:(i + 1) * 0x4000] = state[at + 3:at + 3 + 0x4000]
            at += 3 + 0x4000
        return state, ram

    def press(self, names, frames=10):
        rows = [0] * 8
        for name in names.upper().split("+"):
            if name not in KEYS:
                sys.exit(f"no key {name}: {' '.join(KEYS)}")
            row, bit = KEYS[name]
            rows[row] |= 1 << bit
        self.ask(f"keys {' '.join(map(str, rows))} {frames}")
        time.sleep((frames + 4) * 0.02)


def registers(state):
    a, f, bc, hl, _, sp, i, r, flags, de, bc2, de2, hl2, a2, f2, iy, ix, iff1, iff2, im = struct.unpack_from(
        "<BBHHHHBBBHHHHBBHHBBB", state)
    pc = struct.unpack_from("<H", state, 32)[0]
    r = r & 127 | (flags & 1) << 7
    print(f"PC {pc:04x}  SP {sp:04x}  AF {a:02x}{f:02x}  BC {bc:04x}  DE {de:04x}  HL {hl:04x}  IX {ix:04x}  IY {iy:04x}")
    print(f"AF' {a2:02x}{f2:02x}  BC' {bc2:04x}  DE' {de2:04x}  HL' {hl2:04x}  I {i:02x}  R {r:02x}  IM {im & 3}"
          f"  IFF {iff1}{iff2}  border {flags >> 1 & 7}")
    if state[34] == 4:
        print(f"128K, port 7ffd {state[35]:02x}  AY {state[39:55].hex(' ')}")


def save_png(path, w, h, depth, kind, rows, palette=b""):
    def chunk(name, body):
        return struct.pack(">I", len(body)) + name + body + struct.pack(">I", zlib.crc32(name + body))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, kind, 0, 0, 0))
                           + (chunk(b"PLTE", palette) if palette else b"")
                           + chunk(b"IDAT", zlib.compress(b"".join(b"\0" + r for r in rows))) + chunk(b"IEND", b""))


def lcd_png(path, data, w=800, h=480):
    rgb = bytearray()
    for (c,) in struct.iter_unpack("<H", data):
        rgb += bytes(((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31))
    save_png(path, w, h, 8, 2, [bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h)])


def screen_png(path, pixels, w=400, h=240):
    colours = b"".join(bytes(((v if c & 2 else 0), (v if c & 4 else 0), (v if c & 1 else 0)))
                       for c in range(16) for v in [255 if c & 8 else 215])
    save_png(path, w, h, 4, 3, [bytes(x >> 4 | (x & 15) << 4 for x in pixels[y * w // 2:(y + 1) * w // 2]) for y in range(h)], colours)


def main():
    args = sys.argv[1:]
    if not args or args[0] in ("-h", "--help"):
        sys.exit(__doc__)
    link = Link(os.environ.get("PORT", "COM14"))

    def number():
        return int(args.pop(0), 0)
    while args:
        what = args.pop(0)
        if what == "load":
            path = Path(args.pop(0))
            kind = path.suffix.lower()[1:]
            if kind not in ("sna", "z80", "tap", "tzx"):
                sys.exit("load takes .sna, .z80, .tap and .tzx files")
            link.ask(f"load {kind}", path.read_bytes())
        elif what == "save":
            Path(args.pop(0)).write_bytes(link.memory()[0])
        elif what == "regs":
            registers(link.memory()[0])
        elif what == "peek":
            at, n = number(), number()
            ram = link.memory()[1]
            for a in range(at, min(at + n, 65536), 16):
                row = ram[a:min(a + 16, at + n)]
                print(f"{a:04x}  {row.hex(' '):47}  {''.join(chr(c) if 32 <= c < 127 else '.' for c in row)}")
        elif what == "poke":
            at = number()
            link.ask(f"poke {at}", bytes(int(b, 0) for b in args.pop(0).split(",")))
        elif what == "put":
            at = number()
            link.ask(f"poke {at}", Path(args.pop(0)).read_bytes())
        elif what == "screen":
            screen_png(args.pop(0), link.ask("screen", timeout=10))
        elif what == "lcd":
            lcd_png(args.pop(0), link.ask("lcd", timeout=40))
        elif what == "key":
            link.press(args.pop(0))
        elif what == "type":
            for names in args.pop(0).split():
                link.press(names)
        elif what == "tap":
            link.ask(f"tap {number()} {number()} 100")
            time.sleep(0.3)
        elif what == "hold":
            link.ask(f"tap {number()} {number()} {int(float(args.pop(0)) * 1000)}")
            time.sleep(0.05)
        elif what == "ls":
            print(link.ask(f"ls {args.pop(0).strip('/')}", timeout=20).decode("utf-8", "replace"))
        elif what == "get":
            path = args.pop(0)
            Path(args.pop(0)).write_bytes(link.ask(f"get {path}", timeout=60))
        elif what == "run":
            link.ask(f"run {args.pop(0)}", timeout=20)
        elif what == "set":
            link.ask(f"set {args.pop(0)} {number()}")
        elif what == "reset":
            link.ask("reset")
        elif what in ("wait", "log"):
            link.log(float(args.pop(0)))
        else:
            sys.exit(f"what is {what}?\n{__doc__}")


main()
