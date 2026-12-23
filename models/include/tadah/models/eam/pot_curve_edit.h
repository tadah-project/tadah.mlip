// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_EAM_POT_CURVE_EDIT_H
#define TADAH_MODELS_EAM_POT_CURVE_EDIT_H

// The cutoffs of the knot and bump channels of a potential Context (a
// D2_Knot5 / D2_Blip / D2_Blip5 two-body descriptor, a DM_REAM many-body
// descriptor), and the RCUT contract the commands that fit or evaluate a
// potential follow:
// - Knot channels: the basis vanishes C^4-smoothly at its own largest knot,
//   so the TRUE effective cutoff IS max(knot centre) and RCUT2B/RCUTMB are
//   DERIVED quantities -- `derived_knot_rcut` computes them and
//   `normalize_knot_rcut` rewrites any stated value that differs (warning
//   when the gap is real, or under a smooth cutoff, where pair_style tadah
//   still reads the stated value). Moving RCUT anywhere >= max knot is
//   prediction-exact under a hard cutoff only: a smooth cutoff's f_c(r)
//   depends on RCUT for every pair.
// - D2_Blip5 under a discontinuous cutoff (Cut_Dummy): its bumps vanish
//   C^4-smoothly at the ends of their supports, so a fit DERIVES RCUT2B as
//   the end of the last support (`derived_support_rcut`), as for a knot
//   channel; `normalize_knot_rcut` rewrites a stated value that differs. A
//   potential keeps its stated value (`normalize_potential_knot_rcut`).
// - Other blip channels: RCUT is AUTHORITATIVE and is never auto-changed.
//   Under a discontinuous cutoff (Cut_Dummy) a bump whose support crosses RCUT is
//   hard-truncated mid-tail -> phi(RCUT) != 0 -> an energy/force step at the
//   cutoff, so hpo's startup checks enforce `c + w/eta <= RCUT` as a hard
//   error (`bump_channel_halfwidth`). READING an existing fitted pot stays
//   warn-only: spilled pots exist and their truncation is part of the
//   fitted model. Other cutoffs damp any overhang to zero at RCUT, so the
//   energy has no step there; below a zero of order 4
//   (`channel_cutoff_zero_order`: Cut_Cos, Cut_Poly, ...) the potential is
//   below C^3 at RCUT, which the startup checks warn of.

#include <cstddef>
#include <optional>
#include <memory>
#include <tadah/models/cutoffs.h>
#include <string>
#include <utility>
#include <vector>

#include <tadah/core/context.h>
#include <tadah/core/logger.h>
#include <tadah/models/descriptors/basis_kind.h>
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/descriptors/dm/rhoform.h>

