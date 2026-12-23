#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Multi-rank nested fits of `tadah train` end to end (a TADAH_SOLVERS_MPI
build).

Runs the built `tadah` under the MPI launcher of the MPI it links
(MPIEXEC_EXECUTABLE), on 1 and on 2 ranks, in a scratch copy of the Ta
test set's common/ and of its DM_REAM seed, ta2_refit_seed.tadah, with the
seed in the current format, ta2_refit_seed.upgraded.tadah (HPO's
tests/data/ta, --data), and checks one case:

  restart_refusal   ANNEAL_PT with an active RESTART block.
                    Pins: on 2 ranks the nested fit of its target file of
                    today (RESTART_TODAY, -c of the seed), as `tadah hpo`
                    ran it (--nested, the command being retired), fails on every
                    rank before any evaluation (exit status 1; "a run on 2
                    MPI ranks takes no RESTART block (AFTER_STAGNATION 4,
                    MAX 1): ..." on stderr and on an "ERROR     * startup:
                    line 20 of config.hpo:" line of
                    train.log.r0 and train.log.r1; no stage2_loss.tadah.r*);
                    on 1 rank `tadah train` on the nested fit of the same
                    search runs (status 0, stage2_loss.tadah written). `tadah
                    train` refuses the search on several ranks before it
                    starts (train_ranks_mpi.py pins that refusal).
                    Before the fix: passes as well (a pin of the refusal,
                    tested at spec level only so far).
  gradient_refusal  The finite-difference counters: the finite differences
                    run only in gradient-based searches, which a multi-rank
                    launch refuses, so no multi-rank run can count them.
                    Pins: the nested fit of target_files/dlib_bfgs.hpo, as
                    `tadah hpo` ran it (--nested), (DLIB
                    BFGS, numerical gradients; its ENDOPTIMIZER is on line
                    14) on 2 ranks fails on every rank before any
                    evaluation ("a run on 2 MPI ranks takes STRATEGY TYPE
                    PLAIN with TADAH:ANNEAL_PT or TADAH:ANNEAL_PA only, and
                    the block has STRATEGY TYPE PLAIN with DLIB:BFGS"); on
                    1 rank of the MPI build `tadah train` on its nested fit
                    (BFGS) runs and its DIAGNOSTICS count one-sided
                    differences ("One-sided differences : N", N > 0).
                    Before the fix: passes as well (a pin).
  eamfast           The LAMMPS fast kernels on several ranks: the
                    D2_Knot5 + DM_REAM seed (EAMFAST is on by default) under
                    ANNEAL_PT (SEED 77), PC_LAMMPS with -log lmp.log and the
                    Ecoh target 8.15, not the seed's 8.10: the seed scores
                    about 2.0 and the search finds better potentials (at the
                    seed's own target nothing beats its 3e-8, and the global
                    best was always rank 0's first evaluation, the seed).
                    Pins: on 1 and 2 ranks every rank's journal ends
                    "TADAH:ANNEAL_PT: MAXEVAL reached"; every evaluation
                    instance's LAMMPS log (lmp.log.t<slot>, on 2 ranks
                    lmp.log.r<rank>.t<slot>, both ranks) states "Tadah!
                    EAM-collapse fast path ON" and none "collapse fast path
                    unavailable"; the evaluated set -- (slot, parameters,
                    loss) of every row of stage2_params.tadah and stage2_loss.tadah, the
                    2 ranks' rows together -- is the 1-rank run's; the
                    1-rank run's best (pot_nfp.tadah) is below the seed's
                    loss (stage2_loss.tadah, ITERATION 1) and was found in slot 3
                    or 4, which rank 1 holds on 2 ranks (REPLICAS 4: rank 0
                    holds slots 1-2); the 2-rank global pot_nfp.tadah comes
                    from rank 1 (HPO_SOURCE_RANK 1) and that slot, with the
                    same HPO_BEST_LOSS and the same key lines as the 1-rank
                    run's; the log of the instance tadah creates at
                    startup to read the script's variables is lmp.log on 1
                    rank and lmp.log.r0 / lmp.log.r1 on 2 ranks, with no
                    lmp.log.
                    Before the fix: on 2 ranks both ranks' startup instances
                    wrote the one file lmp.log (no lmp.log.r0, lmp.log.r1);
                    the rest passes as well (a pin). The best checks fail
                    when rank 1's best does not reach pot_nfp.tadah (a
                    tadah in which only rank 0 publishes it: "the 2-rank
                    global pot_nfp.tadah comes from rank 0, slot 1, not
                    from rank 1, slot 4", here and in rhogates), which the
                    checks at the seed's own target passed.
  rhogates          The RHOFORM density gates and the density report on
                    several ranks: the seed with OPTIM boxes on CEMBFUNC 1
                    and 4 and AMPGRIDMB 5 and 7 and the Ecoh target 8.15,
                    once with RHOGATE (SEED 29) and once with RHOBARGATE
                    (SEED 41): seeds whose global best is found in slot 3,
                    on rank 1 of 2.
                    Pins: the 2 ranks' "of which rejected by RHOGATE" /
                    "of which rejected by RHOBARGATE" counts add up to
                    the 1-rank run's, which is > 0; every journal's POTENTIAL
                    SETUP density rows ("Density form", "Density rho(r), -c
                    pot", "Density rhobar, -c pot") are the 1-rank run's; the
                    global best is a search evaluation of rank 1, as in
                    eamfast; rank 1's journal has the lowest "Best total
                    loss" of the 2, and its RESULT density rows ("Density
                    rho(r) : best (eval N)", "Density rhobar : best ...")
                    are the 1-rank RESULT's but for the rank-local
                    evaluation number, and describe another potential than
                    the -c one (their values differ from the POTENTIAL SETUP
                    rows'); the evaluated set is the 1-rank run's.
                    Before the fix: passes as well (a pin). With the seed's
                    own target the global best was rank 0's seed, so these
                    checks held for any 2-rank run in which rank 0
                    evaluated it and never read rank 1's report.

  output_refusal    A startup check that one rank fails alone: the files a
                    run writes into the working directory carry the rank
                    suffix on several ranks, so rank 1 can be refused what
                    rank 0 is not. On 2 ranks, with stage2_loss.tadah.r1, and then
                    pot_nfp.tadah.r1.lock, made read-only before the
                    launch (the eamfast configuration).
                    Pins: the launch fails on every rank, with exit status
                    1, within 20 s (the exit handshake waits 30 s for a
                    rank that is blocked, then aborts the job); its output
                    has rank 1's refusal ("'stage2_loss.tadah.r1' in the working
                    directory '<dir>' cannot be opened: Permission denied
                    (tadah train rewrites it)", "'pot_nfp.tadah.r1.lock' ...
                    cannot be opened: Permission denied (tadah train opens
                    it to lock pot_nfp.tadah.r1)") and rank
                    0's ("the check of the output files failed on another
                    MPI rank"), and no "aborting the job"; no journal
                    (train.log.r0, train.log.r1) and no result file of
                    rank 0 is written, and the read-only file is as it was.
                    Skipped as root, whose writes no permission stops.
                    Before the change: rank 1 stopped alone, rank 0 loaded
                    its data and waited in a collective until the exit
                    handshake aborted the job (with the ranks' agreement
                    replaced by the local flag the case fails).

Exit status 0 when the case passes, 1 when it fails, 77 (Skipped) when the
build has no `tadah` executable or the case cannot run. TADAH_PC_ISOLATION is removed from the
runs' environment: a run with it set is refused, as it is retired.
"""
import argparse
import collections
import os
import pathlib
import re
import shlex
import shutil
import subprocess
import sys
import time

SKIP = 77

# The nested fits of the cases, each one configuration with a FITMODE block,
# as the writer of a configuration writes the seed's search of today (the
# seed given with -c, a target file of TADAH:ANNEAL_PT with THREADS 2 and
# OUTPUT 1, BOUTPUT 1): the seed included with CONFIG, in the current format
# as tadah upgrade writes it (the writer names that file), whose weights
# stage 1 holds, and a STAGE2 of FIT lines, an OBJECTIVE and a SOLVER block.
SEED_HEAD = """CONFIG ../ta2_refit_seed.upgraded.tadah

FITMODE
    STRATEGY NFP
    WORKERS 2
    OUTPUT 1
    BOUTPUT 1
    STAGE1
        TRAINING NONE
        FIX WEIGHTS (1-28) -0.01486990297341713 -0.05126776285857704 -35.151894928468536 3.6758615185015473 0.19552523231341945 16255.661563624068 -23.239094613339454 32.680223642362336 -0.5949019744686157 -0.33406296093117405 1.8752799056304812 0.1434852144462412 -16414.247751883515 -0.1266597980058716 -70.42860438858224 6.597165459818246 370.7719719164337 -206.04292750475938 -64484.85866563534 138.04857086188116 286679.98300036276 23.89170930063044 -122.8816281265912 54498.34591488166 234.21238743720826 -969.0553642090952 38.16068650712686 -277105.8022336977
        SOLVER
            LIB TADAH
            ALGO QR
        ENDSOLVER
    ENDSTAGE1
    STAGE2
"""

PT_SOLVER = """        SOLVER
            LIB TADAH
            ALGO ANNEAL_PT
            SEED {seed}
            MAXEVAL 40
            PARAM CORANA ON
            PARAM NS 2
            PARAM REPLICAS 4
            PARAM T_HOT 1.0
            PARAM T_COLD 0.01
{restart}        ENDSOLVER
"""

RESTART = """            RESTART
                AFTER_STAGNATION 4
                MAX 1
                METHOD   RANDOM 1
            ENDRESTART
"""

# The seed's own Ecoh line (its target 8.10).
ECOH_SEED = ("PC_LAMMPS --script ../common/lammps/Ecoh.in --hotvar hot_a0 2.5 "
             "4.5 3.304 --varloss Ecoh 8.10 800 -log lmp.log -screen none")

# The searches' Ecoh line: the seed potential has Ecoh 8.10 (loss 2.8e-8 at
# the target 8.10, about 2.0 at 8.15), so at 8.15 the search improves on it.
ECOH_SEARCH = ("PC_LAMMPS --script ../common/lammps/Ecoh.in --hotvar hot_a0 "
               "2.5 4.5 3.304 --varloss Ecoh 8.15 800 -log lmp.log "
               "-screen none")


def seed_nested(seed, fits, ecoh, gate="", restart=""):
    """The nested fit of the seed: STAGE2 fits the boxes @p fits (lines
    "KEY (i) low high") against the PC_LAMMPS line @p ecoh and the density
    gate line @p gate, by TADAH:ANNEAL_PT of SEED @p seed (with the RESTART
    block @p restart)."""
    out = SEED_HEAD
    for f in fits:
        out += f"        FIT   {f}\n"
    out += ("        OBJECTIVE\n"
            "            LOSS L2\n"
            "            FAILSCORE 1e16\n"
            f"            {ecoh}\n")
    if gate:
        out += f"            {gate}\n"
    out += "        ENDOBJECTIVE\n"
    out += PT_SOLVER.format(seed=seed, restart=restart)
    return out + "    ENDSTAGE2\nENDFITMODE\n"


# The target file of today of the restart case, which `tadah hpo` runs on
# 2 ranks with -c of the seed: tadah hpo refuses it on several ranks with
# its own refusal, which no other end-to-end test pins (`tadah train`
# refuses such a run before it starts: train_ranks_mpi.py).
RESTART_TODAY = """OPTIMIZER
  STRATEGY
    TYPE PLAIN
    LIB TADAH
    ALGO ANNEAL_PT
    THREADS 2
    SEED 77
    MAXEVAL 40
    PARAM CORANA ON
    PARAM NS 2
    PARAM REPLICAS 4
    PARAM T_HOT 1.0
    PARAM T_COLD 0.01
    RESTART
      AFTER_STAGNATION 4
      MAX 1
      STRATEGY RANDOM 1
    ENDRESTART
  ENDSTRATEGY
ENDOPTIMIZER

LOSS L2
FAILSCORE 1e16
PC_LAMMPS --script ../common/lammps/Ecoh.in --hotvar hot_a0 2.5 4.5 3.304 --varloss Ecoh 8.10 800 -log lmp.log -screen none

OPTIM CEMBFUNC (1) -2.19 -2.15

OUTPUT 1
BOUTPUT 1
"""

# The nested fit of target_files/dlib_bfgs.hpo with the training
# configuration of common/, as the writer writes it; its validation data are
# a copy of the training dataset elastic.tadahdb (Runner), as a nest reads
# each file in one role.
BFGS = """# Ta model configuration shared by the HPO tests (tests/data/ta).
#
# A small descriptor of C^3 forms on Ta: quintic pair blips (D2_Blip5)
# and an EAM-form many-body term of a Gaussian density and Gaussian
# embedding functions (DM_REAM, basis 1), each under Cut_Poly7. The
# datasets are in data/; data/README.md gives their provenance.
#
# The fit is small so that a test run finishes in seconds.

INIT2B true
MODEL M_BLR BF_Linear
TYPE2B D2_Blip5 7 7 Ta Ta
RCTYPE2B Cut_Poly7
SGRID2B  1.5 1.55 1.6 1.65 1.7 1.75 1.8
CGRID2B  LIN 7 0.1 3.0
RCUT2B 5.6

INITMB true
TYPEMB DM_REAM 1 1 1 1 7 7 0 0 Ta Ta
RHOFORM NONNEG
RCTYPEMB Cut_Poly7
RCUTMB 5.6
SGRIDMB     0.2
CGRIDMB     0.0
AMPGRIDMB   1.0
SEMBFUNC  1 1 1 1 1 1 1
CEMBFUNC  1 2 3 4 5 6 7

WATOM 1.0
BIAS false

FITMODE
    STRATEGY NFP
    OUTPUT 1
    BOUTPUT 1
    DATA
        ID train
        DBFILE ../common/data/elastic.tadahdb
        DBFILE ../common/data/eos_bcc.tadahdb
    ENDDATA
    DATA
        ID val
        DBFILE ../common/data/elastic_val.tadahdb
    ENDDATA
    STAGE1
        TRAINING train
        SOLVER
            LIB TADAH
            ALGO SVD
            RANK_TOL 1e-13
        ENDSOLVER
    ENDSTAGE1
    STAGE2
        VALIDATION val
        # DLIB:BFGS over one search parameter (RCUT2B), started at the value of
        # ../common/config.tadah, with a validation energy term (PC_ERMSE); no
        # PC_LAMMPS line, which refuses a gradient-based optimiser.
        # The MPI end-to-end test (tests/mpi/solvers_mpi_e2e.py, gradient_refusal)
        # runs this file and expects its ENDOPTIMIZER on line 14.
        FIT   RCUT2B (1) 4.0 6.0
        OBJECTIVE
            LOSS L2
            FAILSCORE 1e16
            PC_ERMSE 0 0.0001
        ENDOBJECTIVE
        SOLVER
            LIB DLIB
            ALGO BFGS
            MAXEVAL 30
        ENDSOLVER
    ENDSTAGE2
ENDFITMODE
"""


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
        self.nested = args.nested
        self.data = pathlib.Path(args.data).resolve()
        self.root = pathlib.Path(args.workdir).resolve() / args.case
        if self.root.exists():
            shutil.rmtree(self.root)
        self.root.mkdir(parents=True)
        shutil.copytree(self.data / "common", self.root / "common")
        # The validation data of BFGS: a copy of a training dataset, and
        # the validation configuration of today that names it.
        shutil.copy(self.root / "common" / "data" / "elastic.tadahdb",
                    self.root / "common" / "data" / "elastic_val.tadahdb")
        (self.root / "common" / "config_copy.val").write_text(
            "DBFILE ../common/data/elastic_val.tadahdb\n")
        for seed in ("ta2_refit_seed.tadah", "ta2_refit_seed.upgraded.tadah"):
            shutil.copy(self.data / seed, self.root / seed)
        self.env = dict(os.environ)
        self.env.pop("TADAH_PC_ISOLATION", None)
        self.env["OMP_NUM_THREADS"] = "1"

    def run(self, name, nranks, config, prepare=None):
        """Run `tadah train` on the nested fit @p config, written as
        nested.train, in <root>/<name>_n<nranks>; returns the run directory
        and the completed process. @p prepare, when given, is called with
        the run directory before the launch."""
        d = self.root / f"{name}_n{nranks}"
        d.mkdir()
        (d / "nested.train").write_text(config)
        if prepare:
            prepare(d)
        cmd = ([self.mpiexec, self.np_flag, str(nranks)] + self.preflags +
               [self.tadah] + self.postflags +
               ["train", "-c", "nested.train"])
        p = subprocess.run(cmd, cwd=d, env=self.env, capture_output=True,
                           text=True, timeout=240)
        (d / "run.stdout").write_text(p.stdout)
        (d / "run.stderr").write_text(p.stderr)
        print(f"[{name} n={nranks}] exit {p.returncode}: {' '.join(cmd)}")
        return d, p

    def run_today(self, name, nranks, target, tadah_args):
        """Run the nested fit of the target file of today @p target,
        written as config.hpo, with the options @p tadah_args of `tadah
        hpo`, as `tadah hpo` ran it and without the command, which is
        retired: the program of the test tree --nested
        (tadah_nested_three_files), in <root>/<name>_solvers_n<nranks>; returns
        the run directory and the completed process."""
        d = self.root / f"{name}_solvers_n{nranks}"
        d.mkdir()
        (d / "config.hpo").write_text(target)
        if not self.nested:
            raise Skip("this build has no tadah_nested_three_files")
        cmd = ([self.mpiexec, self.np_flag, str(nranks)] + self.preflags +
               [self.nested] + self.postflags +
               ["--hpotarget", "config.hpo"] + tadah_args)
        p = subprocess.run(cmd, cwd=d, env=self.env, capture_output=True,
                           text=True, timeout=240)
        (d / "run.stdout").write_text(p.stdout)
        (d / "run.stderr").write_text(p.stderr)
        print(f"[{name} n={nranks}] exit {p.returncode}: {' '.join(cmd)}")
        return d, p


def journals(d, nranks):
    if nranks == 1:
        return [d / "train.log"]
    return [d / f"train.log.r{r}" for r in range(nranks)]


def suffixes(nranks):
    return [""] if nranks == 1 else [f".r{r}" for r in range(nranks)]


def journal_status(text):
    m = re.search(r"Solver status\s*: (.*)", text)
    return m.group(1).strip() if m else ""


def table(path):
    rows = {}
    for line in path.read_text().splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        tok = line.split()
        rows[tok[0]] = tok[1:]
    return rows


def evaluated_set(d, nranks):
    """(slot and parameters, total loss) of every evaluation, as a
    multiset; the ranks' rows together."""
    out = collections.Counter()
    for s in suffixes(nranks):
        params = table(d / f"stage2_params.tadah{s}")
        loss = table(d / f"stage2_loss.tadah{s}")
        check(params.keys() == loss.keys(),
              f"{d.name}: stage2_params.tadah{s} and stage2_loss.tadah{s} list different "
              "evaluations")
        for it, values in params.items():
            out[(tuple(values), loss[it][-1])] += 1
    return out


def best_pot(d):
    text = (d / "pot_nfp.tadah").read_text()
    m = re.search(r"^# HPO_BEST_LOSS (\S+)$", text, re.M)
    check(m is not None, f"{d.name}: pot_nfp.tadah has no HPO_BEST_LOSS")
    keys = [l for l in text.splitlines() if l.strip() and not l.startswith("#")]
    return m.group(1), keys


def best_source(d):
    """(HPO_SOURCE_RANK, HPO_SOURCE_SLOT, HPO_BEST_LOSS) of pot_nfp.tadah."""
    text = (d / "pot_nfp.tadah").read_text()
    out = []
    for key in ("HPO_SOURCE_RANK", "HPO_SOURCE_SLOT", "HPO_BEST_LOSS"):
        m = re.search(r"^# " + key + r" (\S+)$", text, re.M)
        check(m is not None, f"{d.name}: pot_nfp.tadah has no {key}")
        out.append(m.group(1))
    return int(out[0]), int(out[1]), float(out[2])


# REPLICAS 4 on 2 ranks: contiguous blocks, rank 0 holds slots 1-2 and
# rank 1 slots 3-4 (algorithms_pt.h, slot_offset).
RANK_OF_SLOT_N2 = {1: 0, 2: 0, 3: 1, 4: 1}


def check_best_from_rank1(name, runs):
    """The global best is a search evaluation that rank 1 makes on 2 ranks,
    published by rank 1 (see eamfast in the module docstring)."""
    seed_loss = float(table(runs[1] / "stage2_loss.tadah")["1"][-1])
    rank1, slot1, loss1 = best_source(runs[1])
    check(loss1 < seed_loss,
          f"{name}: the 1-rank best ({loss1:.6e}) is not below the seed's "
          f"loss ({seed_loss:.6e}): the search found nothing better")
    check(RANK_OF_SLOT_N2.get(slot1) == 1,
          f"{name}: the 1-rank best is in slot {slot1}, which rank 1 does not "
          "hold on 2 ranks: the configuration no longer checks a best that "
          "rank 1 publishes (choose another SEED)")
    rank2, slot2, loss2 = best_source(runs[2])
    check((rank2, slot2) == (1, slot1),
          f"{name}: the 2-rank global pot_nfp.tadah comes from rank {rank2}, "
          f"slot {slot2}, not from rank 1, slot {slot1}")
    check(best_pot(runs[1]) == best_pot(runs[2]),
          f"{name}: the global pot_nfp.tadah differs between 1 and 2 ranks")


def check_completed(d, nranks):
    for j in journals(d, nranks):
        check(j.exists(), f"{d.name}: {j.name} is missing")
        status = journal_status(j.read_text())
        check(status == "TADAH:ANNEAL_PT: MAXEVAL reached",
              f"{d.name}: {j.name} ends '{status}', not "
              "'TADAH:ANNEAL_PT: MAXEVAL reached'")


def check_refused(d, p, nranks, line, message, file="config.hpo"):
    check(p.returncode == 1,
          f"{d.name}: exit status {p.returncode}, expected 1 (refused)")
    check(message in p.stderr, f"{d.name}: stderr lacks '{message}'")
    # The startup refusal names the line its block closes at and the file,
    # as every startup refusal of a block's settings does (it was "Error on
    # line {line}: ...", without the file).
    expected = (f"ERROR     * startup: line {line} of {file}: "
                f"{message}")
    for j in journals(d, nranks):
        check(j.exists(), f"{d.name}: {j.name} is missing")
        check(expected in j.read_text(),
              f"{d.name}: {j.name} has no '{expected}' line")
    for s in suffixes(nranks):
        check(not (d / f"stage2_loss.tadah{s}").exists(),
              f"{d.name}: stage2_loss.tadah{s} exists: an evaluation ran")


def case_restart_refusal(r):
    d, p = r.run_today("restart", 2, RESTART_TODAY,
                       ["-c", "../ta2_refit_seed.tadah"])
    # It was "multi-rank HPO does not support RESTART (...): stagnation is
    # tracked per rank; run on one rank or remove RESTART".
    check_refused(d, p, 2, 20,
                  "a run on 2 MPI ranks takes no RESTART block "
                  "(AFTER_STAGNATION 4, MAX 1): each rank counts its own "
                  "evaluations without a new best, so one rank would restart "
                  "without the others; a run with a RESTART block runs on "
                  "one rank")
    config = seed_nested(77, ["CEMBFUNC (1) -2.19 -2.15"], ECOH_SEED,
                         restart=RESTART)
    d, p = r.run("restart", 1, config)
    check(p.returncode == 0, f"{d.name}: exit status {p.returncode}, "
          "expected 0 (RESTART runs on one rank)")
    check((d / "stage2_loss.tadah").exists(), f"{d.name}: no stage2_loss.tadah")


def case_gradient_refusal(r):
    target = (r.data / "target_files" / "dlib_bfgs.hpo").read_text()
    d, p = r.run_today("bfgs", 2, target,
                       ["--validation", "../common/config_copy.val",
                        "-c", "../common/config.tadah"])
    # It was "multi-rank HPO supports only STRATEGY TYPE PLAIN with LIB
    # TADAH and ALGO ANNEAL_PT or ANNEAL_PA; got DLIB:BFGS on 2 ranks".
    check_refused(d, p, 2, 14,
                  "a run on 2 MPI ranks takes STRATEGY TYPE PLAIN with "
                  "TADAH:ANNEAL_PT or TADAH:ANNEAL_PA only, and the block has "
                  "STRATEGY TYPE PLAIN with DLIB:BFGS")
    d, p = r.run("bfgs", 1, BFGS)
    check(p.returncode == 0, f"{d.name}: exit status {p.returncode}")
    m = re.search(r"One-sided differences\s*: (\d+)",
                  (d / "train.log").read_text())
    check(m is not None and int(m.group(1)) > 0,
          f"{d.name}: DIAGNOSTICS count no one-sided differences")


def case_eamfast(r):
    config = seed_nested(77, ["CEMBFUNC (1) -2.19 -2.15",
                              "CEMBFUNC (4) -0.1665 -0.1630"], ECOH_SEARCH)
    runs = {}
    for n in (1, 2):
        d, p = r.run("eamfast", n, config)
        check(p.returncode == 0, f"{d.name}: exit status {p.returncode}")
        check_completed(d, n)
        for s in suffixes(n):
            logs = sorted(d.glob(f"lmp.log{s}.t*"))
            check(logs, f"{d.name}: no lmp.log{s}.t<slot> evaluation log")
            for lg in logs:
                text = lg.read_text()
                check("Tadah! EAM-collapse fast path ON" in text,
                      f"{d.name}: {lg.name} does not state the EAM-collapse "
                      "fast path")
                check("collapse fast path unavailable" not in text,
                      f"{d.name}: {lg.name} fell back to the generic kernel")
        startup = ["lmp.log"] if n == 1 else [f"lmp.log.r{q}" for q in range(n)]
        for name in startup:
            check((d / name).exists(),
                  f"{d.name}: no {name} (the log of the startup instance)")
        if n > 1:
            check(not (d / "lmp.log").exists(),
                  f"{d.name}: lmp.log exists: the ranks' startup instances "
                  "shared one log file")
        runs[n] = d
    check(evaluated_set(runs[1], 1) == evaluated_set(runs[2], 2),
          "eamfast: the 2-rank run evaluated another set than the 1-rank run")
    check_best_from_rank1("eamfast", runs)


def density_rows(text, section):
    """The 'Density ...' rows of a journal section."""
    m = re.search(r"^-- " + section + r" -+\n(.*?)(?=^-- |\Z)", text,
                  re.M | re.S)
    check(m is not None, f"no {section} section")
    return [l.strip() for l in m.group(1).splitlines()
            if l.strip().startswith("Density")]


def gate_rejects(text, key):
    m = re.search(r"of which rejected by " + key + r": (\d+)", text)
    return int(m.group(1)) if m else 0


def best_loss(text):
    m = re.search(r"Best total loss\s*: (\S+)", text)
    check(m is not None, "a journal has no 'Best total loss'")
    return float(m.group(1))


def density_values(rows):
    """What a density row reports, without its label ('Density rho(r), -c
    pot:' or 'Density rho(r) : best (eval N)')."""
    out = []
    for x in rows:
        label, _, value = x.partition(":")
        value = re.sub(r"^\s*best \(eval \d+\)", "", value).strip()
        name = label.replace(", -c pot", "").strip()
        out.append((name, value))
    return out


def case_rhogates(r):
    boxes = ["CEMBFUNC (1) -2.19 -2.15", "CEMBFUNC (4) -0.1665 -0.1630",
             "AMPGRIDMB (5) -0.6 -0.05", "AMPGRIDMB (7) -0.3 0.3"]
    for gate, label, seed in (("RHOGATE 1e-6", "RHOGATE", 29),
                              ("RHOBARGATE bcc 3.304 0.9 1.1",
                               "RHOBARGATE", 41)):
        config = seed_nested(seed, boxes, ECOH_SEARCH, gate=gate)
        name = {"RHOGATE": "rho_sign", "RHOBARGATE": "lattice_rhobar"}[label]
        runs = {}
        for n in (1, 2):
            d, p = r.run(name, n, config)
            check(p.returncode == 0, f"{d.name}: exit status {p.returncode}")
            check_completed(d, n)
            runs[n] = d
        one = (runs[1] / "train.log").read_text()
        two = [j.read_text() for j in journals(runs[2], 2)]
        n_one = gate_rejects(one, label)
        check(n_one > 0, f"{name}: the 1-rank run has no {label} rejection")
        n_two = sum(gate_rejects(t, label) for t in two)
        check(n_two == n_one,
              f"{name}: the 2 ranks count {n_two} {label} rejections, the "
              f"1-rank run {n_one}")
        setup = density_rows(one, "POTENTIAL SETUP")
        check(len(setup) >= 2, f"{name}: no density report in POTENTIAL SETUP")
        for q, t in enumerate(two):
            check(density_rows(t, "POTENTIAL SETUP") == setup,
                  f"{name}: rank {q}'s POTENTIAL SETUP density rows differ "
                  "from the 1-rank run's")
        check_best_from_rank1(name, runs)
        owner = min(range(2), key=lambda q: best_loss(two[q]))
        check(owner == 1,
              f"{name}: rank {owner}'s journal has the lowest best, not rank 1's "
              "(the global best's)")
        drop_eval = lambda rows: [re.sub(r"\(eval \d+\)", "(eval N)", x)
                                  for x in rows]
        result = drop_eval(density_rows(one, "RESULT"))
        check(result, f"{name}: no density rows in RESULT")
        check(drop_eval(density_rows(two[owner], "RESULT")) == result,
              f"{name}: the RESULT density rows of rank {owner} (the global "
              "best) differ from the 1-rank run's")
        setup_values = density_values(
            [x for x in setup if not x.startswith("Density form")])
        check(density_values(density_rows(two[owner], "RESULT")) !=
              setup_values,
              f"{name}: rank {owner}'s RESULT density rows report the values "
              "of the -c potential")
        check(evaluated_set(runs[1], 1) == evaluated_set(runs[2], 2),
              f"{name}: the 2-rank run evaluated another set than the 1-rank "
              "run")


def case_output_refusal(r):
    if os.geteuid() == 0:
        raise Skip("running as root: file permissions are not enforced")
    config = seed_nested(77, ["CEMBFUNC (1) -2.19 -2.15"], ECOH_SEARCH)
    for name, file, says in (
            ("loss_r1", "stage2_loss.tadah.r1",
             "cannot be opened: Permission denied (tadah train rewrites it)"),
            ("lock_r1", "pot_nfp.tadah.r1.lock",
             "cannot be opened: Permission denied (tadah train opens it to "
             "lock pot_nfp.tadah.r1)")):
        def prepare(d, file=file):
            (d / file).write_text("kept\n")
            (d / file).chmod(0o444)
        start = time.monotonic()
        d, p = r.run(name, 2, config, prepare=prepare)
        elapsed = time.monotonic() - start
        out = p.stdout + p.stderr
        check(p.returncode == 1,
              f"{d.name}: exit status {p.returncode}, expected 1 (refused)")
        refusal = f"'{file}' in the working directory '{d}' {says}"
        check(refusal in out, f"{d.name}: the output lacks '{refusal}'")
        other = "the check of the output files failed on another MPI rank"
        check(other in out, f"{d.name}: the output lacks '{other}'")
        check("aborting the job" not in out,
              f"{d.name}: the exit handshake aborted the job")
        check(elapsed < 20, f"{d.name}: the launch took {elapsed:.1f} s")
        for f in ("train.log.r0", "train.log.r1", "stage2_loss.tadah.r0"):
            check(not (d / f).exists(), f"{d.name}: {f} was written")
        check((d / file).read_text() == "kept\n",
              f"{d.name}: {file} was changed")


CASES = {
    "output_refusal": case_output_refusal,
    "restart_refusal": case_restart_refusal,
    "gradient_refusal": case_gradient_refusal,
    "eamfast": case_eamfast,
    "rhogates": case_rhogates,
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--case", required=True, choices=sorted(CASES))
    ap.add_argument("--mpiexec", required=True)
    ap.add_argument("--numproc-flag", default="-n")
    ap.add_argument("--preflags", default="")
    ap.add_argument("--postflags", default="")
    ap.add_argument("--tadah", default="")
    ap.add_argument("--nested", default="",
                    help="the program of the nested fit of today's files, "
                         "as tadah hpo ran it (tadah_nested_three_files)")
    ap.add_argument("--data", required=True,
                    help="the Ta test set, solvers/tests/data/ta")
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
