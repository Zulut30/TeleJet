#!/usr/bin/env python3
"""Merges single-architecture builds of TeleJet.app into one universal bundle.

Usage: telejet_mac_universal.py ARM64_APP X86_64_APP OUTPUT_APP

CI builds arm64 and x86_64 on two runners at once instead of one universal
Xcode build that compiles everything twice. This copies the arm64 bundle and
replaces each Mach-O file that differs from its x86_64 copy with a lipo of
both, the way Xcode's universal build combines its per-architecture links.
Both bundles must hold the same files, except the Swift runtime that only the
x86_64 build embeds (see x86_64_only). A differing file that is not Mach-O
keeps its arm64 copy and is listed. Each slice keeps its own linker
signature; the CI bundle has no bundle signature to renew.
"""
import filecmp
import os
import shutil
import subprocess
import sys

MACHO_MAGIC = {
    b"\xfe\xed\xfa\xce", b"\xce\xfa\xed\xfe",
    b"\xfe\xed\xfa\xcf", b"\xcf\xfa\xed\xfe",
    b"\xca\xfe\xba\xbe", b"\xbe\xba\xfe\xca",
}


def is_macho(path):
    with open(path, "rb") as stream:
        return stream.read(4) in MACHO_MAGIC


def entries(root):
    """Relative paths of files and symlinks in a bundle."""
    result = set()
    for base, directories, names in os.walk(root):
        for name in names + [d for d in directories
                if os.path.islink(os.path.join(base, d))]:
            result.add(os.path.relpath(os.path.join(base, name), root))
    return result


def archs(path):
    return subprocess.run(["lipo", "-archs", path], check=True,
        capture_output=True, text=True).stdout.split()


def x86_64_only(path):
    """Whether a file may be missing from the arm64 build.

    macOS has the Swift runtime from 10.14.4 on. The x86_64 build supports
    older systems, so Xcode embeds the runtime in Contents/Frameworks; arm64
    Macs start at macOS 11 and the arm64 build doesn't. A universal Xcode
    build embeds it too, so the merged bundle keeps the x86_64 copy.
    """
    directory, name = os.path.split(path)
    return (directory == os.path.join("Contents", "Frameworks")
        and name.startswith("libswift") and name.endswith(".dylib"))


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    arm64, x86_64, output = sys.argv[1:4]
    left, right = entries(arm64), entries(x86_64)
    extra = {path for path in right - left if x86_64_only(path)}
    if left != right - extra:
        for path in sorted(left - right):
            print(f"only in the arm64 build: {path}")
        for path in sorted(right - left - extra):
            print(f"only in the x86_64 build: {path}")
        sys.exit("The two builds hold different files.")

    if os.path.exists(output):
        shutil.rmtree(output)
    shutil.copytree(arm64, output, symlinks=True)
    for path in sorted(extra):
        target = os.path.join(output, path)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.copy2(os.path.join(x86_64, path), target,
            follow_symlinks=False)
        print(f"from the x86_64 build only: {path}")
    merged, differing = [], []
    for path in sorted(left):
        first, second = os.path.join(arm64, path), os.path.join(x86_64, path)
        if os.path.islink(first) or filecmp.cmp(first, second, shallow=False):
            continue
        if is_macho(first) and is_macho(second):
            subprocess.run(["lipo", "-create", first, second,
                "-output", os.path.join(output, path)], check=True)
            merged.append(path)
        else:
            differing.append(path)

    for path in merged:
        print(f"universal: {path} ({' '.join(archs(os.path.join(output, path)))})")
    for path in differing:
        print(f"kept the arm64 copy of a differing file: {path}")
    executable = os.path.join(output, "Contents", "MacOS",
        os.path.splitext(os.path.basename(os.path.normpath(output)))[0])
    if sorted(archs(executable)) != ["arm64", "x86_64"]:
        sys.exit(f"{executable} is not universal.")
    print(f"Merged {len(merged)} Mach-O files into {output}.")


if __name__ == "__main__":
    main()
