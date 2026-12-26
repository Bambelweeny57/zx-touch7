#!/usr/bin/env python3
"""Build the 48K Spectrum for the PC, test it, and save its screens as build/*.png.

    ~/.platformio/penv/Scripts/python.exe test/spectrum/run.py
"""
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE.parents[1] / "components"
OUT = HERE / "build"
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")


def png(ppm):
    head, data = ppm.read_bytes().split(b"\n", 1)
    w, h = map(int, head.split()[1:3])
    rows = b"".join(b"\0" + data[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    ppm.with_suffix(".png").write_bytes(
        b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
    ppm.unlink()


OUT.mkdir(exist_ok=True)
exe = OUT / "spectrum_test.exe"
subprocess.run([ZIG, "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-DSPECTRUM_TEST", "-I", SRC / "z80",
                "-I", SRC / "spectrum", "-o", exe, HERE / "spectrum_test.c", SRC / "spectrum" / "spectrum.c"], check=True)
code = subprocess.run([exe], cwd=OUT).returncode
for f in OUT.glob("*.ppm"):
    png(f)
sys.exit(code)
