// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_ENGINES_TRAIN_ENGINE_H
#define TADAH_MLIP_ENGINES_TRAIN_ENGINE_H

#include <tadah/core/context.h>
#include <tadah/mlip/engines/iengine.h>
#include <tadah/mlip/training_record.h>

#include <string>

namespace tadah {
namespace mlip {
namespace engines {

/**
 * @brief Provides core training functionality.
 */
class TrainEngine : public IEngine {
public:
  /** Runs the fit of the FITMODE block of @p task, or the plain fit, the
   *  strategy SINGLE that fit::StrategyRegistry gives
   *  (fit::SingleStrategy), on the context and the key provenance of a task
   *  without a block and without a configuration file (a context that a
   *  program builds); returns the status of its outcome. A configuration
   *  file without a FITMODE block is refused, a dry run too
   *  (fit::without_block_refusal()): rank 0 writes the configuration with
   *  the block to std::cout and throws the message, and every other rank
   *  returns 1 and prints nothing. With DRY_RUN true in the
   *  context (--dry-run), which it takes out of it, a dry run
   *  (fit::RunInput::dry_run): the warnings of the run are held
   *  (core::LogNotes), and once the strategy returns 0 they are printed
   *  under "Warnings and hints", with the two lines that end the dry run.
   *  On several MPI ranks (fit::program_ranks()) a configuration with a
   *  FITMODE block whose outermost stage has a solver that uses one rank
   *  is refused (fit::ranks_refusal()): rank 0 throws the refusal, and
   *  every other rank returns 1 and prints nothing. */
  int run(tadah::mlip::Task &task) override;
  /** Refuses, on rank 0, a configuration file without a FITMODE block, as
   *  run() does, before anything of the run is printed (the Scheduler logs
   *  the command after validate()), so that standard output holds the
   *  configuration with the block alone at every VERBOSE; then a name of
   *  MODEL, TYPE2B, TYPEMB, RCTYPE2B or RCTYPEMB that is not registered
   *  (require_registered_names()), and a configuration with INIT2B and
   *  INITMB both false and no DESCRIPTOR block, which switches the
   *  many-body term on (a block under INITMB false is refused as
   *  models::resolve_embed_blocks() refuses it). */
  void validate(const tadah::mlip::Task &task) override;
  /** Writes @p context as the potential file @p outfile: its training
   *  record @p record (the keys of the run that wrote it, a comment block
   *  no loader of a potential reads; nothing when it is empty), then the
   *  key lines of
   *  @p context with NUMERIC significant digits (resolved from @p context)
   *  and without the keys of training_record_keys(), EMBF0 and RHOFORM
   *  normalised (write_potential_with_record). The record is its caller's:
   *  fit::SingleStrategy::run and ExpandEngine::run give the record of
   *  their run;
   *  a key of the list that @p context holds is not copied into it. A context with a DM_REAM block but no RHOFORM throws
   *  models::DensityFormError before the file is opened; a file that cannot
   *  be written throws std::runtime_error naming it. */
  static void dumpPotFile(const std::string &outfile,
                          const core::Context &context,
                          const TrainingRecord &record = TrainingRecord());
};

} // namespace engines
} // namespace mlip
} // namespace tadah

#endif // TADAH_MLIP_ENGINES_TRAIN_ENGINE_H

