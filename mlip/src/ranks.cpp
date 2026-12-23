// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fit/ranks.h>

#include <utility>

namespace tadah {
namespace mlip {
namespace fit {

namespace {

// The application's source of the ranks (set_rank_hook).
RankHook &rank_hook() {
  static RankHook hook;
  return hook;
}

}  // namespace

void set_rank_hook(RankHook hook) { rank_hook() = std::move(hook); }

Ranks program_ranks() {
  const RankHook &hook = rank_hook();
  return hook ? hook() : Ranks();
}

}  // namespace fit
}  // namespace mlip
}  // namespace tadah
