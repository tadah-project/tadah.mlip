#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""The balance table of a fit, as `tadah train` prints it for a plain fit
and for a nested fit, and keeps it in the training record of the potential
it writes.

    check_fit_balance.py --tadah <tadah> --case train|nfp|nfp_killed|pinned

Each case runs `tadah` on a tiny self-contained problem (Ta cells of four
atoms in two datasets, energies and forces, D2_BP, no LAMMPS) in a fresh
temporary directory and checks:

  train       `tadah train` prints one table -- a "Fit balance: LAMBDA ..."
              line, the line of the error scales, the column header, a row
              per quantity of every dataset and of each dataset, the
              prior's row -- and then the legend, one line per column and
              one on what sums, followed by the one WARNING of a fit that
              predicts its training data worse than their mean (this
              tiny fit does, in energy and force; the WARNING names both
              RMSEs as the table prints them); the training record of
              pot_single.tadah
              ends with the same lines (its last lines, before the end of
              the record). At -v 0 nothing is printed and the record holds
              the table all the same.
  nfp         a nested fit prints the table once, at the end of the run, after
              "[stage 2] pot_nfp.tadah:"; it is the table of the training record
              of pot_nfp.tadah, and that of a retrain of pot_nfp.tadah on
              the same data (the table of the evaluation's own fit); the
              BDUMP archives of the new bests have none.
  nfp_killed  a nested fit killed by SIGKILL once its first best potential is
              on disk: pot_nfp.tadah has the table of its fit in its
              training record (that of a retrain of it).
  pinned      FIX WEIGHTS pins both coefficients (a nested fit searches the
              first as FIT WEIGHTS): `tadah train` prints and records
              "Fit balance: none (every coefficient is fixed: none was
              fitted)" under ALGO SVD and SVD_EVIDENCE (OALGO 1 and 3), and
              so does the training record of the pot_nfp.tadah of the
              nested fit -- which skips the fit under ALGO SVD and fits
              under ALGO SVD_EVIDENCE -- and of a retrain of it.
  none        M_KRR implementation 2, whose fit has no table: the plain and
              the nested fit print the none line, wrapped to lines of at
              most 78 characters, without the legend of the columns, and
              their potentials record the same lines.

Each configuration of a plain fit that a case runs (config.train,
pinned1.train, pinned3.train, krr2.train) holds one FITMODE block and no
key of it outside, and passes `tadah train --dry-run`.

Every file lives in a fresh temporary directory, removed afterwards unless
--keep is given. The cases nfp and nfp_killed need a build with
TADAH_ENABLE_SOLVERS: with --nfp OFF they exit 77, which CTest reports as
Skipped; the cases pinned and none then run their tadah train part
alone.
"""
import argparse
import math
import os
import pathlib
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

SKIP = 77

# The plain fit, with its FITMODE block as the writer of a configuration
# (tadah_write_fitmode) writes it from the form without the block (DBFILE,
# LAMBDA 1e-3, OALGO 3, FORCE true, ESIGMA 2 and FSIGMA 0.2 at the top
# level): OALGO 3 is the solver's ALGO SVD_EVIDENCE.
CONFIG = """INIT2B true
INITMB false
TYPE2B D2_BP 2 2 Ta Ta
CGRID2B 0.5 1.4
SGRID2B 3.0 5.0
RCTYPE2B Cut_PT
RCUT2B 5.0
MODEL M_BLR BF_Linear
BIAS false

FITMODE
    DATA
        DBFILE train1.db train2.db
    ENDDATA
    STAGE1
        OBJECTIVE
            LAMBDA 1e-3
            FORCE true
            ESIGMA 2
            FSIGMA 0.2
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO SVD_EVIDENCE
        ENDSOLVER
    ENDSTAGE1
