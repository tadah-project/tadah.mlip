#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""pair_style tadah in a LAMMPS compiled with fast floating-point math.

    check_fast_math.py --lammps DIR --work DIR --cmake EXE --generator NAME
                       --jobs N --cxx EXE
    check_fast_math.py --self-check

Builds `lmp` twice from the LAMMPS sources in DIR, each with the pair style
of the repository that holds this file, configured the way a user does
(lammps/integration/README.md: PKG_ML-TADAH, CMAKE_PROJECT_INCLUDE and
TADAH_LAMMPS_SOURCE_DIR added to the LAMMPS configure), in DIR/reference
and DIR/fast_math of --work:

  reference   CMAKE_BUILD_TYPE=Release, CMAKE_CXX_FLAGS="-O3"
  fast_math   CMAKE_BUILD_TYPE=Release, CMAKE_CXX_FLAGS="-O3 -ffast-math"

Both serial (BUILD_MPI=OFF, BUILD_OMP=OFF), with the package MOLECULE
(atom_style bond, for the DIMER potential), downloads off, the compiler EXE,
in new build directories (about a minute and a half each on 12 to 20
processes). Every source the fast_math build compiles must have
-ffast-math as the last of -ffast-math and -fno-fast-math on its command
line, and no source of the reference build may (compile_commands.json): otherwise the comparison would not be one.

Then each case runs both executables on one fixed configuration (`run 0`,
newton on) and compares, as relative differences,

  energy   |dE| / |E|                     the potential energy
  forces   max |dF_ia| / max |F_ia|       every atom, every component
  virial   max |dW_ab| / max |W_aa|       the virial part of the pressure
                                          tensor (compute pressure NULL
                                          virial), six components

The cases are one potential of each kind that the pair style reads, each
run in the kernel it names (the fast-path line of pair_coeff is checked):

  quickstart      D2_Blip + DM_mBlipEnv, linear KRR (the Quick Start
                  potential): the generic many-body kernel; bcc Ta
  two_species     the same descriptors on Ta and Nb, two atom types
  dm_ream         D2_Knot5 + DM_REAM, linear: the EAM fast path (the
                  fixture as tadah upgrade writes it)
  dm_ream_generic the same with EAMFAST false: the generic kernel
  nonlinear       BF_Polynomial2: the full-list kernel
  pair_fast       D2_LJ, two-body only: the pair fast path
  pair_generic    the same with EAMFAST false
  kr2             the published Tadah!Kr2 (D2_mJoin of D2_ZBL and D2_BP):
                  fcc Kr
  dimer           the published Tadah!N2 (DIMER, BF_Polynomial2): 512 N2
                  molecules, atom_style bond

The Ta cells are 5 x 5 x 5 bcc cells (a = 3.30 A, 250 atoms), the Kr cell
4 x 4 x 4 fcc cells (a = 5.72 A, 256 atoms), every atom displaced by up to
0.12 A (Kr: 0.15 A) along each axis from a fixed seed, so no force vanishes
by symmetry; the N2 molecules are those of the dimer case of
lammps/tests/mpi/check_pair_tadah_mpi.py.

Fast math lets the compiler reorder sums and contract a multiply and an add,
so results differ in the last bits: almost every value of every case
differs. The tolerance holds that, and a result that depends on more is a
defect. Measured with GCC 13.3 on x86-64 and the LAMMPS release
stable_22Jul2025_update3, the largest differences of each case (the row
dm_ream, of the fixture as tadah upgrade writes it, with GCC 15.2 and the
LAMMPS development version of 11 Feb 2026, which give every other row
within one unit of its last digit):

  case             energy    forces    virial
  quickstart       4.5e-16   9.6e-15   3.7e-14
  two_species      3.5e-16   8.7e-15   1.4e-14
  dm_ream          3.3e-13   9.5e-12   3.5e-12
  dm_ream_generic  3.4e-13   2.2e-11   2.9e-11
  nonlinear        2.3e-16   1.2e-14   7.3e-15
  pair_fast        0         7.2e-13   9.0e-15
  pair_generic     0         1.2e-15   4.0e-16
  kr2              1.9e-15   7.3e-14   2.2e-14
  dimer            3.4e-12   2.6e-14   4.6e-14

