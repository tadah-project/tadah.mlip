// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_BUMP_SUPPORT_GATE_H
#define TADAH_SOLVERS_BUMP_SUPPORT_GATE_H

// Per-candidate bump-support gate (BUMPGATE CANDIDATE, the default).
//
// On a hard (Cut_Dummy) cutoff channel every compact bump must satisfy
//   c + w/eta <= RCUT
// or the truncated overhang is an energy/force STEP at the cutoff. The
// legacy startup gate (BUMPGATE STRICT) enforces this on the OPTIM box
// CORNER (CGRID high bound, SGRID low bound) — exact per index, since
// reach(c, eta) = c + w/eta is monotone in both — but rejects the whole
// box when only the corner region is infeasible, forcing users to shrink
// boxes until near-cutoff bumps degenerate into spikes.
//
// CANDIDATE mode instead allows the full boxes: startup errors only when a
// box contains NO feasible point, and this header supplies the per-
// evaluation test NFP_Host::operator() runs BEFORE any training work.
// Violating candidates return a graded band-D failure (rankable — the
// annealer keeps a slope back toward feasibility — but never publishable
// as best). The prebuilt NN list needs no padding: RCUT stays
// authoritative on bump channels and nn_safe_rcutmax covers every OPTIM
// RCUT high bound, so any in-box candidate this gate passes is inside the
// list (a candidate outside the box is not evaluated: box_penalty.h).
//
// The table is built ONCE (NFP_Host ctor) and arms only bumps whose box
// can actually violate — a config that passes the STRICT corner check
// arms nothing and evaluates byte-identically.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <tadah/core/context.h>
#include <tadah/core/number_format.h>
#include <tadah/core/utils.h>
#include <tadah/solvers/cutoff_channels.h>
#include <tadah/solvers/dloss_dtheta.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/models/descriptors/basis_kind.h>
#include <tadah/models/descriptors/d_base.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/eam/pot_curve_edit.h>

