#!/usr/bin/env python3
"""Build the Spectrum for the PC, test it, and save its screens as build/*.png.

    ~/.platformio/penv/Scripts/python.exe test/spectrum/run.py
"""
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from ppm2png import png  # noqa: E402

SRC = HERE.parents[1] / "components"
OUT = HERE / "build"
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")

OUT.mkdir(exist_ok=True)
exe = OUT / "spectrum_test.exe"
subprocess.run([ZIG, "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-DSPECTRUM_TEST", "-I", SRC / "z80",
                "-I", SRC / "spectrum", "-o", exe, HERE / "spectrum_test.c", SRC / "spectrum" / "spectrum.c",
                SRC / "spectrum" / "snapshot.c", SRC / "spectrum" / "ay.c", SRC / "spectrum" / "tape.c"], check=True)
code = subprocess.run([exe, HERE.parents[1] / "games" / "01 FAV"], cwd=OUT).returncode
for f in OUT.glob("*.ppm"):
    png(f)
sys.exit(code)