The DM_REAM potential, whose coefficients are of order 1e3 and cancel,
amplifies round-off most (as between runs on different numbers of MPI
ranks, check_pair_tadah_mpi.py). The tolerance, 1e-9 for each quantity, is
290 times the largest difference in the energy and 46 and 34 times those in
the forces and the virial.

Each case is judged on its own, and every value of both runs (the energy,
the six virial components, every force component) must be finite: fast
math lets the compiler assume no value is NaN or infinite, and a NaN
compares as within any tolerance.

The potential file of every case must begin with the format line
(FORMAT_LINE of tests/potential_format/check_potential_format.py), which
pair_coeff requires: a potential of an earlier release, without it, stops
the script before the builds.

The script prints the version of the LAMMPS sources, each case's three
differences and how many of its values differ at all, and the largest of
each quantity over all cases with its tolerance. A LAMMPS run that fails
stops it with the case, the build and the last LOG_LINES lines of the
run's log.lammps (the runs write no screen output).

--self-check: the judgement on made-up results, without LAMMPS: a NaN or
an infinity in the second of two cases, in a force or virial component
that is not the first, or in the energy, stops it; a force beyond the
tolerance in the first of two cases fails; equal results pass. Then, also
without LAMMPS: the potential of every case begins with the format line;
a potential without it stops a case; a run of a made-up `lmp` that writes
an error to log.lammps and exits with 1 stops the first case with its name,
the build and that error, and one that writes no log.lammps says so.
Before it: a NaN in any but the first force or virial component, or in a
case followed by another, passed; a case read a potential without the
format line, and a failed run named neither its case nor its log.

