#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A value check fails when its reference set differs, and when the C
library of the build has no set.

    check_sets_fail.py --reference <dir> --libc <name> --file <name>
                       --workdir <scratch> -- <check command ...>

The check command is check_legacy_potential_values.py or
check_quickstart_values.py with its arguments but --reference, --libc and
--workdir, which this script gives. It runs the command twice, in a build
whose check is exact (whose flags neither fuse multiply-adds nor use fast
math):

- with a copy of the reference directory in which the first value of the
  last column of --file in the set of --libc has its 16th significant digit
  changed, a value that a double holds apart from the original: the check
  must exit 1 and name the first differing line of --file;
- with --libc no-such-c-library, a C library without a set: the check must
  exit 1 and name the missing set.
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

MISSING = "no-such-c-library"


def change_digit(field, position=16):
    """@p field with its significant digit @p position changed."""
    seen = 0
    chars = list(field)
    for k, c in enumerate(chars):
        if c.isdigit():
            seen += 1
            if seen == position:
                chars[k] = str((int(c) + 5) % 10)
                return "".join(chars)
        if c in "eE":
            break
    raise ValueError(f"{field} has fewer than {position} significant digits")


def run(command, reference, libc, workdir):
    shutil.rmtree(workdir, ignore_errors=True)
    return subprocess.run(command + ["--reference", str(reference), "--libc",
                                     libc, "--workdir", str(workdir)],
                          capture_output=True, text=True, timeout=300)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--reference", required=True, type=Path)
    ap.add_argument("--libc", required=True)
    ap.add_argument("--file", required=True)
    ap.add_argument("--workdir", required=True, type=Path)
    ap.add_argument("command", nargs=argparse.REMAINDER)
    args = ap.parse_args()
    command = args.command[1:] if args.command[:1] == ["--"] else args.command

    shutil.rmtree(args.workdir, ignore_errors=True)
    copy = args.workdir / "reference"
    shutil.copytree(args.reference, copy)
    target = copy / args.libc / args.file
    if not target.is_file():
        print(f"FAIL: no reference set for the C library '{args.libc}' of "
              f"this build: {args.reference / args.libc / args.file} does "
              "not exist")
        return 1
    lines = target.read_text().splitlines(keepends=True)
    fields = lines[1].split()
    changed = change_digit(fields[-1])
    lines[1] = lines[1].replace(fields[-1], changed, 1)
    target.write_text("".join(lines))

    failures = []
    r = run(command, copy, args.libc, args.workdir / "changed")
    if r.returncode != 1 or f"{args.file}: line 2 is" not in r.stdout:
        failures.append(f"with {fields[-1]} changed to {changed} in line 2 of "
                        f"{args.libc}/{args.file}, the check exited with "
                        f"{r.returncode} and printed:\n{r.stdout}{r.stderr}")
    r = run(command, args.reference, MISSING, args.workdir / "missing")
    if r.returncode != 1 or (f"no reference set for the C library "
                             f"'{MISSING}'") not in r.stdout:
        failures.append(f"with --libc {MISSING}, the check exited with "
                        f"{r.returncode} and printed:\n{r.stdout}{r.stderr}")
    if failures:
        print("FAIL:\n" + "\n".join(failures))
        return 1
    shutil.rmtree(args.workdir, ignore_errors=True)
    print(f"the check fails on a changed value of {args.libc}/{args.file} and "
          "names a missing set")
    return 0


if __name__ == "__main__":
    sys.exit(main())
