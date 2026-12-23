// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_NESTED_WRITER_H
#define TADAH_SOLVERS_NESTED_WRITER_H

#include <tadah/core/context.h>
#include <tadah/mlip/fit/writer.h>
#include <tadah/mlip/key_provenance.h>

namespace tadah {
namespace solvers {

/**
 * @brief The lines of a nested fit that its target file and its validation
 *        configuration give in the current form: the reader of the writer
 *        of a configuration (mlip::fit::NestedReader), which
 *        engines::registerAllSolversEngines() sets.
 *
 * The files are those of the run of tadah hpo on @p context, the context of
 * today's parse of the training configuration, whose keys came from
 * @p provenance (nfp_run_input(): its HPOTARGET and VALIDATION, of an
 * option or a line of the file; else @p input.target). They are read as
 * tadah hpo reads them: the target file by the parser of a target file
 * (NFPTargets), then the validation configuration, when there is one, by
 * its reader (validation_config_file(), validation_block()). A file that
 * they refuse is refused with today's message, and so is TYPE PRESTAGE
 * without an EXPLORE block, which the start of a run refuses today
 * (require_prestage_explore()) and no line of a SOLVER block can say. What
 * the parse prints is not printed. So a line means in the written text
 * what it means today:
 *  - the run settings of the target file (WORKERS, PC_ISOLATION,
 *    PC_WORKER_TIMEOUT, OUTPUT, BOUTPUT, QFLUSH, DIGITS, DUMP, BDUMP)
 *    stand directly in FITMODE, and the THREADS of the STRATEGY-level
 *    optimiser is the line WORKERS;
 *  - the datasets of the validation configuration, with its filters and
 *    the lines of the files it includes, are the DATA block of the ID
 *    @p ids.validation;
 *  - in STAGE2, each OPTIM or FIT line is a FIT line, of the path of a
 *    setting of stage 1 that it fits (OPTIM LAMBDA (1) is FIT
 *    STAGE1.OBJECTIVE.LAMBDA (1), OPTIM WDBFILE (2) is FIT
 *    train.WDBFILE (2) for the ID train of @p ids.training, OPTIM
 *    OALGO (2) is FIT STAGE1.SOLVER.RANK_TOL (1)) and of WEIGHTS for
 *    OPTIM FIXWEIGHT; a setting of the objective that no stage fits
 *    (ALPHA, BETA) by its path too, which tadah train refuses; then the
 *    OBJECTIVE block, and the SOLVER block;
 *  - the OBJECTIVE block holds the loss lines and the objective settings,
 *    with the lines of an OBJECTIVE block of the file as they stand. Of
 *    the LOSS, FAILSCORE and PC_SCRIPT_TIMEOUT (or MAXTIME) lines at the
 *    top level, which apply to the lines after them, the last line of each
 *    stands first in the block, the value that the metric lines and the
 *    run take today, and a PC_LAMMPS, PC_FAILPROBE or PC_OBSERVABLE line
 *    that took another value from a line above it, or the default, gives
 *    it as its own option: --failscore, --maxtime, the loss function of
 *    each --varloss term without one, --loss;
 *  - the SOLVER block holds the lines of the OPTIMIZER or SOLVER block of
 *    the file: the STRATEGY and REFINE blocks give their lines to it, and
 *    a TYPE line gives none, as N_STARTS and an EXPLORE block say how the
 *    solver runs; the INIT blocks of OPTIMIZER, STRATEGY and REFINE, one
 *    chain of starting points of the solver in the order of the file, are
 *    one INIT block, where the first stands; GRAD_STRATEGY is GRADIENT,
 *    LOG_HP is LOG_ABOVE, a STRATEGY line in INIT or RESTART is METHOD,
 *    and OPTIM_SCALE of the top level is SCALE;
 *  - the THREADS of an EXPLORE block, which sets how many candidates the
 *    exploration proposes together, is the count key of its algorithm
 *    with the value that THREADS gives it: PARAM REPLICAS, the larger of
 *    THREADS and 2, for TADAH:ANNEAL_PT; POPULATION, the larger of 4
 *    THREADS and 16, for TADAH:ANNEAL_PA; PARAM EVALS_AT_ONCE for
 *    DLIB:GFS; no line where the count is given, and for ASA:ASA, which
 *    runs the points of a block on the workers of the run. Beside the
 *    line PARAM REPLICAS AUTO, whose AUTO takes that count today, the
 *    line is PARAM REPLICAS with the count, and THREADS gives none. The
 *    line of another algorithm stays, as the start of a run refuses it
 *    today.
 * A line keeps its comment and the comment lines above it; the comment of
 * a line that gives no line stands where its line stood, and the comment
 * lines before the first line of a file stand first in its block.
 *
 * @throws std::runtime_error with today's refusal of either file.
 */
mlip::fit::NestedLines nested_lines(const mlip::fit::WriterInput& input,
                                    const core::Context& context,
                                    const mlip::KeyProvenance* provenance,
                                    const mlip::fit::NestedIds& ids);

}  // namespace solvers
}  // namespace tadah

#endif  // TADAH_SOLVERS_NESTED_WRITER_H
