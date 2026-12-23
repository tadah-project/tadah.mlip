#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""A nested fit of `tadah train` when evaluations fail.

Runs a nested fit of `tadah train` on a tiny self-contained problem (four Ta
atoms, D2_BP, no LAMMPS) whose evaluations fail, and checks what the run
leaves behind.
A failed evaluation's loss is FAILSCORE, here the default, the largest
double; only a usable (feasible) loss can become the incumbent.

Cases (--case):

  random_skip  TADAH:RANDOM, MAXEVAL 20; a validation skip cap no potential
               meets fails every evaluation.
  gfs_throws   DLIB:GFS, MAXEVAL 24, eight dimensions; every training throws
               (ALGO QR of stage 1 with LAMBDA 0 refuses the one data
               row, the structure's energy, for the four weights of D2_BP
               4; the startup checks read no descriptors). Every evaluation of
               examples/CLI/ex_2 failed in this way before its OALGO fix
               (OALGO 3 with BIAS true and LAMBDA != 0, which tadah hpo
               refuses when a run starts), and dlib crashed (SIGSEGV) at its
               first trust-region step.
  gfs_mixed    DLIB:GFS, MAXEVAL 40, one dimension; the three starting
               points fail, the upper part of the box is usable. dlib
               crashed here too. GFS picks some points at random, and which
               ones depends on the timing of its evaluations: the usable
               part is wide enough for 40 evaluations to reach it.

For random_skip and gfs_throws, no evaluation produced a usable loss:

  * tadah *exits* with status 1 (not killed by a signal) and says on stderr
    "no evaluation produced a usable loss; no pot_nfp.tadah was written";
  * the journal trailer reads "STOPPED -- no evaluation produced a usable
    loss", and its DIAGNOSTICS count every evaluation as an unusable loss
    and do not claim that every evaluation produced one;
  * stage2_loss.tadah has one row per evaluation, numbered 1, 2, 3, ..., each
    FAILSCORE; there is no pot_nfp.tadah.

