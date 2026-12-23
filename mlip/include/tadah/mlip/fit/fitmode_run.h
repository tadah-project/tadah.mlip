// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_FITMODE_RUN_H
#define TADAH_MLIP_FIT_FITMODE_RUN_H

#include <tadah/core/config_tree.h>
#include <tadah/core/context.h>
#include <tadah/mlip/fit/fitmode.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/strategy.h>
#include <tadah/mlip/nfptarget_syntax.h>
#include <tadah/mlip/key_provenance.h>
#include <tadah/mlip/training_record.h>

#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

/**
 * @brief The names of the blocks that the parse of a configuration of
 *        `tadah train` reads into trees: the blocks of @p registry where
 *        they open (block_names()), and each block that opens inside
 *        FITMODE also in every other block inside FITMODE, so that a block
 *        out of its place is read and refused by its name
 *        (fitmode_input()); and each retired block of a target file of
 *        @p registry (RetiredEntry::opens_in) where that file opened it,
 *        on a line of its name alone, with the blocks inside FITMODE and
 *        the other retired blocks inside it, so that it is refused once, by
 *        its name; a line of such a name with values is a line, which the
 *        resolver refuses with the text of the name.
 *
 * A line of a block name with values is refused: "Key DATA on line 4 of
 * config.train is not accepted here: DATA opens a block and takes no value
 * (unexpected 'train'); the line ID train inside the block names it" (the
 * hint for a block that takes an ID line, and one value).
 */
core::BlockNames train_block_names(
    const Registry &registry = every_build_registry());

/**
 * @brief The record of a fit of a FITMODE block: the completed block
 *        @p completed as lines of a configuration, the lines of a block
 *        before the blocks inside it, each block closed by its END line and
 *        its lines indented by four blanks a level ("FITMODE",
 *        "    STRATEGY SINGLE", ..., "ENDFITMODE").
 */
TrainingRecord fitmode_record(const CompletedBlock &completed);

/**
 * @brief The words of the refusal of a line of the objective key @p key in
 *        the stage @p stage (STAGE1), whose objective, of the form @p form,
 *        does not read the key: "ALPHA is a setting of the sum, and the
 *        objective of stage 1 is the kernel system; the line is left out".
 *
 * The refusal of such a line (fitmode_input()) is these words after those
 * that name the line; the writer of a configuration of today's form
 * (write_configuration()) leaves the line out under them.
 */
std::string wrong_form_text(const Registry &registry, const std::string &key,
                            const std::string &stage,
                            const std::string &form);

/** @brief What `tadah train` runs for a configuration with a FITMODE
 *         block: the strategy, by its name, and its input. */
struct FitModeRun {
  std::string strategy;
  RunInput input;
};

