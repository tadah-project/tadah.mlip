// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_ENGINES_ANALYSIS_CHECK_BOUNDS_ENGINE_H
#define TADAH_MLIP_ENGINES_ANALYSIS_CHECK_BOUNDS_ENGINE_H

#include <tadah/mlip/engines/iengine.h>

namespace tadah {
namespace mlip {
namespace engines {

/** `tadah analysis check_bounds`. Reads the FIT lines with bounds of the
 *  stages of a configuration with a FITMODE block, samples the corners of
 *  their bounds, runs the pre-flight audit at each corner. Returns non-zero
 *  exit code if any corner fails. A configuration file without the block
 *  is refused, and the configuration with the block is printed on standard
 *  output: with a target file of the retired option --hpotarget or of an
 *  HPOTARGET line, its OPTIM and FIT lines in STAGE2. */
class AnalysisCheckBoundsEngine final : public IEngine {
 public:
  void validate(const tadah::mlip::Task& task) override;
  int  run(tadah::mlip::Task& task) override;
};

}  // namespace engines
}  // namespace mlip
}  // namespace tadah

#endif
