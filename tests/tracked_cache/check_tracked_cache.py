#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""No file under a .cache directory is tracked by git.

    check_tracked_cache.py <source directory>
    check_tracked_cache.py --self-test <scratch directory>

Editor and tool caches (.cache/) hold paths of the machine they were made
on and are ignored; a tracked one is reported and the status is 1. A source
tree that is not a git work tree is not checked (status 77, skipped).
--self-test makes a throw-away repository with a tracked cache file and
fails unless exactly that file is reported.
"""

import os
import shutil
import subprocess
import sys


def tracked_caches(root):
    out = subprocess.run(["git", "-C", root, "ls-files", "-z"],
                         capture_output=True, check=True).stdout
    names = out.decode("utf-8", "surrogateescape").split("\0")
    return [n for n in names if ".cache" in n.split("/")[:-1]]


def is_work_tree(root):
    r = subprocess.run(["git", "-C", root, "rev-parse", "--show-toplevel"],
                       capture_output=True, text=True)
    return r.returncode == 0 and os.path.realpath(r.stdout.strip()) == os.path.realpath(root)


def self_test(scratch):
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(os.path.join(scratch, "m", ".cache", "x"))
    os.makedirs(os.path.join(scratch, "m", "cache"))
    for p in ("m/.cache/x/a.idx", "m/cache/b.txt", "m/.cache_file"):
        with open(os.path.join(scratch, p), "w") as f:
            f.write("x\n")
    subprocess.run(["git", "-C", scratch, "init", "-q"], check=True)
    subprocess.run(["git", "-C", scratch, "add", "-f", "."], check=True)
    found = tracked_caches(scratch)
    if found != ["m/.cache/x/a.idx"]:
        print("self-test: expected only m/.cache/x/a.idx, got", found)
        return 1
    print("self-test: ok")
    return 0


def main(argv):
    if len(argv) == 3 and argv[1] == "--self-test":
        return self_test(argv[2])
    if len(argv) != 2:
        print(__doc__)
        return 2
    if not is_work_tree(argv[1]):
        print("not a git work tree: not checked")
        return 77
    found = tracked_caches(argv[1])
    for n in found:
        print("tracked cache file:", n)
    if found:
        return 1
    print("no tracked file under a .cache directory")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
