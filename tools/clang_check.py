#!/usr/bin/env python3
"""Fast local compile check with clang-cl, run before pushing.

GCC and Clang reject some code that MSVC accepts, for example ?: between two
different rpl producer types. The Linux CI job finds that hours after a push;
this parses the changed files with clang-cl in seconds.

Usage: python tools/clang_check.py [files...] [--base REF] [-j N] [--warnings]

Without files it checks the C++ sources changed since REF (default
origin/dev), committed or not, and a source that includes each changed header.
It only parses (clang-cl /Zs) using the Release build's own flags, so the
files need a configured out/ build. Code inside #ifdef blocks for Linux or
macOS is not compiled on Windows; CI still covers that.
"""
import argparse
import concurrent.futures
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "out")
CACHE = os.path.join(BUILD, "clang-check")
NINJA_FILE = "build-Release.ninja"
VCVARS = [
    r"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat",
    r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
    r"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat",
]
CLANG_CL = [
    r"C:\Program Files\LLVM\bin\clang-cl.exe",
    r"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\clang-cl.exe",
]


def load_rewriter():
    """Reuse the MSVC to clang-cl argument rewrite of the clang-tidy tooling."""
    path = os.path.join(ROOT, "tools", "clangtidy", "compile_db.py")
    spec = importlib.util.spec_from_file_location("compile_db", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def key(path):
    return os.path.normcase(os.path.abspath(path))


def ninja_program():
    with open(os.path.join(BUILD, "CMakeCache.txt"), encoding="utf-8", errors="replace") as cache:
        for line in cache:
            if line.startswith("CMAKE_MAKE_PROGRAM:"):
                return line.split("=", 1)[1].strip()
    return shutil.which("ninja") or "ninja"


def output_key(output):
    return os.path.normcase(os.path.normpath(output))


def compile_database():
    """Release compile commands by source, cached until ninja regenerates."""
    os.makedirs(CACHE, exist_ok=True)
    cached = os.path.join(CACHE, "compdb.json")
    ninja_file = os.path.join(BUILD, NINJA_FILE)
    if (not os.path.exists(cached)
            or os.path.getmtime(cached) < os.path.getmtime(ninja_file)):
        raw = subprocess.run(
            [ninja_program(), "-f", NINJA_FILE, "-t", "compdb"],
            cwd=BUILD, check=True, capture_output=True, text=True,
            errors="surrogateescape").stdout
        database = {"commands": {}, "outputs": {}}
        for entry in json.loads(raw):
            if (entry["file"].endswith((".cpp", ".cxx"))
                    and entry.get("output", "").endswith(".obj")):
                source = key(os.path.join(entry["directory"], entry["file"]))
                database["commands"][source] = entry["command"]
                database["outputs"][output_key(entry["output"])] = source
        with open(cached, "w", encoding="utf-8") as stream:
            json.dump(database, stream)
    with open(cached, encoding="utf-8") as stream:
        return json.load(stream)


def msvc_environment():
    """INCLUDE and the rest of the MSVC environment that clang-cl reads."""
    if "VCToolsInstallDir" in os.environ:
        return dict(os.environ)
    vcvars = next((path for path in VCVARS if os.path.exists(path)), None)
    if not vcvars:
        sys.exit("error: vcvars64.bat not found")
    dump = subprocess.run(
        f'cmd /c ""{vcvars}" -vcvars_ver=14.44 >nul 2>&1 && set"',
        capture_output=True, text=True, errors="replace").stdout
    environment = dict(os.environ)
    for line in dump.splitlines():
        name, separator, value = line.partition("=")
        if separator:
            environment[name] = value
    return environment


def git(*arguments):
    return subprocess.run(["git", *arguments], cwd=ROOT, check=True,
        capture_output=True, text=True).stdout.split("\n")


def changed_files(base):
    try:
        merge_base = git("merge-base", "HEAD", base)[0].strip()
    except subprocess.CalledProcessError:
        print(f"warning: no merge base with {base}, checking the last commit")
        merge_base = "HEAD~1"
    names = git("diff", "--name-only", merge_base, "--", "Telegram")
    names += git("ls-files", "--others", "--exclude-standard", "--", "Telegram")
    return sorted({name for name in names
        if name.endswith((".cpp", ".h")) and os.path.exists(os.path.join(ROOT, name))})


def header_consumer(header, database):
    """A compiled source for a header: its own .cpp, else one including it."""
    paired = key(header[:-2] + ".cpp")
    if paired in database["commands"]:
        return paired
    deps = subprocess.run([ninja_program(), "-f", NINJA_FILE, "-t", "deps"],
        cwd=BUILD, capture_output=True, text=True, errors="replace").stdout
    target, source = key(header), None
    for line in deps.splitlines():
        if not line.startswith("    "):
            output = line.partition(": #deps ")[0]
            source = database["outputs"].get(output_key(output))
        elif source and key(os.path.join(BUILD, line.strip())) == target:
            return source
    return None


def check(source, command, rewriter, clang, environment, warnings):
    arguments = rewriter.rewrite(command)
    arguments = [clang] + arguments[1:] + [
        "/Zs",
        "-Wno-c++11-narrowing",
        # range-v3 omits this return for _MSC_VER with NDEBUG, relying on
        # __assume; clang-cl defines both and rejects the constexpr function.
        "/DRANGES_EXPECT_UNREACHABLE_RETURN(R)="
        "do { return (RANGES_EXPECT(false), R); } while (false)",
    ]
    if not warnings:
        arguments.append("/w")
    started = time.time()
    result = subprocess.run(arguments, cwd=BUILD, env=environment,
        capture_output=True, text=True, errors="replace",
        creationflags=getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0))
    return source, result.returncode, time.time() - started, result.stdout + result.stderr


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("files", nargs="*")
    parser.add_argument("--base", default="origin/dev")
    parser.add_argument("-j", "--jobs", type=int, default=8)
    parser.add_argument("--warnings", action="store_true")
    parser.add_argument("--max", type=int, default=60,
        help="skip a change set larger than this (an upstream sync); CI covers it")
    options = parser.parse_args()

    clang = next((path for path in CLANG_CL if os.path.exists(path)),
        shutil.which("clang-cl"))
    if not clang:
        sys.exit("error: clang-cl not found (install LLVM)")
    files = options.files or changed_files(options.base)
    if not files:
        print("clang check: no changed C++ files.")
        return 0
    if not options.files and len(files) > options.max:
        print(f"clang check: {len(files)} changed files, more than --max "
            f"{options.max}; skipped, CI covers them.")
        return 0
    database = compile_database()
    commands = database["commands"]
    sources = {}
    for name in files:
        path = os.path.join(ROOT, name) if not os.path.isabs(name) else name
        source = key(path)
        if source.endswith(".h"):
            source = header_consumer(path, database)
            if not source:
                print(f"skip  {name}: no compiled source includes it")
                continue
        if source not in commands:
            print(f"skip  {name}: not in the build (reconfigure first)")
            continue
        sources[source] = name
    if not sources:
        print("clang check: no compiled source to check.")
        return 0

    rewriter = load_rewriter()
    environment = msvc_environment()
    started, failed = time.time(), 0
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        jobs = [pool.submit(check, source, commands[source], rewriter, clang,
            environment, options.warnings) for source in sources]
        for job in concurrent.futures.as_completed(jobs):
            source, code, seconds, output = job.result()
            name = os.path.relpath(source, key(ROOT))
            print(f"{'ok  ' if code == 0 else 'FAIL'}  {name} ({seconds:.0f} s)")
            if code != 0:
                failed += 1
                lines = [line for line in output.splitlines() if line.strip()]
                for line in lines[:20]:
                    print("      " + line)
                if len(lines) > 20:
                    print(f"      ... {len(lines) - 20} more lines")
            elif options.warnings and output.strip():
                print("      " + output.strip().replace("\n", "\n      "))
    print(f"{len(sources) - failed}/{len(sources)} passed in {time.time() - started:.0f} s")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