namespace tadah {
namespace models {
namespace potedit {

/** \brief Effective cutoff of a knot channel, from the pot Context alone.
 *  suffix is "2B" (TYPE2B family + CGRID2B) or "MB" (DM_REAM bcode +
 *  CGRIDMB). Returns max knot centre for knot channels; std::nullopt for
 *  bump families or when the channel keys are absent. */
std::optional<double> derived_knot_rcut(const core::Context &ctx,
                                        const std::string &suffix);

/** \brief Effective cutoff of a D2_Blip5 line under a cutoff with a step
 *  (channel_cutoff_is_discontinuous: Cut_Dummy, or no RCTYPE2B), from the
 *  Context alone: the end of its last support, max_k(c_k + 3/eta_k) over
 *  CGRID2B and SGRID2B. Its bumps vanish C^4-smoothly at the ends of their
 *  supports, so that cutoff gives the energies of every larger one, and a
 *  smaller one would cut a bump with a step. std::nullopt for suffix "MB",
 *  for another descriptor or cutoff, and for grids that cannot be read, do
 *  not pair or hold a width that is not finite and > 0 (their own errors,
 *  where the descriptor is built). */
std::optional<double> derived_support_rcut(const core::Context &ctx,
                                           const std::string &suffix);

/** \brief The cutoff a fit derives for the channel: derived_knot_rcut(),
 *  else derived_support_rcut(). */
std::optional<double> derived_rcut(const core::Context &ctx,
                                   const std::string &suffix);

/** \brief F2 normalisation of a configuration to fit (train, hpo startup,
 *  analysis check_bounds; a potential evaluated with its coefficients takes
 *  normalize_potential_knot_rcut): for each KNOT channel, and each D2_Blip5
 *  channel under Cut_Dummy, compare the stated RCUT2B/RCUTMB against
 *  `derived_rcut` and, whenever they differ at
 *  all (exact comparison), rewrite the key in ctx (RCUT*MAX follows via
 *  Context internal-key derivation), so every consumer uses the same
 *  cutoff. A difference above 1e-9 relative is logged as a WARNING, a
 *  smaller one (e.g. the ~3e-13 gap of <= 1.5.0 knot pots) at INFO; both
 *  prefixed with `who`. Under a smooth cutoff (not
 *  `channel_cutoff_is_discontinuous`) any difference is a WARNING that
 *  also says pair_style tadah reads the stated value (LAMMPS then differs
 *  from train/predict/hpo on that file until it is re-written). On a
 *  D2_mJoin or DM_mJoin line each knot descriptor's own RCUT value is
 *  derived from its own knots (D_mJoin::parse_context) and the message
 *  names it ("TYPE2B descriptor 1 (D2_Knot5): "), without the pair_style
 *  note (tadah predict and LAMMPS take the cutoffs a potential file states
 *  for a joined line). Other bump channels are never modified. The RADIUS
 *  of each DM_Embed density under CUTOFF TYPE NONE is set to the end of its
 *  last support (derive_embed_radii), with a note of the same levels when
 *  it differs. Returns true if anything changed. */
bool normalize_knot_rcut(core::Context &ctx, const std::string &who);

/** \brief One message of normalize_knot_rcut: its level (WARNING or INFO)
 *  and its text, which the logging form prints. */
struct KnotRcutNote {
  core::LogLevel level = core::LogLevel::INFO;
  std::string text;
};

/** \brief normalize_knot_rcut that appends its messages to @p notes instead
 *  of logging them, for a caller that reports them itself (tadah hpo writes
 *  them to its journal). */
bool normalize_knot_rcut(core::Context &ctx, const std::string &who,
                         std::vector<KnotRcutNote> &notes);

/** \brief normalize_knot_rcut for a potential that is evaluated with its
 *  coefficients (tadah predict): the cutoff of a line
 *  of one knot descriptor is rewritten as normalize_knot_rcut rewrites it
 *  (every fit of such a line derives it, so its coefficients were fitted
 *  with the derived value), and the stated cutoffs of a D2_mJoin or
 *  DM_mJoin line are kept: its coefficients were fitted with them (every
 *  fit before Tadah! 2.0.0 kept them; a fit now writes the derived ones),
 *  and pair_style tadah reads them. The stated cutoff of a D2_Blip5 line
 *  and the RADIUS of a DM_Embed density are kept: a potential fitted
 *  before they were derived may hold a larger one, and its tables in
 *  pair_style tadah span it. Logs as the two-argument form; returns true
 *  if anything changed. */
bool normalize_potential_knot_rcut(core::Context &ctx, const std::string &who);

/** \brief Support half-width w of a BUMP channel, from the pot Context alone:
 *  bump k spans [c_k - w/eta_k, c_k + w/eta_k]. suffix is "2B" (TYPE2B
 *  D2_Blip -> 2, D2_Blip5 -> 3) or "MB" (DM_REAM density, bcode 0 -> 2,
 *  bcode 3 -> 3). std::nullopt for knot/Gaussian channels or when the channel
 *  keys are absent (malformed channels are not policed here). The
 *  Context-level twin of `derived_knot_rcut` for the bump families. */
std::optional<double> bump_channel_halfwidth(const core::Context &ctx,
                                             const std::string &suffix);

/** \brief The order of the zero of the channel's cutoff function at its
 *  radius (Cut_Base::zero_order): 0 for the step of Cut_Dummy, 2 for
 *  Cut_Cos, smoothness::infinite for Cut_PT. The cutoff RCTYPE{suffix} is
 *  built at the channel's RCUT{suffix}MAX, or its first RCUT{suffix} value.
 *  RCTYPE{suffix} absent matches the D2_Base/DM_Base constructor default
 *  (Cut_Dummy): 0; an unknown cutoff name or a missing radius is
 *  conservatively a step: 0. A bump reaching past the radius is
 *  C^(order - 1) there, below C^3 for an order below 4 (the bump-support
 *  checks of nested fitting). */
int channel_cutoff_zero_order(const core::Context &ctx,
                              const std::string &suffix);

/** \brief The order of the zero of the cutoff @p name (a cutoff of the
 *  registry, Cut_Dummy ... Cut_PT) at its radius @p rcut, as
 *  channel_cutoff_zero_order() gives it for a channel: the cutoff of the
 *  density of a DM_Embed block (CUTOFF TYPE, RADIUS). An unknown name is
 *  conservatively a step: 0. */
int cutoff_zero_order(const std::string &name, double rcut);

/** \brief True when the channel's cutoff function is a hard step:
 *  channel_cutoff_zero_order() is 0 (Cut_Dummy, an absent RCTYPE{suffix}).
 *  Gates the bump-support-vs-RCUT hard errors. */
bool channel_cutoff_is_discontinuous(const core::Context &ctx,
                                     const std::string &suffix);

}  // namespace potedit
}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_EAM_POT_CURVE_EDIT_H
