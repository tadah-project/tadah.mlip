// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_ENGINES_EXPORT_ENGINE_H
#define TADAH_MLIP_ENGINES_EXPORT_ENGINE_H

#include <tadah/mlip/engines/iengine.h>
#include <tadah/models/eam/eam_setfl_write.h>

namespace tadah {
namespace mlip {
namespace engines {

/**
 * @brief `tadah export`: a potential of the EAM form (models::EamForm)
 *        written as a setfl file for pair_style eam/alloy or eam/fs
 *        (models::eam_export::write_setfl), with the errors of LAMMPS's
 *        interpolation.
 *
 * Keys: POTENTIAL (-p), OUTFILE (-o), STYLE (alloy or fs, default alloy),
 * NR and NRHO (10000 each), RHOMAX and LATTICE. validate() checks the keys
 * before the potential is read; run() reads it, writes the file and
 * prints the report (at VERBOSE 1 and above).
 */
class ExportEngine : public IEngine {
public:
  int run(tadah::mlip::Task &task) override;
  void validate(const tadah::mlip::Task &task) override;

  /** The settings of the keys of @p c, the source aside.
   *  @throws std::runtime_error naming the key and its value for a key of
   *  another command or a value out of its range. */
  static models::eam_export::Settings settings(const core::Context &c);
};

}  // namespace engines
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_ENGINES_EXPORT_ENGINE_H