ENDFITMODE
"""

# The plain fits of CONFIG with both coefficients pinned, under ALGO SVD and
# SVD_EVIDENCE (OALGO 1 and 3 of the form without the block, with FIXINDEX
# 1 2 and FIXWEIGHT 0.3 -0.2), as the writer writes them.
CONFIG_PINNED = {
    oalgo: CONFIG.replace("ALGO SVD_EVIDENCE", f"ALGO {algo}").replace(
        "    STAGE1\n", "    STAGE1\n        FIX WEIGHTS (1,2) 0.3 -0.2\n")
    for oalgo, algo in ((1, "SVD"), (3, "SVD_EVIDENCE"))
}

# The nested fit of CONFIG, one configuration with a FITMODE block: a search
# of stage 2 on the validation data, of MAXEVAL {maxeval}.
NESTED = """INIT2B true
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
    BDUMP 1 bests
    DATA
        ID train
        DBFILE train1.db train2.db
    ENDDATA
    DATA
        ID val
        DBFILE val.db
    ENDDATA
    STAGE1
        TRAINING train
        OBJECTIVE
            LAMBDA 1e-3
            FORCE true
            ESIGMA 2
            FSIGMA 0.2
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO SVD_EVIDENCE
        ENDSOLVER
    ENDSTAGE1
    STAGE2
        VALIDATION val
        FIT   CGRID2B (1) 0.1 0.9
        FIT   SGRID2B (2) 4.0 6.0
        OBJECTIVE
            LOSS L2
            PC_ERMSE 0 1
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO RANDOM
            MAXEVAL {maxeval}
            SEED 3
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
"""

COLUMNS = ["quantity", "dataset", "n", "RMSE", "unit", "r/sigma", "share",
           "gamma"]
HEAD = re.compile(r"Fit balance: (?:LAMBDA \S+|FIT LAMBDA)"
                  r"( \(evidence approximation: \S+\))?"
                  r"(; ENORM SQRT)?; \d+ coefficients"
                  r"( \(\d+ more fixed\))?, rank (\d+)$")
SCALE_KEY = {"energy": "ESIGMA", "force": "FSIGMA", "stress": "SSIGMA"}
PINNED = ("Fit balance: none (every coefficient is fixed: none was "
          "fitted)")
LEGEND_END = ("  Over the rows 'all' and the prior's: share sums to 1, gamma to "
              "the rank.")
# The WARNING after the table of a fit worse than the mean of its data.
WORSE = "WARNING: the fit predicts its training data worse than their mean: "

# M_KRR implementation 2 (energies only: FORCE false, ESIGMA its default),
# as the writer writes it from MODEL M_KRR Kern_Linear 2 and LAMBDA 1e-3:
# implementation 2 is FORM KERNEL in the objective.
CONFIG_KRR2 = """INIT2B true
INITMB false
TYPE2B D2_BP 2 2 Ta Ta
CGRID2B 0.5 1.4
SGRID2B 3.0 5.0
RCTYPE2B Cut_PT
RCUT2B 5.0
MODEL M_KRR Kern_Linear
SBASIS 3
BIAS false

FITMODE
    DATA
        DBFILE train1.db train2.db
    ENDDATA
    STAGE1
        OBJECTIVE
            FORM KERNEL
            LAMBDA 1e-3
        ENDOBJECTIVE
    ENDSTAGE1
ENDFITMODE
"""

# The nested fits of the pinned configurations (OALGO 1 and 3 of today:
# the SOLVER of stage 1), whose search fits the first pinned coefficient.
NESTED_PINNED = {
    1: """INIT2B true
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
    DATA
        ID train
        DBFILE train1.db train2.db
    ENDDATA
    DATA
        ID val
        DBFILE val.db
    ENDDATA
    STAGE1
        TRAINING train
        FIX WEIGHTS (1,2) 0.3 -0.2
        OBJECTIVE
            LAMBDA 1e-3
            FORCE true
            ESIGMA 2
            FSIGMA 0.2
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO SVD
        ENDSOLVER
    ENDSTAGE1
    STAGE2
        VALIDATION val
        FIT   WEIGHTS (1) 0.1 0.5
        OBJECTIVE
            LOSS L2
            PC_ERMSE 0 1
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO RANDOM
            MAXEVAL 6
            SEED 3
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
""",
    3: """INIT2B true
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
    DATA
        ID train
        DBFILE train1.db train2.db
    ENDDATA
    DATA
        ID val
        DBFILE val.db
    ENDDATA
    STAGE1
        TRAINING train
        FIX WEIGHTS (1,2) 0.3 -0.2
        OBJECTIVE
            LAMBDA 1e-3
            FORCE true
            ESIGMA 2
            FSIGMA 0.2
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO SVD_EVIDENCE
        ENDSOLVER
    ENDSTAGE1
    STAGE2
        VALIDATION val
        FIT   WEIGHTS (1) 0.1 0.5
        OBJECTIVE
            LOSS L2
            PC_ERMSE 0 1
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO RANDOM
            MAXEVAL 6
            SEED 3
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
""",
}

# The nested fit of CONFIG_KRR2, a search of MAXEVAL 4.
NESTED_KRR2 = """INIT2B true
INITMB false
TYPE2B D2_BP 2 2 Ta Ta
CGRID2B 0.5 1.4
SGRID2B 3.0 5.0
RCTYPE2B Cut_PT
RCUT2B 5.0
MODEL M_KRR Kern_Linear
SBASIS 3
BIAS false

