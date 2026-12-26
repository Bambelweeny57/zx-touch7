#!/usr/bin/env python3
"""Build the touch keyboard for the PC and test it, typing into the 48K Spectrum.

    ~/.platformio/penv/Scripts/python.exe test/keyboard/run.py
"""
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")
exe = HERE / "build" / "keyboard_test.exe"
exe.parent.mkdir(exist_ok=True)
subprocess.run([ZIG, "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-I", ROOT / "src", "-I", ROOT / "components/z80",
                "-I", ROOT / "components/spectrum", "-o", exe, HERE / "keyboard_test.c", ROOT / "src/keyboard.c",
                ROOT / "components/spectrum/spectrum.c", ROOT / "components/spectrum/tape.c",
                ROOT / "components/spectrum/ay.c"], check=True)
sys.exit(subprocess.run([exe]).returncode)