Exit status: 0 every difference is within its tolerance; 1 one is not, a
value is not finite, or a step fails (the check of the potentials, the
configure, the build, the check of the compile commands, a LAMMPS run, a
kernel line).
"""

import argparse
import json
import math
import os
import random
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPOSITORY = os.path.dirname(os.path.dirname(HERE))
PAIR = os.path.join(REPOSITORY, "lammps")
POTS = os.path.join(PAIR, "tests", "tests_data", "pots")
MLIPS = os.path.join(REPOSITORY, "docs", "source", "mlips")
sys.path.insert(0, os.path.join(PAIR, "tests", "mpi"))
import check_pair_tadah_mpi as mpi  # noqa: E402  (write_dimers, read_dump)
sys.path.insert(0, os.path.join(REPOSITORY, "tests", "potential_format"))
import check_potential_format as potential_format  # noqa: E402  (FORMAT_LINE)

RUN_TIMEOUT = 600  # seconds, per LAMMPS run
LOG_LINES = 20  # lines of log.lammps that a failed LAMMPS run prints
TOLERANCE = {"energy": 1e-9, "forces": 1e-9, "virial": 1e-9}
BUILDS = [("reference", "-O3"), ("fast_math", "-O3 -ffast-math")]
MASS = {"Ta": 180.95, "Nb": 92.906, "Kr": 83.798, "N": 14.007}

# case -> (potential file, extra key lines, elements of the atom types,
#          configuration, kernel line expected or None, forbidden or None)
CASES = [
    ("quickstart", os.path.join(POTS, "ta_quickstart_blip_env.tadah"), [],
     ["Ta"], "ta", None, mpi.ANY_FAST),
    ("two_species", os.path.join(POTS, "tanb_blip_env_any_pair.tadah"), [],
     ["Ta", "Nb"], "tanb", None, mpi.ANY_FAST),
    # The fixture as tadah upgrade writes it: pair_coeff refuses
    # ta_ream_knot5.tadah, a potential of an earlier release without the
    # format line.
    ("dm_ream", os.path.join(POTS, "ta_ream_knot5.upgraded.tadah"), [],
     ["Ta"], "ta", mpi.FAST, None),
    ("dm_ream_generic", os.path.join(POTS, "ta_ream_knot5.upgraded.tadah"),
     ["EAMFAST false"], ["Ta"], "ta", None, mpi.ANY_FAST),
    ("nonlinear", os.path.join(POTS, "ta_poly2_blip_env.tadah"), [],
     ["Ta"], "ta", None, mpi.ANY_FAST),
    ("pair_fast", os.path.join(POTS, "ta_lj_cutcos.tadah"), [],
     ["Ta"], "ta", mpi.PAIR_FAST, None),
    ("pair_generic", os.path.join(POTS, "ta_lj_cutcos.tadah"),
     ["EAMFAST false"], ["Ta"], "ta", None, mpi.ANY_FAST),
    ("kr2", os.path.join(MLIPS, "Tadah.Kr2"), [], ["Kr"], "kr",
     mpi.PAIR_FAST, None),
    ("dimer", os.path.join(MLIPS, "tadah.n2"), [], ["N"], "dimers", None,
     mpi.ANY_FAST),
]
# configuration -> (lattice, lattice constant in A, cells per edge, largest
# displacement along each axis in A, seed, elements of the atom types)
CRYSTALS = {
    "ta": ("bcc", 3.30, 5, 0.12, 4711, ["Ta"]),
    "tanb": ("bcc", 3.30, 5, 0.12, 4711, ["Ta", "Nb"]),
    "kr": ("fcc", 5.72, 4, 0.15, 4711, ["Kr"]),
}
BASIS = {"bcc": [(0, 0, 0), (0.5, 0.5, 0.5)],
         "fcc": [(0, 0, 0), (0.5, 0.5, 0), (0.5, 0, 0.5), (0, 0.5, 0.5)]}


class Failure(Exception):
    pass


def run(command, cwd=None, timeout=None):
    """The output of @p command; Failure when it does not exit with 0."""
    try:
        done = subprocess.run(command, cwd=cwd, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, timeout=timeout)
    except subprocess.TimeoutExpired:
        raise Failure("no exit within %d s: %s" % (timeout, shlex.join(command)))
    text = done.stdout.decode("utf-8", "replace")
    if done.returncode != 0:
        raise Failure("exit status %d: %s\n%s"
                      % (done.returncode, shlex.join(command), text[-4000:]))
    return text


def lammps_version(sources):
    path = os.path.join(sources, "src", "version.h")
    with open(path) as f:
        defined = dict(re.findall(r'^#define\s+(\w+)\s+"([^"]*)"', f.read(), re.M))
    if "LAMMPS_VERSION" not in defined:
        raise Failure("%s defines no LAMMPS_VERSION" % path)
    return ", ".join(v for v in (defined["LAMMPS_VERSION"],
                                 defined.get("LAMMPS_UPDATE")) if v)


def build(args, name, flags):
    """Configures and builds `lmp` in the new directory WORK/name; returns
    its path."""
    out = os.path.join(args.work, name)
    shutil.rmtree(out, ignore_errors=True)
    configure = [
        args.cmake, "-S", os.path.join(args.lammps, "cmake"), "-B", out,
        "-G", args.generator,
        "-DCMAKE_CXX_COMPILER=" + args.cxx,
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_CXX_FLAGS=" + flags,
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
        "-DBUILD_MPI=OFF", "-DBUILD_OMP=OFF", "-DBUILD_SHARED_LIBS=OFF",
        "-DBUILD_TESTING=OFF", "-DWITH_JPEG=OFF", "-DWITH_PNG=OFF",
        "-DWITH_GZIP=OFF", "-DWITH_CURL=OFF", "-DWITH_FFMPEG=OFF",
        "-DDOWNLOAD_POTENTIALS=OFF", "-DFETCHCONTENT_FULLY_DISCONNECTED=ON",
        "-DPKG_MOLECULE=ON",
        "-DPKG_ML-TADAH=ON",
        "-DCMAKE_PROJECT_INCLUDE=" + os.path.join(
            PAIR, "integration", "TadahLAMMPSProjectInclude.cmake"),
        "-DTADAH_LAMMPS_SOURCE_DIR=" + PAIR,
    ]
    for step, command in (("configure", configure),
                          ("build", [args.cmake, "--build", out, "--target",
                                     "lmp", "--parallel", str(args.jobs)])):
        start = time.time()
        try:
            run(command)
        except Failure as e:
            raise Failure("the %s step of the %s build: %s" % (step, name, e))
        print("%s: %s %.0f s" % (name, step, time.time() - start), flush=True)
    lmp = os.path.join(out, "lmp")
    if not os.access(lmp, os.X_OK):
        raise Failure("the %s build wrote no executable %s" % (name, lmp))
    return lmp


def check_flags(args, name, fast):
    """Every source compiled has -ffast-math when @p fast, none otherwise."""
    path = os.path.join(args.work, name, "compile_commands.json")
    with open(path) as f:
        entries = json.load(f)
    wrong, ours = [], 0
    for entry in entries:
        words = entry.get("arguments") or shlex.split(entry["command"])
        last = [w for w in words if w in ("-ffast-math", "-fno-fast-math")]
        if (last[-1:] == ["-ffast-math"]) != fast:
            wrong.append(entry["file"])
        if os.path.abspath(entry["file"]).startswith(REPOSITORY + os.sep):
            ours += 1
    if not entries or not ours:
        raise Failure("%s names no source%s" % (
            path, "" if not entries else " of the pair style or its libraries"))
    if wrong:
        raise Failure("%d of the %d sources of the %s build are compiled %s "
                      "-ffast-math, such as %s" % (
                          len(wrong), len(entries), name,
                          "without" if fast else "with", wrong[0]))
    print("%s: %d sources, %d of them of the pair style and its libraries, "
          "all %s -ffast-math" % (name, len(entries), ours,
                                  "with" if fast else "without"), flush=True)


def write_crystal(path, lattice, a, n, jitter, seed, elements):
    """A data file (atom_style atomic): n x n x n cells of @p lattice, each
    atom displaced at random by up to @p jitter A along each axis; with two
    elements, each atom's type drawn at random."""
    rng = random.Random(seed)
    atoms = []
    for i in range(n):
        for j in range(n):
            for k in range(n):
                for b in BASIS[lattice]:
                    t = rng.randrange(len(elements)) + 1
                    atoms.append((t, [(c + o) * a + rng.uniform(-jitter, jitter)
                                      for c, o in zip((i, j, k), b)]))
    with open(path, "w") as f:
        f.write("%s %s of check_fast_math.py\n\n%d atoms\n%d atom types\n\n"
                % (lattice, "-".join(elements), len(atoms), len(elements)))
        for axis in "xyz":
            f.write("0 %.17g %slo %shi\n" % (n * a, axis, axis))
        f.write("\nMasses\n\n")
        for t, e in enumerate(elements, 1):
            f.write("%d %g\n" % (t, MASS[e]))
        f.write("\nAtoms # atomic\n\n")
        for idx, (t, p) in enumerate(atoms, 1):
            f.write("%d %d %.17g %.17g %.17g\n" % (idx, t, *p))


