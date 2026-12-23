// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/solvers/collapse_report.h>

#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/dc_selector.h>
#include <tadah/solvers/lammps_sim.h>
#include <tadah/tadah.lammps/eam_collapse.h>

#include <exception>
#include <sstream>
#include <string>

namespace tadah::solvers::detail {

bool scripts_select_cubic_tables(const std::vector<LammpsSim> &scripts) {
  bool any = false;
  for (const LammpsSim &sim : scripts) {
    /* The last pair_style tadah command of a script is the one in force. */
    std::optional<bool> cubic;
    for (const std::string &line : sim.script_lines) {
      std::istringstream in(line);
      std::vector<std::string> t;
      for (std::string w; in >> w;) t.push_back(w);
      if (t.size() < 2 || t[0] != "pair_style" || t[1] != "tadah") continue;
      cubic = t.size() == 4 && t[2] == "table" && t[3] == "cubic";
    }
    if (!cubic) continue;
    if (!*cubic) return false;
    any = true;
  }
  return any;
}

std::optional<CollapseSummary> summarise_collapse(const core::Context &pot,
                                                  const bool cubic) {
  CollapseSummary s;
  s.cubic = cubic;
  try {
    /* pair_coeff maps the one LAMMPS atom type to the one element. */
    const int ntypes =
        pot.has_stored("ATOM") ? static_cast<int>(pot.size("ATOM")) : 0;
    if (ntypes != 1) return std::nullopt;
    /* DC_Selector resolves DESCRIPTOR blocks in the context it is given. */
    core::Context c = pot;
    const models::DC_Selector S(c);
    if (!collapse_applies(c, S)) return std::nullopt;
    s.weights = c.has_stored("WEIGHTS");
    EamCollapseTables T;
    std::string why;
    if (!build_collapse(c, S, T, why,
                        table_layout(cubic ? TableOrder::Cubic
                                           : TableOrder::Septic))) {
      s.why = why;
      return s;
    }
    const EamPairTables &P = T.pairs.front();
    s.built = true;
    s.has_mb = T.has_mb;
    s.phi_r_lo = P.phi_cert.r_lo;
    s.phi_range = collapse_detail::range_clause("phi table", P.phi_cert);
    if (T.has_mb) {
      s.rho_r_lo = P.rho_cert.r_lo;
      s.rho_range = collapse_detail::range_clause("rho table", P.rho_cert);
    }
  } catch (const std::exception &e) {
    s = CollapseSummary{};
    s.cubic = cubic;
    s.why = e.what();
  }
  return s;
}

std::string format_collapse_summary(const CollapseSummary &s) {
  if (!s.built) return "none (" + s.why + ")";
  return std::string(s.cubic ? "cubic" : "septic") + " tables: " +
         (s.has_mb ? s.phi_range + ", " + s.rho_range : s.phi_range);
}

std::string collapse_warning(const CollapseSummary &start,
                             const CollapseSummary &best,
                             const std::size_t eval) {
  if (!start.built) return "";
  const std::string at = "the best potential (eval " + std::to_string(eval) + ")";
  if (!best.built)
    return "pair_style tadah builds no tables for " + at + " (" + best.why +
           ") and evaluates it without them, which is slower than the -c "
           "potential, whose tables it builds";
  using collapse_detail::fmt_r;
  std::string ranges;
  const auto table = [&](const char *name, double best_lo, double start_lo) {
    if (!(best_lo > start_lo)) return;
    if (!ranges.empty()) ranges += ", ";
    ranges += std::string(name) + " table from r = " + fmt_r(best_lo) +
              " A (-c potential: " + fmt_r(start_lo) + " A)";
  };
  table("phi", best.phi_r_lo, start.phi_r_lo);
  if (best.has_mb && start.has_mb) table("rho", best.rho_r_lo, start.rho_r_lo);
  if (ranges.empty()) return "";
  return "the tables of pair_style tadah are certified for " + at +
         " from larger distances than for the -c potential: " + ranges +
         "; pair_style tadah evaluates closer pairs analytically, which is "
         "slower";
}

}  // namespace tadah::solvers::detail