FITMODE
    STRATEGY NFP
    QFLUSH 1
    BDUMP 1 bests
    DATA
        ID train
        DBFILE train1.db train2.db
    ENDDATA
    DATA
        ID val
        DBFILE val.db
    ENDDATA
    STAGE1
        TRAINING train
        OBJECTIVE
            FORM KERNEL
            LAMBDA 1e-3
        ENDOBJECTIVE
    ENDSTAGE1
    STAGE2
        VALIDATION val
        FIT   CGRID2B (1) 0.1 0.9
        FIT   SGRID2B (2) 4.0 6.0
        OBJECTIVE
            LOSS L2
            PC_ERMSE 0 1
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO RANDOM
            MAXEVAL 4
            SEED 3
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
"""


def structure(k, shift):
    """A cell of four Ta atoms, each structure displaced its own way, with
    an energy and forces that are not those of any pair model."""
    a = 3.301 + 0.02 * k
    pos = [(0.0, 0.0, 0.0), (1.6505, 1.6505, 0.0),
           (0.0, 0.0, 3.301), (1.6505, 1.6505, 4.9515)]
    lines = [f"cell {k}", "1.0 1.0 1.0",
             f"{-8.1 * 4 + 0.05 * math.sin(1.3 * k + shift)!r} 0.0",
             f"{a!r} 0.0 0.0", f"0.0 {a!r} 0.0", f"0.0 0.0 {2 * a!r}",
             "0.0 0.0 0.0", "0.0 0.0 0.0", "0.0 0.0 0.0"]
    for i, (x, y, z) in enumerate(pos):
        dx = 0.07 * math.sin(k + i + shift)
        dy = 0.05 * math.cos(2 * k + i)
        dz = 0.06 * math.sin(3 * k - i)
        f = [0.3 * math.sin(k * 0.7 + i), -0.2 * math.cos(k + 0.5 * i),
             0.1 * math.sin(2.0 * k * i + shift)]
        lines.append(f"Ta {x + dx!r} {y + dy!r} {z + dz!r} "
                     f"{f[0]!r} {f[1]!r} {f[2]!r}")
    return "\n".join(lines) + "\n\n"


def write_inputs(work):
    for name, shift, count in (("train1.db", 0.0, 4), ("train2.db", 0.9, 3)):
        (work / name).write_text("".join(structure(k, shift)
                                         for k in range(count)))
    (work / "val.db").write_text("".join(structure(k, 2.1) for k in range(2)))
    (work / "config.train").write_text(CONFIG)
    (work / "config.val").write_text("DBFILE val.db\n")
    for oalgo in (1, 3):
        (work / f"pinned{oalgo}.train").write_text(CONFIG_PINNED[oalgo])
    (work / "krr2.train").write_text(CONFIG_KRR2)


def run(tadah, work, *args, check=True):
    proc = subprocess.run([tadah, *args], cwd=work, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, timeout=600,
                          env=dict(os.environ, OMP_NUM_THREADS="1"))
    if check and proc.returncode != 0:
        raise AssertionError(f"`tadah {' '.join(args)}` exited "
                             f"{proc.returncode}:\n{proc.stdout}")
    return proc.stdout


# The keys of a plain fit that a configuration with a FITMODE block holds
# inside the block alone.
BLOCK_KEYS = ("DBFILE", "WDBFILE", "EFILTER", "FFILTER", "ZERO_COM_FORCE",
              "ENERGY", "FORCE", "STRESS", "ESIGMA", "FSIGMA", "SSIGMA",
              "LAMBDA", "OALGO", "FIXINDEX", "FIXWEIGHT", "VERBOSE",
              "OUTFILE")


def block_failures(tadah, work, name):
    """The configuration @p name of a plain fit holds one FITMODE block and
    no key of it outside, and passes `tadah train --dry-run`, which the form
    without the block passes as well."""
    failures = []
    blocks = 0
    inside = False
    for line in (work / name).read_text().splitlines():
        key = line.split()[0] if line.split() else ""
        if key == "FITMODE":
            blocks += 1
            inside = True
        elif key == "ENDFITMODE":
            inside = False
        elif not inside and key in BLOCK_KEYS:
            failures.append(f"{name} has the line of {key} outside its "
                            f"FITMODE block: {line}")
    if blocks != 1:
        failures.append(f"{name} has {blocks} FITMODE blocks, not one")
    out = run(tadah, work, "train", "-c", name, "--dry-run", check=False)
    if f"tadah train --dry-run: {name} passed the checks before a run" \
            not in out:
        failures.append(f"tadah train -c {name} --dry-run:\n{out}")
    return failures


def record_lines(path):
    """The lines of the training record of the potential @p path, without
    their leading '# '."""
    out, inside = [], False
    for line in pathlib.Path(path).read_text().splitlines():
        if line == "# --- training record (no key is read from it) ---":
            inside = True
        elif line == "# --- end of training record ---":
            inside = False
        elif inside:
            out.append(line[2:] if line.startswith("# ") else line[1:])
    return out


def record_table(path):
    """The balance table of the training record of @p path: its lines from
    "Fit balance:" on."""
    rec = record_lines(path)
    for i, line in enumerate(rec):
        if line.startswith("Fit balance:"):
            return rec[i:]
    return []


def printed_tables(output):
    """Each table the output prints: from a "Fit balance:" line to its
    prior's row (to its last line for none)."""
    lines = output.splitlines()
    tables, i = [], 0
    while i < len(lines):
        if lines[i].startswith("Fit balance:"):
            t = [lines[i]]
            i += 1
            none = t[0].startswith("Fit balance: none (")
            while i < len(lines) and lines[i].startswith(
                    "    " if none else "  "):
                t.append(lines[i])
                i += 1
                if t[-1].startswith("  prior"):
                    break
            tables.append(t)
        else:
            i += 1
    return tables