def write_input(path, data, pot, elements, bond):
    """The LAMMPS input of one run: `run 0`, the forces dumped by atom id,
    the energy and the virial part of the pressure tensor in thermo."""
    style = "bond" if bond else "atomic"
    lines = [
        "units           metal",
        "atom_style      " + style,
        "newton          on",
        "boundary        p p p",
        "read_data       " + data,
        "pair_style      tadah",
        "pair_coeff      * * %s %s" % (pot, " ".join(elements)),
    ]
    if bond:
        lines += ["bond_style      zero", "bond_coeff      1 %r" % bond]
    lines += [
        "neighbor        2.0 bin",
        "compute         vir all pressure NULL virial",
        "thermo_style    custom step pe c_vir[1] c_vir[2] c_vir[3] "
        "c_vir[4] c_vir[5] c_vir[6]",
        "thermo_modify   format float %.17g",
        "dump            d all custom 1 forces.dump id fx fy fz",
        "dump_modify     d format float %.17g sort id",
        "run             0",
    ]
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")


def results(directory):
    """(energy, [six virial components], {id: [fx, fy, fz]}) of one run."""
    with open(os.path.join(directory, "log.lammps")) as f:
        rows = mpi.thermo_blocks(f.read())
    if not rows or not rows[0]:
        raise Failure("%s/log.lammps has no thermo row" % directory)
    row = rows[0][0]
    virial = [row["c_vir[%d]" % i] for i in range(1, 7)]
    _, forces = mpi.read_dump(os.path.join(directory, "forces.dump"))
    return row["PotEng"], virial, forces