For gfs_mixed the run ends as a successful one: status 0, the trailer
"DLIB:GFS: MAXEVAL reached" (the search spent its MAXEVAL; it read
"COMPLETED", which nothing recorded, before each HPO driver recorded why it
ended), pot_nfp.tadah holds the lowest stage2_loss.tadah row, and every failed
evaluation's row records FAILSCORE.

  fd_straddle  DLIB:BFGS from CGRID2B[2] = 1.6, PARAM fd_step 0.2: the
               finite-difference stencil of the start point is 1.8 and 1.4,
               and a skip cap fails 1.4. A difference never mixes a usable
               loss with a failure: the gradient at 1.6 is the one-sided
               difference into the usable side, 1.8 and 2.0, with the loss
               at 1.6 that dlib has just evaluated. The search goes on to
               the bound 2.0, the best, and ends "DLIB:BFGS: FTOL_ABS
               reached" after 40 evaluations, status 0; the journal names
               the difference taken without 1.4 and DIAGNOSTICS count it
               ("Mixed-kind stencils : 1").
               Until then the search ended at that gradient after three
               evaluations, 1.6, 1.8 and 1.4, with the trailer "STOPPED --
               no usable gradient: a failed evaluation in the
               finite-difference stencil".
  fd_inside    DLIB:BFGS from CGRID2B[2] = 1.25, inside the failure region:
               the start and its stencil 1.45 and 1.05 fail. The failed
               loss at the start fails its gradient before the stencil is
               evaluated: one evaluation, and a journal warning that names
               the loss ("DLIB:BFGS stopped: no usable gradient: a failed
               evaluation in the finite-difference stencil (the loss at
               CGRID2B[2] = 1.25 is 1.797693135e+308)"). No evaluation is
               usable: status 1, as for random_skip. The difference of two
               failures was an exact 0, a gradient dlib took for
               convergence: six evaluations (1.25, 1.45, 1.05 twice; eight
               before HPO's centre fix, each gradient evaluating 1.25
               again) and no warning.
  failscore_zero  FAILSCORE 0: a startup error at its line, status 1, no
               evaluation. With 0 there was no failure band, and a run all
               of whose evaluations failed ended COMPLETED with a
               pot_nfp.tadah that held a failed evaluation.

Every file lives in a fresh temporary directory, removed afterwards unless
--keep is given. No network, no LAMMPS.
"""
import argparse
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

STRUCTURE = """test_bcc_ta
1.0 1.0 1.0
{energy} 0.0
3.301 0.0 0.0
0.0 3.301 0.0
0.0 0.0 6.602
0.0 0.0 0.0
0.0 0.0 0.0
0.0 0.0 0.0
Ta {x0} 0.0 0.0  0.0 0.0 0.0
Ta {x1} 1.6505 1.6505  0.0 0.0 0.0
Ta {x0} 0.0 3.301  0.0 0.0 0.0
Ta {x1} 1.6505 4.9515  0.0 0.0 0.0

"""

# Each case is one configuration with a FITMODE block: the training data, a
# linear fit of stage 1, and the search of stage 2 on the validation data.
# ESIGMA 250 meV/atom: the energy row of the one 4-atom training structure
# keeps the factor 1 (1/(4 x 0.25 eV)), so the fits, their losses and the
# CGRID2B[2] at which the validation ERMSE passes the 9.9 cap are those of
# the cases as they were written.
CASES = {
    "random_skip": {
        "evals": 20, "usable": False,
        "train": """INIT2B true
INITMB false
TYPE2B D2_BP 4 4 Ta Ta
CGRID2B 0.5 1.4 2.4 3.4
SGRID2B 3.0 5.0 4.0 2.0
RCTYPE2B Cut_PT
RCUT2B 5.0
MODEL M_BLR BF_Linear
BIAS false

FITMODE
    STRATEGY NFP
    QFLUSH 1
    DIGITS 15
    DATA
        ID train
        DBFILE train.db
    ENDDATA
    DATA
        ID val
        DBFILE val.db
    ENDDATA
    STAGE1
        TRAINING train
        OBJECTIVE
            LAMBDA 1e-3
            ESIGMA 250
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO CHOLESKY
        ENDSOLVER
    ENDSTAGE1
    STAGE2
        VALIDATION val
        FIT   CGRID2B (1) 0.1 0.9
        FIT   CGRID2B (2) 1.0 2.0
        FIT   SGRID2B (2) 4.0 6.0
        OBJECTIVE
            LOSS L2
            PC_ERMSE 0 1 --skip-above 1e-30
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO RANDOM
            MAXEVAL 20
            SEED 3
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
""",
    },
    "gfs_throws": {
        "evals": 24, "usable": False,
        "train": """INIT2B true
INITMB false
TYPE2B D2_BP 4 4 Ta Ta
CGRID2B 0.5 1.4 2.4 3.4
SGRID2B 3.0 5.0 4.0 2.0
RCTYPE2B Cut_PT
RCUT2B 5.0
MODEL M_BLR BF_Linear
BIAS false

FITMODE
    STRATEGY NFP
    QFLUSH 1
    DIGITS 15
    DATA
        ID train
        DBFILE train.db
    ENDDATA
    DATA
        ID val
        DBFILE val.db
    ENDDATA
    STAGE1
        TRAINING train
        OBJECTIVE
            LAMBDA 0
            ESIGMA 250
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO QR
        ENDSOLVER
    ENDSTAGE1
    STAGE2
        VALIDATION val
        FIT   CGRID2B (1-4) 0.1 5.0
        FIT   SGRID2B (1-4) 0.1 5.0
        OBJECTIVE
            LOSS L2
            PC_ERMSE 0 1
        ENDOBJECTIVE
        SOLVER
            LIB DLIB
            ALGO GFS
            MAXEVAL 24
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
""",
    },
    "gfs_mixed": {
        # CGRID2B[2] in [1, 2]: the validation ERMSE falls from 10.0 to
        # 9.75 and passes the 9.8 cap near 1.53 (9.875 at 1.475, 9.801 at
        # 1.525, 9.766 at 1.575). The starting points, the Sobol points
        # 1.5078125 and 1.0078125 (block 62 of METHOD SOBOL 2: the chain
        # hands its first method the SEED itself) and the configuration's
        # 1.4, all fail. A block of two Sobol points has one in each half of
        # the box, so the cap fails a little more than half of it. (The case
        # ran with SEED 1 and the cap 9.9, where block 1 drew 1.25 and
        # 1.375; it draws 1.375 and 1.875.)
        "evals": 40, "usable": True, "cap": 9.8,
        "train": """INIT2B true
INITMB false
TYPE2B D2_BP 2 2 Ta Ta
CGRID2B 0.5 1.4
SGRID2B 3.0 5.0
RCTYPE2B Cut_PT
RCUT2B 5.0
MODEL M_BLR BF_Linear
BIAS false

FITMODE
    STRATEGY NFP
    QFLUSH 1
    DIGITS 15
    DATA
        ID train
        DBFILE train.db
    ENDDATA
    DATA
        ID val
        DBFILE val.db
    ENDDATA
    STAGE1
        TRAINING train
        OBJECTIVE
            LAMBDA 1e-3
            ESIGMA 250
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO CHOLESKY
        ENDSOLVER
    ENDSTAGE1
    STAGE2
        VALIDATION val
        FIT   CGRID2B (2) 1.0 2.0
        OBJECTIVE
            LOSS L2
            PC_ERMSE 0 1 --skip-above 9.8
        ENDOBJECTIVE
        SOLVER
            INIT
                METHOD SOBOL 2
                METHOD CONFIG
                SEED 62
            ENDINIT
            LIB DLIB
            ALGO GFS
            MAXEVAL 40
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
""",
    },
    "fd_straddle": {
        "evals": 40, "usable": True, "kind": "fd_side",
        "train": """INIT2B true
INITMB false
TYPE2B D2_BP 2 2 Ta Ta
CGRID2B 0.5 1.6
SGRID2B 3.0 5.0
RCTYPE2B Cut_PT
RCUT2B 5.0
MODEL M_BLR BF_Linear
BIAS false

FITMODE
    STRATEGY NFP
    QFLUSH 1
    DIGITS 15
    DATA
        ID train
        DBFILE train.db
    ENDDATA
    DATA
        ID val
        DBFILE val.db
    ENDDATA
    STAGE1
        TRAINING train
        OBJECTIVE
            LAMBDA 1e-3
            ESIGMA 250
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO CHOLESKY
        ENDSOLVER
    ENDSTAGE1
    STAGE2
        VALIDATION val
        FIT   CGRID2B (2) 1.0 2.0
        OBJECTIVE
            LOSS L2
            PC_ERMSE 0 1 --skip-above 9.9
        ENDOBJECTIVE
        SOLVER
            LIB DLIB
            ALGO BFGS
            MAXEVAL 60
            PARAM fd_step 0.2
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
""",
    },
    "fd_inside": {
        "evals": 1, "usable": False, "kind": "fd_inside",
        "train": """INIT2B true
INITMB false
TYPE2B D2_BP 2 2 Ta Ta
CGRID2B 0.5 1.25
SGRID2B 3.0 5.0
RCTYPE2B Cut_PT
RCUT2B 5.0
MODEL M_BLR BF_Linear
BIAS false

FITMODE
    STRATEGY NFP
    QFLUSH 1
    DIGITS 15
    DATA
        ID train
        DBFILE train.db
    ENDDATA
    DATA
        ID val
        DBFILE val.db
    ENDDATA
    STAGE1
        TRAINING train
        OBJECTIVE
            LAMBDA 1e-3
            ESIGMA 250
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO CHOLESKY
        ENDSOLVER
    ENDSTAGE1
    STAGE2
        VALIDATION val
        FIT   CGRID2B (2) 1.0 2.0
        OBJECTIVE
            LOSS L2
            PC_ERMSE 0 1 --skip-above 9.9
        ENDOBJECTIVE
        SOLVER
            LIB DLIB
            ALGO BFGS
            MAXEVAL 60
            PARAM fd_step 0.2
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
""",
    },
    "failscore_zero": {
        "evals": 0, "usable": False, "kind": "startup_error",
        "train": """INIT2B true
INITMB false
TYPE2B D2_BP 4 4 Ta Ta
CGRID2B 0.5 1.4 2.4 3.4
SGRID2B 3.0 5.0 4.0 2.0
RCTYPE2B Cut_PT
RCUT2B 5.0
MODEL M_BLR BF_Linear
BIAS false

FITMODE
    STRATEGY NFP
    QFLUSH 1
    DIGITS 15
    DATA
        ID train
        DBFILE train.db
    ENDDATA
    DATA
        ID val
        DBFILE val.db
    ENDDATA
    STAGE1
        TRAINING train
        OBJECTIVE
            LAMBDA 1e-3
            ESIGMA 250
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO CHOLESKY
        ENDSOLVER
    ENDSTAGE1
    STAGE2
        VALIDATION val
        FIT   CGRID2B (1) 0.1 0.9
        OBJECTIVE
            LOSS L2
            FAILSCORE 0
            PC_ERMSE 0 1 --skip-above 1e-30
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO RANDOM
            MAXEVAL 20
            SEED 3
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
""",
    },
}

NO_USABLE_STATUS = "STOPPED -- no evaluation produced a usable loss"
FD_SIDE_STATUS = "DLIB:BFGS: FTOL_ABS reached"
FD_SIDE_NOTE = ("finite differences: at CGRID2B[2] = 1.6 (a usable loss), the "
                "stencil point CGRID2B[2] = 1.4 (loss 1.797693135e+308) is of "
                "another kind, so the difference is taken without it: "
                "one-sided 3-point difference, at CGRID2B[2] = 1.8 and "
                "CGRID2B[2] = 2 with the loss at the point itself")
GFS_MAXEVAL_STATUS = "DLIB:GFS: MAXEVAL reached"
FD_INSIDE_STOP = ("DLIB:BFGS stopped: no usable gradient: a failed evaluation "
                  "in the finite-difference stencil (the loss at CGRID2B[2] "
                  "= 1.25 is 1.797693135e+308)")
# The refusal names the line of the configuration (it was "Error on line
# 13: ...", without the file), after the "ERROR: " every command prints.
FAILSCORE_ZERO_ERROR = ("ERROR: line 39 of nested.train: FAILSCORE must be "
                        "a positive finite number, got '0'")
NO_USABLE_ERROR = ("no evaluation produced a usable loss; no pot_nfp.tadah "
                   "was written")
# The default FAILSCORE, the largest double, as stage2_loss.tadah prints it with
# DIGITS 15.
FAILSCORE_ROW = "1.797693134862316e+308"
# Its value: the 16 printed digits round above the largest double, which
# float() reads as inf.
FAILSCORE = sys.float_info.max
# A loss at or above this is a failure: FAILSCORE, a graded failure, or the
# score of a point outside the OPTIM box.
FAIL_BAND_FLOOR = 0.999 * FAILSCORE


def loss_of(text):
    """A stage2_loss.tadah value; the FAILSCORE row is the largest double."""
    return FAILSCORE if text == FAILSCORE_ROW else float(text)
# stage2_loss.tadah prints 16 significant digits: losses closer than this cannot
# be ordered from the file.
PRINT_RESOLUTION = 2e-15


def write_inputs(work, case):
    for name, offset, energy in (("train.db", 0.0, -0.001),
                                 ("val.db", 0.07, -0.04)):
        (work / name).write_text(STRUCTURE.format(
            energy=energy, x0=repr(0.0 + offset), x1=repr(1.6505 + offset)))
    (work / "nested.train").write_text(case["train"])


def data_rows(path):
    if not path.exists():
        return []
    rows = []
    for line in path.read_text().splitlines():
        s = line.strip()
        if s and not s.startswith("#"):
            rows.append(s.split())
    return rows


def journal_value(journal, key):
    m = re.search(re.escape(key) + r"\s*: ([^\n]*)", journal)
    return m.group(1).strip() if m else None


def check_startup_error(work, rc, stderr):
    """failscore_zero: refused before any evaluation."""
    failures = []
    if rc != 1:
        failures.append(f"exit status {rc}, expected 1")
    if FAILSCORE_ZERO_ERROR not in stderr:
        failures.append(f"stderr lacks {FAILSCORE_ZERO_ERROR!r}")
    if data_rows(work / "stage2_loss.tadah"):
        failures.append("stage2_loss.tadah has rows")
    if (work / "pot_nfp.tadah").exists():
        failures.append("pot_nfp.tadah exists")
    return failures


def check_files(work, case, rc, stderr, journal):
    """Failures, as a list."""
    if case.get("kind") == "startup_error":
        return check_startup_error(work, rc, stderr)
    failures = []
    rows = data_rows(work / "stage2_loss.tadah")
    iters = [int(r[0]) for r in rows]
    if iters != list(range(1, case["evals"] + 1)):
        failures.append(f"stage2_loss.tadah rows are {iters}, expected 1 .. "
                        f"{case['evals']}")
    failed = [r for r in rows if loss_of(r[-1]) >= FAIL_BAND_FLOOR]
    status = journal_value(journal, "Solver status")
    unusable = journal_value(journal, "Unusable losses")
    unusable_n = int(unusable.split()[0]) if unusable else None
    if unusable_n != len(failed):
        failures.append(f"journal 'Unusable losses' is {unusable!r}; "
                        f"stage2_loss.tadah has {len(failed)} failed rows")
    if "[ok] Every evaluation produced a usable loss" in journal:
        failures.append("the journal claims every evaluation produced a "
                        "usable loss")

    if not case["usable"]:
        if rc != 1:
            failures.append(f"exit status {rc}, expected 1")
        if NO_USABLE_ERROR not in stderr:
            failures.append(f"stderr lacks {NO_USABLE_ERROR!r}")
        if status != NO_USABLE_STATUS:
            failures.append(f"journal status {status!r}, expected "
                            f"{NO_USABLE_STATUS!r}")
        if len(failed) != len(rows):
            failures.append(f"{len(rows) - len(failed)} stage2_loss.tadah rows are "
                            f"not FAILSCORE")
        if "[!] No evaluation produced a usable loss." not in journal:
            failures.append("the journal DIAGNOSTICS do not say that no "
                            "evaluation produced a usable loss")
        if (work / "pot_nfp.tadah").exists():
            failures.append("pot_nfp.tadah exists")
        if case.get("kind") == "fd_inside":
            xs = [float(r[-1]) for r in data_rows(work / "stage2_params.tadah")]
            if [round(x, 12) for x in xs] != [1.25]:
                failures.append(f"the evaluations are {xs}, expected the "
                                "start point 1.25 alone")
            if journal.count(FD_INSIDE_STOP) != 1:
                failures.append(f"the journal does not say {FD_INSIDE_STOP!r} "
                                "once")
        return failures

    if rc != 0:
        failures.append(f"exit status {rc}, expected 0")
    if NO_USABLE_ERROR in stderr:
        failures.append(f"stderr says {NO_USABLE_ERROR!r}")
    if case.get("kind") == "fd_side":
        if status != FD_SIDE_STATUS:
            failures.append(f"journal status {status!r}, expected "
                            f"{FD_SIDE_STATUS!r}")
        if "stopped: no usable gradient" in journal:
            failures.append("the journal says the search stopped without a "
                            "usable gradient")
        if journal.count(FD_SIDE_NOTE) != 1:
            failures.append(f"the journal does not say {FD_SIDE_NOTE!r} once")
        if not re.search(r"Mixed-kind stencils\s*: 1 ", journal):
            failures.append("DIAGNOSTICS do not count one mixed-kind stencil")
        xs = [float(r[-1]) for r in data_rows(work / "stage2_params.tadah")]
        if [round(x, 12) for x in xs[:4]] != [1.6, 1.8, 1.4, 2.0]:
            failures.append(f"the first evaluations are {xs[:4]}, expected "
                            "1.6, its stencil 1.8 and 1.4, and 2.0")
        if [r[-1] == FAILSCORE_ROW for r in rows] != \
                [i == 2 for i in range(len(rows))]:
            failures.append("only the stencil point 1.4 should fail: "
                            f"{[r[-1] for r in rows]}")
    else:
        if status != GFS_MAXEVAL_STATUS:
            failures.append(f"journal status {status!r}, expected "
                            f"{GFS_MAXEVAL_STATUS!r}")
        if any(r[-1] != FAILSCORE_ROW for r in rows[:3]):
            failures.append("the three starting points did not all fail: "
                            f"{[r[-1] for r in rows[:3]]}")
    usable = {int(r[0]): loss_of(r[-1]) for r in rows
              if loss_of(r[-1]) < FAIL_BAND_FLOOR}
    if not usable:
        failures.append("no evaluation produced a usable loss")
        return failures
    cap = case.get("cap", 9.9)
    if any(v > cap * cap for v in usable.values()):
        failures.append("a row is neither FAILSCORE nor a usable loss: "
                        f"{sorted(usable.values())[-1]!r}")
    header = {}
    best = work / "pot_nfp.tadah"
    if not best.exists():
        failures.append("pot_nfp.tadah is missing")
        return failures
    for line in best.read_text().splitlines():
        m = re.match(r"#\s*(HPO_BEST_LOSS|HPO_SOURCE_EVAL)\s+(\S+)", line)
        if m:
            header[m.group(1)] = m.group(2)
    lowest = min(usable.values())
    candidates = {i for i, v in usable.items()
                  if abs(v - lowest) <= PRINT_RESOLUTION * abs(lowest)}
    if int(header.get("HPO_SOURCE_EVAL", "0")) not in candidates:
        failures.append(f"pot_nfp.tadah holds {header}, the lowest "
                        f"stage2_loss.tadah row(s) are {sorted(candidates)}")
    return failures


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--tadah", required=True, help="path to the tadah binary")
    ap.add_argument("--case", required=True, choices=sorted(CASES))
    ap.add_argument("--keep", action="store_true",
                    help="keep the working directory")
    opts = ap.parse_args()

    case = CASES[opts.case]
    tadah = os.path.abspath(opts.tadah)
    work = pathlib.Path(tempfile.mkdtemp(prefix="tadah_nfp_failed_"))
    try:
        write_inputs(work, case)
        env = dict(os.environ, OMP_NUM_THREADS="1")
        env.pop("TADAH_FAILSCORE_GRADING", None)
        try:
            proc = subprocess.run(
                [tadah, "train", "-c", "nested.train"],
                cwd=work, env=env, capture_output=True, text=True,
                timeout=240)
        except subprocess.TimeoutExpired:
            print("FAIL: tadah train did not end within 240 s")
            return 1
        rc = proc.returncode
        print(f"tadah train ({opts.case}): exit status {rc}")
        journal = (work / "train.log").read_text() \
            if (work / "train.log").exists() else ""
        print(f"journal status: {journal_value(journal, 'Solver status')}")

        if rc < 0:
            failures = [f"killed by signal {-rc} instead of exiting"]
        else:
            failures = check_files(work, case, rc, proc.stderr, journal)
        if failures:
            print("--- stdout (tail) ---\n" + proc.stdout[-3000:])
            print("--- stderr (tail) ---\n" + proc.stderr[-3000:])
            for f in failures:
                print("FAIL: " + f)
            return 1
        print("PASS")
        return 0
    finally:
        if opts.keep:
            print(f"kept {work}")
        else:
            shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
