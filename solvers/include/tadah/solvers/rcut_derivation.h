// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_RCUT_DERIVATION_H
#define TADAH_SOLVERS_RCUT_DERIVATION_H

// Cutoff support for knot-family potentials inside the HPO loop.
//
// A knot channel's basis vanishes C^4-smoothly at its largest knot, so its
// effective cutoff IS max(knot centre) and the RCUT2B/RCUTMB keys are
// derived quantities:
//  * per evaluation (update_context hook) the keys are re-derived from the
//    CURRENT grid values, so OPTIM'd knot positions move the cutoff with
//    them (the evaluation's Trainer is built from that context);
//  * the ONE-TIME neighbour build must be sized for the largest cutoff any
//    evaluation can reach — i.e. also the OPTIM upper bounds of the knot
//    grids, which the legacy RCUT-only scan missed (an OPTIM'd knot pushed
//    beyond the stated RCUT would silently outrun the prebuilt NN list).
// A knot channel is a line of one knot descriptor or a knot descriptor of
// a joined line (cutoff_channels.h), whose own RCUT entry is derived from
// its own knots.
// A support channel (D2_Blip5 under Cut_Dummy) is derived the same way:
// its cutoff is the end of its last support, max(c + 3/eta), and the
// one-time list covers the largest end the OPTIM boxes of its centres and
// widths reach (the largest centre with the smallest eta). So is the
// RADIUS of a DM_Embed density under CUTOFF TYPE NONE: the end of its last
// support, derived per candidate by models::write_embed_coordinates.
// Other bump (blip) channels are never touched: RCUT is authoritative there and
// never auto-extended. Their counterpart protection is the bump-support
// GATE — under a hard Cut_Dummy cutoff a truncated overhang (c + w/eta
// past RCUT) is an energy/force step at the cutoff. A SEED whose bumps
// spill is a hard startup error in every mode (validate_nfp_setup). OPTIM
// boxes: BUMPGATE STRICT hard-errors on a violating box corner (legacy);
// BUMPGATE CANDIDATE (default) errors only on a box with NO feasible
// point and rejects violating trials per evaluation BEFORE training
// (bump_support_gate.h, graded band-D). Either way no spilling trial is
// ever trained, and the prebuilt NN list needs no bump-side padding:
// nn_safe_rcutmax below covers every OPTIM RCUT high bound, so any in-box
// candidate the gate passes is inside the list (a candidate outside the
// box is not evaluated: box_penalty.h).

#include <cmath>
#include <string>

#include <tadah/core/context.h>
#include <tadah/solvers/cutoff_channels.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/models/descriptors/d_base.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/eam/pot_curve_edit.h>

