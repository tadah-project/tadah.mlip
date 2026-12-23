// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_SINGLE_STRATEGY_H
#define TADAH_MLIP_FIT_SINGLE_STRATEGY_H

#include <tadah/mlip/fit/strategy.h>

namespace tadah {
namespace mlip {
namespace fit {

/**
 * @brief The strategy SINGLE: the plain fit of `tadah train`.
 *
 * One fit of the model of the context to its datasets, which writes the
 * potential to OUTFILE.
 */
class SingleStrategy : public Strategy {
public:
  /**
   * @brief Checks the settings of @p input, loads and prepares its
   *        blocks of data (RunInput::data; none: its datasets, DBFILE, as
   *        one block of training data, training_block()) with load_data(),
   *        fits the model to the training data, the sets of several blocks
   *        joined in their order, and writes the potential with the
   *        training record of the run (engines::TrainEngine::dumpPotFile).
   *
   * A dry run (RunInput::dry_run) makes the same checks, prints the start
   * report at every VERBOSE and returns before the fit: it fits nothing and
   * writes nothing.
   *
   * A refusal throws. @return status EXIT_FAILURE when AUDIT error refuses
   * the fit after its findings are printed, and nothing is written;
   * otherwise EXIT_SUCCESS.
   */
  RunOutcome run(const RunInput &input) override;
};

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_SINGLE_STRATEGY_H
