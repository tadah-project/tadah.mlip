// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_EAM_SETFL_WRITE_H
#define TADAH_MODELS_EAM_SETFL_WRITE_H

#include <tadah/models/eam/eam_form.h>

#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace tadah {
namespace models {
namespace eam_export {

/** The pair style of LAMMPS a setfl file is written for. */
enum class Style { Alloy, FS };

/** "eam/alloy" or "eam/fs". */
const char *style_name(Style s);

struct Settings {
  Style style = Style::Alloy;
  int nr = 10000;                  ///< nodes of the r grid, >= 5
  int nrho = 10000;                ///< nodes of the density grid, >= 5
  std::optional<double> rhomax;    ///< the last density of the grid
  std::string lattice = "none";    ///< the element lines' lattice
  double a0 = 0.0;                 ///< and lattice constant
  std::string source;              ///< the potential, named in the header
};

/** The largest error of the derivative of one written function, as LAMMPS
 *  interpolates it, against the potential's function, relative to the
 *  largest magnitude of that derivative, over [low, high] (31 points
 *  inside every grid segment there). */
struct CurveError {
  std::string name;   ///< "phi Ta-W", "rho Ta from W", "rho from W", "F Ta"
  double rel = 0.0;
  double low = 0.0, high = 0.0;
  /** F only: the largest error in the first two segments of the density
   *  grid (densities below 2 drho), relative to the same magnitude. */
  double head = 0.0;
};

struct Report {
  int nr = 0, nrho = 0;
  double rc = 0.0, dr = 0.0, rhomax = 0.0, drho = 0.0;
  std::vector<CurveError> phi, rho, F;
};

/** The first r of the error report of phi and rho: a quarter of the
 *  cutoff. */
constexpr double kReportRFraction = 0.25;

/** Write the potential @p f as a setfl file for pair_style eam/alloy or
 *  eam/fs (@p s) to @p out, and return the errors of LAMMPS's
 *  interpolation of what it wrote.
 *
 *  The r grid has nr nodes from 0 to the largest cutoff, the density grid
 *  nrho nodes from 0 to rhomax: RHOMAX when given, else the density from
 *  which every F is constant (EamForm::embedding_support(), divided under
 *  eam/alloy by the smallest positive factor c_i below), else 1 for a
 *  potential without a many-body term. Node 0 of an r table is the linear
 *  extrapolation of nodes 1 and 2 (no pair is at r = 0); the last node
 *  holds the limit from below at the cutoff.
 *
 *  eam/fs: the block of element j holds, for each element i, the density
 *  at an atom of i from a neighbour of j, and F_i. eam/alloy: one density
 *  per element j, rho_j(r) = rho(a, j, r) for the element a that receives
 *  the most, when rho(i, j, r) = c_i rho_j(r) for every pair, and
 *  F_i(x) = F(c_i x) plus the BIAS energy of i.
 *
 *  @throws std::runtime_error naming the cause, and nothing is written:
 *  a density that is negative at a node; under eam/alloy, densities that
 *  do not factor (naming the pair, and eam/fs); no RHOMAX for a
 *  many-body term whose embedding function is not constant above some
 *  density. */
Report write_setfl(const EamForm &f, const Settings &s, std::ostream &out);

}  // namespace eam_export
}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_EAM_SETFL_WRITE_H
