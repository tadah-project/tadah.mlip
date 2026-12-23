// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_EAM_EXPAND_H
#define TADAH_MODELS_EAM_EXPAND_H

#include <tadah/core/context.h>
#include <tadah/models/eam/eam_setfl_io.h>

#include <string>
#include <vector>

namespace tadah {
namespace models {
namespace eam_expand {

/** \brief The expansion of a single-element setfl EAM table in uniform
 *  quintic B-splines (Blip5): what `tadah expand` computes.
 *
 * Each of the three functions -- the pair function phi(r), the density
 * rho(r) and the embedding F(rho) -- is a sum of n Blip5 bumps of spacing
 * h, centred at (k - 2) h, k = 0 .. n - 1: phi and rho on [0, rcut]
 * (h = rcut / n, so each vanishes with four derivatives at rcut) and F on
 * [0, 1.5 rho_max] (h = 1.5 rho_max / n; F is zero-referenced, F(0) = 0,
 * and constant beyond). The coefficients are the linear least-squares
 * solution of value and derivative rows, 16 per knot interval each,
 * weighted by the targets, solved by Givens QR row by row in a fixed order
 * (no BLAS, no LAPACK, no iteration).
 *
 * The region: r_min is the nearest-neighbour distance of the crystal at
 * a/a0 = SCAN min and rho_max the largest host density of the lattice
 * scan a/a0 from SCAN min to SCAN max, both rounded to 6 significant
 * digits. The table has full weight on r >= 0.9 r_min and on rho up to
 * 1.25 rho_max, F evaluated as LAMMPS does (linearly continued past the
 * table's last density). Below 0.9 r_min, phi and rho continue
 * as their quadratic Taylor polynomials at weight 0.1 (rho's linear one if
 * the quadratic would turn over above r = 0); beyond 1.25 rho_max, F's
 * slope falls linearly to 0 at the grid's end, at weight 0.1, and one
 * value row at full weight holds the plateau. F below half the host
 * density at a/a0 = SCAN max is the quadratic through F(0) = 0 that meets
 * the table's value and slope there, at weight 0.1.
 *
 * The targets: the energy and force tolerances are converted per function
 * through lattice sums (the largest shell multiplicity of the crystal
 * within rcut, and the largest |F'|, |F''| and |rho'| over the fitted
 * range). The ratios of a function's largest value and derivative errors
 * on a fixed grid of the fitted range to their targets give its measure M
 * at each size n of the ladder 8, 12, 16, 24, 32, 48, ... up to MAXBASIS:
 * the largest of the two ratios, leaving out a ratio that no size up to
 * MAXBASIS meets; when neither ratio is met by any size, the value ratio.
 * The function takes the smallest size with M <= 1, else the size of the
 * smallest M, the smaller of equal ones. So a larger MAXBASIS never turns
 * a function that meets its targets into one that misses them, and when a
 * function meets no target set, never gives it a larger largest ratio.
 */

/** The settings of an expansion (the keys of tadah expand). */
struct Settings {
  double scan_min = 0.75;         ///< SCAN: smallest a/a0
  double scan_max = 1.10;         ///< SCAN: largest a/a0
  int maxbasis = 512;             ///< MAXBASIS: largest n of a function
  double energy_tolerance = 1e-4; ///< TOLERANCE: eV/atom
  double force_tolerance = 1e-3;  ///< TOLERANCE: eV/A
  std::string lattice;            ///< fcc, bcc or hcp (lower case)
  double a0 = 0.0;                ///< lattice constant, A
};

/** The three functions of an EAM potential. */
enum class Curve { Phi = 0, Rho = 1, F = 2 };

/** "phi", "rho" or "F". */
const char *curve_name(Curve c);

/** The region of the expansion and the quantities it is derived from. */
struct Region {
  std::string lattice;    ///< fcc, bcc or hcp
  double a0 = 0;          ///< A
  double rcut = 0;        ///< the table's cutoff, A
  double r_min = 0;       ///< nearest neighbours at a/a0 = SCAN min, A
  double r_join = 0;      ///< 0.9 r_min: full weight above it
  double rho_max = 0;     ///< largest host density of the scan
  double rho_low = 0;     ///< half the host density at a/a0 = SCAN max
  double rho_join = 0;    ///< 1.25 rho_max: full weight below
  double rho_end = 0;     ///< 1.5 rho_max: the end of F's grid
  double rho_check = 0;   ///< rho_max: F's error range ends
  double table_rho_end = 0;  ///< the last density of the F table
  double F0 = 0;          ///< the table's F(0)
  int shell = 0;          ///< largest shell multiplicity within rcut at a0
  double value_target[3] = {0, 0, 0};       ///< per Curve
  double derivative_target[3] = {0, 0, 0};  ///< per Curve
};

/** One function at one size n. */
struct CurveFit {
  Curve curve = Curve::Phi;
  int n = 0;
  double h = 0;             ///< bump spacing; centres (k - 2) h
  std::vector<double> c;    ///< coefficients (F: zero-referenced columns)
  double value_error = 0;       ///< largest |fit - table| on the error grid
  double derivative_error = 0;  ///< largest |fit' - table'|
  double value_target = 0;
  double derivative_target = 0;
  /** The smallest and the largest point of the error grid (r in A; F: the
   *  density) where the value error exceeds its target, and where the
   *  derivative error does (both 0 when none does). */
  double value_over_low = 0, value_over_high = 0;
  double derivative_over_low = 0, derivative_over_high = 0;
  /** Whether some size up to MAXBASIS meets the value target, and the
   *  derivative target (the ladder sets them; fit(): both true). */
  bool value_met_by_some = true, derivative_met_by_some = true;
  /** Both errors within their targets. */
  bool met() const;
  /** value_error / value_target + derivative_error / derivative_target. */
  double score() const;
  /** The measure M: the largest of the ratios of the targets met by some
   *  size (value_met_by_some, derivative_met_by_some), or the value ratio
   *  when neither is. */
  double measure() const;
  /** The centre of bump k. */
  double centre(int k) const { return (k - 2) * h; }
  /** Value and first derivative at @p x (F: F(x) - F(0)). */
  void eval(double x, double &v, double &d) const;
  /** Value, first and second derivative at @p x. */
  void eval(double x, double &v, double &d, double &d2) const;
};

/** One check of the shape of the result. */
struct Check {
  std::string what;  ///< what holds when it passes
  bool held = false;
};

/** What an expansion gives. */
struct Result {
  Region region;
  CurveFit phi, rho, F;
  double scan_energy_error = 0;    ///< largest |dE| of the scan, eV/atom
  double scan_pressure_error = 0;  ///< largest |dP| of the scan, GPa
  /** Largest error of a force component (eV/A) on one atom of the crystal
   *  of the scan displaced by 0.02 a, the others in place. */
  double scan_force_error = 0;
  /** The smallest and the largest a/a0 of the scan whose energy error per
   *  atom exceeds the energy tolerance (both 0 when none does). */
  double scan_energy_over_low = 0, scan_energy_over_high = 0;
  std::vector<Check> checks;
  const CurveFit &curve(Curve c) const;
};

/** The sizes of the nested ladder 8, 12, 16, 24, 32, 48, ... that are at
 *  most @p maxbasis. */
std::vector<int> ladder_sizes(int maxbasis);

/** The smallest and the largest MAXBASIS accepted. */
constexpr int kMinBasis = 8;
constexpr int kMaxBasis = 4096;

/** \brief An expansion of one table with its settings. */
class Expansion {
public:
  /** Sets up the region and the targets of @p table (read and splined)
   *  under @p settings; the lattice and a0 of @p settings are used.
   *  @throws std::runtime_error naming the cause for a crystal whose
   *  nearest neighbours of the scan lie at or beyond the cutoff, a scan
   *  without density, or an F table that ends below the densities of the
   *  scan. */
  Expansion(const EAMSetflIO &table, const Settings &settings);

