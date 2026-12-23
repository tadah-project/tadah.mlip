// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_START_REPORT_H
#define TADAH_MLIP_FIT_START_REPORT_H

#include <tadah/core/context.h>
#include <tadah/mlip/design_matrix/design_matrix_size.h>
#include <tadah/mlip/fit/data_loader.h>
#include <tadah/mlip/fit/fitmode.h>
#include <tadah/mlip/fit/fitmode_registry.h>

#include <cstddef>
#include <ostream>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

/**
 * @brief The start report of a run of a configuration with a FITMODE
 *        block: what `tadah train` prints before its first stage.
 *
 * Built from @p fitmode, the resolved block of the run (fitmode_input():
 * the completed tree with -o and -v as the lines of OUTFILE and VERBOSE),
 * so that it agrees with the record of the potential on every value and
 * source; from @p data, the data the run loaded, with the report of the
 * loader; and from @p model, the context of the model of stage 1 once its
 * defaults are set (the expanded grids, WATOM), whose linear parameters
 * number @p linear; and from @p matrix, the design matrix that the fit of
 * stage 1 builds (M_Tadah_Base::design_matrix_size()), to which the report
 * adds the rows of the training data of @p data.
 *
 * Its parts, in order: the file of -c; the strategy with its source and
 * how it executes its stages, @p arrangement (Strategy::arrangement()); the
 * potential the configuration includes, if any; each DATA
 * block with the number of its files, the structures that its filters keep
 * of those the files hold, the stages that read it and every line of the
 * completed block, and no such part for a FITMODE block without a DATA
 * block; the transforms, as the loader reports them, a derived ESHIFT
 * with the blocks it reads and what it takes of them (the structures with
 * an energy; the one-atom structures with an energy of each element, with
 * their blocks where it reads several); the table
 * of parameters (WEIGHTS, each key of the architecture whose values are
 * nonlinear parameters and each parameter of a DESCRIPTOR block, with the
 * number of its values, its class, linear or nonlinear, and what the stage
 * does with it, fitted or fixed, with the source of a fixed value); every
 * setting of each stage that the stage reads, and of a line TRAINING NONE
 * that the stage reads no training data; the design matrix of the fit of
 * stage 1, with training data: its rows of each kind and its columns, and
 * the memory of the matrices of its size that the fit holds, or that it
 * builds none (matrices 0), and in a nested fit (a stage around stage 1)
 * that it is the matrix of one evaluation, which each evaluation that runs
 * at the same time holds; the run settings that a stage reads. A setting
 * that the run does not read is left out (FSIGMA under FORCE false, ALPHA
 * and BETA without FIT LAMBDA, LAMBDA under FIT LAMBDA, which the evidence
 * approximation fits, AUDIT_SAMPLE under AUDIT off), and a written line of one says that it is not used; ESHIFT_ATOM
 * and ESHIFT_DBATOM stand in the transforms. A source stands in brackets,
 * one for each line: [line 13] for a line of the file of -c,
 * [line 4 of ta.arch] for a line of an included file, [pot.tadah] for a
 * line of an included potential, [default], [implied by FIT LAMBDA],
 * [option -o]; values of one source share it. In a stage around a fit
 * (StageView::inside), a default loss term gives its weight, [default:
 * weight 1/ESIGMA^2, ESIGMA 1 of stage 1], and the budget of the default
 * algorithm with the settings it takes, [default: 25 for each of 1 fitted
 * value]. Where written LIB and ALGO lines replace the default algorithm of
 * a stage, and where written lines of loss terms replace the default terms
 * of a stage around a fit, a line in brackets says so. No line is longer
 * than 80 characters, but for a value that is longer on its own (a file
 * name).
 */
std::vector<std::string> start_report(
    const FitMode &fitmode, const LoadedData &data, const core::Context &model,
    std::size_t linear, const DesignMatrixSize &matrix,
    const std::string &arrangement,
    const Registry &registry = program_registry());

/** @brief Writes the lines of start_report() to @p out, each with its end
 *         of line. */
void print_start_report(std::ostream &out, const FitMode &fitmode,
                        const LoadedData &data, const core::Context &model,
                        std::size_t linear, const DesignMatrixSize &matrix,
                        const std::string &arrangement,
                        const Registry &registry = program_registry());

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_START_REPORT_H
