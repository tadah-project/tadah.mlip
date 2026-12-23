// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_DETAIL_FIT_SWITCH_GUARD_H
#define TADAH_MLIP_DETAIL_FIT_SWITCH_GUARD_H

// Internal helper, not part of the public API: FORCE and STRESS of a
// configuration, set for one scope. They say what a fit fits, and the
// descriptor calculator reads them to decide whether it computes the
// derivatives of the descriptors: code that needs other descriptors than
// the fit sets them for its call of the calculator alone.

#include <tadah/core/context.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tadah {
namespace mlip {
namespace detail {

/** Sets @p key to @p value in @p ctx, replacing any stored value. */
inline void set_fit_switch(tadah::core::Context &ctx, const char *key,
                           bool value) {
  ctx.remove(key);
  ctx.add(key, std::string(value ? "true" : "false"));
}

/** Sets FORCE and/or STRESS on a context (a switch given as nullopt is left
 *  alone) and restores the exact prior state when the scope ends: the
 *  stored values as they were written, or the absence of the key, also when
 *  an exception leaves the scope. No other thread may read the context
 *  while the guard changes it: a guard opens and closes outside any
 *  parallel region. */
class ScopedFitSwitches {
public:
  ScopedFitSwitches(tadah::core::Context &ctx, std::optional<bool> force,
                    std::optional<bool> stress)
      : ctx_(ctx) {
    if (force) save_and_set("FORCE", *force);
    if (stress) save_and_set("STRESS", *stress);
  }

  ~ScopedFitSwitches() {
    for (auto it = saved_.rbegin(); it != saved_.rend(); ++it) {
      ctx_.remove(it->key);
      if (it->prior)
        for (const auto &v : *it->prior) ctx_.add(it->key, v);
    }
  }

  ScopedFitSwitches(const ScopedFitSwitches &) = delete;
  ScopedFitSwitches &operator=(const ScopedFitSwitches &) = delete;

private:
  struct Saved {
    const char *key;
    std::optional<std::vector<std::string>> prior;
  };

  void save_and_set(const char *key, bool value) {
    Saved s{key, std::nullopt};
    // has_stored, not contains(): contains() inserts the blueprint default,
    // so an absent key would come back stored.
    if (ctx_.has_stored(key)) s.prior = ctx_(key);
    saved_.push_back(std::move(s));
    set_fit_switch(ctx_, key, value);
  }

  tadah::core::Context &ctx_;
  std::vector<Saved> saved_;
};

}  // namespace detail
}  // namespace mlip
}  // namespace tadah
#endif
