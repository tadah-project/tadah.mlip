// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_NFP_H
#define TADAH_SOLVERS_NFP_H

#include <tadah/core/context.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/strategy.h>

#include <string>

namespace tadah {
namespace mlip {
class KeyProvenance;
}
namespace solvers {

struct OptimizerSpec;
struct StageInput;

/* The strategy NFP: the nested fit of `tadah hpo`, which searches the
 * stage of its run input and fits the potential of each candidate it
 * evaluates. Its run is the run of run_nfp() below, which takes from its
 * run input, in place of keys of the context, the stage
 * (mlip::fit::RunInput::stage, or the target file of stage_file), the
 * validation configuration (validation) and the check of `tadah hpo
 * --check` (dry_run); it reads no HPOTARGET, VALIDATION or CHECK of
 * RunInput::context. The HPOTARGET and VALIDATION the context holds stay in
 * the run's copy of it, so that the training record of each potential the
 * run writes lists them, as it lists every key of the context; a CHECK it
 * holds is taken out of that copy unread. RunOutcome::status is the status
 * run_nfp() returns, and the run throws what run_nfp() throws.
 * engines::registerAllSolversEngines() registers it in
 * mlip::fit::StrategyRegistry. The command `tadah hpo`, which is retired,
 * ran it on nfp_run_input() of its task's context, and the tests that run
 * the nested fit of today's three files still do. It checks the elements
 * of the run first (ATOM and WATOM, of the training data).
 *
 * `tadah train` runs it for a FITMODE block with STRATEGY NFP
 * (mlip::fit::fitmode_input()): the context of stage 1, the stage of its
 * lowered STAGE2 block, the DATA blocks by role (RunInput::data), the
 * record of the block (RunInput::record) and the resolved block
 * (RunInput::fitmode), from which the run prints the start report once
 * the data are loaded (on rank 0, at VERBOSE 1 and above, and at every
 * VERBOSE in a dry run). Its dry run then ends as that of `tadah train`:
 * the WARNING and HINT lines of the startup are messages of the Logger at
 * WARNING level, which `tadah train --dry-run` prints at its end. */
class NfpStrategy : public mlip::fit::Strategy {
public:
    mlip::fit::RunOutcome run(const mlip::fit::RunInput& input) override;
    /* "stage 1 inside every evaluation of stage 2". */
    std::string arrangement() const override;
};

/* The entries of this module in the registry of the FITMODE block, which
 * engines::registerAllSolversEngines() adds to the program's
 * (mlip::fit::add_module_entries()): the blocks inside the SOLVER of a
 * stage (INIT, NOISE, EXPLORE, INNER, RESTART) where a target file opens
 * them; the keys of the SOLVER, OBJECTIVE and those blocks that a target
 * file takes there, each of the kind of its block, whose values the
 * parser of the stage reads, but THREADS and GRAD_STRATEGY, whose places
 * are WORKERS and GRADIENT, each given once in its block, but a key that
 * adds a line for each line of the target file (PARAM, METHOD) and STEP,
 * which takes a line for each key it sets the step of; PC_ISOLATION with
 * the default of this build
 * (THREAD in an MPI build, else PROCESS), and in an MPI build
 * PC_WORKER_TIMEOUT without a default; every algorithm of the
 * module, those it refuses among them, as a solver of the loss; those
 * that use several MPI ranks (rank_backends()), with the key and the
 * blocks of a SOLVER with which a solver runs on one rank (N_STARTS,
 * EXPLORE, RESTART); the keys of the objective that give a loss term
 * (mlip::fit::KeyEntry::loss_term); and the defaults of stage 2 of NFP
 * (mlip::fit::Registry::around): NLOPT:LN_BOBYQA with MAXEVAL 25 for each
 * fitted value and STEP 0.25, and the loss terms PC_ERMSE, PC_FRMSE and
 * PC_SRMSE_GPA of the quantities of stage 1, refused for PC_ERMSE under
 * ENORM SQRT; and the names of a target file that FITMODE retires
 * (mlip::fit::Registry::retired), each refused with what replaces it:
 * THREADS, MAXTIME outside a SOLVER block, OPTIM, OPTIM_SCALE,
 * GRAD_STRATEGY, LOG_HP, TYPE, a STRATEGY line of an INIT or RESTART
 * block, and the blocks OPTIMIZER, STRATEGY and REFINE; and so the names
 * of the table of removed names of a target file, the blocks LOCAL and
 * PRESTAGE among them. */
mlip::fit::Registry fitmode_entries();

/* The run input of `tadah hpo`, the retired command, for its context @p ctx
 * (the parse of its three files) and the provenance
 * of its keys @p provenance: the target file of its HPOTARGET as the
 * stage (none without one), the values of its VALIDATION as the validation
 * configuration, and CHECK true as the dry run. CHECK is taken out of the
 * context of the input; HPOTARGET and VALIDATION stay in it. */
mlip::fit::RunInput nfp_run_input(core::Context ctx,
                                  const mlip::KeyProvenance* provenance);

/* Runs one HPO job in the current directory. Returns the process exit
 * status: 0 when the optimiser ends on its own (stop criteria met, or a
 * gradient-based search ended at a point without a usable gradient,
 * trailer "STOPPED -- no usable gradient: ...") and an evaluation, on any MPI
 * rank, produced a usable loss; EXIT_FAILURE (1)
 * when it ends on its own without one (no best_pot.tadah; trailer
 * "STOPPED -- no evaluation produced a usable loss"); and 128 + the signal
 * number when SIGINT, SIGTERM or SIGUSR2 stopped it (130, 143, 140 on
 * Linux), with or without a usable loss. The result files are flushed and
 * the journal trailer written in every case. An error is thrown after the
 * trailer: "FAILED -- best-potential persistence: <cause>" when a best
 * potential could not be saved (durable_best::Error, however the run then
 * ended; the draw of the run's identity included), "FAILED --
 * <what>" for another std::exception and "FAILED -- non-standard
 * exception" for any other; the caller exits with 1. A startup error
 * (the configuration, validate_nfp_setup()) is thrown before any trailer,
 * after an "ERROR startup: ..." journal line. See run_driver.h.
 *
 * With CHECK true in the context (`tadah hpo --check`, CHECK true in a
 * configuration file without WEIGHTS) it makes the startup checks of the
 * run alone, in the
 * run's order -- the working directory and the journal, result files,
 * best potentials and locks the run writes there
 * (NFPTargets::check_run_outputs, before a run opens its journal), the
 * training configuration, the target file (its DUMP and BDUMP directories
 * included) and its LAMMPS scripts, the search-space files the run writes
 * (NFPTargets::check_search_space_files), validate_nfp_setup(),
 * PC_ISOLATION and THREADS, the training and
 * validation datasets (loaded as the run loads them), HEALTH_LOG, the
 * pre-flight audit and the STRATEGY TYPE and RESTART settings -- then
 * writes the summary of write_check_summary() (check_summary.h) to
 * standard output, with the WARNING and HINT lines the run writes to its
 * journal at startup, and returns 0. It evaluates nothing, installs no
 * signal handler, starts no worker and writes no file: no journal (one an
 * earlier run in the process left open is closed:
 * NFPLog::begin_without_journal), no search-space sidecar, no result file,
 * no DUMP or BDUMP directory. A startup error is thrown as the run throws
 * it, after those WARNING and HINT lines on standard error. CHECK is taken
 * out of the context (the run's too, CHECK false); a potential has no
 * CHECK line (Tadah.MLIP's training_record_keys()) and no parse stores a
 * potential's (Tadah.CORE's run_setting_keys()). A check starts no
 * PC_ISOLATION PROCESS worker and draws no identity of the run: the run
 * does both after the check's last step, and stops if either fails.
 *
 * A run creates its DUMP and BDUMP directories, the one inside the other's
 * after it, once it has prepared the publication of its potential (its
 * identity drawn), just before its first evaluation: a run that stops
 * before creates none.
 *
 * This is the run of the strategy NFP (NfpStrategy) on the run input that
 * nfp_run_input() makes of the context, made on the context itself rather
 * than on a copy: what the run changes in it stays changed for the caller,
 * CHECK taken out among it. */
int run_nfp(core::Context&);
/* The same, with where the context's keys came from (the command line, the
 * configuration file, the defaults): the journal's POTENTIAL SETUP names
 * the source of FORCE and STRESS. run_nfp(ctx) records "default" for a key
 * the context does not hold and "source not recorded" for one it does. */
int run_nfp(core::Context&, const mlip::KeyProvenance* provenance);
/* The same, with the stage of the run given (StageInput, nfp_targets.h): the
 * run reads its lines in place of the target file of HPOTARGET, which the
 * context need not hold (an HPOTARGET it holds is not read, and the
 * training record lists it as it lists every key of the context). The
 * journal and the summary of a check name the file of the stage
 * (NFPTargets::target_file). */
int run_nfp(core::Context&, const mlip::KeyProvenance* provenance,
            const StageInput& stage);

/* NOISE_CALIBRATION gate: run only for a non-trivial calibration knob
 * (N >= 2 evaluations). Defined in nfp.cpp; declared here so unit tests
 * can exercise the predicate without invoking the full optimiser. */
bool should_run_noise_calibration(std::size_t noise_n);

/* Whether a launch on `world_size` ranks can run `spec`: the reason it
 * cannot, or an empty string when it can. run_nfp() raises the reason as
 * its error before any evaluation. For a parsed spec the reason names the
 * line its OPTIMIZER block closes at, "line N of <file>: a run on 2 MPI
 * ...\nLine: ENDOPTIMIZER" (with_block_line, phase_specs.h).
 *
 * The TADAH_SOLVERS_MPI communicator is intentionally owned only by the plain
 * parallel-annealing drivers (STRATEGY TYPE PLAIN, TADAH:ANNEAL_PT/PA),
 * and a multi-rank run refuses an active RESTART: the stagnation watchdog
 * is per rank, so a rank that stagnated would restart and wait in the
 * driver's next collective while its peers fail. A size-one run
 * (including an MPI-enabled binary launched without mpirun) retains the
 * complete serial optimiser surface, RESTART included. */
std::string nfp_mpi_dispatch_refusal(int world_size, const OptimizerSpec& spec);

/* nfp_mpi_dispatch_refusal(world_size, spec).empty(). */
bool nfp_mpi_dispatch_supported(int world_size, const OptimizerSpec& spec);

} // namespace solvers
} // namespace tadah

#endif