/**
 * @brief What `tadah train` runs for a configuration with a FITMODE block:
 *        @p trees, the trees of its parse (train_block_names()), and
 *        @p configuration, the context of the task, with @p provenance,
 *        where its keys came from (null: no option is known).
 *
 * Refused, in this order, each refusal naming every case it finds:
 *  - an option of the command line that sets a key of the configuration
 *    but -o and -v (--force, --efilter, --lscale, ...), with the line of
 *    its key in the file;
 *  - a block of the grammar out of its place (OBJECTIVE directly in
 *    FITMODE), with the lines to write;
 *  - a line of the configuration's own files, not of a potential, of a
 *    key that the block holds (ESIGMA, DBFILE, VERBOSE at the top level),
 *    with its place in the block, and of a retired key (OALGO, FIXINDEX
 *    and FIXWEIGHT, a third value of MODEL, LAMBDA -1, and HPOTARGET and
 *    VALIDATION, which named the files of a nested fit), with the line
 *    that replaces it;
 *  - a strategy that `tadah train` does not run: one that this program
 *    does not register (StrategyRegistry), or that it was built without,
 *    with the message of that build;
 *  - what the resolver finds (FitMode::issues), each with its text;
 *  - the ESHIFT of the run, every case together: an ESHIFT line of the
 *    configuration's own files (the file of -c and each file it includes
 *    that is no potential) beside ESHIFT_ATOM true or ESHIFT_DBATOM true
 *    ("ESHIFT on line 3 of config.train gives the reference energies, and
 *    ESHIFT_DBATOM true on line 9 asks to derive them; one of the two lines
 *    stays"), those two together, and a derivation that would replace the
 *    ESHIFT of an included potential while a stage holds linear parameters
 *    of that potential (FIX LINEAR, FIX WEIGHTS without values);
 *  - an output (OUTFILE, -o) that is a file the run reads (the
 *    configuration, a file of its CONFIG or SETFL lines, a dataset of a
 *    DATA block that a stage reads) or a dataset of any DATA block
 *    (require_output_not_read()), or a new file that cannot be created
 *    (require_output_creatable()).
 *
 * Otherwise the context of stage 1 (stage_context()), with the options -o
 * and -v in the completed block as the lines of OUTFILE and VERBOSE, the
 * default OUTFILE the registry's (pot_single.tadah under the strategy
 * SINGLE, pot_nfp.tadah under NFP), and the run settings
 * that the loader reads (ESHIFT_ATOM, ESHIFT_DBATOM), and the derivation
 * of a line of them (RunInput::derivation), which refuses data that do not
 * determine it and replaces the ESHIFT of an included potential: that
 * ESHIFT leaves the context; the warning of the lines of an included
 * potential that the run does not read, which ends, when it names a toggle
 * of ESHIFT, by where the ESHIFT of the run comes from; the DATA blocks that
 * stage 1 reads as training data, in the order of its TRAINING line, with
 * their filters and ZERO_COM_FORCE, then those that a later stage reads as
 * validation data, in the order of its VALIDATION line, with their
 * filters; for a strategy of two stages, stage 2 as the parser of the
 * module reads it (RunInput::stage): its lines and blocks as written but
 * TRAINING and VALIDATION, with the default lines of its OBJECTIVE and
 * SOLVER of a stage around a fit (resolve(): the default loss terms, the
 * default algorithm and its MAXEVAL and STEP) at no line of the file, each
 * FIT line with a path lowered to the key
 * that a candidate writes (STAGE1.OBJECTIVE.FSIGMA (1) to FSIGMA (1),
 * STAGE1.SOLVER.RANK_TOL (1) to OALGO (2), train.WDBFILE (1) to WDBFILE at
 * the position of the entry in the DBFILE of stage 1), with the run
 * settings directly in FITMODE that the
 * module reads (WORKERS, PC_ISOLATION, DUMP, ...) as written, but one that
 * the stage restates; and its record (fitmode_record()).
 *
 * @throws std::runtime_error with the refusal.
 */
FitModeRun fitmode_input(const std::vector<core::ConfigNode> &trees,
                         const core::Context &configuration,
                         const KeyProvenance *provenance,
                         const Registry &registry = every_build_registry());

/** @brief What a command that checks the data or the bounds of a fit reads
 *         of a configuration with a FITMODE block (fitmode_reading()). */
struct FitModeReading {
  /** The resolved block. */
  FitMode fitmode;
  /** The context of stage 1 (stage_context()), the one that tadah train
   *  gives the fit of the linear parameters: a candidate of a stage around
   *  stage 1 sets its values in it. */
  core::Context context;
  /** The FIT lines with bounds of every stage, in the order of the file,
   *  each as the parser of the stage reads it (lowered as fitmode_input()
   *  lowers it: STAGE1.OBJECTIVE.FSIGMA (1) to FSIGMA (1)) at its origin;
   *  the file and the CONFIG lines are those of the FITMODE block. */
  TargetLines bounds;
  /** The datasets of the DATA blocks that a stage reads as training data:
   *  those of stage 1 in the order of its TRAINING line, then those of each
   *  later stage, each block once. */
  std::vector<std::string> training;
};

/**
 * @brief What `tadah analysis check_bounds`, `suggest_bounds` and
 *        `dataset_stats` read of a configuration with a FITMODE block:
 *        @p trees, the trees of its parse (train_block_names()), and
 *        @p configuration, the context of the task, with @p provenance,
 *        where its keys came from (null: none is known), for the command
 *        of the blueprint task @p command ("ANALYSIS.check_bounds").
 *
 * Refused as fitmode_input() refuses them, with its texts: a block of the
 * grammar out of its place; a retired option of the command line of
 * @p command (--hpotarget of tadah analysis check_bounds, which names the
 * place of the lines of its file in STAGE2); a line of the configuration's
 * own files of a key that the block holds, or of a retired key (an
 * HPOTARGET line among them); what the resolver finds,
 * but in the OBJECTIVE and SOLVER blocks of a stage other than STAGE1 and
 * in the algorithm of such a stage. Those are the objective and the solver
 * of a stage around stage 1, which these commands do not read and which
 * only the optional module of the iterative solvers knows in full (`tadah
 * train --dry-run` checks them): a build without the module reads the
 * block alike. The strategy need not be one that this program runs. The
 * option -v is the line of VERBOSE, as fitmode_input() takes it.
 *
 * @throws std::runtime_error with the refusal.
 */
