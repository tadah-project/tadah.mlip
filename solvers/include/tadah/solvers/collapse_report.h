// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_COLLAPSE_REPORT_H
#define TADAH_SOLVERS_COLLAPSE_REPORT_H

// The tables of pair_style tadah in the journal of a nested fit.
//
// A potential that pair_style tadah evaluates from tables (EAMFAST,
// tadah::collapse_applies of eam_collapse.h) gets, in train.log, the range
// over which each table is certified: the -c potential's in POTENTIAL
// SETUP, the best's in RESULT, built as the pair style builds them
// (tadah::build_collapse), so the numbers are those of the LAMMPS log line
// of the same potential. Below a range the pair style evaluates pairs
// analytically, which is slower; the journal warns at the end of the run
// when a range of the best begins at a larger distance than the -c
// potential's (NFPLog::finish). The tables are built for the -c potential
// and for each candidate that may become the best, not for every
// evaluation. They are of the order the PC_LAMMPS scripts select with
// `pair_style tadah` or `pair_style tadah table cubic`
// (scripts_select_cubic_tables), and the rows name it.

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace tadah::core { class Context; }
namespace tadah::solvers { class LammpsSim; }

namespace tadah::solvers::detail {

/** The tables pair_style tadah builds for one potential. */
struct CollapseSummary {
  bool        built = false;   ///< the tables are built
  bool        cubic = false;   ///< cubic tables (`table cubic`); else septic
  bool        weights = true;  ///< WEIGHTS given (a training configuration may have none)
  std::string why;             ///< why they are not (built false)
  bool        has_mb = false;  ///< a rho table beside the phi table
  double      phi_r_lo = 0.0;  ///< lowest certified distance of the phi table
  double      rho_r_lo = 0.0;  ///< the same of the rho table (has_mb)
  /** "phi table certified for r in [a, b]" and "rho table certified for r
   *  in [c, d]": the clauses of the LAMMPS log line (rho_range empty
   *  without a many-body term). */
  std::string phi_range;
  std::string rho_range;
};

/** Whether the LAMMPS scripts @p scripts select cubic tables: each script
 *  that has a `pair_style tadah` line ends on `pair_style tadah table
 *  cubic`, and at least one has such a line. Septic tables, the order
 *  `pair_style tadah` gives, are reported for scripts without the line and
 *  for scripts that end on different orders. */
bool scripts_select_cubic_tables(const std::vector<LammpsSim> &scripts);

/** The tables of the potential @p pot (its WEIGHTS, its descriptors and
 *  the one element of ATOM, to which pair_coeff maps the one atom type),
 *  cubic when @p cubic, else septic, or nullopt when pair_style tadah would
 *  not tabulate it: EAMFAST false, a model outside the conditions of
 *  EAMFAST, or more than one element. Never throws: a context that cannot
 *  be read gives built = false and the reason. */
std::optional<CollapseSummary> summarise_collapse(const core::Context &pot,
                                                  bool cubic = false);

/** The journal text of @p s: "septic tables: phi table certified for r in
 *  [a, b], rho table certified for r in [c, d]" ("cubic tables: " for cubic
 *  ones), or "none (<why>)". */
std::string format_collapse_summary(const CollapseSummary &s);

/** The WARNING of a best potential (evaluation @p eval) whose tables begin
 *  at a larger distance than those of the -c potential @p start, or that
 *  has no tables where the -c potential has them; "" otherwise, and when
 *  @p start has no tables. */
std::string collapse_warning(const CollapseSummary &start,
                             const CollapseSummary &best, std::size_t eval);

}  // namespace tadah::solvers::detail

#endif  // TADAH_SOLVERS_COLLAPSE_REPORT_H