def legend_count(output):
    return sum(1 for line in output.splitlines()
               if line.startswith("  gamma ") and "effective" in line)


def unwrap(lines, k):
    """The text of the line lines[k] and of the lines after it that
    continue it (four blanks), joined by a blank; the index after them."""
    text = lines[k]
    k += 1
    while k < len(lines) and lines[k].startswith("    "):
        text += " " + lines[k].strip()
        k += 1
    return text, k


def table_failures(table, quantities, datasets):
    """What is wrong with the lines of @p table of a fit of @p quantities in
    @p datasets datasets."""
    f = []
    if not table:
        return ["no table"]
    head, k = unwrap(table, 0)
    m = HEAD.match(head)
    if not m:
        return [f"no table header: {head}"]
    rank = int(m.group(4))
    scales, k = unwrap(table, k) if k < len(table) else ("", k)
    if not scales.startswith("  error scales: ") or \
            [c.split()[0] for c in scales[16:].split("; ")] != \
            [SCALE_KEY[q] for q in quantities]:
        f.append(f"error scales of {quantities}: {scales}")
    if len(table) <= k or table[k].split() != COLUMNS:
        f.append(f"column header: {table[k:k + 1]}")
    rows = [line.split() for line in table[k + 1:]]
    want = []
    for q in quantities:
        want.append((q, "all"))
        if datasets > 1:
            want += [(q, str(d)) for d in range(1, datasets + 1)]
    got = [(r[0], r[1]) for r in rows[:-1]]
    if got != want:
        f.append(f"rows {got}, expected {want}")
    if not rows or rows[-1][0] != "prior" or len(rows[-1]) != 3:
        f.append(f"no prior row: {table[-1:]}")
        return f
    # gamma: the rows of every dataset and the prior's sum to the rank;
    # share: they sum to 1 (to the printed digits).
    gamma = sum(float(r[-1]) for r in rows[:-1] if r[1] == "all")
    gamma += float(rows[-1][2])
    share = sum(float(r[-2]) for r in rows[:-1] if r[1] == "all")
    share += float(rows[-1][1])
    if abs(gamma - rank) > 2e-3 * max(rank, 1):
        f.append(f"gamma sums to {gamma}, the rank is {rank}")
    if abs(share - 1.0) > 2e-3:
        f.append(f"the shares sum to {share}")
    return f


