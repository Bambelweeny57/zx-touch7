#!/usr/bin/env python3
"""Build the Z80 core for the PC and run every test on it (about a minute on 8 cores).

    ~/.platformio/penv/Scripts/python.exe test/z80/run.py [own] [fuse] [sst] [zex]

With no names: all of them. The test suites are other people's, so they are not in the repo: the
first run fetches them into data/ (git-ignored, about 1.4 GB, nearly all of it SingleStepTests).
Compiler: $ZIG, or zig in D:/Github/Tools/zig (pip install --target D:/Github/Tools/zig ziglang).
"""
import os
import subprocess
import sys
import tarfile
import time
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE.parents[1] / "components" / "z80"
DATA = HERE / "data"
ZIG = os.environ.get("ZIG", "D:/Github/Tools/zig/ziglang/zig.exe")
FUSE = "https://raw.githubusercontent.com/FuseEmulator/fuse-emulator-svn/HEAD/fuse/z80/tests/"
ZEX = "https://raw.githubusercontent.com/superzazu/z80/HEAD/roms/"
SST = "https://codeload.github.com/SingleStepTests/z80/tar.gz/HEAD"
SST_FILES = 1604


def fetch(url, path):
    if path.exists():
        return
    print("fetching", url, flush=True)
    path.parent.mkdir(parents=True, exist_ok=True)
    part = path.with_name(path.name + ".part")
    urllib.request.urlretrieve(url, part)
    part.replace(path)


def fetch_sst():
    out = DATA / "sst"
    if out.is_dir() and len(list(out.glob("*.json"))) == SST_FILES:
        return
    tar = DATA / "sst.tar.gz"
    fetch(SST, tar)
    out.mkdir(exist_ok=True)
    with tarfile.open(tar) as t:
        for m in t:
            if m.isfile() and "/v1/" in m.name and m.name.endswith(".json"):
                (out / Path(m.name).name).write_bytes(t.extractfile(m).read())
    tar.unlink()


def main():
    which = sys.argv[1:] or ["own", "fuse", "sst", "zex"]
    exe = HERE / "build" / "z80_test.exe"
    exe.parent.mkdir(exist_ok=True)
    subprocess.run([ZIG, "cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-I", SRC, "-o", exe,
                    HERE / "z80_test.c"], check=True)

    jobs = []
    if "zex" in which:                      # the longest: first
        for f in ("zexall.cim", "zexdoc.cim"):
            fetch(ZEX + f, DATA / f)
            jobs.append(["zex", DATA / f])
    if "own" in which:
        jobs.append(["own"])
    if "fuse" in which:
        for f in ("tests.in", "tests.expected"):
            fetch(FUSE + f, DATA / "fuse" / f)
        jobs.append(["fuse", DATA / "fuse/tests.in", DATA / "fuse/tests.expected"])
    if "sst" in which:
        fetch_sst()
        files = sorted((DATA / "sst").glob("*.json"))
        if len(files) != SST_FILES:
            sys.exit(f"SingleStepTests: {len(files)} files, not {SST_FILES}")
        jobs += [["sst"] + [f.name for f in files[i:i + 100]] for i in range(0, len(files), 100)]

    def run(job):
        cwd = DATA / "sst" if job[0] == "sst" else HERE
        r = subprocess.run([exe] + job, capture_output=True, text=True, cwd=cwd)
        return job[0], r.returncode, r.stdout + r.stderr

    start, bad, tests = time.time(), 0, 0
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 1)) as pool:
        for name, code, out in pool.map(run, jobs):
            bad += code != 0
            if name == "sst":               # one line for all of them, plus any failures
                tests += int(out.rsplit("SST: ", 1)[1].split()[0]) if "SST: " in out else 0
                if code == 0:
                    continue
            print(out, end="", flush=True)
    if "sst" in which:
        print(f"SST: {tests} tests in all")
    print("FAILED" if bad else "all passed", f"({time.time() - start:.0f} s)")
    return bad != 0


if __name__ == "__main__":
    sys.exit(main())