namespace tadah {
namespace solvers {
namespace detail {

/** \brief Re-derive RCUT2B/RCUTMB from the CURRENT knot grids. Called from
 *  NFP_Host::update_context on every evaluation, so it is deliberately
 *  silent (the one-time user-facing explanation is logged by
 *  validate_nfp_setup at startup) and cheap (a max over the grid; no-op
 *  add/remove churn is avoided). The comparison is EXACT: Context text is
 *  lossless, so an unchanged cutoff compares equal, while any tolerance
 *  would make the cutoff depend on the evaluation history of the
 *  (persistent, per-thread) trainer context rather than on theta alone.
 *  Returns true when a key changed — Context::add refreshes
 *  RCUT2BMAX/RCUTMBMAX/RCUTMAX automatically. */
inline bool apply_knot_rcut_derivation(core::Context &ctx, bool knot2b,
                                       bool knotmb) {
  bool changed = false;
  auto apply = [&](const char *sfx) {
    /* knot and support channels alike (derived_channels) */
    for (const auto &ch : derived_channels(ctx, sfx)) {
      const auto d = models::potedit::derived_rcut(ch.context, sfx);
      if (d && set_channel_rcut(ctx, ch, *d)) changed = true;
    }
  };
  if (knot2b) apply("2B");
  if (knotmb) apply("MB");
  return changed;
}

/** \brief Cutoff for the ONE-TIME neighbour-list build: the stated RCUTMAX,
 *  any OPTIM RCUT2B/RCUTMB upper bounds (legacy behaviour), and — for knot
 *  channels — the OPTIM upper bounds of their CGRID2B/CGRIDMB entries (a
 *  knot moved to its bound IS the new effective cutoff and the prebuilt
 *  list must cover it); for support channels and DM_Embed densities under
 *  CUTOFF TYPE NONE, the largest end of a support the OPTIM boxes of the
 *  centres and widths reach. */
inline double nn_safe_rcutmax(const core::Context &master,
                              const NFPTargets &trg) {
  double rcutmax = master.get<double>("RCUTMAX");
  /* The OPTIM entries [first, first + count) of key (every entry by
   * default). */
  auto scan = [&](const std::string &key, std::size_t first = 0,
                  std::size_t count = static_cast<std::size_t>(-1)) {
    const auto it = trg.optimap.find(key);
    if (it == trg.optimap.end()) return;
    for (std::size_t i = first;
         i < it->second.opt.size() && i - first < count; ++i)
      if (it->second.opt[i] && it->second.highbound[i] > rcutmax)
        rcutmax = it->second.highbound[i];
  };
  scan("RCUT2B");
  scan("RCUTMB");
  for(const auto &kv:trg.optimap)
    if(kv.first.size()>=22 &&
       kv.first.compare(kv.first.size()-22,22,".DENSITY.CUTOFF.RADIUS")==0)
      scan(kv.first);
  for (const char *sfx : {"2B", "MB"}) {
    const std::string ckey = std::string("CGRID") + sfx;
    for (const auto &ch : knot_channels(master, sfx)) {
      if (!ch.joined) {
        scan(ckey);
        continue;
      }
      scan(ckey, ch.first(ckey),
           ch.context.contains(ckey) ? ch.context.size(ckey) : 0);
    }
  }
  /* The OPTIM entry i of key, its bound (high or low) when it is fitted,
   * else @p seed. */
  auto bound = [&](const std::string &key, std::size_t i, bool high,
                   double seed) {
    const auto it = trg.optimap.find(key);
    if (it == trg.optimap.end() || i >= it->second.opt.size() ||
        !it->second.opt[i])
      return seed;
    return high ? it->second.highbound[i] : it->second.lowbound[i];
  };
  /* Support channels: the end of the support of each bump at its largest
   * centre and smallest eta (a width low bound is > 0: the rules of the
   * bounds). */
  for (const char *sfx : {"2B", "MB"}) {
    const std::string ckey = std::string("CGRID") + sfx;
    const std::string skey = std::string("SGRID") + sfx;
    for (const auto &ch : support_channels(master, sfx)) {
      const auto w = models::potedit::bump_channel_halfwidth(ch.context, sfx);
      if (!w) continue;
      core::v_type mu, eta;
      models::D_Base::get_grid(ch.context, ckey, mu);
      models::D_Base::get_grid(ch.context, skey, eta);
      const std::size_t c0 = ch.first(ckey), s0 = ch.first(skey);
      for (std::size_t i = 0; i < mu.size() && i < eta.size(); ++i) {
        const double reach = bound(ckey, c0 + i, true, mu[i]) +
                             *w / bound(skey, s0 + i, false, eta[i]);
        if (reach > rcutmax) rcutmax = reach;
      }
    }
  }
  /* A DM_Embed density under CUTOFF TYPE NONE: the end of the support of
   * each density function at its largest centre and widest scale. */
  for (const auto &spec : models::embed_specs(master)) {
    if (spec.cutoff != "NONE") continue;
    const auto &d = spec.density;
    const std::string ckey = core::to_upper(spec.id + ".density.centres");
    const bool widths = d.coordinates == models::EmbedCoordinates::Widths;
    const std::string skey =
        core::to_upper(spec.id + (widths ? ".density.widths" : ".density.eta"));
    for (std::size_t i = 0; i < d.centres.size(); ++i) {
      models::EmbedComponent one = d;
      one.centres = {bound(ckey, i, true, d.centres[i])};
      if (d.basis != models::EmbedBasis::Knot5)
        one.scales = {bound(skey, i, widths, d.scales[i])};
      const double reach = one.centres[0] + models::embed_support(d.basis) /
                                                models::embed_eta(one, 0);
      if (reach > rcutmax) rcutmax = reach;
    }
  }
  return rcutmax;
}

} // namespace detail
} // namespace solvers
} // namespace tadah

#endif // TADAH_SOLVERS_RCUT_DERIVATION_H