def compare(reference, fast):
    """The three relative differences, and how many of the values differ."""
    (e0, w0, f0), (e1, w1, f1) = reference, fast
    if set(f0) != set(f1):
        raise Failure("the two runs dump different atoms")
    for build_name, (e, w, f) in (("reference", reference),
                                  ("fast_math", fast)):
        named = [("the energy", e)] + [
            ("virial component %d" % (k + 1), v) for k, v in enumerate(w)] + [
            ("force component %s of atom %d" % ("xyz"[k], i), v)
            for i in sorted(f) for k, v in enumerate(f[i])]
        for what, v in named:
            if not math.isfinite(v):
                raise Failure("%s of the %s run is %r" % (what, build_name, v))
    values = [(e0, e1)] + list(zip(w0, w1)) + [
        (a, b) for i in f0 for a, b in zip(f0[i], f1[i])]
    differ = sum(1 for a, b in values if a != b)
    scale_f = max(abs(v) for row in f0.values() for v in row)
    scale_w = max(abs(v) for v in w0[:3])
    diffs = {
        "energy": abs(e1 - e0) / abs(e0),
        "forces": max(abs(b - a) for i in f0 for a, b in zip(f0[i], f1[i]))
        / scale_f,
        "virial": max(abs(b - a) for a, b in zip(w0, w1)) / scale_w,
    }
    return diffs, differ, len(values)


def potential_text(case):
    """The text of the potential file of @p case with its extra key lines.
    Failure, naming the case, when the file does not begin with the format
    line, which pair_coeff requires, or has a key of the extra lines."""
    name, pot, extra = case[:3]
    with open(pot) as f:
        text = f.read()
    first = text.split("\n", 1)[0]
    if first.split() != potential_format.FORMAT_LINE:
        raise Failure("the case %s: the first line of %s is %r, not %s: "
                      "pair_coeff refuses a potential without the format "
                      "line" % (name, pot, first,
                                " ".join(potential_format.FORMAT_LINE)))
    for line in extra:
        key = line.split()[0]
        if re.search(r"^%s\s" % key, text, re.M):
            raise Failure("the case %s: %s has a %s line already"
                          % (name, pot, key))
        text += ("" if text.endswith("\n") else "\n") + line + "\n"
    return text


def run_lammps(name, build_name, lmp, where):
    """Runs @p lmp on ../in.case in the directory @p where. Failure, naming
    the case @p name, the build and the last LOG_LINES lines of the run's
    log.lammps, when the run does not exit with 0 in RUN_TIMEOUT."""
    try:
        run([lmp, "-in", "../in.case", "-screen", "none"], cwd=where,
            timeout=RUN_TIMEOUT)
    except Failure as e:
        log = os.path.join(where, "log.lammps")
        try:
            with open(log, errors="replace") as f:
                tail = f.read().splitlines()[-LOG_LINES:]
            end = "the last %d lines of %s:\n%s" % (len(tail), log,
                                                    "\n".join(tail))
        except OSError as missing:
            end = "no log of the run: %s" % missing
        raise Failure("%s, %s build: %s\n%s"
                      % (name, build_name, str(e).rstrip(), end))


