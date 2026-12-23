// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_STRATEGY_H
#define TADAH_MLIP_FIT_STRATEGY_H

#include <tadah/core/config_tree.h>
#include <tadah/core/context.h>
#include <tadah/mlip/fit/data_loader.h>
#include <tadah/mlip/fit/fitmode.h>
#include <tadah/mlip/key_provenance.h>
#include <tadah/mlip/training_record.h>

#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

/**
 * @brief What a strategy runs on.
 *
 * The settings of the fit are the keys of @ref context; what says which
 * run it is -- its stage, its validation data and whether it is a dry
 * run -- is given beside them, and no strategy reads it from a key of the
 * context (HPOTARGET, VALIDATION, CHECK).
 */
struct RunInput {
  /** The settings of the fit, under the keys of a configuration
   *  (TaskFactory's context of a `tadah train` or `tadah hpo` task). */
  core::Context context;
  /** Where the keys of @ref context came from (Task::getKeyProvenance());
   *  null for a context that a program built, which counts as one file. */
  const KeyProvenance *provenance = nullptr;
  /** The stage that a nested fit (NFP) searches, by its lines: the node
   *  that holds them, each with its origin (the lines of a target file
   *  that a program read, or wrote; stage 2 of a FITMODE block, its
   *  lines lowered, fitmode_input()). Without it the stage is the target
   *  file @ref stage_file; with neither, the nested fit has no stage and
   *  refuses the run, as `tadah hpo` refuses a configuration without a
   *  target file. SINGLE reads neither. */
  std::optional<core::ConfigNode> stage;
  /** The stage that a nested fit searches, by its target file (the
   *  --hpotarget of `tadah hpo`), when @ref stage is not given: the
   *  strategy reads the file where its run reads the lines of its stage,
   *  after the checks of the configuration. */
  std::optional<std::string> stage_file;
  /** The validation configuration of a nested fit (the --validation of
   *  `tadah hpo`), each value as given: the file whose DBFILE lines list
   *  the validation datasets, of which the run takes one and refuses
   *  more; empty for a run without one. SINGLE reads none. */
  std::vector<std::string> validation;
  /** A dry run (`tadah train --dry-run`, `tadah hpo --check`): the strategy
   *  makes the checks of its run, in the run's order, and prints what they
   *  found; it evaluates and fits nothing and writes no file. SINGLE makes
   *  the checks before its fit, prints the start report of a configuration
   *  with a FITMODE block at every VERBOSE and returns before the fit; its
   *  caller prints the warnings of the checks and the end of the dry run
   *  (engines::TrainEngine::run). */
  bool dry_run = false;
  /** The blocks of data of a configuration with a FITMODE block, which
   *  load_data() prepares: those that stage 1 reads as training data, in
   *  the order of its TRAINING line, then those that another stage reads
   *  as validation data, in the order of its VALIDATION line; empty: the
   *  one block of the DBFILE lines of @ref context (training_block()), and
   *  for a nested fit its validation configuration (@ref validation). */
  std::vector<DataBlock> data;
  /** How a configuration with a FITMODE block derives its ESHIFT, which
   *  load_data() reads (fitmode_input()): the line of the derivation, and
   *  the ESHIFT of an included potential that it replaces. Empty for a
   *  configuration without the block. */
  Derivation derivation;
  /** The warning of a fit whose FIX lines hold every linear parameter, in
   *  the words of a configuration with a FITMODE block: it names the lines
   *  (fitmode_input()). Empty: the warning of the FIXINDEX and FIXWEIGHT
   *  of @ref context (all_weights_pinned_warning()). */
  std::string held_warning;
  /** The warning of a configuration with a FITMODE block that includes a
   *  potential: the lines of the potential that the run does not read,
   *  named, with the place of the run's own in the block
   *  (potential_lines_beside_block(), fitmode_input()); the strategy
   *  prints it. Empty for none, and for a configuration without the block,
   *  whose strategy names them itself
   *  (ignore_configuration_potential_lines()). */
  std::string ignored_lines_warning;
  /** The training record of a configuration with a FITMODE block: the block
   *  as the run resolved it (fitmode_record()). None: the record of the
   *  keys of @ref context (training_record()), taken once the lines of a
   *  potential that the run does not read are named
   *  (ignore_configuration_potential_lines()). */
  std::optional<TrainingRecord> record;
  /** The resolved FITMODE block of a configuration with the block, from
   *  which the record comes too: the run prints its start report from it
   *  (start_report()). Null for a configuration without the block. */
  std::shared_ptr<const FitMode> fitmode;
};

/**
 * @brief How a run of a strategy ended, once it returns (a refusal
 *        throws instead).
 */
struct RunOutcome {
  /** The exit status of the run: EXIT_SUCCESS, or EXIT_FAILURE for a run
   *  stopped after its checks had been printed (the plain fit under
   *  AUDIT error). */
  int status = EXIT_SUCCESS;
};

/**
 * @brief A way of running a fit: the plain fit (SINGLE), a nested fit.
 *
 * StrategyRegistry builds one by its name. An instance holds no settings of
 * its own: everything a run reads is in its RunInput.
 */
class Strategy {
public:
  virtual ~Strategy() = default;
  /** Runs the fit of @p input; it may write files (the potential). */
  virtual RunOutcome run(const RunInput &input) = 0;
  /** How the strategy executes its stages, in words, which its start
   *  report states: "stage 1" for a strategy of one stage. */
  virtual std::string arrangement() const { return "stage 1"; }
};

/**
 * @brief The strategies of this program, by name.
 *
 * SINGLE, the plain fit (SingleStrategy), is registered in every build. An
 * application registers the strategies of its optional modules, or records
 * that it was built without one (registerNotBuilt), as it does for the
 * engines (engines::EngineFactory).
 */
class StrategyRegistry {
public:
  /** Builds a new instance of a strategy. */
  using Builder = std::function<std::unique_ptr<Strategy>()>;

  /**
   * @brief A new instance of the strategy @p name.
   * @return empty when nothing is registered for @p name.
   * @throws std::runtime_error with the message registerNotBuilt() gave
   *         when the program was built without that strategy.
   */
  static std::unique_ptr<Strategy> create(const std::string &name);

  /**
   * @brief Registers the builder of the strategy @p name; it replaces a
   *        builder, or a registerNotBuilt() entry, of that name.
   */
  static void registerStrategy(const std::string &name, Builder builder);

  /**
   * @brief Records that this program was built without the strategy
   *        @p name, and why: create() then throws
   *        std::runtime_error(@p message). It replaces a builder of that
   *        name. The message is the whole refusal, as for
   *        engines::EngineFactory::registerNotBuilt().
   */
  static void registerNotBuilt(const std::string &name,
                               const std::string &message);

  /**
   * @brief The message registerNotBuilt() recorded for @p name; empty when
   *        a builder is registered for it, or nothing is.
   */
  static std::string notBuiltMessage(const std::string &name);
};

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_STRATEGY_H