def case_train(tadah, work):
    failures = block_failures(tadah, work, "config.train")
    out = run(tadah, work, "train", "-c", "config.train")
    tables = printed_tables(out)
    if len(tables) != 1:
        return failures + [f"tadah train printed {len(tables)} tables:\n"
                           f"{out}"]
    failures += table_failures(tables[0], ["energy", "force"], 2)
    rec = record_table(work / "pot_single.tadah")
    if rec != tables[0]:
        failures.append(f"the record's table {rec} is not the printed one "
                        f"{tables[0]}")
    if record_lines(work / "pot_single.tadah")[-len(rec):] != rec:
        failures.append("the table is not the end of the training record")
    if legend_count(out) != 1:
        failures.append(f"the legend is printed {legend_count(out)} times")
    elif out.splitlines()[-2:-1] != [LEGEND_END]:
        failures.append(f"the legend does not follow the table:\n{out}")
    else:
        worse = out.splitlines()[-1]
        rmse = {r[0]: r[3] for r in (line.split() for line in tables[0])
                if len(r) > 3 and r[1] == "all"}
        if WORSE not in worse or any(
                f"the {q} RMSE, {rmse.get(q)} " not in worse
                for q in ("energy", "force")):
            failures.append(f"no WARNING of a fit worse than the mean of its "
                            f"data, with the RMSEs {rmse}, follows the "
                            f"legend:\n{out}")

    quiet = run(tadah, work, "train", "-c", "config.train", "-v", "0",
                "-o", "quiet.tadah")
    if quiet.strip():
        failures.append(f"tadah train -v 0 printed:\n{quiet}")
    if record_table(work / "quiet.tadah") != rec:
        failures.append("tadah train -v 0 wrote another table into the "
                        "record")
    return failures


# The FITMODE block of a retrain of the pot_nfp.tadah of a nested fit on
# the training data, which the writer gives a configuration of today's form
# (CONFIG of the potential and its DBFILE): a block reads no setting of an
# included potential, so the block holds those that today's retrain read
# from it, as the potential holds them.
RETRAIN = """FITMODE
    DATA
        DBFILE train1.db train2.db
    ENDDATA
    STAGE1
        OBJECTIVE
            ESIGMA 2
            FORCE true
            FSIGMA 0.2
            LAMBDA 0.001
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO SVD_EVIDENCE
        ENDSOLVER
    ENDSTAGE1
ENDFITMODE
"""

# The same for the pinned fits (OALGO 1 and 3 of the potential): the FIX
# WEIGHTS line holds the pinned coefficients of the potential, the first
# one searched (fix_weights()).
RETRAIN_PINNED = {
    1: """FITMODE
    DATA
        DBFILE train1.db train2.db
    ENDDATA
    STAGE1
        FIX WEIGHTS {fix}
        OBJECTIVE
            ESIGMA 2
            FORCE true
            FSIGMA 0.2
            LAMBDA 0.001
        ENDOBJECTIVE
    ENDSTAGE1
ENDFITMODE
""",
    3: """FITMODE
    DATA
        DBFILE train1.db train2.db
    ENDDATA
    STAGE1
        FIX WEIGHTS {fix}
        OBJECTIVE
            ESIGMA 2
            FORCE true
            FSIGMA 0.2
            LAMBDA 0.001
        ENDOBJECTIVE
        SOLVER
            LIB TADAH
            ALGO SVD_EVIDENCE
        ENDSOLVER
    ENDSTAGE1
ENDFITMODE
""",
}


def fix_weights(pot):
    """The indices and the values of the line FIX WEIGHTS of the training
    record of the potential @p pot, each value in the shortest form that
    reads back as the same number, as the writer writes them. (A potential
    holds no FIXINDEX or FIXWEIGHT line, settings of its fit; before it
    held the keys of its architecture alone they were read from those
    lines.)"""
    for line in pathlib.Path(pot).read_text().splitlines():
        words = line.split()
        if words[:3] == ["#", "FIX", "WEIGHTS"] and len(words) > 4:
            return (f"{words[3]} " +
                    " ".join(repr(float(v)) for v in words[4:]))
    raise AssertionError(f"{pot} has no line FIX WEIGHTS in its record")


