#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""`tadah train` on two MPI ranks (a TADAH_SOLVERS_MPI build).

Runs the built `tadah` under the MPI launcher of the MPI it links
(MPIEXEC_EXECUTABLE) in a scratch directory with the datasets of unit 1 of
the tutorial of Nested Fitting (--data) and its architecture, each rank with
its standard output and error in files of its own (rank<N>.stdout,
rank<N>.stderr: a shell started by the launcher names them by the rank that
the launcher gives it, OMPI_COMM_WORLD_RANK, PMI_RANK or PMIX_RANK), and
checks one case:

  plain      A plain fit: STRATEGY SINGLE, stage 1 on TADAH:SVD.
             Pins: on 2 ranks the launch fails (exit status 1); rank 0's
             standard error is the refusal, "ERROR: tadah train: this run is
             on 2 MPI ranks, and the solver of stage 1, TADAH:SVD, uses one.
             TADAH:ANNEAL_PT and TADAH:ANNEAL_PA use several ranks; every
             other run is started on one rank", rank 1 prints nothing, and
             no file is written. On 1 rank the same configuration fits and
             writes pot_single.tadah.
             Before the fix: on 2 ranks each rank fits and writes
             pot_single.tadah (exit status 0).
  bobyqa     A nested fit whose stage 2 runs NLOPT:LN_BOBYQA, stage 1 on
             TADAH:SVD.
             Pins: as plain, with "the solver of stage 2, NLOPT:LN_BOBYQA";
             no journal and no table is written.
             Before the fix: each rank refuses the run with the text of
             `tadah hpo` ("a run on 2 MPI ranks takes STRATEGY TYPE PLAIN
             with TADAH:ANNEAL_PT or TADAH:ANNEAL_PA only, ...") and writes
             its journal.
  anneal_pt  A nested fit whose stage 2 runs TADAH:ANNEAL_PT (REPLICAS 2,
             MAXEVAL 8), stage 1 on TADAH:SVD.
             Pins: on 2 ranks it runs (exit status 0), nothing on standard
             error; the journal of each rank (train.log.r0, .r1) ends
             "TADAH:ANNEAL_PT: MAXEVAL reached", each rank writes its
             stage2_loss.tadah.r<N>, and pot_nfp.tadah, the potential of the run,
             is written, and no best_pot.tadah.
             Before the change: the potential is best_pot.tadah.
  end_bound  The end of a nested fit on 2 ranks at VERBOSE 1: stage 2 runs
             TADAH:ANNEAL_PT (REPLICAS 4, MAXEVAL 40) on RCUT2B between
             4.85 and 4.9, where the loss falls towards 4.9, once with SEED
             7 and once with SEED 11: seeds whose pot_nfp.tadah comes from
             rank 0 (HPO_SOURCE_RANK 0) and from rank 1.
             Pins: rank 0 alone prints the end lines, the solver's
             "Stage 2: the solver stopped at MAXEVAL (TADAH:ANNEAL_PT:
             MAXEVAL reached)" first; then, for the potential of rank 0, one
             line "Stage 2: RCUT2B (1) <value> lies at its upper bound 4.9"
             for each value that the bound occupancy of train.log.r0
             flags, and for the potential of rank 1 the one line "Stage 2:
             pot_nfp.tadah holds the best evaluation of MPI rank 1, whose
             journal train.log.r1 says which fitted values lie at or
             near a bound".
             Before the fix: the run of SEED 11 printed the values at a
             bound of the best of rank 0, which has none, and no line of
             the potential of rank 1, whose RCUT2B lies at its upper bound.
             Each run, whose two ranks evaluate, writes pot_nfp.tadah, the
             potential of each rank, pot_nfp.tadah.r0 and pot_nfp.tadah.r1,
             and no best_pot.tadah. Before the change: the potentials were
             best_pot.tadah, best_pot.tadah.r0 and best_pot.tadah.r1.
  without_block
             A configuration without a FITMODE block (the architecture and a
             DBFILE line), on 2 ranks at VERBOSE 2: once with -v 2 and once
             with a VERBOSE 2 line and no -v.
             Pins: the launch fails (exit status 1); rank 0's standard
             output is the configuration with the block, without a line of
             the log, and its standard error the refusal, "ERROR: tadah
             train: config.train has no FITMODE block, ..."; rank 1 prints
             nothing. The standard output of the launch, saved as a file,
             passes `tadah train --dry-run` on 1 rank.
             Before the fix: rank 1 logged "INFO: Running tadah train" on
             standard output, and the saved file was refused at that line.

  empty      A plain fit on 1 rank whose DATA block has the line EFILTER 0 1,
             which drops every structure of its dataset (whose energies are
             below 0 eV/atom).
             Pins: the run is refused before the fit (exit status 1); rank
             0's standard error is the refusal alone, "ERROR: tadah train:
             the training data hold no structure after loading and
             filtering: of the <n> structures of
             ../data/ta_eos_train.tadahdb, EFILTER 0 1 on line 5 of
             config.train drops <n>", and no file is written.
             Before the fix: the run fits and writes pot_single.tadah, whose
             linear parameters are all zero (exit status 0).