def run_case(args, lmps, case):
    name, pot, extra, elements, config, expect, forbid = case
    directory = os.path.join(args.work, "runs", name)
    os.makedirs(directory)
    text = potential_text(case)
    with open(os.path.join(directory, "pot.tadah"), "w") as f:
        f.write(text)
    bond = None
    if config == "dimers":
        found = re.search(r"^DIMER\s+\S+\s+(\S+)", text, re.M)
        if not found:
            raise Failure("%s has no DIMER line" % pot)
        bond = float(found.group(1))
        mpi.write_dimers(os.path.join(directory, "cell.data"), bond)
    else:
        write_crystal(os.path.join(directory, "cell.data"), *CRYSTALS[config])
    write_input(os.path.join(directory, "in.case"), "../cell.data",
                "../pot.tadah", elements, bond)
    out = []
    for build_name, lmp in lmps:
        where = os.path.join(directory, build_name)
        os.makedirs(where)
        run_lammps(name, build_name, lmp, where)
        with open(os.path.join(where, "log.lammps")) as f:
            log = f.read()
        if expect and not re.search(re.escape(expect), log):
            raise Failure("%s, %s build: no line '%s' in the log"
                          % (name, build_name, expect))
        if forbid and re.search(re.escape(forbid), log):
            raise Failure("%s, %s build: the log has the line '%s'"
                          % (name, build_name, forbid))
        out.append(results(where))
    return name, out[0], out[1]


def evaluate(name, reference, fast):
    """Compares one case (Failure on a value that is not finite), prints its
    differences and returns them with the quantities beyond the tolerance."""
    diffs, differ, total = compare(reference, fast)
    beyond = [q for q in TOLERANCE if not diffs[q] <= TOLERANCE[q]]
    print("%-16s %4d atoms  energy %8.2e  forces %8.2e  virial %8.2e  "
          "(%d of %d values differ)%s" % (
              name, len(reference[2]), diffs["energy"], diffs["forces"],
              diffs["virial"], differ, total,
              "  FAIL: " + ", ".join(beyond) if beyond else ""), flush=True)
    return diffs, beyond


def judge(cases):
    """Every case of @p cases, (name, reference, fast) results, judged on its
    own: the largest difference of each quantity over the cases, and the
    (case, quantity) pairs beyond the tolerance. Failure on a value that is
    not finite."""
    largest = {q: (0.0, None) for q in TOLERANCE}
    failed = []
    for name, reference, fast in cases:
        diffs, beyond = evaluate(name, reference, fast)
        failed += [(name, q) for q in beyond]
        for q, d in diffs.items():
            if d > largest[q][0]:
                largest[q] = (d, name)
    return largest, failed


def self_check():
    """judge() on made-up results, no LAMMPS run: a NaN or an infinity in a
    case that is not the first, in a force or virial component that is not
    the first, stops it; a difference beyond the tolerance in a case before
    a case within it fails; equal results pass. Then check_cases() and
    run_case() without LAMMPS (check_runs())."""
    def results_of(e, w, f):
        return e, list(w), {i: list(v) for i, v in f.items()}

    good = results_of(-10.0, [1.0, 2.0, 3.0, 0.1, 0.2, 0.3],
                      {1: [1.0, 0.5, 0.25], 2: [-1.0, -0.5, -0.25]})
    problems = []

    def expect_failure(label, cases):
        try:
            judge(cases)
        except Failure as e:
            print("  stopped as expected: %s" % e)
            return
        problems.append(label + ": not stopped")

    for bad, label in ((float("nan"), "NaN"), (float("inf"), "infinity")):
        force = results_of(*good)
        force[2][2][1] = bad
        expect_failure("%s force, second case" % label,
                       [("first", good, good), ("second", good, force)])
        virial = results_of(*good)
        virial[1][4] = bad
        expect_failure("%s virial, second case" % label,
                       [("first", good, good), ("second", good, virial)])
        energy = results_of(*good)
        energy = (bad, energy[1], energy[2])
        expect_failure("%s energy of the reference, second case" % label,
                       [("first", good, good), ("second", energy, good)])
    off = results_of(*good)
    off[2][2][2] *= 1 + 1e-6
    _, failed = judge([("first", good, off), ("second", good, good)])
    if failed != [("first", "forces")]:
        problems.append("a force beyond the tolerance in the first case of "
                        "two: %r" % failed)
    _, failed = judge([("first", good, good), ("second", good, good)])
    if failed:
        problems.append("equal results: %r" % failed)
    scratch = tempfile.mkdtemp(prefix="check_fast_math_")
    try:
        problems += check_runs(scratch)
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
    for problem in problems:
        print("FAIL: " + problem)
    print("FAILED" if problems else "PASSED")
    return 1 if problems else 0


