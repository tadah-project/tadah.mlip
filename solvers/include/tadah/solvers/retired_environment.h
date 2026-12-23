// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_RETIRED_ENVIRONMENT_H
#define TADAH_SOLVERS_RETIRED_ENVIRONMENT_H

#include <string>

namespace tadah {
namespace mlip {
namespace fit {
struct FitMode;
}  // namespace fit
}  // namespace mlip
namespace solvers {

class NFPTargets;

/**
 * @brief The refusal of the environment variables that set a key of a
 *        nested fit, which are retired (nfptarget_registry::kEnvs): for
 *        each that is set and not empty, in the order of the registry, the
 *        message of its entry with the line of its key that replaces it,
 *        one message a line; "" when none is set.
 *
 * The line holds the value of the variable as set. @p command ("tadah
 * train", "tadah hpo") heads each message. For a configuration with a
 * FITMODE block (@p fitmode, resolved), the line stands where FITMODE takes
 * the key: a run setting directly in FITMODE; an objective or a solver
 * setting, under the name of the key there (SCALE for OPTIM_SCALE), in the
 * OBJECTIVE or SOLVER block of the last stage of the strategy, the stage
 * that @p targets were read from, printed with the block when the stage
 * does not write it; in place of a line of the key that the file holds
 * there. For a target file (@p fitmode null), the line stands in the target
 * file: in its OBJECTIVE block, or in its SOLVER block under the name of
 * the key there, when the file has the block and the key stands in it.
 */
std::string retired_environment_refusal(const std::string &command,
                                        const NFPTargets &targets,
                                        const mlip::fit::FitMode *fitmode);

}  // namespace solvers
}  // namespace tadah

#endif  // TADAH_SOLVERS_RETIRED_ENVIRONMENT_H
