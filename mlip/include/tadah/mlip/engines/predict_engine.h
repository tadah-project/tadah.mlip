// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_ENGINES_PREDICT_ENGINE_H
#define TADAH_MLIP_ENGINES_PREDICT_ENGINE_H

#include <tadah/core/context.h>
#include <tadah/mlip/engines/iengine.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_readers/istructure_reader.h>

#include <string>

namespace tadah {
namespace mlip {
namespace engines {

/**
 * @brief The structure of @p source (STRUCTURE), read by @p reader, as a
 *        prediction takes it: with eweight 0 when the source gives no
 *        energy, so that the energy filter (EFILTER) does not read one.
 */
Structure read_structure_to_predict(IStructureReader &reader,
                                    const std::string &source);

/**
 * @brief Provides core prediction functionality.
 */
class PredictEngine: public IEngine {
public:
  int run(tadah::mlip::Task &task) override;
  void validate(const tadah::mlip::Task &task) override;
};

} // namespace engines
} // namespace mlip
} // namespace tadah

#endif // TADAH_MLIP_ENGINES_PREDICT_ENGINE_H