FitModeReading fitmode_reading(
    const std::vector<core::ConfigNode> &trees,
    const core::Context &configuration, const KeyProvenance *provenance,
    const std::string &command,
    const Registry &registry = every_build_registry());

/**
 * @brief The text of a line of HPOTARGET outside a FITMODE block, which
 *        named a target file, whose lines stand in STAGE2: "HPOTARGET is
 *        retired. Replaced by: " and @p replacement, where those lines
 *        stand or the configuration that holds them. tadah train and tadah
 *        analysis check_bounds refuse the line with it, after "Key
 *        HPOTARGET on line 1 of nested.train is not accepted here: ".
 */
std::string retired_target_text(const std::string &replacement);

/**
 * @brief The line of the resolved block @p fitmode by which its run reads
 *        no training data: "TRAINING NONE on line 13 of nested.train"; empty
 *        for a run that reads training data.
 */
std::string no_training_line(const FitMode &fitmode);

/**
 * @brief The refusal of a stage of the resolved block @p fitmode that reads
 *        no training data (TRAINING NONE) and whose FIX lines leave some of
 *        the @p linear linear parameters of its model to fit: "Key TRAINING
 *        on line 13 of nested.train is not accepted here: stage 1 reads no
 *        training data, and the FIX lines of STAGE1 hold WEIGHTS (1-6) of
 *        its 9 linear parameters, so it would fit WEIGHTS (7-9) to none; a
 *        FIX line holds them".
 *
 * Empty when they hold every one, and for a block without the line. The
 * resolver refuses the line in a stage without a FIX line; the number of
 * the linear parameters is that of the model, which the strategy builds.
 */
std::string unheld_refusal(const FitMode &fitmode, std::size_t linear);

/**
 * @brief The refusal of a FIX line of the resolved block @p fitmode that
 *        takes its values from WEIGHTS, FIX LINEAR or FIX WEIGHTS with a
 *        list and no values, whose WEIGHTS give a number of values other
 *        than @p linear, the number of the linear parameters of its model:
 *        "Key FIX on line 7 of refit.train is not accepted here: FIX LINEAR
 *        holds each of the 10 linear parameters of the model at its value
 *        in WEIGHTS, and WEIGHTS on line 9 of pot.tadah (CONFIG on line 1
 *        of refit.train) gives 9 values; a WEIGHTS line of 10 values gives
 *        one for each"; of FIX WEIGHTS (1-9): "... FIX WEIGHTS (1-9) holds
 *        each linear parameter it lists at its value in WEIGHTS, and
 *        WEIGHTS on line 9 of pot.tadah (CONFIG on line 1 of refit.train)
 *        gives 9 values for the 10 linear parameters of the model; a
 *        WEIGHTS line of 10 values gives one for each".
 *
 * A FIX WEIGHTS line that lists a number past @p linear is refused first:
 * "Key FIX on line 7 of fit.train is not accepted here: FIX WEIGHTS (8-26)
 * names WEIGHTS (10-26), and the model has 9 linear parameters, WEIGHTS
 * (1-9)".
 *
 * Empty for a block without such a line, and when the numbers agree. The
 * number of the linear parameters is that of the model, which the strategy
 * builds; the line would otherwise hold each parameter at the value of its
 * number in WEIGHTS, which is not known to be the value of that parameter
 * (of a potential fitted without an intercept and given BIAS true, one
 * parameter off).
 */
std::string fix_linear_refusal(const FitMode &fitmode, std::size_t linear);

