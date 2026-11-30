#!/usr/bin/env python3
"""Lets a TeleJet CI build reuse the compiled objects of an earlier build.

  telejet_objects.py record BUILD_DIR
      Stores the commit that BUILD_DIR was built from, before it is packed.
  telejet_objects.py restore-times BUILD_DIR
      Run in the checkout after unpacking an earlier BUILD_DIR. A checkout
      gives every file the current time, which would make ninja rebuild
      everything. This gives all tracked files (submodules included) an old
      time and the files changed since the recorded commit the current one,
      so ninja rebuilds only what those changes affect. A submodule that moved
      to another commit counts as changed as a whole. Fails, and the caller
      removes BUILD_DIR, when the recorded commit cannot be compared.
"""
import os
import subprocess
import sys
import time

COMMIT_FILE = ".telejet-objects-commit"
# Older than any build output: unchanged sources never look newer than them.
OLD = 946684800  # 2000-01-01


def git(*arguments, cwd="."):
    return subprocess.run(["git", "-c", "core.quotepath=off", *arguments],
        cwd=cwd, check=True, capture_output=True, text=True,
        errors="surrogateescape").stdout


def tracked_files(root):
    listing = git("ls-files", "--recurse-submodules", "-z", cwd=root)
    return [os.path.join(root, path) for path in listing.split("\0") if path]


def set_time(path, stamp):
    try:
        os.utime(path, (stamp, stamp))
        return True
    except OSError:
        return False  # a dangling symlink is no build input


def record(build_dir):
    with open(os.path.join(build_dir, COMMIT_FILE), "w") as stream:
        stream.write(git("rev-parse", "HEAD").strip() + "\n")


def restore_times(build_dir):
    with open(os.path.join(build_dir, COMMIT_FILE)) as stream:
        base = stream.read().strip()
    head = git("rev-parse", "HEAD").strip()
    if base != head:
        git("fetch", "--quiet", "--no-tags", "--depth=1", "origin", base)
    changed = [path for path in git("diff", "--name-only", "--no-renames",
        "-z", base, head).split("\0") if path]

    files = tracked_files(".")
    for path in files:
        set_time(path, OLD)
    now = time.time()
    touched = 0
    for path in changed:
        if os.path.isdir(path):
            # A submodule at another commit: everything in it may differ.
            touched += sum(set_time(file, now) for file in tracked_files(path))
        elif set_time(path, now):
            touched += 1
    print(f"Reusing the objects built from {base[:10]}: {len(changed)} paths "
        f"changed since, {touched} of {len(files)} tracked files are newer.")


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in ("record", "restore-times"):
        sys.exit(__doc__)
    if sys.argv[1] == "record":
        record(sys.argv[2])
    else:
        restore_times(sys.argv[2])


if __name__ == "__main__":
    main()
