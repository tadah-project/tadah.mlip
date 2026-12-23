// SPDX-License-Identifier: LGPL-2.1-or-later
// The plain fit of a task of tadah train (TaskFactory) whose configuration
// file has no FITMODE block. tadah train refuses such a file
// (TrainEngine::run, fit::without_block_refusal()); the tests of the plain
// fit of today's form run the context of its parse with the strategy
// SINGLE and the key provenance of the parse, as a program that builds its
// context runs the plain fit.
#ifndef TADAH_MLIP_TESTS_PLAIN_FIT_TASK_H
#define TADAH_MLIP_TESTS_PLAIN_FIT_TASK_H

#include <tadah/mlip/engines/train_engine.h>
#include <tadah/mlip/fit/strategy.h>
#include <tadah/mlip/key_provenance.h>
#include <tadah/mlip/task.h>

namespace tadah_tests {

/* Runs @p task as TrainEngine::run does, but the plain fit of the context
 * of a configuration file without a FITMODE block in place of its refusal;
 * returns the status, or throws the refusal of the fit. A task with a
 * FITMODE block, or of no file, is run by TrainEngine::run. */
inline int run_plain_fit(tadah::mlip::Task &task) {
  const tadah::mlip::KeyProvenance *provenance = task.getKeyProvenance();
  if (!task.getTrees().empty() || !provenance ||
      provenance->file_path().empty())
    return tadah::mlip::engines::TrainEngine().run(task);
  tadah::mlip::fit::RunInput input;
  input.context = task.getContext();
  input.provenance = provenance;
  // DRY_RUN, the option --dry-run, which TrainEngine::run takes out of the
  // context before it runs.
  if (input.context.has_stored("DRY_RUN"))
    input.context.remove("DRY_RUN");
  return tadah::mlip::fit::StrategyRegistry::create("SINGLE")
      ->run(input)
      .status;
}

}  // namespace tadah_tests

#endif  // TADAH_MLIP_TESTS_PLAIN_FIT_TASK_H
