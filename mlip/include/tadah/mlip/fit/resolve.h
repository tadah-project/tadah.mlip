// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_RESOLVE_H
#define TADAH_MLIP_FIT_RESOLVE_H

#include <tadah/core/config_tree.h>
#include <tadah/core/context.h>
#include <tadah/mlip/fit/fitmode.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/models/fit_terms.h>

#include <functional>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

/**
 * @brief The names of the blocks of @p registry, for a parse that reads a
 *        FITMODE block into a tree (core::CoreUserConfigParser::parse()
 *        with core::BlockNames): each where it opens, a numbered block as
 *        STAGE1 to STAGE<n> for the largest number of stages of a strategy.
 *        @p reason_of gives, for a name, the reason a line of the name with
 *        values is refused.
 */
core::BlockNames block_names(
    const Registry &registry,
    const std::function<core::BlockNames::ValueReason(const std::string &)>
        &reason_of);

/**
 * @brief The completed tree of the FITMODE block of @p trees (the trees of
 *        a parse with block_names()), for the architecture @p architecture
 *        (the context of that parse).
 *
 * Every stage of the strategy, every block and every key the run reads is
 * written out, each line with its source: a line of the file; the default
 * of its registry entry; implied by a line (the algorithm of FIT LAMBDA or
 * of a written FORM). A key of the optional module of the iterative
 * solvers (Module::Solvers) gets its default only in a run with a stage of
 * an iterative algorithm. The lines of a block keep the order of the
 * registry's keys, the lines of one key the order of the file.
 *
 * Each value is held to the type and bounds of its registry entry, and a
 * solver key to the fewer values its algorithm takes (AlgorithmEntry::
 * values). A FIT line with bounds names, by its first word, a key of the
 * architecture, WEIGHTS, the path of a DESCRIPTOR block, or a setting that
 * a fit can determine (KeyEntry::fit) of a stage before it, by its path
 * (STAGE1.OBJECTIVE.FSIGMA, STAGE1.SOLVER.RANK_TOL) or of a DATA block that
 * such a stage reads as training data (train.WDBFILE). What a block holds
 * that the registry does not take, and what the grammar of FITMODE refuses,
 * are FitMode::issues, in the order found; a line with an issue is not in
 * the tree. The typed views, FitMode::data and
 * FitMode::stages, hold the DATA blocks, in the order of the file, and the
 * stages of the strategy.
 *
 * A stage whose objective reads validation data around a stage whose
 * objective reads training data (StageView::inside: stage 2 of NFP) takes
 * the defaults of the registry (Registry::around): while no line of its
 * objective gives a loss term, the default terms, one for each quantity
 * that the objective inside reads, of target 0 and the weight one over the
 * square of the first value of its error scale there, as the line gives it
 * or by its default (PC_ERMSE 0 1); without LIB and ALGO lines, the default
 * algorithm, and with it the settings of the algorithm that no line gives,
 * MAXEVAL for each value that the FIT lines with bounds of the stage fit.
 * Such a stage without a VALIDATION line, default terms under the setting
 * inside that puts a scale in another unit (ENORM SQRT), and the default
 * algorithm in a stage without a FIT line with bounds, which it would have
 * nothing to fit, are issues. The lines are Source::Default.
 *
 * A run setting that a stage may restate (KeyEntry::restate: the settings
 * of the evaluations of a stage, such as DUMP) stands directly in FITMODE
 * or in a stage, where KEY NONE says that the stage does not take the
 * value of the run. A stage makes evaluations under an iterative
 * algorithm: such a line in a stage of a closed-form algorithm, and
 * directly in FITMODE when every stage has one, is an issue
 * (Issue::Code::NoEvaluations), and so is a line there of another run
 * setting that only the evaluations read (KeyEntry::evaluations_only():
 * WORKERS, PC_ISOLATION, PC_WORKER_TIMEOUT, HEALTH_LOG).
 *
 * A stage of the line TRAINING NONE (StageView::no_training) reads no
 * training data: it has FIX lines, the fit of its model draws no basis from
 * the data, and a stage after it fits other parameters. A FITMODE block
 * needs a DATA block when a stage reads training data. In a run that reads
 * none, ESHIFT_ATOM true, ESHIFT_DBATOM true and an AUDIT other than off
 * are issues; so is WDBFILE or ZERO_COM_FORCE in a block read as validation
 * data alone, and the ID NONE. A DATA block that no stage reads is an issue,
 * and so is a VALIDATION line that names a block that a stage reads as
 * training data (in a nest a file has one role); neither is judged beside
 * an issue of a line of a stage, of an ID line or of the layout of several
 * blocks, whose fix decides what each block is read as.
 */
