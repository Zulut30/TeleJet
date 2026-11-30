#!/usr/bin/env python3
"""Keeps the inputs of the TeleJet link compressed on disk (Windows WOF).

Mangled template names are about 85% of the 16 GB of objects and libraries
that the link reads, and they compress 12:1 with XPRESS16K. A link that finds
its inputs out of memory (after a break, or when other programs use the RAM)
then reads 1.3 GB from the disk instead of 16 GB. Compression keeps the file
times, so ninja sees no change. A rebuilt object is written uncompressed;
tools/dev_win64.ps1 runs this after every successful build to compress it.

Usage: python tools/compact_objects.py [-j N]
"""
import argparse
import concurrent.futures
import ctypes
import os
import subprocess
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "out")
NINJA_FILE = "build-Release.ninja"
EXECUTABLE = "Release/TeleJet.exe"
CACHE = os.path.join(BUILD, "dev_link_inputs.txt")
BATCH = 64
MIN_SIZE = 1 << 20
BELOW_NORMAL_PRIORITY_CLASS = 0x4000

kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.GetCompressedFileSizeW.restype = ctypes.c_uint32
kernel32.GetCompressedFileSizeW.argtypes = [ctypes.c_wchar_p,
    ctypes.POINTER(ctypes.c_uint32)]


def ninja_program():
    with open(os.path.join(BUILD, "CMakeCache.txt"), encoding="utf-8",
            errors="replace") as cache:
        for line in cache:
            if line.startswith("CMAKE_MAKE_PROGRAM:"):
                return line.split("=", 1)[1].strip()
    return "ninja"


def link_inputs():
    """Objects and libraries of the link, listed again after CMake runs."""
    manifest = os.path.join(BUILD, NINJA_FILE)
    if (os.path.exists(CACHE)
            and os.path.getmtime(CACHE) >= os.path.getmtime(manifest)):
        with open(CACHE, encoding="utf-8") as stream:
            return stream.read().splitlines()
    query = subprocess.run(
        [ninja_program(), "-f", NINJA_FILE, "-t", "query", EXECUTABLE],
        cwd=BUILD, capture_output=True, text=True, errors="replace").stdout
    paths, inputs = [], False
    for line in query.splitlines():
        if line.startswith("  ") and not line.startswith("    "):
            inputs = line.strip().startswith("input:")
            continue
        name = line.strip()
        # "|" marks libraries the link reads, "||" order-only targets.
        if not inputs or not name or name.startswith("||"):
            continue
        path = os.path.normpath(os.path.join(BUILD, name.lstrip("| ")))
        if os.path.isfile(path):
            paths.append(path)
    with open(CACHE, "w", encoding="utf-8") as stream:
        stream.write("\n".join(paths))
    return paths


def size_on_disk(path):
    high = ctypes.c_uint32()
    low = kernel32.GetCompressedFileSizeW(path, ctypes.byref(high))
    if low == 0xFFFFFFFF and ctypes.get_last_error():
        return None
    return (high.value << 32) + low


def compact(batch):
    subprocess.run(["compact", "/c", "/exe:xpress16k", "/i", "/q", *batch],
        capture_output=True, creationflags=BELOW_NORMAL_PRIORITY_CLASS)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("-j", "--jobs", type=int, default=4)
    options = parser.parse_args()

    started = time.time()
    pending = []
    for path in link_inputs():
        size = os.path.getsize(path) if os.path.exists(path) else 0
        disk = size_on_disk(path) if size >= MIN_SIZE else None
        if disk is not None and disk >= size:
            pending.append(path)
    if not pending:
        print("link inputs already compressed")
        return
    before = sum(os.path.getsize(path) for path in pending)
    batches = [pending[i:i + BATCH] for i in range(0, len(pending), BATCH)]
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        list(pool.map(compact, batches))
    after = sum(size_on_disk(path) or 0 for path in pending)
    print(f"compressed {len(pending)} link inputs, {before >> 20} MB "
        f"to {after >> 20} MB in {time.time() - started:.0f} s")


if __name__ == "__main__":
    main()
