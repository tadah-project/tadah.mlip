// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/eam/pot_curve_edit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

#include <memory>

#include <tadah/core/finite.h>
#include <tadah/core/logger.h>
#include <tadah/core/registry.h>
#include <tadah/models/cut_all.h>
#include <tadah/models/descriptors/basis_dispatch.h>
#include <tadah/models/descriptors/d_base.h>
#include <tadah/models/descriptors/d_mjoin.h>
#include <tadah/models/descriptors/d2/d2_blip.h>
#include <tadah/models/descriptors/d2/d2_blip5.h>
#include <tadah/models/descriptors/d2/d2_knot5.h>
#include <tadah/models/descriptors/dm/dm_ream.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/descriptors/dm/ream_density.h>
#include <tadah/models/descriptors/dm/rhoform.h>
#include <tadah/core/number_format.h>

namespace tadah {
namespace models {
namespace potedit {

namespace {

std::vector<double> read_grid(const core::Context &c, const std::string &key) {
  core::v_type v;
  D_Base::get_grid(c, key, v);
  return std::vector<double>(v.begin(), v.end());
}

}  // namespace

std::optional<double> derived_knot_rcut(const core::Context &ctx,
                                        const std::string &suffix) {
  try {
    if (suffix == "2B") {
      if (!ctx.contains("TYPE2B") || !ctx.contains("CGRID2B") ||
          ctx.size("CGRID2B") == 0)
        return std::nullopt;
      if (ctx.get<std::string>("TYPE2B", 0) != "D2_Knot5") return std::nullopt;
      const auto g = read_grid(ctx, "CGRID2B");
      return *std::max_element(g.begin(), g.end());
    }
    if (suffix == "MB") {
      if (!ctx.contains("TYPEMB") || !ctx.contains("CGRIDMB") ||
          ctx.size("CGRIDMB") == 0)
        return std::nullopt;
      if (ctx.get<std::string>("TYPEMB", 0) != "DM_REAM") return std::nullopt;
      if (basis_kind_from_code(ctx.get<int>("TYPEMB", 1)) != BasisKind::Knot5)
        return std::nullopt;
      const auto g = read_grid(ctx, "CGRIDMB");
      return *std::max_element(g.begin(), g.end());
    }
  } catch (const std::exception &) {
    return std::nullopt;  // malformed channel: not ours to police here
  }
  throw std::invalid_argument("derived_knot_rcut: suffix must be 2B or MB");
}

std::optional<double> derived_support_rcut(const core::Context &ctx,
                                           const std::string &suffix) {
  if (suffix == "MB") return std::nullopt;
  if (suffix != "2B")
    throw std::invalid_argument(
        "derived_support_rcut: suffix must be 2B or MB");
  try {
    if (!ctx.contains("TYPE2B") || ctx.size("TYPE2B") == 0 ||
        ctx.get<std::string>("TYPE2B", 0) != "D2_Blip5")
      return std::nullopt;
    if (!channel_cutoff_is_discontinuous(ctx, "2B")) return std::nullopt;
    if (!ctx.contains("CGRID2B") || !ctx.contains("SGRID2B"))
      return std::nullopt;
    const auto c = read_grid(ctx, "CGRID2B");
    const auto eta = read_grid(ctx, "SGRID2B");
    if (c.empty() || c.size() != eta.size()) return std::nullopt;
    const double w = bump_halfwidth(BasisKind::Blip5);
    double end = -std::numeric_limits<double>::infinity();
    for (std::size_t k = 0; k < c.size(); ++k) {
      if (!(eta[k] > 0.0) || !core::is_finite(eta[k]) ||
          !core::is_finite(c[k]))
        return std::nullopt;
      end = std::max(end, c[k] + w / eta[k]);
    }
    if (!core::is_finite(end)) return std::nullopt;
    return end;
  } catch (const std::exception &) {
    return std::nullopt;  // malformed channel: not ours to police here
  }
}

std::optional<double> derived_rcut(const core::Context &ctx,
                                   const std::string &suffix) {
  if (auto knot = derived_knot_rcut(ctx, suffix)) return knot;
  return derived_support_rcut(ctx, suffix);
}

bool normalize_knot_rcut(core::Context &ctx, const std::string &who) {
  std::vector<KnotRcutNote> notes;
  const bool changed = normalize_knot_rcut(ctx, who, notes);
  for (const auto &n : notes) core::Logger::instance().log(n.level, n.text);
  return changed;
}

namespace {
/* The note of normalize_knot_rcut for a knot channel whose cutoff is
 * @p derived and whose stated cutoff is @p stated (@p have: one is stated)
 * under the cutoff @p rctype (its context and suffix @p c, @p sfx), the
 * channel named by @p where ("" for a line of one descriptor, else "TYPE2B
 * descriptor 1 (D2_Knot5): ") and, for a descriptor of a joined line, its
 * entry of RCUT2B or RCUTMB (@p entry, 1-based as an OPTIM line numbers the
 * whole key; 0 for a line of one descriptor). */
KnotRcutNote knot_rcut_note(const core::Context &c, const char *sfx,
                            const std::string &who, const std::string &where,
                            std::size_t entry, bool have, double stated,
                            double derived) {
  const std::string key = std::string("RCUT") + sfx;
  // The key as the note names it: "RCUT2B (1)" for an entry of a joined
  // line, which holds the cutoff of each of its descriptors.
  const std::string key_entry =
      entry ? key + " (" + std::to_string(entry) + ")" : key;
  // Only a real mismatch is worth a WARNING; a gap within 1e-9 relative
  // (e.g. the ~3e-13 left by the <= 1.5.0 writers, which rounded CGRID to
  // 12 decimals but not RCUT) is fixed at INFO.
  const bool mismatch =
      !have || std::fabs(stated - derived) >
                   1e-9 * std::max(1.0, std::fabs(derived));
  // Shortest exact text: the values may differ in the 13th digit.
  const std::string d_txt = core::format_roundtrip(derived);
  // The channel whose cutoff this is, as the configuration names it: a
  // D2_Knot5 of a joined line is one descriptor of its line.
  const std::string channel = std::string(sfx) == "2B"
                                  ? (entry ? "a D2_Knot5 descriptor"
                                           : "a D2_Knot5 line")
                                  : "a knot DM_REAM density";
  const std::string set_by = ", which the CGRID" + std::string(sfx) +
                             " knot positions set.";
  std::ostringstream msg;
  msg << who << ": " << where << key_entry << " ";
  if (!have) {
    msg << "is missing: the cutoff of " << channel
        << " is its largest knot, " << d_txt << set_by;
  } else if (stated < derived) {
    msg << core::format_roundtrip(stated) << " is below the largest knot ("
        << d_txt << "): the cutoff of " << channel
        << " is its largest knot, " << d_txt << set_by;
  } else {
    msg << core::format_roundtrip(stated) << " is above the largest knot ("
        << d_txt << "): the knot basis vanishes at its largest knot, so "
        << "the cutoff of " << channel << " is " << d_txt << set_by;
  }
  // pair_style tadah (Tadah.LAMMPS, never modified here) reads the stated
  // RCUT from a potential file and does not re-derive it. Under a smooth
  // cutoff the RCUT value enters f_c(r) of every pair, so LAMMPS then
  // differs from train/predict/hpo on that file, even for a sub-1e-9 gap:
  // say so at default visibility. A hard cutoff (Cut_Dummy) past the
  // largest knot is prediction-exact: no note, INFO stays INFO. A
  // descriptor of a joined line (@p where names it) has no such note:
  // tadah predict, as LAMMPS, takes the cutoff a
  // potential file states for it (normalize_potential_knot_rcut).
  const bool smooth_note =
      have && where.empty() && !channel_cutoff_is_discontinuous(c, sfx);
  if (smooth_note) {
    std::ostringstream gap;
    gap << std::setprecision(2)
        << std::fabs(stated - derived) / std::max(1.0, std::fabs(derived));
    msg << " Under the smooth RCTYPE" << sfx << " the cutoff value enters "
        << "every pair term, and pair_style tadah (LAMMPS) reads the stated "
        << key << " without re-deriving it: on a potential file stating "
        << core::format_roundtrip(stated) << ", LAMMPS differs from tadah "
        << "train and tadah predict (relative " << key << " gap "
        << gap.str() << ") until the potential is re-written — a potential "
        << "written by tadah train carries the derived value.";
  }
  return {(mismatch || smooth_note) ? core::LogLevel::WARNING
                                    : core::LogLevel::INFO,
          msg.str()};
}

/* The note of normalize_knot_rcut for a D2_Blip5 channel under Cut_Dummy
 * whose cutoff is the end of its last support, @p derived: the arguments of
 * knot_rcut_note. The cutoff has a step, so the pair_style note of a
 * smooth cutoff never applies. */
KnotRcutNote support_rcut_note(const std::string &who,
                               const std::string &where, std::size_t entry,
                               bool have, double stated, double derived) {
  const std::string key_entry =
      entry ? "RCUT2B (" + std::to_string(entry) + ")" : "RCUT2B";
  const bool mismatch =
      !have || std::fabs(stated - derived) >
                   1e-9 * std::max(1.0, std::fabs(derived));
  const std::string d_txt = core::format_roundtrip(derived);
  const std::string channel =
      entry ? "a D2_Blip5 descriptor" : "a D2_Blip5 line";
  const std::string set_by =
      ", which the CGRID2B centres and SGRID2B widths set.";
  std::ostringstream msg;
  msg << who << ": " << where << key_entry << " ";
  if (!have) {
    msg << "is missing: under Cut_Dummy the cutoff of " << channel
        << " is the end of its last support, " << d_txt << set_by;
  } else if (stated < derived) {
    msg << core::format_roundtrip(stated)
        << " is below the end of the last support (" << d_txt
        << "): under Cut_Dummy the cutoff of " << channel
        << " is the end of its last support, " << d_txt << set_by;
  } else {
    msg << core::format_roundtrip(stated)
        << " is above the end of the last support (" << d_txt
        << "): every bump vanishes at the end of its support, so under "
        << "Cut_Dummy the cutoff of " << channel << " is " << d_txt
        << set_by;
  }
  return {mismatch ? core::LogLevel::WARNING : core::LogLevel::INFO,
          msg.str()};
}

/* The note of normalize_knot_rcut for the channel of @p c whose cutoff is
 * @p derived: knot_rcut_note for a knot channel, support_rcut_note for a
 * D2_Blip5 channel under Cut_Dummy. */
KnotRcutNote rcut_note(const core::Context &c, const char *sfx,
                       const std::string &who, const std::string &where,
                       std::size_t entry, bool have, double stated,
                       double derived) {
  if (derived_knot_rcut(c, sfx))
    return knot_rcut_note(c, sfx, who, where, entry, have, stated, derived);
  return support_rcut_note(who, where, entry, have, stated, derived);
}

/* The note of normalize_knot_rcut for the RADIUS of the density of the
 * DM_Embed block @p id under CUTOFF TYPE NONE: @p stated, set to the end
 * of the last density support, @p derived. */
KnotRcutNote embed_radius_note(const std::string &who, const std::string &id,
                               double stated, double derived) {
  const bool mismatch =
      std::fabs(stated - derived) > 1e-9 * std::max(1.0, std::fabs(derived));
  const std::string d_txt = core::format_roundtrip(derived);
  std::ostringstream msg;
  msg << who << ": DESCRIPTOR " << id << ": RADIUS "
      << core::format_roundtrip(stated) << " is "
      << (stated < derived ? "below" : "above")
      << " the end of the last density support (" << d_txt
      << "): under CUTOFF TYPE NONE the radius is that end, " << d_txt
      << ", which the density CENTRES and their ETA or WIDTHS set.";
  return {mismatch ? core::LogLevel::WARNING : core::LogLevel::INFO,
          msg.str()};
}

/* Whether the TYPE`sfx` line of @p ctx joins descriptors (D2_mJoin,
 * DM_mJoin; a TYPEMB line configured by DESCRIPTOR blocks does not). */
bool joins_descriptors(const core::Context &ctx, const char *sfx) {
  const std::string type_key = std::string("TYPE") + sfx;
  if (!ctx.contains(type_key) || ctx.size(type_key) == 0) return false;
  if (std::string(sfx) == "MB" && !ctx.blocks("DESCRIPTOR").empty())
    return false;
  return ctx.get<std::string>(type_key, 0).find("mJoin") != std::string::npos;
}

/* normalize_knot_rcut, and with @p fit false normalize_potential_knot_rcut:
 * a joined line, a D2_Blip5 line and a DM_Embed RADIUS are left as
 * stated. */
bool normalize_knot_rcut_lines(core::Context &ctx, const std::string &who,
                               std::vector<KnotRcutNote> &notes, bool fit) {
  /* The cutoff a fit derives (knots, D2_Blip5 under Cut_Dummy), or the
   * largest knot alone for a potential. */
  auto derived_of = [fit](const core::Context &c, const char *sfx) {
    return fit ? derived_rcut(c, sfx) : derived_knot_rcut(c, sfx);
  };
  bool changed = false;
  if (fit && !ctx.blocks("DESCRIPTOR").empty()) {
    std::vector<EmbedRadiusChange> radii;
    try {
      radii = derive_embed_radii(ctx);
    } catch (const std::exception &) {
      radii.clear();  // a block DM_Embed refuses: its own error, when built
    }
    for (const auto &r : radii)
      notes.push_back(embed_radius_note(who, r.id, r.stated, r.derived));
    if (!radii.empty()) changed = true;
  }
  for (const char *sfx : {"2B", "MB"}) {
    const std::string key = std::string("RCUT") + sfx;
    // Exact: every consumer (train, predict, analysis
    // check_bounds, hpo startup and hpo's per-evaluation derivation) must
    // use the same cutoff, so ANY difference is rewritten (a joined line of
    // a potential is left as stated, below).
    if (joins_descriptors(ctx, sfx)) {
      // A potential keeps the cutoffs of its joined line: its coefficients
      // were fitted with them (every fit before Tadah! 2.0.0 kept them).
      if (!fit) continue;
      // A joined line: each knot descriptor's own RCUT value, derived from
      // its own knots (D_mJoin::parse_context gives each descriptor its
      // RCUT value and its share of CGRID, in the order of the line).
      std::vector<core::Context> parts;
      try {
        parts = D_mJoin::parse_context(ctx, std::string("TYPE") + sfx);
      } catch (const std::exception &) {
        continue;  // a line D_mJoin refuses: its own error, when it is built
      }
      std::vector<double> values;
      std::size_t at = 0;  // the entry of the part's RCUT value
      for (std::size_t k = 0; k < parts.size(); ++k) {
        const core::Context &part = parts[k];
        const std::size_t n = part.contains(key) ? part.size(key) : 0;
        const auto derived = derived_of(part, sfx);
        if (derived && n == 1 && part.get<double>(key) != *derived) {
          if (values.empty()) {
            values.resize(ctx.size(key));
            for (std::size_t i = 0; i < values.size(); ++i)
              values[i] = ctx.get<double>(key, i);
          }
          if (at < values.size()) {
            const std::string where =
                std::string("TYPE") + sfx + " descriptor " +
                std::to_string(k + 1) + " (" +
                part.get<std::string>(std::string("TYPE") + sfx, 0) + "): ";
            notes.push_back(rcut_note(part, sfx, who, where, at + 1, true,
                                      part.get<double>(key), *derived));
            values[at] = *derived;
          }
        }
        at += n;
      }
      if (!values.empty()) {
        ctx.remove(key);
        ctx.add(key, values);
        changed = true;
      }
      continue;
    }
    const auto derived = derived_of(ctx, sfx);
    if (!derived) continue;
    const bool have = ctx.contains(key) && ctx.size(key) > 0;
    const double stated = have ? ctx.get<double>(key) : -1.0;
    if (have && stated == *derived) continue;
    notes.push_back(rcut_note(ctx, sfx, who, "", 0, have, stated, *derived));
    ctx.remove(key);
    ctx.add(key, *derived);
    changed = true;
  }
  return changed;
}
}  // namespace

bool normalize_knot_rcut(core::Context &ctx, const std::string &who,
                         std::vector<KnotRcutNote> &notes) {
  return normalize_knot_rcut_lines(ctx, who, notes, true);
}

bool normalize_potential_knot_rcut(core::Context &ctx,
                                   const std::string &who) {
  std::vector<KnotRcutNote> notes;
  const bool changed = normalize_knot_rcut_lines(ctx, who, notes, false);
  for (const auto &n : notes) core::Logger::instance().log(n.level, n.text);
  return changed;
}

std::optional<double> bump_channel_halfwidth(const core::Context &ctx,
                                             const std::string &suffix) {
  try {
    if (suffix == "2B") {
      if (!ctx.contains("TYPE2B") || ctx.size("TYPE2B") == 0)
        return std::nullopt;
      const std::string n = ctx.get<std::string>("TYPE2B", 0);
      if (n == "D2_Blip") return bump_halfwidth(BasisKind::Blip);
      if (n == "D2_Blip5") return bump_halfwidth(BasisKind::Blip5);
      return std::nullopt;
    }
    if (suffix == "MB") {
      if (!ctx.contains("TYPEMB") || ctx.size("TYPEMB") == 0)
        return std::nullopt;
      if (ctx.get<std::string>("TYPEMB", 0) != "DM_REAM") return std::nullopt;
      const double w =
          bump_halfwidth(basis_kind_from_code(ctx.get<int>("TYPEMB", 1)));
      if (w > 0.0) return w;
      return std::nullopt;
    }
  } catch (const std::exception &) {
    return std::nullopt;  // malformed channel: not ours to police here
  }
  throw std::invalid_argument(
      "bump_channel_halfwidth: suffix must be 2B or MB");
}

int cutoff_zero_order(const std::string &name, double rcut) {
  try {
    std::unique_ptr<Cut_Base> fc(
        core::factory<Cut_Base, double &>(name, rcut));
    return fc ? fc->zero_order() : 0;
  } catch (const std::exception &) {
    return 0;  // unknown cutoff name: conservatively a step
  }
}

int channel_cutoff_zero_order(const core::Context &ctx,
                              const std::string &suffix) {
  const std::string key = "RCTYPE" + suffix;
  const std::string rkey = "RCUT" + suffix, rmax = rkey + "MAX";
  try {
    if (!ctx.contains(key) || ctx.size(key) == 0)
      return 0;  // D2_Base/DM_Base ctor default: Cut_Dummy
    // The cutoff as the descriptor builds it, at the channel's own radius.
    double rcut = (ctx.contains(rmax) && ctx.size(rmax) > 0)
                      ? ctx.get<double>(rmax)
                      : ctx.get<double>(rkey);
    std::unique_ptr<Cut_Base> fc(core::factory<Cut_Base, double &>(
        ctx.get<std::string>(key, 0), rcut));
    return fc ? fc->zero_order() : 0;
  } catch (const std::exception &) {
    return 0;  // unknown cutoff name or no radius: conservatively a step
  }
}

bool channel_cutoff_is_discontinuous(const core::Context &ctx,
                                     const std::string &suffix) {
  return channel_cutoff_zero_order(ctx, suffix) == 0;
}

}  // namespace potedit
}  // namespace models
}  // namespace tadah