def retrain_table(tadah, work, pot, block=RETRAIN):
    (work / "retrain.train").write_text(f"CONFIG {pot}\n\n{block}")
    run(tadah, work, "train", "-c", "retrain.train", "-o", "retrained.tadah",
        "-v", "0")
    return record_table(work / "retrained.tadah")


def case_nfp(tadah, work):
    failures = []
    (work / "nested.train").write_text(NESTED.format(maxeval=12))
    out = run(tadah, work, "train", "-c", "nested.train")
    tables = printed_tables(out)
    if len(tables) != 1:
        return [f"the nested fit printed {len(tables)} tables:\n{out}"]
    lines = out.splitlines()
    at = lines.index(tables[0][0])
    if at == 0 or lines[at - 1] != "[stage 2] pot_nfp.tadah:":
        failures.append(f"the table does not follow '[stage 2] pot_nfp.tadah:'"
                        f":\n{out}")
    if any(line.startswith("[stage 2]") for line in lines[at:]):
        failures.append(f"the table is not printed at the end:\n{out}")
    failures += table_failures(tables[0], ["energy", "force"], 2)
    rec = record_table(work / "pot_nfp.tadah")
    if rec != tables[0]:
        failures.append(f"pot_nfp.tadah's table {rec} is not the printed "
                        f"one {tables[0]}")
    again = retrain_table(tadah, work, "pot_nfp.tadah")
    if again != rec:
        failures.append(f"a retrain of pot_nfp.tadah has the table "
                        f"{again}, pot_nfp.tadah {rec}")
    archives = sorted((work / "bests").glob("*.tadah"))
    if not archives:
        failures.append("no BDUMP archive was written")
    for a in archives:
        if record_table(a):
            failures.append(f"the BDUMP archive {a.name} has a table")
    return failures


def case_nfp_killed(tadah, work):
    (work / "nested.train").write_text(NESTED.format(maxeval=100000000))
    out = open(work / "run.out", "w")
    proc = subprocess.Popen(
        [tadah, "train", "-c", "nested.train"],
        cwd=work, stdout=out, stderr=subprocess.STDOUT,
        env=dict(os.environ, OMP_NUM_THREADS="1"))
    best = work / "pot_nfp.tadah"
    deadline = time.monotonic() + 120
    while proc.poll() is None and time.monotonic() < deadline:
        if best.exists() and "# HPO_BEST_LOSS" in best.read_text():
            break
        time.sleep(0.002)
    if proc.poll() is not None:
        out.close()
        return [f"the nested fit exited with {proc.returncode} before it was "
                f"killed:\n{(work / 'run.out').read_text()}"]
    proc.send_signal(signal.SIGKILL)
    rc = proc.wait(timeout=60)
    out.close()
    failures = []
    if rc != -signal.SIGKILL:
        failures.append(f"the nested fit was not killed by SIGKILL (status "
                        f"{rc})")
    if not best.exists():
        return failures + ["no pot_nfp.tadah after the kill"]
    rec = record_table(best)
    failures += table_failures(rec, ["energy", "force"], 2)
    again = retrain_table(tadah, work, "pot_nfp.tadah")
    if again != rec:
        failures.append(f"a retrain of the published pot_nfp.tadah has the "
                        f"table {again}, pot_nfp.tadah {rec}")
    return failures


