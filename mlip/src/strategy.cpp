// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fit/single_strategy.h>
#include <tadah/mlip/fit/strategy.h>

#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace tadah {
namespace mlip {
namespace fit {

namespace {

// The builders of the strategies; SINGLE is there in every build.
std::unordered_map<std::string, StrategyRegistry::Builder> &builders() {
  static std::unordered_map<std::string, StrategyRegistry::Builder> reg{
      {"SINGLE", [] { return std::make_unique<SingleStrategy>(); }}};
  return reg;
}

// The strategies this program was built without, with the message that
// says why (registerNotBuilt); a name is in at most one of the two
// registries.
std::unordered_map<std::string, std::string> &not_built() {
  static std::unordered_map<std::string, std::string> reg;
  return reg;
}

}  // namespace

std::unique_ptr<Strategy> StrategyRegistry::create(const std::string &name) {
  const auto &nb = not_built();
  const auto refused = nb.find(name);
  if (refused != nb.end()) throw std::runtime_error(refused->second);
  const auto &reg = builders();
  const auto it = reg.find(name);
  if (it == reg.end()) return nullptr;
  return it->second();
}

void StrategyRegistry::registerStrategy(const std::string &name,
                                        Builder builder) {
  not_built().erase(name);
  builders()[name] = std::move(builder);
}

void StrategyRegistry::registerNotBuilt(const std::string &name,
                                        const std::string &message) {
  builders().erase(name);
  not_built()[name] = message;
}

std::string StrategyRegistry::notBuiltMessage(const std::string &name) {
  const auto &nb = not_built();
  const auto it = nb.find(name);
  return it == nb.end() ? std::string() : it->second;
}

}  // namespace fit
}  // namespace mlip
}  // namespace tadah