FitMode resolve(const std::vector<core::ConfigNode> &trees,
                const core::Context &architecture,
                const Registry &registry = every_build_registry());

/**
 * @brief The run settings that act on training data alone: ESHIFT_ATOM,
 *        ESHIFT_DBATOM and AUDIT. A run that reads no training data refuses
 *        them set (resolve()): the two true, AUDIT other than off.
 */
const std::vector<std::string> &training_data_run_settings();

/**
 * @brief The context of stage @p stage of @p fitmode, under the keys that
 *        a fit reads from a context, for the engines that read one.
 *
 * It starts from a new Context, so that no line of an included potential
 * but those of the architecture reaches the stage, and writes these keys
 * and no other:
 *  - the architecture: the keys of Registry::architecture that the context
 *    of the parse stores, MODEL with its first two values, with the
 *    DESCRIPTOR blocks, the recorded lines of retired and deprecated keys,
 *    and the lines that gave each key its values;
 *  - DBFILE, the files of its training data in the order of its TRAINING
 *    line, and WDBFILE, their priorities, when the WDBFILE line of one of
 *    its DATA blocks is not the default (1 for each entry, what a fit takes
 *    without the key) or a FIT line of another stage names the priorities
 *    of one of them (train.WDBFILE);
 *  - the objective settings of its objective (Lowering::Copy), a line of
 *    the configuration with the values it gives (SSIGMA 0.4): LAMBDA is
 *    -1 under FIT LAMBDA; the default of a setting that a fit reads only
 *    with a FIT line (KeyEntry::read_with: ALPHA and BETA, with FIT
 *    LAMBDA) only in a stage of that line; the third value of MODEL is that
 *    of its form (FORM KERNEL: 2);
 *  - OALGO, the number of its closed-form algorithm under a form that
 *    gives one, and RANK_TOL as its second value when a line gives it or a
 *    FIT line of another stage names it (STAGE1.SOLVER.RANK_TOL), the
 *    start of that fit (the default is the algorithm's own), and the
 *    solver settings of the algorithm that a fit reads under their own
 *    names (Lowering::Copy: POSTERIOR), a line of the configuration;
 *  - FIXINDEX and FIXWEIGHT, from its FIX lines: the values given, or
 *    those of the WEIGHTS of the architecture;
 *  - the run settings that a fit reads (Lowering::Copy).
 *
 * @throws std::invalid_argument for a @p fitmode with issues or without
 *         the stage @p stage.
 */
core::Context stage_context(const FitMode &fitmode, int stage,
                            const Registry &registry = every_build_registry());

/**
 * @brief The names by which the texts of the linear fit of the context of
 *        stage @p stage (stage_context()) name what it lowers into OALGO and
 *        FIXINDEX: each value of OALGO by the algorithm of @p registry that
 *        gives it, as a SOLVER block writes it (LIB:ALGO, "TADAH:QR" for
 *        OALGO 2), its second value by RANK_TOL, the weights FIXINDEX
 *        pins by the FIX lines of the stage ("the FIX lines of STAGE1"),
 *        which a FIX line to write goes in ("STAGE1"), and LAMBDA -1 by
 *        FIT LAMBDA. The FIX lines as written (fix_lines) are the
 *        caller's to give (fix_lines_text()).
 *
 * A run of a configuration with a FITMODE block gives those of stage 1,
 * whose fit is the linear one, to its fits (models::LinearFitTermsScope).
 */
models::LinearFitTerms linear_fit_terms(
    int stage, const Registry &registry = every_build_registry());

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_RESOLVE_H