Exit status 0 when the case passes, 1 when it fails, 77 (Skipped) when the
build has no `tadah` executable or the launcher gives no rank number.
TADAH_PC_ISOLATION is removed from the runs' environment: a run with it set
is refused, as it is retired.
"""
import argparse
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys

SKIP = 77

ARCH = """INIT2B     true
TYPE2B     D2_Blip5 9 9 Ta Ta
RCTYPE2B   Cut_PT
RCUT2B     5.3
CGRID2B    LIN 9 2.0 4.0
SGRID2B    LIN 9 1.5 1.5
MODEL      M_BLR BF_Linear
"""

PLAIN = ("CONFIG  ta.arch\n" + "FITMODE\n" + "    DATA\n" +
         "        DBFILE  ../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n" +
         "ENDFITMODE\n")


def nested(solver, fit="        FIT  RCUT2B (1) 4.0 6.5\n", run=""):
    """The nested fit of unit 1 whose SOLVER block of stage 2 holds the
    lines @p solver, with the FIT line @p fit and the run settings @p run
    directly in FITMODE, joined from parts as the configurations of the
    tests of tadah train are."""
    return ("CONFIG  ta.arch\n" + "FITMODE\n" + "    STRATEGY  NFP\n" + run +
            "    DATA\n" + "        ID      train\n" +
            "        DBFILE  ../data/ta_eos_train.tadahdb\n" +
            "    ENDDATA\n" + "    DATA\n" + "        ID      val\n" +
            "        DBFILE  ../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n" +
            "    STAGE1\n" + "        TRAINING  train\n" + "    ENDSTAGE1\n" +
            "    STAGE2\n" + "        VALIDATION  val\n" + fit +
            "        OBJECTIVE\n" +
            "            PC_ERMSE  0 1\n" + "        ENDOBJECTIVE\n" +
            "        SOLVER\n" + solver + "        ENDSOLVER\n" +
            "    ENDSTAGE2\n" + "ENDFITMODE\n")


BOBYQA = ("            LIB  NLOPT\n" + "            ALGO  LN_BOBYQA\n" +
          "            MAXEVAL  4\n")

ANNEAL_PT = ("            LIB  TADAH\n" + "            ALGO  ANNEAL_PT\n" +
             "            SEED  7\n" + "            MAXEVAL  8\n" +
             "            PARAM  REPLICAS 2\n")


def at_bound(seed):
    """The search of case end_bound with SEED @p seed."""
    return ("            LIB  TADAH\n" + "            ALGO  ANNEAL_PT\n" +
            f"            SEED  {seed}\n" + "            MAXEVAL  40\n" +
            "            PARAM  CORANA ON\n" + "            PARAM  NS 2\n" +
            "            PARAM  REPLICAS 4\n" +
            "            PARAM  T_HOT 1.0\n" +
            "            PARAM  T_COLD 0.01\n")


def refusal(stage, solver):
    return ("ERROR: tadah train: this run is on 2 MPI ranks, and the solver "
            f"of stage {stage}, {solver}, uses one. TADAH:ANNEAL_PT and "
            "TADAH:ANNEAL_PA use several ranks; every other run is started "
            "on one rank\n")


# The shell that the launcher starts for each rank: it runs the command of
# its arguments with its output in files named by the rank.
RANK_SHELL = ('r=${OMPI_COMM_WORLD_RANK:-${PMI_RANK:-${PMIX_RANK:-x}}}; '
              'exec "$0" "$@" >"rank$r.stdout" 2>"rank$r.stderr"')


class Failure(Exception):
    pass


class Skip(Exception):
    pass


def check(cond, what):
    if not cond:
        raise Failure(what)


class Runner:
    def __init__(self, args):
        self.mpiexec = args.mpiexec
        self.np_flag = args.numproc_flag
        self.preflags = shlex.split(args.preflags or "")
        self.postflags = shlex.split(args.postflags or "")
        self.tadah = args.tadah
        self.root = pathlib.Path(args.workdir).resolve() / args.case
        if self.root.exists():
            shutil.rmtree(self.root)
        (self.root / "data").mkdir(parents=True)
        data = pathlib.Path(args.data).resolve()
        for f in ("ta_eos_train.tadahdb", "ta_eos_val.tadahdb"):
            shutil.copy(data / f, self.root / "data" / f)
        self.env = dict(os.environ)
        self.env.pop("TADAH_PC_ISOLATION", None)
        self.env["OMP_NUM_THREADS"] = "1"

    def run(self, name, nranks, config, verbose="0", arch=ARCH,
            options=()):
        """Runs `tadah train -c config.train -v <verbose>` (without -v when
        @p verbose is None), with the options @p options after them, on
        @p nranks ranks in <root>/<name>_n<nranks>, with ta.arch the
        architecture @p arch; returns the run directory, the completed
        process and the standard output and error of each rank."""
        d = self.root / f"{name}_n{nranks}"
        d.mkdir()
        (d / "ta.arch").write_text(arch)
        (d / "config.train").write_text(config)
        verbosity = [] if verbose is None else ["-v", verbose]
        cmd = ([self.mpiexec, self.np_flag, str(nranks)] + self.preflags +
               ["sh", "-c", RANK_SHELL, self.tadah] + self.postflags +
               ["train", "-c", "config.train"] + verbosity + list(options))
        p = subprocess.run(cmd, cwd=d, env=self.env, capture_output=True,
                           text=True, timeout=240)
        (d / "run.stdout").write_text(p.stdout)
        (d / "run.stderr").write_text(p.stderr)
        print(f"[{name} n={nranks}] exit {p.returncode}: {shlex.join(cmd)}")
        if (d / "rankx.stderr").exists():
            raise Skip("the launcher gives the ranks no OMPI_COMM_WORLD_RANK, "
                       "PMI_RANK or PMIX_RANK")
        out = []
        for r in range(nranks):
            files = [d / f"rank{r}.stdout", d / f"rank{r}.stderr"]
            check(all(f.exists() for f in files),
                  f"{d.name}: rank {r} wrote no rank{r}.stdout, "
                  f"rank{r}.stderr")
            out.append(tuple(f.read_text() for f in files))
        return d, p, out


def written(d):
    """The files of the run directory @p d that the run wrote."""
    given = {"ta.arch", "config.train", "run.stdout", "run.stderr"}
    return sorted(f.name for f in d.iterdir()
                  if f.name not in given and not f.name.startswith("rank"))


def check_refused(d, p, out, message):
    check(p.returncode == 1,
          f"{d.name}: exit status {p.returncode}, expected 1 (refused)")
    check(out[0] == ("", message),
          f"{d.name}: rank 0 printed {out[0]!r}, expected only the refusal "
          f"{message!r} on standard error")
    check(out[1] == ("", ""),
          f"{d.name}: rank 1 printed {out[1]!r}, expected nothing")
    check(not written(d), f"{d.name}: the run wrote {written(d)}")


def case_plain(r):
    d, p, out = r.run("plain", 2, PLAIN)
    check_refused(d, p, out, refusal(1, "TADAH:SVD"))
    d, p, out = r.run("plain", 1, PLAIN)
    check(p.returncode == 0, f"{d.name}: exit status {p.returncode}, "
          f"expected 0: {out[0][1]}")
    check(written(d) == ["pot_single.tadah"],
          f"{d.name}: the run wrote {written(d)}, not pot_single.tadah")


def case_bobyqa(r):
    d, p, out = r.run("bobyqa", 2, nested(BOBYQA))
    check_refused(d, p, out, refusal(2, "NLOPT:LN_BOBYQA"))


def case_anneal_pt(r):
    d, p, out = r.run("anneal_pt", 2, nested(ANNEAL_PT))
    check(p.returncode == 0,
          f"{d.name}: exit status {p.returncode}, expected 0: "
          f"{out[0][1]}{out[1][1]}")
    for rank in (0, 1):
        check(out[rank][1] == "",
              f"{d.name}: rank {rank} printed on standard error: "
              f"{out[rank][1]!r}")
        journal = d / f"train.log.r{rank}"
        check(journal.exists(), f"{d.name}: {journal.name} is missing")
        check("TADAH:ANNEAL_PT: MAXEVAL reached" in journal.read_text(),
              f"{d.name}: {journal.name} does not end 'TADAH:ANNEAL_PT: "
              "MAXEVAL reached'")
        check((d / f"stage2_loss.tadah.r{rank}").exists(),
              f"{d.name}: stage2_loss.tadah.r{rank} is missing")
    check((d / "pot_nfp.tadah").exists(),
          f"{d.name}: pot_nfp.tadah is missing")
    check(not (d / "best_pot.tadah").exists(),
          f"{d.name}: best_pot.tadah is written")


def flagged_at_upper(journal):
    """The rows of the bound occupancy of the final best of @p journal that
    flag a value at its upper bound (HI): (key, value, bound) of each, the
    value and the bound as the table gives them."""
    rows, in_table = [], False
    for line in journal.read_text().splitlines():
        if line.startswith("  Bound occupancy of the final best"):
            in_table = True
        elif in_table and line.startswith("    ") and " HI " in line:
            f = line.split()
            rows.append((f[0], float(f[2]), float(f[3])))
        elif in_table and not line.startswith("    "):
            in_table = False
    return rows


END_LINE = re.compile(
    r"Stage 2: (\S+) \(1\) (\S+) lies (at|near) its upper bound (\S+)"
    r"(?: \((less than 0\.01|\S+) % of the width of its bounds away\))?")


def check_bound_line(name, line, row, lo, hi):
    """The end line @p line of the value that the journal row @p row flags
    at its upper bound @p hi (the lower one is @p lo), in the form of
    bound_line: "at" for a value within 1e-9 of the bound, otherwise
    "near" with its distance as a share of the width of the bounds."""
    key, tvalue, tbound = row
    m = END_LINE.fullmatch(line)
    check(m is not None, f"{name}: the end line {line!r} is neither "
          "'lies at its upper bound B' nor 'lies near its upper bound B "
          "(S % of the width of its bounds away)'")
    key_end, value, form, bound, share = m.groups()
    value, bound = float(value), float(bound)
    check(key_end == key, f"{name}: the end line {line!r} names {key_end}, "
          f"the journal row names {key}")
    check(bound == hi and abs(tbound - hi) < 1e-3,
          f"{name}: the end line {line!r} gives the bound {bound}, "
          f"expected {hi}, the journal row {tbound}")
    check(abs(value - tvalue) < 1e-3,
          f"{name}: the end line {line!r} gives the value {value}, the "
          f"journal row {tvalue}")
    gap = hi - value
    if gap < 1e-9:
        check(form == "at" and share is None,
              f"{name}: the end line {line!r} lies on the bound but is not "
              "of the form 'lies at its upper bound B'")
        return
    check(form == "near" and share is not None,
          f"{name}: the end line {line!r} is {gap:.3g} from the bound but "
          "is not of the form 'lies near its upper bound B (S % of the "
          "width of its bounds away)'")
    expected = 100.0 * gap / (hi - lo)
    if share == "less than 0.01":
        check(expected < 0.02, f"{name}: the end line {line!r} says less "
              f"than 0.01 %, the value is {expected:.3g} % away")
    else:
        digits = len(share.partition(".")[2])
        check(abs(float(share) - expected) <= 0.5 * 10 ** -digits + 0.011,
              f"{name}: the end line {line!r} gives the share {share} %, "
              f"the value is {expected:.3g} % of the width away")


def case_empty(r):
    config = PLAIN.replace("    ENDDATA\n",
                           "        EFILTER  0 1\n    ENDDATA\n")
    d, p, out = r.run("empty", 1, config)
    check(p.returncode == 1,
          f"{d.name}: exit status {p.returncode}, expected 1 (refused)")
    refused = re.fullmatch(
        r"ERROR: tadah train: the training data hold no structure after "
        r"loading and filtering: of the (\d+) structures of "
        r"\.\./data/ta_eos_train\.tadahdb, EFILTER 0 1 on line 5 of "
        r"config\.train drops \1\n", out[0][1])
    check(out[0][0] == "" and refused is not None,
          f"{d.name}: rank 0 printed {out[0]!r}, expected only the refusal "
          "of the training data on standard error")
    check(not written(d), f"{d.name}: the run wrote {written(d)}")


def case_end_bound(r):
    sources = set()
    for seed in (7, 11):
        d, p, out = r.run(f"end_bound_seed{seed}", 2,
                          nested(at_bound(seed),
                                 "        FIT  RCUT2B (1) 4.85 4.9\n",
                                 "    WORKERS   2\n"),
                          verbose="1",
                          arch=ARCH.replace("RCUT2B     5.3",
                                            "RCUT2B     4.89"))
        check(p.returncode == 0,
              f"{d.name}: exit status {p.returncode}, expected 0: "
              f"{out[0][1]}{out[1][1]}")
        for f in ("pot_nfp.tadah", "pot_nfp.tadah.r0", "pot_nfp.tadah.r1"):
            check((d / f).exists(), f"{d.name}: {f} is missing")
        check(not (d / "best_pot.tadah").exists(),
              f"{d.name}: best_pot.tadah is written")
        key = [l for l in (d / "pot_nfp.tadah").read_text().splitlines()
               if l.startswith("# HPO_SOURCE_RANK ")]
        check(len(key) == 1, f"{d.name}: pot_nfp.tadah has no "
              "HPO_SOURCE_RANK line")
        source = int(key[0].split()[-1])
        sources.add(source)
        end = [l for l in out[0][0].splitlines() if l.startswith("Stage 2: ")]
        check(not [l for l in out[1][0].splitlines()
                   if l.startswith("Stage 2: ")],
              f"{d.name}: rank 1 printed end lines: {out[1][0]!r}")
        check(end[:1] == ["Stage 2: the solver stopped at MAXEVAL "
                          "(TADAH:ANNEAL_PT: MAXEVAL reached)"],
              f"{d.name}: rank 0's end lines {end} do not start with the "
              "solver's")
        if source == 0:
            flagged = flagged_at_upper(d / "train.log.r0")
            check(flagged, f"{d.name}: train.log.r0 flags no value of "
                  "the potential of rank 0 at a bound")
            check(len(end) == 1 + len(flagged) and all(
                row[0] == "RCUT2B" for row in flagged),
                  f"{d.name}: the end lines {end} are not those of the "
                  f"values that train.log.r0 flags, {flagged}")
            for row, l in zip(flagged, end[1:]):
                check_bound_line(d.name, l, row, 4.85, 4.9)
        else:
            check(end[1:] == [
                f"Stage 2: pot_nfp.tadah holds the best evaluation of MPI "
                f"rank {source}, whose journal train.log.r{source} says "
                "which fitted values lie at or near a bound"],
                  f"{d.name}: the end lines {end} do not name the journal "
                  f"of rank {source}, which published pot_nfp.tadah")
    check(sources == {0, 1},
          f"end_bound: pot_nfp.tadah came from ranks {sorted(sources)} "
          "with SEED 7 and 11, not from rank 0 and from rank 1")


def case_without_block(r):
    config = ARCH + "DBFILE  ../data/ta_eos_train.tadahdb\n"
    for name, text, verbose in (
            ("without_block_v2", config, "2"),
            ("without_block_line", "VERBOSE 2\n" + config, None)):
        d, p, out = r.run(name, 2, text, verbose=verbose)
        check(p.returncode == 1,
              f"{d.name}: exit status {p.returncode}, expected 1 (refused)")
        check(out[1] == ("", ""),
              f"{d.name}: rank 1 printed {out[1]!r}, expected nothing")
        check(out[0][1].startswith("ERROR: tadah train: config.train has "
                                   "no FITMODE block"),
              f"{d.name}: rank 0's standard error {out[0][1]!r} is not the "
              "refusal of a configuration without a FITMODE block")
        check("INFO:" not in out[0][0] and "\nFITMODE\n" in out[0][0],
              f"{d.name}: rank 0's standard output {out[0][0]!r} is not the "
              "configuration with the block alone")
        check(not written(d), f"{d.name}: the run wrote {written(d)}")
        # The standard output of the launch: that of each rank.
        saved = out[0][0] + out[1][0]
        d, p, dry = r.run(name + "_saved", 1, saved, options=["--dry-run"])
        check(p.returncode == 0,
              f"{d.name}: the standard output of {name}, saved as a file, "
              f"is refused by --dry-run (exit status {p.returncode}): "
              f"{dry[0][1]}")


CASES = {
    "plain": case_plain,
    "bobyqa": case_bobyqa,
    "anneal_pt": case_anneal_pt,
    "end_bound": case_end_bound,
    "empty": case_empty,
    "without_block": case_without_block,
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--case", required=True, choices=sorted(CASES))
    ap.add_argument("--mpiexec", required=True)
    ap.add_argument("--numproc-flag", default="-n")
    ap.add_argument("--preflags", default="")
    ap.add_argument("--postflags", default="")
    ap.add_argument("--tadah", default="")
    ap.add_argument("--data", required=True,
                    help="the datasets of the tutorial of Nested Fitting")
    ap.add_argument("--workdir", required=True)
    args = ap.parse_args()
    if not args.tadah:
        print("TADAH-SKIP: this build has no tadah executable")
        return SKIP
    try:
        CASES[args.case](Runner(args))
    except Skip as e:
        print(f"TADAH-SKIP: {e}")
        return SKIP
    except (Failure, subprocess.TimeoutExpired) as e:
        print(f"FAILED ({args.case}): {e}", file=sys.stderr)
        return 1
    print(f"PASSED ({args.case})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
