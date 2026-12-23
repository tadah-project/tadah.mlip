// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_ENGINES_EXPAND_ENGINE_H
#define TADAH_MLIP_ENGINES_EXPAND_ENGINE_H

#include <tadah/mlip/engines/iengine.h>
#include <tadah/models/eam/eam_expand.h>

namespace tadah {
namespace mlip {
namespace engines {

/**
 * @brief `tadah expand`: the expansion of a single-element setfl EAM table
 *        (models::eam_expand) written as a potential, with its report.
 *
 * Keys: EAM (the table), OUTFILE (default pot.tadah), SCAN (0.75 1.10),
 * MAXBASIS (512), TOLERANCE (1e-4 1e-3) and LATTICE (only for a table whose
 * header gives no crystal of fcc, bcc or hcp with a positive lattice
 * constant; refused otherwise). validate() checks the keys before the
 * table is read; run() reads the table, expands it, writes the potential
 * and prints the report (at VERBOSE 1 and above) and its WARNINGs.
 */
class ExpandEngine : public IEngine {
public:
  int run(tadah::mlip::Task &task) override;
  void validate(const tadah::mlip::Task &task) override;

  /** The settings of the keys of @p c, the crystal aside.
   *  @throws std::runtime_error naming the key and its value for a key of
   *  another command or a value out of its range. */
  static models::eam_expand::Settings settings(const core::Context &c);
};

}  // namespace engines
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_ENGINES_EXPAND_ENGINE_H
