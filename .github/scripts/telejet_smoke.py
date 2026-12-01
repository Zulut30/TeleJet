#!/usr/bin/env python3
"""Starts a TeleJet build on a fresh profile and checks that it comes up.

Usage: telejet_smoke.py EXECUTABLE [--timeout SECONDS] [--settle SECONDS]

The app starts in the tray with -debug on a temporary -workdir. The check
waits for its "Cold startup ready" log line, keeps it running a few seconds,
quits it through a second instance (-quit) and fails on an early exit, a
missing startup line, a failed quit or an "Assertion Failed!" line in its
logs. Run it under xvfb-run on Linux.
"""
import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

STARTUP = re.compile(r"Cold startup ready in \d+ ms.*")


def read_lines(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as stream:
            return stream.read().splitlines()
    except OSError:
        return []


def startup_line(log):
    for line in reversed(read_lines(log)):
        match = STARTUP.search(line)
        if match:
            return match.group(0)
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("executable")
    parser.add_argument("--timeout", type=float, default=120)
    parser.add_argument("--settle", type=float, default=5)
    options = parser.parse_args()

    executable = os.path.abspath(options.executable)
    work = tempfile.mkdtemp(prefix="telejet-smoke-")
    # A fresh profile counts as a new version, and a new version registers
    # the tg://, ton:// and tonsite:// handlers with its own -workdir: links
    # would then open this temporary profile instead of the user's TeleJet.
    os.makedirs(os.path.join(work, "tdata"))
    with open(os.path.join(work, "tdata", "experimental_options.json"),
              "w") as options_file:
        options_file.write('{ "skip-url-scheme-register": true }')
    log = os.path.join(work, "log.txt")
    started = time.time()
    process = subprocess.Popen(
        [executable, "-workdir", work, "-debug", "-startintray"])

    ready = None
    while time.time() - started < options.timeout and process.poll() is None:
        time.sleep(0.5)
        ready = startup_line(log)
        if ready:
            break

    failure = None
    if process.poll() is not None:
        failure = f"exited during startup with code {process.returncode}"
    elif not ready:
        failure = f"no startup line in {options.timeout:.0f} s"
    else:
        time.sleep(options.settle)
        if process.poll() is not None:
            failure = (f"exited {options.settle:.0f} s after startup "
                f"with code {process.returncode}")

    # Quit through the app itself, so its shutdown path runs as well.
    if process.poll() is None:
        try:
            subprocess.run([executable, "-workdir", work, "-quit"], timeout=60)
            code = process.wait(timeout=30)
            if not failure and code != 0:
                failure = f"quit with code {code}"
        except subprocess.TimeoutExpired:
            process.kill()
            failure = failure or "did not quit in time"

    asserts = [line
        for path in glob.glob(os.path.join(work, "**", "*.txt"), recursive=True)
        for line in read_lines(path) if "Assertion Failed!" in line]
    if asserts and not failure:
        failure = "assertion failed"

    seconds = time.time() - started
    if failure:
        print(f"FAIL  {failure} ({seconds:.0f} s)")
        for line in asserts[:3]:
            print("      " + line)
        for line in read_lines(log)[-30:]:
            print("      " + line)
        return 1
    print(f"ok    {ready}; quit cleanly ({seconds:.0f} s)")
    shutil.rmtree(work, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
