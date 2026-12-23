#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""An earlier Quick Start potential predicts as before, and warns of its
parts below C^3 once.

    check_quickstart_values.py --tadah <tadah> --quickstart <docs/source/quickstart>
                               --reference <tests/quickstart_values>
                               --libc <glibc|musl|...> --workdir <scratch>
                               [--inexact-build ON|OFF]

The potential is pot.tadah of the reference directory: the Quick Start
potential before its refit with forms smooth to the third derivative, a
D2_Blip pair term under Cut_Cos and a DM_mBlipEnv embedding, all below
C^3. ``tadah predict -p <reference>/pot.tadah -d db.predict -F -S``, with
db.predict of the Quick Start directory, run in the scratch directory,
must exit 0 and write energy.pred equal to energy.pred of the reference
set, and the lines of forces.pred of the first structure (the header and
162 lines) equal to its forces_structure0.pred.

The reference set is the subdirectory of the reference directory named by
--libc, the C library of the build, which the build files detect from the
toolchain: the values that a default build (Release, with flags that neither
fuse multiply-adds nor use fast math) with that C library wrote before a
potential below C^3 warned, printed to 19 significant digits, so equal files
are the same energies and forces bit for bit. Each C library has a set of its
own: the cos and sin of the potential's cutoffs are not correctly rounded by
every C library, and glibc and musl round some arguments differently, so
their default builds differ in the last bits. A C library without a set fails
the check, which names the missing set. In a build whose flags fuse
multiply-adds or use fast math (--inexact-build ON: with TADAH_MARCH_NATIVE,
TADAH_ENABLE_FAST_MATH, or such flags in CMAKE_CXX_FLAGS, as
-march=x86-64-v3), whose arithmetic may differ in the last bits, the files
must hold the same lines and columns, and each predicted value must equal the
reference within 1e-12 times the largest magnitude of its file. A failed
check prints the files of this build as its reference set holds them; a file
that the build did not write is a failure that names it.

Its output must hold each of the four warnings of the potential, its
parts below C^3 (KNOWN_WARNINGS), once, as a WARNING of the log at the
default level, and ``tadah predict ... -v 0``, the level of errors alone,
none of them.
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

KNOWN_WARNINGS = (
    "D2_Blip (TYPE2B): C^2 at its knots; D2_Blip5 with SGRID2B x1.5 is C^4",
    "RCTYPE2B Cut_Cos: C^1 at RCUT2B, which 4 pair basis functions reach "
    "past; functions that end inside RCUT2B, or the cutoff Cut_Poly7 or "
    "Cut_PT, give C^3",
    "DM_mBlipEnv (TYPEMB): C^1 at RCUTENV and C^2 at its embedding knots; "
    "DM_Embed is C^4 with a DESCRIPTOR block of a Gaussian density (CENTRES, "
    "ETA and CUTOFF RADIUS as CGRIDMB, SGRIDMB and RCUTMB, CUTOFF TYPE "
    "Cut_Poly7) and a Blip5 embedding (ETA 1 over the spacing of its "
    "CENTRES, REFERENCE ZERO)",
    "RCTYPEMB Cut_Cos: C^1 at RCUTMB, where the Gaussian density does not "
    "vanish; the cutoff Cut_Poly7 or Cut_PT gives C^3",
)

RELATIVE = 1e-12
# The lines of forces.pred of the first structure: the header and 162 lines.
FORCE_LINES = 163


def rows(lines):
    """The rows of a prediction file after its header, as lists of fields."""
    return [line.split() for line in lines[1:] if line.strip()]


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
    scale = max(abs(float(r[2])) for r in r_rows)
    for g, r in zip(g_rows, r_rows):
        if g[:2] != r[:2] or len(g) != len(r):
            return [f"{name}: row {r[0]} is {g}, not {r}"]
        if abs(float(g[2]) - float(r[2])) > RELATIVE * scale:
            return [f"{name}: row {r[0]} predicts {g[2]}, not {r[2]}"]
    return []


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--tadah", required=True)
    ap.add_argument("--quickstart", required=True, type=Path)
    ap.add_argument("--reference", required=True, type=Path)
    ap.add_argument("--libc", required=True)
    ap.add_argument("--workdir", required=True, type=Path)
    ap.add_argument("--inexact-build", choices=("ON", "OFF"), default="OFF")
    args = ap.parse_args()
    inexact = args.inexact_build == "ON"

    shutil.rmtree(args.workdir, ignore_errors=True)
    args.workdir.mkdir(parents=True)
    command = [args.tadah, "predict", "-p", str(args.reference / "pot.tadah"),
               "-d", str(args.quickstart / "db.predict"), "-F", "-S"]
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
    reference_set = args.reference / args.libc
    computed = {}
    energy = written(args.workdir / "energy.pred")
    if energy is None:
        failures.append("energy.pred: not written")
    else:
        computed["energy.pred"] = energy
    force = written(args.workdir / "forces.pred")
    if force is None:
        failures.append("forces.pred: not written")
    else:
        computed["forces_structure0.pred"] = force[:FORCE_LINES]
    if not reference_set.is_dir():
        failures.append(f"no reference set for the C library '{args.libc}' "
                        f"of this build: {reference_set} does not exist")
    else:
        for name, got in computed.items():
            ref = (reference_set / name).read_text().splitlines()
            failures += compare(name, got, ref, inexact)
    output = run.stdout + run.stderr
    for w in KNOWN_WARNINGS:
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
    print("tadah predict of an earlier Quick Start potential: the energies and "
          "forces of before, " +
          ("within 1e-12 (an inexact build)" if inexact else "bit for bit") +
          f" with the set of {args.libc}, and its four warnings once, none at "
          "-v 0")
    return 0


if __name__ == "__main__":
    sys.exit(main())
