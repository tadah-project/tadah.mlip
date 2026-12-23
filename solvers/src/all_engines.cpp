// SPDX-License-Identifier: LGPL-2.1-or-later

#include <tadah/mlip/fit/strategy.h>
#include <tadah/mlip/fit/writer.h>

#include <tadah/solvers/engines/all_engines.h>
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/nested_writer.h>

#include <stdexcept>
#include <iostream>

namespace tadah {
namespace solvers {
namespace engines {

void registerAllSolversEngines() {
  // The strategy that tadah train runs for a FITMODE block with STRATEGY
  // NFP, whose stage 2 holds the blocks and keys of this module.
  mlip::fit::StrategyRegistry::registerStrategy(
      "NFP", [] { return std::make_unique<NfpStrategy>(); });
  static const bool entries_added = [] {
    mlip::fit::add_module_entries(fitmode_entries());
    return true;
  }();
  (void)entries_added;
  // The writer of a configuration reads the target file and the
  // validation configuration of a nested fit with this module.
  mlip::fit::set_nested_reader(nested_lines);
}

} // namespace engines
} // namespace solvers
} // namespace tadah
