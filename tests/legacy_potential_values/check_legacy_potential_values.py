#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A published potential below C^3, or one that reads a setfl file,
predicts as before, and warns of its parts below C^3 once.

    check_legacy_potential_values.py --tadah <tadah> --potential <file>
                                     --dataset <file> --reference <dir>
                                     --libc <glibc|musl|...>
                                     --workdir <scratch> [--forces]
                                     [--input <file> ...]
                                     [--inexact-build ON|OFF]

``tadah predict -p <potential> -d <dataset>`` (with ``-F -S`` under
--forces), run in the scratch directory, into which each --input file (the
setfl file of a potential) is copied first, must exit 0 and write energy.pred
(and forces.pred and stress.pred under --forces) equal to those of the
reference set.

The reference set is the subdirectory of the reference directory named by
--libc, the C library of the build, which the build files detect from the
toolchain: the values that a default build (Release, with flags that neither
fuse multiply-adds nor use fast math) with that C library wrote before a
training configuration below C^3 was refused, printed to 19 significant
digits, so equal files are the same energies and forces bit for bit. Each C
library has a set of its own: the cos, sin and exp of the potentials are not
correctly rounded by every C library, and glibc and musl round some arguments
differently, so their default builds differ in the last bits. A C library
without a set fails the check, which names the missing set. In a build whose
flags fuse multiply-adds or use fast math (--inexact-build ON: with
TADAH_MARCH_NATIVE, TADAH_ENABLE_FAST_MATH, or such flags in CMAKE_CXX_FLAGS,
as -march=x86-64-v3), whose arithmetic may differ in the last bits, the files
must hold the same lines and columns, and each predicted value must equal the
reference within 1e-12 times the largest magnitude of its file. A failed
check prints the files of this build as its reference set holds them; a file
that the build did not write is a failure that names it.

Its output must hold each line of warnings.txt of the reference directory,
the warnings of the parts of the potential below C^3, once, as a WARNING of
the log at the default level, and ``tadah predict ... -v 0``, the level of
errors alone, none of them.
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

RELATIVE = 1e-12


def rows(lines):
    """The rows of a prediction file after its header, as lists of fields."""
    return [line.split() for line in lines[1:] if line.strip()]


def numbers(row):
    """The fields of @p row that are numbers, as floats, by position."""
    out = {}
    for k, field in enumerate(row):
        try:
            out[k] = float(field)
        except ValueError:
            pass
    return out


def written(path):
    """The lines of the file @p path that tadah predict wrote, or None when
    it wrote none."""
    try:
        return path.read_text().splitlines()
    except FileNotFoundError:
        return None


def compare(name, got, ref, inexact):
    """The failures of the lines @p got of the file @p name against @p ref."""
    if got == ref:
        return []
    if not inexact:
        for k, (g, r) in enumerate(zip(got, ref)):
            if g != r:
                return [f"{name}: line {k + 1} is\n  {g}\nnot\n  {r}"]
        return [f"{name}: {len(got)} lines, not {len(ref)}"]
    if got[:1] != ref[:1] or len(got) != len(ref):
        return [f"{name}: its header or number of lines differs"]
    g_rows, r_rows = rows(got), rows(ref)
    scale = max((abs(v) for r in r_rows for v in numbers(r).values()),
                default=0.0)
    for g, r in zip(g_rows, r_rows):
        gn, rn = numbers(g), numbers(r)
        if len(g) != len(r) or gn.keys() != rn.keys():
            return [f"{name}: row {r} is {g}"]
        for k in rn:
            if abs(gn[k] - rn[k]) > RELATIVE * scale:
                return [f"{name}: row {r} has {g[k]} in column {k + 1}, "
                        f"not {r[k]}"]
    return []


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tadah", required=True)
    ap.add_argument("--potential", required=True, type=Path)
    ap.add_argument("--dataset", required=True, type=Path)
    ap.add_argument("--reference", required=True, type=Path)
    ap.add_argument("--libc", required=True)
    ap.add_argument("--workdir", required=True, type=Path)
    ap.add_argument("--forces", action="store_true")
    ap.add_argument("--input", action="append", default=[], type=Path)
    ap.add_argument("--inexact-build", choices=("ON", "OFF"), default="OFF")
    args = ap.parse_args()
    inexact = args.inexact_build == "ON"

    shutil.rmtree(args.workdir, ignore_errors=True)
    args.workdir.mkdir(parents=True)
    for f in args.input:
        shutil.copy(f, args.workdir / f.name)
    command = [args.tadah, "predict", "-p", str(args.potential.resolve()),
               "-d", str(args.dataset.resolve())]
    if args.forces:
        command += ["-F", "-S"]
    quiet = subprocess.run(command + ["-v", "0"], cwd=args.workdir,
                           capture_output=True, text=True, timeout=300)
    run = subprocess.run(command, cwd=args.workdir, capture_output=True,
                         text=True, timeout=300)
    for r in (quiet, run):
        if r.returncode != 0:
            print(f"FAIL: tadah predict exited with {r.returncode}:\n"
                  f"{r.stdout}{r.stderr}")
            return 1

    failures = []
    files = ["energy.pred"] + (["forces.pred", "stress.pred"] if args.forces
                               else [])
    reference_set = args.reference / args.libc
    computed = {}
    for name in files:
        got = written(args.workdir / name)
        if got is None:
            failures.append(f"{name}: not written")
        else:
            computed[name] = got
    if not reference_set.is_dir():
        failures.append(f"no reference set for the C library '{args.libc}' "
                        f"of this build: {reference_set} does not exist")
    else:
        for name, got in computed.items():
            ref = (reference_set / name).read_text().splitlines()
            failures += compare(name, got, ref, inexact)
    warnings = [w for w in
                (args.reference / "warnings.txt").read_text().splitlines()
                if w.strip()]
    output = run.stdout + run.stderr
    for w in warnings:
        if output.count(f"] WARNING: {w}\n") != 1:
            failures.append(f"the output does not hold once:\n  {w}")
        if w in quiet.stdout + quiet.stderr:
            failures.append(f"the output of -v 0 holds:\n  {w}")
    if failures:
        print("FAIL:\n" + "\n".join(failures) + f"\noutput:\n{output}"
              f"\noutput of -v 0:\n{quiet.stdout}{quiet.stderr}"
              f"\nthe files of this build ({args.libc}), as {reference_set} "
              "holds them:")
        for name, got in computed.items():
            print(f"=== {name}\n" + "\n".join(got))
        return 1
    shutil.rmtree(args.workdir, ignore_errors=True)
    print(f"tadah predict of {args.potential.name}: the energies" +
          (" and forces" if args.forces else "") + " of before, " +
          ("within 1e-12 (an inexact build)" if inexact else "bit for bit") +
          f" with the set of {args.libc}, and its {len(warnings)} warnings "
          "once, none at -v 0")
    return 0


if __name__ == "__main__":
    sys.exit(main())
