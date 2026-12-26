#!/usr/bin/env python3
"""Build the menu for the PC, test it, and save its screens as build/*.png.

    ~/.platformio/penv/Scripts/python.exe test/menu/run.py
"""
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from ppm2png import png  # noqa: E402

SRC = HERE.parents[1] / "src"
OUT = HERE / "build"
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")
OUT.mkdir(exist_ok=True)
exe = OUT / "menu_test.exe"
subprocess.run([ZIG, "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-I", SRC, "-o", exe, HERE / "menu_test.c",
                SRC / "menu.c", SRC / "gfx.c", SRC / "settings.c"], check=True)
code = subprocess.run([exe, SRC / "font.bin"], cwd=OUT).returncode
for f in OUT.glob("*.ppm"):
    png(f)
sys.exit(code)