def case_pinned(tadah, work, nfp):
    """FIX WEIGHTS pins every coefficient: the none line of tadah train, of
    pot_nfp.tadah and of a retrain of it are the same (the nested fit only
    with @p nfp, a build with TADAH_ENABLE_SOLVERS)."""
    failures = []
    for oalgo in (1, 3):
        failures += block_failures(tadah, work, f"pinned{oalgo}.train")
        out = run(tadah, work, "train", "-c", f"pinned{oalgo}.train", "-o",
                  f"pinned{oalgo}.tadah")
        printed = printed_tables(out)
        rec = record_table(work / f"pinned{oalgo}.tadah")
        if printed != [[PINNED]] or rec != [PINNED]:
            failures.append(f"tadah train (OALGO {oalgo}) printed {printed} "
                            f"and recorded {rec}, expected [{PINNED!r}]")
    if not nfp:
        return failures
    for oalgo in (1, 3):
        best = work / "pot_nfp.tadah"
        if best.exists():
            best.unlink()
        nested = f"pinned{oalgo}_nested.train"
        (work / nested).write_text(NESTED_PINNED[oalgo])
        out = run(tadah, work, "train", "-c", nested)
        rec = record_table(best)
        if rec != [PINNED]:
            failures.append(f"the nested fit (OALGO {oalgo}) recorded {rec} "
                            f"in pot_nfp.tadah, expected [{PINNED!r}]:\n"
                            f"{out}")
        printed = printed_tables(out)
        if printed != [[PINNED]]:
            failures.append(f"the nested fit (OALGO {oalgo}) printed "
                            f"{printed}")
        again = retrain_table(
            tadah, work, "pot_nfp.tadah",
            RETRAIN_PINNED[oalgo].format(fix=fix_weights(best)))
        if again != rec:
            failures.append(f"a retrain of pot_nfp.tadah (OALGO {oalgo}) "
                            f"has {again}, pot_nfp.tadah {rec}")
    return failures


def case_none(tadah, work, nfp):
    """A fit without a table: its none line, wrapped, printed without the
    legend and recorded (the nested fit only with @p nfp)."""
    failures = block_failures(tadah, work, "krr2.train")
    out = run(tadah, work, "train", "-c", "krr2.train", "-o", "krr2.tadah")
    printed = printed_tables(out)
    rec = record_table(work / "krr2.tadah")
    if len(printed) != 1 or printed[0] != rec or \
            not rec[0].startswith("Fit balance: none (MODEL M_KRR"):
        return failures + [f"tadah train printed {printed} and recorded "
                           f"{rec}"]
    if len(rec) < 2 or any(not line.startswith("    ") for line in rec[1:]) \
            or max(len(line) for line in rec) > 78:
        failures.append(f"the none line is not wrapped to 78 characters, "
                        f"with lines of four blanks after the first: {rec}")
    if legend_count(out):
        failures.append(f"tadah train printed the legend after none:\n{out}")
    if not nfp:
        return failures
    (work / "krr2_nested.train").write_text(NESTED_KRR2)
    out = run(tadah, work, "train", "-c", "krr2_nested.train")
    best = record_table(work / "pot_nfp.tadah")
    if printed_tables(out) != [best] or best != rec:
        failures.append(f"the nested fit printed {printed_tables(out)}, "
                        f"pot_nfp.tadah has {best}, tadah train {rec}")
    if legend_count(out):
        failures.append(f"the nested fit printed the legend after none:\n"
                        f"{out}")
    return failures


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--tadah", required=True)
    ap.add_argument("--case", required=True,
                    choices=("train", "nfp", "nfp_killed", "pinned",
                             "none"))
    ap.add_argument("--nfp", default="ON", choices=("ON", "OFF"))
    ap.add_argument("--keep", action="store_true")
    opts = ap.parse_args()
    if opts.case not in ("train", "pinned", "none") and opts.nfp == "OFF":
        print(f"SKIP: the case {opts.case} runs a nested fit, which needs a "
              "build with TADAH_ENABLE_SOLVERS=ON")
        return SKIP
    tadah = os.path.abspath(opts.tadah)
    work = pathlib.Path(tempfile.mkdtemp(prefix="tadah_fit_balance_"))
    try:
        write_inputs(work)
        case = {"train": case_train, "nfp": case_nfp,
                "nfp_killed": case_nfp_killed,
                "pinned": lambda t, w: case_pinned(t, w, opts.nfp == "ON"),
                "none": lambda t, w: case_none(t, w, opts.nfp == "ON"),
                }[opts.case]
        failures = case(tadah, work)
    except AssertionError as e:
        failures = [str(e)]
    finally:
        if opts.keep:
            print(f"kept {work}")
        else:
            shutil.rmtree(work, ignore_errors=True)
    for f in failures:
        print(f"FAIL: {f}")
    if failures:
        return 1
    print(f"PASS: {opts.case}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
