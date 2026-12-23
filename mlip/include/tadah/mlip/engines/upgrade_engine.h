// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_ENGINES_UPGRADE_ENGINE_H
#define TADAH_MLIP_ENGINES_UPGRADE_ENGINE_H

#include <tadah/mlip/engines/iengine.h>

namespace tadah {
namespace mlip {
namespace engines {

/**
 * @brief `tadah upgrade -p OLD -o NEW`: the potential OLD of an earlier
 *        release written in the current format as NEW
 *        (upgrade_potential()), with stage2_hotvar.tadah beside NEW for
 *        the --hotvar values of a nested fit, and its report on standard
 *        output (at VERBOSE 1 and above).
 *
 * `tadah upgrade --config OLD -o NEW`: the training configuration OLD with
 * each deprecated and retired item that a rule converts replaced
 * (upgrade_configuration()), its report on standard output (at VERBOSE 1
 * and above) and, when NEW keeps deprecated or retired items, a WARNING
 * that lists them on standard error and the status 1.
 *
 * Keys: POTENTIAL (-p) or CONFIG (--config), OUTFILE (-o), required, and
 * VERBOSE. validate() refuses another key and an output that is the file
 * read; run() reads OLD, writes NEW and prints the report. A refusal writes
 * nothing; so does a stage2_hotvar.tadah that cannot be opened, named in
 * the message. An existing NEW, or stage2_hotvar.tadah beside it, is
 * written over, and the report says so of stage2_hotvar.tadah.
 */
class UpgradeEngine : public IEngine {
public:
  int run(tadah::mlip::Task &task) override;
  void validate(const tadah::mlip::Task &task) override;
};

}  // namespace engines
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_ENGINES_UPGRADE_ENGINE_H