def check_cases(cases):
    """potential_text() of every case of @p cases: Failure on the first
    potential that pair_coeff would refuse for its format line."""
    for case in cases:
        potential_text(case)


def check_runs(scratch):
    """The problems of the checks of the cases and of a failed LAMMPS run,
    in the new directory @p scratch, without LAMMPS: the potential of every
    case of CASES begins with the format line; a case of a potential without
    it stops check_cases(); run_case() of the first case of CASES with a
    made-up `lmp` that writes an error to log.lammps and exits with 1 stops
    with the case, the build and the error, and with one that writes no
    log.lammps says so."""
    problems = []
    try:
        check_cases(CASES)
    except Failure as e:
        problems.append("the potentials of the cases: %s" % e)
    old = os.path.join(scratch, "old.tadah")
    with open(old, "w") as f:
        f.write("ATOM Ta\nWEIGHTS 1 2\n")
    try:
        check_cases([("earlier", old, [])])
        problems.append("a potential without the format line: not stopped")
    except Failure as e:
        print("  stopped as expected: %s" % e)
        if "the case earlier:" not in str(e):
            problems.append("a potential without the format line: the "
                            "message names no case: %s" % e)
    error = "ERROR: pair_coeff: a made-up refusal (pair_tadah.cpp:1)"
    for label, script, wanted in (
            ("with a log", "printf 'LAMMPS (made up)\\n%s\\nLast command: "
             "pair_coeff * * ../pot.tadah Ta\\n' > log.lammps\n" % error,
             ["%s, reference build: exit status 1:" % CASES[0][0], error,
              "Last command: pair_coeff * * ../pot.tadah Ta"]),
            ("without a log", "",
             ["%s, reference build: exit status 1:" % CASES[0][0],
              "no log of the run:"])):
        work = os.path.join(scratch, label.replace(" ", "_"))
        lmp = os.path.join(scratch, "lmp_" + label.replace(" ", "_"))
        with open(lmp, "w") as f:
            f.write("#!/bin/sh\n%sexit 1\n" % script)
        os.chmod(lmp, 0o755)
        try:
            run_case(argparse.Namespace(work=work),
                     [("reference", lmp), ("fast_math", lmp)], CASES[0])
            problems.append("a failed LAMMPS run %s: not stopped" % label)
            continue
        except Failure as e:
            text = str(e)
        print("  stopped as expected: %s" % text.replace("\n", "\n    "))
        problems += ["a failed LAMMPS run %s: the message has no %r"
                     % (label, part) for part in wanted if part not in text]
    return problems


def main():
    if sys.argv[1:] == ["--self-check"]:
        return self_check()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    for name in ("lammps", "work", "cmake", "generator", "cxx"):
        parser.add_argument("--" + name, required=True)
    parser.add_argument("--jobs", type=int, required=True)
    args = parser.parse_args()
    args.work = os.path.abspath(args.work)
    args.lammps = os.path.abspath(args.lammps)
    os.environ["OMP_NUM_THREADS"] = "1"
    try:
        print("LAMMPS sources: %s (%s)" % (args.lammps,
                                           lammps_version(args.lammps)))
        check_cases(CASES)
        lmps = []
        for name, flags in BUILDS:
            lmps.append((name, build(args, name, flags)))
            check_flags(args, name, "-ffast-math" in flags.split())
        runs = os.path.join(args.work, "runs")
        shutil.rmtree(runs, ignore_errors=True)
        largest, failed = judge(run_case(args, lmps, case) for case in CASES)
    except (Failure, mpi.Failure) as e:
        print("FAILED: %s" % e)
        return 1
    print("largest relative differences, fast math against the reference:")
    for q, (d, case) in largest.items():
        print("  %-7s %8.2e (%s)  tolerance %.0e"
              % (q, d, case, TOLERANCE[q]))
    if failed:
        print("FAILED: beyond the tolerance: %s"
              % ", ".join("%s of %s" % (q, c) for c, q in failed))
        return 1
    print("PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