namespace tadah {
namespace solvers {
namespace detail {

/** \brief Effective truncation cutoff of one channel (RCUT{sfx}MAX
 *  semantics: the cutoff object truncates at the max over the per-pair
 *  RCUT list). Non-OPT'd entries contribute their config value to
 *  fixed_max; OPT'd entries contribute their sampled value at eval time
 *  (flat_idx) and their bounds to the reachable range. */
struct BindingRcut {
  /* max over non-OPT'd RCUT entries; -inf when EVERY entry is OPT'd */
  double fixed_max = -std::numeric_limits<double>::infinity();
  /* flat theta indices of OPT'd RCUT{sfx} entries */
  std::vector<long> flat_idx;
  /* worst / best cutoff any candidate can carry:
   *   min_reachable = max(fixed_max, max_j lowbound[j])
   *   max_reachable = max(fixed_max, max_j highbound[j]) */
  double min_reachable = -std::numeric_limits<double>::infinity();
  double max_reachable = -std::numeric_limits<double>::infinity();
};

/** \brief The centres and widths of a bump channel (@p ckey, @p skey),
 *  read as its descriptor reads them (D_Base::get_grid). A channel whose
 *  grids cannot be read, or do not pair up, cannot build its descriptor:
 *  that is an error naming the key, not a channel to skip
 *  (validate_nfp_setup refuses such a configuration first). */
inline std::pair<core::v_type, core::v_type>
read_bump_grids(const core::Context &ctx, const std::string &ckey,
                const std::string &skey) {
  std::pair<core::v_type, core::v_type> g;
  for (const auto &[key, out] :
       {std::pair<const std::string &, core::v_type &>{ckey, g.first},
        std::pair<const std::string &, core::v_type &>{skey, g.second}}) {
    try {
      models::D_Base::get_grid(ctx, key, out);
    } catch (const std::exception &e) {
      throw std::runtime_error("BUMPGATE: " + key + " cannot be read: " +
                               e.what());
    }
  }
  if (g.first.empty() || g.first.size() != g.second.size())
    throw std::runtime_error(
        "BUMPGATE: " + ckey + " has " + std::to_string(g.first.size()) +
        " value(s) and " + skey + " " + std::to_string(g.second.size()) +
        ", which do not pair");
  return g;
}

/** \brief The BindingRcut of the RCUT`sfx` values of @p ctx: a whole
 *  configuration, or the own context of a descriptor of a joined line
 *  (cutoff_channels.h), whose value i is entry @p first + i of the whole
 *  key, as an OPTIM line numbers it. */
inline BindingRcut derive_binding_rcut(const core::Context &ctx,
                                       const NFPTargets &trg,
                                       const std::string &sfx,
                                       std::size_t first = 0) {
  BindingRcut rc;
  const std::string rkey = std::string("RCUT") + sfx;
  if (!ctx.contains(rkey) || ctx.size(rkey) == 0) return rc;

  /* the per-pair RCUT list (or its one value), as the cutoff reads it */
  core::v_type rvals;
  try {
    models::D_Base::get_grid(ctx, rkey, rvals);
  } catch (const std::exception &e) {
    throw std::runtime_error("BUMPGATE: " + rkey + " cannot be read: " +
                             e.what());
  }
  if (rvals.empty())
    throw std::runtime_error("BUMPGATE: " + rkey + " has no value");

  /* the OPTIM entry of rkey (OPTIM keys are upper-cased at parse; the
   * density gates' reach shares this range) */
  const auto itr = trg.optimap.find(rkey);
  const bool has_opt = itr != trg.optimap.end();

  /* flat theta indices come from the one shared flattening contract */
  const auto prefs = make_param_ref_table(trg);

  for (std::size_t i = 0; i < rvals.size(); ++i) {
    const std::size_t e = first + i;  // its entry of the whole key
    const bool opt = has_opt && e < itr->second.opt.size() &&
                     itr->second.opt[e];
    if (opt) {
      for (const auto &r : prefs)
        if (r.theta_name == itr->first && r.token == e)
          rc.flat_idx.push_back(static_cast<long>(r.flat_idx));
      rc.min_reachable = std::max(rc.min_reachable, itr->second.lowbound[e]);
      rc.max_reachable = std::max(rc.max_reachable, itr->second.highbound[e]);
    } else {
      rc.fixed_max = std::max(rc.fixed_max, rvals[i]);
    }
  }
  rc.min_reachable = std::max(rc.min_reachable, rc.fixed_max);
  rc.max_reachable = std::max(rc.max_reachable, rc.fixed_max);
  return rc;
}

/** \brief The compact density of a DM_Embed block (Blip, Blip5,
 *  WendlandC2, WendlandC4) under a CUTOFF TYPE below C^3 at its RADIUS (the
 *  order of its zero there below 4): its function i reaches
 *  c_i + w/eta_i, with eta_i the value i of the ETA line, or 1 over the
 *  value i of a WIDTHS line. A density of CUTOFF TYPE NONE has its RADIUS
 *  at the end of its last support in every candidate
 *  (models::write_embed_coordinates), and one C^3 at RADIUS needs no
 *  check: neither is listed. */
struct EmbedBumpChannel {
  std::string id;               /* the ID of the block */
  std::string cname, sname, rname;  /* as a FIT line names them:
                                       ta.density.centres, ta.density.eta
                                       (or .widths), ta.density.cutoff.radius */
  std::string ckey, skey, rkey; /* the same, upper case: the OPTIM keys */
  double w = 0.0;               /* Blip 2, Blip5 3, Wendland 1 */
  bool widths = false;          /* the scales are widths: eta = 1/width */
  core::v_type mu, scales;
  double radius = 0.0;
};

inline std::vector<EmbedBumpChannel>
embed_bump_channels(const core::Context &ctx) {
  std::vector<EmbedBumpChannel> out;
  if (ctx.blocks("DESCRIPTOR").empty()) return out;
  for (const auto &spec : models::embed_specs(ctx)) {
    if (spec.cutoff == "NONE") continue;
    const auto &d = spec.density;
    const double w = models::embed_support(d.basis);
    if (!(w > 0.0) || !std::isfinite(w)) continue;
    if (models::potedit::cutoff_zero_order(spec.cutoff, spec.radius) >
        models::smoothness::required)
      continue;  /* a cutoff C^3 at RADIUS: no gate */
    EmbedBumpChannel ch;
    ch.id = spec.id;
    ch.widths = d.coordinates == models::EmbedCoordinates::Widths;
    ch.cname = spec.id + ".density.centres";
    ch.sname = spec.id + (ch.widths ? ".density.widths" : ".density.eta");
    ch.rname = spec.id + ".density.cutoff.radius";
    ch.ckey = core::to_upper(ch.cname);
    ch.skey = core::to_upper(ch.sname);
    ch.rkey = core::to_upper(ch.rname);
    ch.w = w;
    ch.mu = d.centres;
    ch.scales = d.scales;
    ch.radius = spec.radius;
    out.push_back(std::move(ch));
  }
  return out;
}

/** \brief The BindingRcut of the RADIUS of the density of @p ch: its one
 *  value, fixed or fitted. */
inline BindingRcut embed_binding_rcut(const EmbedBumpChannel &ch,
                                      const NFPTargets &trg) {
  BindingRcut rc;
  const auto itr = trg.optimap.find(ch.rkey);
  if (itr != trg.optimap.end() && !itr->second.opt.empty() &&
      itr->second.opt[0]) {
    for (const auto &r : make_param_ref_table(trg))
      if (r.theta_name == itr->first && r.token == 0)
        rc.flat_idx.push_back(static_cast<long>(r.flat_idx));
    rc.min_reachable = itr->second.lowbound[0];
    rc.max_reachable = itr->second.highbound[0];
  } else {
    rc.fixed_max = ch.radius;
    rc.min_reachable = rc.max_reachable = ch.radius;
  }
  return rc;
}

/** \brief One bump channel under a cutoff below C^3 at its radius (the
 *  order of its zero there below 4: Cut_Dummy, Cut_Cos, ...) with the bumps
 *  that can violate c + w/eta <= rcut for SOME candidate in the OPTIM
 *  boxes. */
struct BumpGateChannel {
  std::string ckey, skey, rkey;  /* "CGRID2B"/"SGRID2B"/"RCUT2B" or MB */
  double w = 0.0;                /* half-width units: Blip 2, Blip5 3 */
  /* the scales are widths (a DM_Embed density with a WIDTHS line):
   * eta = 1/width, so s_flat and s_fix below hold a width */
  bool widths = false;
  BindingRcut rcut;
  struct Bump {
    long c_flat = -1;            /* flat theta idx of the centre, or -1 */
    double c_fix = 0.0;          /*   fixed (seed) centre when c_flat < 0 */
    long s_flat = -1;            /* flat theta idx of eta, or -1 */
    double s_fix = 0.0;          /*   fixed (seed) eta when s_flat < 0 */
    std::size_t index = 0;       /* 0-based entry of the whole CGRID key */
  };
  std::vector<Bump> bumps;
};

/** \brief Build the per-candidate gate table. Empty result = nothing can
 *  ever violate (cutoffs C^3 at their radius, non-bump bases, or fully-feasible
 *  boxes) — the caller skips the per-eval check entirely. Bumps that are
 *  fully static (centre, eta AND every RCUT entry non-OPT'd) are the seed
 *  check's job and are never armed. */
inline std::vector<BumpGateChannel>
build_bump_gate_table(const core::Context &ctx, const NFPTargets &trg) {
  std::vector<BumpGateChannel> tbl;
  const auto prefs = make_param_ref_table(trg);
  auto flat_of = [&prefs](const std::string &key, std::size_t i) -> long {
    for (const auto &r : prefs)
      if (r.theta_name == key && r.token == i)
        return static_cast<long>(r.flat_idx);
    return -1;
  };

  /* Each bump channel: a line of one bump descriptor, or a bump
   * descriptor of a joined line with its own centres, widths and cutoff
   * (cutoff_channels.h), whose value i of a key is its entry first + i. */
  for (const char *sfx : {"2B", "MB"}) {
    for (const auto &bc : bump_channels(ctx, sfx)) {
      const core::Context &own = bc.context;
      const auto wopt = models::potedit::bump_channel_halfwidth(own, sfx);
      if (!wopt) continue;
      if (models::potedit::channel_cutoff_zero_order(own, sfx) >
          models::smoothness::required)
        continue;  /* a cutoff C^3 at RCUT (cutoffs.h): no gate */
      BumpGateChannel ch;
      ch.w = *wopt;
      ch.ckey = std::string("CGRID") + sfx;
      ch.skey = std::string("SGRID") + sfx;
      ch.rkey = std::string("RCUT") + sfx;
      const auto [mu, eta] = read_bump_grids(own, ch.ckey, ch.skey);
      const std::size_t c0 = bc.first(ch.ckey), s0 = bc.first(ch.skey);

      ch.rcut = derive_binding_rcut(own, trg, sfx, bc.rcut_index());
      if (!std::isfinite(ch.rcut.min_reachable)) continue;
      const double tol = models::bump_rcut_tol(ch.rcut.min_reachable);

      const auto itc = trg.optimap.find(ch.ckey);
      const auto its = trg.optimap.find(ch.skey);
      for (std::size_t i = 0; i < mu.size(); ++i) {
        const std::size_t ci = c0 + i, si = s0 + i;  // entries of the keys
        /* A radial bump width is > 0, seed and OPTIM box alike:
         * validate_nfp_setup refuses a seed width <= 0 and NFPTargets a box
         * low bound <= 0 (models::optim_low_bound_rule). */
        const bool s_opt_i = its != trg.optimap.end() &&
                             si < its->second.opt.size() && its->second.opt[si];
        const double w_seed = eta[i];
        const double w_lo = s_opt_i ? its->second.lowbound[si] : w_seed;
        if (!(w_seed > 0.0) || !(w_lo > 0.0))
          throw std::logic_error(
              "internal error: BUMPGATE: " + bc.prefix() + ch.skey + " (" +
              std::to_string(si + 1) + ") = " + core::to_string(w_seed) +
              (s_opt_i ? " (low bound " + core::to_string(w_lo) + ")"
                       : std::string()) +
              ": a radial bump width must be > 0 (validate_nfp_setup and the "
              "rules of the bounds refuse it)");
        BumpGateChannel::Bump b;
        b.index = ci;
        b.c_fix = mu[i];
        b.s_fix = eta[i];
        const bool c_opt = itc != trg.optimap.end() &&
                           ci < itc->second.opt.size() && itc->second.opt[ci];
        if (c_opt) b.c_flat = flat_of(ch.ckey, ci);
        if (s_opt_i) b.s_flat = flat_of(ch.skey, si);
        if (b.c_flat < 0 && b.s_flat < 0 && ch.rcut.flat_idx.empty())
          continue;  /* fully static: the startup seed check owns this bump */

        /* Arm only when the WORST corner (max centre, min eta, min rcut)
         * violates — otherwise no candidate in the boxes can spill and the
         * per-eval check would be dead weight. */
        const double c_hi = b.c_flat >= 0 ? itc->second.highbound[ci] : b.c_fix;
        if (c_hi + ch.w / w_lo <= ch.rcut.min_reachable + tol) continue;
        ch.bumps.push_back(b);
      }
      if (!ch.bumps.empty()) tbl.push_back(std::move(ch));
    }
  }
  /* The compact density of each DM_Embed block under a cutoff below C^3
   * at its RADIUS (embed_bump_channels): one value per key, its entry i
   * the function i of the density. */
  for (const auto &ec : embed_bump_channels(ctx)) {
    BumpGateChannel ch;
    ch.w = ec.w;
    ch.widths = ec.widths;
    ch.ckey = ec.ckey;
    ch.skey = ec.skey;
    ch.rkey = ec.rkey;
    ch.rcut = embed_binding_rcut(ec, trg);
    const double tol = models::bump_rcut_tol(ch.rcut.min_reachable);
    const auto itc = trg.optimap.find(ch.ckey);
    const auto its = trg.optimap.find(ch.skey);
    for (std::size_t i = 0; i < ec.mu.size() && i < ec.scales.size(); ++i) {
      BumpGateChannel::Bump b;
      b.index = i;
      b.c_fix = ec.mu[i];
      b.s_fix = ec.scales[i];
      const bool c_opt = itc != trg.optimap.end() &&
                         i < itc->second.opt.size() && itc->second.opt[i];
      const bool s_opt = its != trg.optimap.end() &&
                         i < its->second.opt.size() && its->second.opt[i];
      if (c_opt) b.c_flat = flat_of(ch.ckey, i);
      if (s_opt) b.s_flat = flat_of(ch.skey, i);
      if (b.c_flat < 0 && b.s_flat < 0 && ch.rcut.flat_idx.empty())
        continue;  /* fully static: the startup seed check owns this bump */
      /* the worst corner: the largest centre and the widest function (the
       * smallest eta, or the largest width) */
      const double c_hi = c_opt ? itc->second.highbound[i] : b.c_fix;
      const double x_worst =
          s_opt ? (ec.widths ? its->second.highbound[i]
                             : its->second.lowbound[i])
                : b.s_fix;
      const double eta_worst = ec.widths ? 1.0 / x_worst : x_worst;
      if (c_hi + ch.w / eta_worst <= ch.rcut.min_reachable + tol) continue;
      ch.bumps.push_back(b);
    }
    if (!ch.bumps.empty()) tbl.push_back(std::move(ch));
  }
  /* A DM_Embed density under CUTOFF TYPE NONE has no bump to gate: its
   * RADIUS is the end of its last support in every candidate
   * (models::write_embed_coordinates). */
  return tbl;
}

/** \brief The per-candidate test. Returns 0 when every armed bump is
 *  feasible at p; otherwise the summed scale-free overhang
 *  sum_violating (c + w/eta - rcut) / (w/eta) — additive across bumps and
 *  strictly monotone in every violating coordinate, so within the graded
 *  band any move that shrinks any violation is strictly downhill.
 *  A width eta <= 0 (only an optimiser that leaves the OPTIM box, whose
 *  width low bound is > 0, evaluates one) has no support edge and is a
 *  violation too: it counts 1 - eta rcut / w, the continuation of the
 *  overhang measure (which tends to 1 as eta -> 0+), growing as eta falls;
 *  a NaN width counts +inf (the top of the graded band).
 *  p is the REAL-space theta vector (optimizers call host(sp.out(x))). */
template <class ParamVec>
inline double bump_gate_violation(const std::vector<BumpGateChannel> &tbl,
                                  const ParamVec &p) {
  double v = 0.0;
  for (const auto &ch : tbl) {
    double rcut = ch.rcut.fixed_max;
    for (long j : ch.rcut.flat_idx) rcut = std::max(rcut, p(j));
    const double tol = models::bump_rcut_tol(rcut);
    for (const auto &b : ch.bumps) {
      const double c = b.c_flat >= 0 ? p(b.c_flat) : b.c_fix;
      const double x = b.s_flat >= 0 ? p(b.s_flat) : b.s_fix;
      if (!(x > 0.0)) {
        v += std::isnan(x) ? std::numeric_limits<double>::infinity()
                           : 1.0 - x * rcut / ch.w;
        continue;
      }
      const double eta = ch.widths ? 1.0 / x : x;
      const double reach = c + ch.w / eta;
      if (reach > rcut + tol) v += (reach - rcut) * eta / ch.w;
    }
  }
  return v;
}

/** \brief The journal text of a BUMPGATE reject, with the violation @p v
 *  (bump_gate_violation) in the shortest round-trip form
 *  (core::format_roundtrip): exact, and a v below 5e-7 does not read 0. */
inline std::string bump_gate_reject_what(double v) {
  return "BUMPGATE rejected the candidate (c + w/eta past the cutoff, "
         "violation=" +
         core::format_roundtrip(v) + ")";
}

} // namespace detail
} // namespace solvers
} // namespace tadah

#endif // TADAH_SOLVERS_BUMP_SUPPORT_GATE_H