  const Region &region() const { return region_; }

  /** The fit of @p curve at size @p n (n >= 8). */
  CurveFit fit(Curve curve, int n) const;

  /** The fit of @p curve the ladder chooses. */
  CurveFit ladder(Curve curve) const;

  /** The three ladders, the scan errors and the checks. */
  Result run() const;

  /** Energy per atom (eV, F zero-referenced) and pressure (GPa) of the
   *  crystal of the region at a/a0 = @p s, of the table (as LAMMPS
   *  pair_style eam/alloy evaluates it) or of @p fit. */
  void scan_point(double s, double &energy, double &pressure) const;
  void scan_point(const Result &fit, double s, double &energy,
                  double &pressure) const;

  /** The table's function @p curve at @p x: value and derivative, as LAMMPS
   *  evaluates it (F zero-referenced: F(x) - F(0)). */
  void table(Curve curve, double x, double &v, double &d) const;

private:
  void table2(Curve curve, double x, double &v, double &d, double &d2,
              bool left) const;
  void errors(CurveFit &f) const;

  const EAMSetflIO &table_;
  Settings settings_;
  Region region_;
};

/** The potential of @p result for element @p element: TYPE2B D2_Blip5 with
 *  Cut_Dummy at rcut (its weights hold phi) and one DM_Embed block (DENSITY
 *  BASIS Blip5, FORM SIGNED, CUTOFF NONE, RADIUS rcut; EMBEDDING BASIS
 *  Blip5, REFERENCE ZERO), M_BLR BF_Linear, WEIGHTS of phi then F. */
core::Context potential(const Result &result, const std::string &element);

}  // namespace eam_expand
}  // namespace models
}  // namespace tadah
#endif  // TADAH_MODELS_EAM_EXPAND_H