/**
 * @brief The refusal of stage 1 of the resolved block @p fitmode whose
 *        algorithm is TADAH:SVD_EVIDENCE and whose LAMBDA is not 0, of a
 *        model whose fit has the intercepts @p intercepts (BIAS true: the
 *        numbers of their linear parameters, from 1, that no FIX line
 *        holds): the evidence approximation and its uniform penalty take
 *        every linear parameter alike, which the penalty of every other
 *        algorithm leaves out for an intercept. Of the line FIT LAMBDA:
 *        "Key FIT on line 8 of fit.train is not accepted here: FIT LAMBDA
 *        fits LAMBDA by the evidence approximation with TADAH:SVD_EVIDENCE,
 *        which penalises every linear parameter alike, also the 2
 *        intercepts of BIAS true, WEIGHTS (1-2), which the penalty of every
 *        other algorithm leaves out. FIT LAMBDA needs BIAS false, or the
 *        line FIX
 *        WEIGHTS (1-2) with their values in STAGE1; with BIAS true, the line
 *        LAMBDA with a value of 0 or more, in the OBJECTIVE block of STAGE1,
 *        takes the place of FIT LAMBDA" (beside a written line ALGO
 *        SVD_EVIDENCE: "... with BIAS true, the line LAMBDA in the
 *        OBJECTIVE block of STAGE1 takes the place of FIT LAMBDA: LAMBDA 0,
 *        or a value above 0 without the line ALGO SVD_EVIDENCE on line 12
 *        of fit.train"); of a LAMBDA line above 0, at the
 *        line ALGO SVD_EVIDENCE: "... TADAH:SVD_EVIDENCE penalises ..., so
 *        with BIAS true it takes LAMBDA 0 alone; TADAH:SVD, TADAH:QR or
 *        TADAH:CHOLESKY fits with LAMBDA 0.01". Of one intercept: "the
 *        intercept of BIAS true, WEIGHTS (1)", "FIX WEIGHTS (1) with its
 *        value".
 *
 * Empty without intercepts, and for any other algorithm or LAMBDA 0. The
 * intercepts are those of the model, which the strategy builds.
 */
std::string evidence_intercepts_refusal(
    const FitMode &fitmode, const std::vector<std::size_t> &intercepts);
/**
 * @brief The FIX lines of stage @p stage of the resolved block @p fitmode,
 *        as written, each with its place: "FIX WEIGHTS (3) on line 14 of
 *        t.train", "FIX LINEAR on line 7 of refit.train and FIX WEIGHTS
 *        (2) on line 8 of refit.train"; empty for a stage without one.
 *
 * The texts of the linear fit of stage 1 name the weights FIXINDEX pins by
 * them (models::LinearFitTerms::fix_lines).
 */
std::string fix_lines_text(const FitMode &fitmode, int stage = 1);
/**
 * @brief The refusal of a run of the resolved block @p fitmode on @p ranks
 *        MPI ranks whose outermost stage has a solver that uses one rank:
 *        "tadah train: this run is on 2 MPI ranks, and the solver of stage
 *        2, NLOPT:LN_BOBYQA, uses one. TADAH:ANNEAL_PT and TADAH:ANNEAL_PA
 *        use several ranks; every other run is started on one rank".
 *
 * The stages inside the outermost one are executed in the evaluations of
 * each rank. Its solver uses several ranks when its algorithm is one of the
 * Registry::rank_algorithms of @p registry and its SOLVER block holds no
 * key or block of Registry::one_rank; the refusal names such a line
 * ("TADAH:ANNEAL_PT with N_STARTS on line 18 of config.train"). Empty on
 * one rank, and for a solver that uses several.
 */
std::string ranks_refusal(const FitMode &fitmode, int ranks,
                          const Registry &registry = program_registry());

/**
 * @brief The entries of the index list of the values @p indices of a
 *        FIXINDEX line, as a fit reads them: the values joined, without the
 *        blanks around '-' and ':', then split at commas and blanks. "1, 3"
 *        (the values "1," and "3") gives 1 and 3, "1 - 2 4" gives 1-2 and
 *        4, "1-3:2" stays one entry. A FIX WEIGHTS line lists them joined by
 *        commas: the line that the refusal of a configuration and tadah
 *        upgrade write for FIXINDEX and FIXWEIGHT lines, which the block
 *        accepts.
 */
std::vector<std::string> fixindex_entries(
    const std::vector<std::string> &indices);

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_FITMODE_RUN_H
