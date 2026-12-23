// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_EAM_LATTICE_H
#define TADAH_MODELS_EAM_LATTICE_H

#include <tadah/core/number_format.h>
#include <tadah/core/finite.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace models {
namespace eam_lattice {

/** \brief Ideal-lattice neighbour distances for monatomic bcc/fcc/hcp crystals.
 *
 * Used by the lattice scan of tadah expand (which embedding densities / pair
 * distances a crystal visits) and by the density gates of tadah hpo. All
 * atoms in these lattices are symmetry-equivalent, so distances from a
 * single basis atom describe every atom. hcp uses the ideal c/a =
 * sqrt(8/3).
 */

/// true if \p lattice is one of the supported monatomic lattices. Expects the
/// canonical lower-case form (EAMSetflIO normalises the header label on read).
inline bool supported(const std::string &lattice) {
  return lattice == "bcc" || lattice == "fcc" || lattice == "hcp";
}

/// nearest-neighbour distance for lattice constant \p a
inline double nn_distance(const std::string &lattice, double a) {
  if (lattice == "fcc") return a / std::sqrt(2.0);
  if (lattice == "hcp") return a;
  return a * std::sqrt(3.0) / 2.0;  // bcc (and fallback)
}

/** All neighbour distances (one central atom) up to \p rcut, d <= rcut (a
 *  shell at exactly rcut included, as D2_EAM and DM_EAM count it), for
 *  lattice constant \p a. Unknown lattice falls back to bcc (caller should
 *  report).
 *  The lattice points of a cube of ceil(rcut / e) + 1 cells each way (e the
 *  cell's shortest edge: a for bcc and fcc) are visited with an int index:
 *  rcut / e must be finite and at most 2147483645 (INT_MAX - 2), else
 *  std::invalid_argument naming the lattice, a, rcut and rcut / e (the cost
 *  grows as (rcut / e)^3). */
inline std::vector<double> neighbour_distances(const std::string &lattice,
                                               double a, double rcut) {
  // lattice vectors (rows) and fractional basis
  double A[3][3];
  std::vector<std::array<double, 3>> basis;
  if (lattice == "fcc") {
    A[0][0] = a; A[0][1] = 0; A[0][2] = 0;
    A[1][0] = 0; A[1][1] = a; A[1][2] = 0;
    A[2][0] = 0; A[2][1] = 0; A[2][2] = a;
    basis = {{0, 0, 0}, {0.5, 0.5, 0}, {0.5, 0, 0.5}, {0, 0.5, 0.5}};
  } else if (lattice == "hcp") {
    const double c = a * std::sqrt(8.0 / 3.0);
    A[0][0] = a;       A[0][1] = 0;                  A[0][2] = 0;
    A[1][0] = -0.5 * a; A[1][1] = a * std::sqrt(3.0) / 2.0; A[1][2] = 0;
    A[2][0] = 0;       A[2][1] = 0;                  A[2][2] = c;
    basis = {{0, 0, 0}, {1.0 / 3.0, 2.0 / 3.0, 0.5}};
  } else {  // bcc + fallback
    A[0][0] = a; A[0][1] = 0; A[0][2] = 0;
    A[1][0] = 0; A[1][1] = a; A[1][2] = 0;
    A[2][0] = 0; A[2][1] = 0; A[2][2] = a;
    basis = {{0, 0, 0}, {0.5, 0.5, 0.5}};
  }
  const double amin = std::min({std::fabs(A[0][0]), std::fabs(A[1][1]),
                                std::fabs(A[2][2])});
  // The cube's half-width, ceil(rcut / amin) + 1, and the loops' ++i past
  // it must fit an int.
  constexpr double kMaxSpan = std::numeric_limits<int>::max() - 2.0;
  const double span = rcut / amin;
  if (!(span <= kMaxSpan))
    throw std::invalid_argument(
        "eam_lattice::neighbour_distances: the neighbours of the " + lattice +
        " lattice of lattice constant a = " + core::format_roundtrip(a) +
        " within r = " + core::format_roundtrip(rcut) + " lie up to " +
        core::format_roundtrip(span) + " lattice vectors away, more than "
        "the enumeration's int index reaches (" +
        core::format_roundtrip(kMaxSpan) + ")");
  const int N = static_cast<int>(std::ceil(span)) + 1;
  std::vector<double> out;
  for (int i = -N; i <= N; ++i)
    for (int j = -N; j <= N; ++j)
      for (int k = -N; k <= N; ++k)
        for (const auto &b : basis) {
          const double fx = i + b[0], fy = j + b[1], fz = k + b[2];
          const double x = fx * A[0][0] + fy * A[1][0] + fz * A[2][0];
          const double y = fx * A[0][1] + fy * A[1][1] + fz * A[2][1];
          const double z = fx * A[0][2] + fy * A[1][2] + fz * A[2][2];
          const double d = std::sqrt(x * x + y * y + z * z);
          if (d > 1e-9 && d <= rcut) out.push_back(d);
        }
  return out;
}

/** \brief One neighbour shell of a monatomic lattice: distance in units of
 *  the lattice constant, and the number of neighbours at that distance. */
struct Shell {
  double d;  ///< shell radius / a
  int m;     ///< multiplicity
};

/** Neighbour shells (d, m) of a monatomic bcc/fcc/hcp crystal with
 *  d <= @p dmax (d in units of the lattice constant a; hcp: a is the
 *  in-plane constant, ideal c/a = sqrt(8/3)), sorted by ascending d.
 *
 *  bcc and fcc are grouped by the exact integer n4 = |2R/a|^2, with
 *  d = sqrt(n4)/2 and n4 <= 4 dmax^2, so every shell radius is one exactly
 *  rounded square root. hcp groups the sorted neighbour_distances(hcp, 1,
 *  dmax) at a relative tolerance of 1e-12 and represents a shell by its
 *  smallest member (equivalent neighbours of the hcp lattice differ by an
 *  ulp). The lattice name is case-insensitive; anything other than
 *  bcc/fcc/hcp, or a non-finite dmax, throws.
 *
 *  Cost: the lattice points of the cube |i|, |j|, |k| <= dmax + 2 are
 *  visited, O(dmax^3) time. bcc/fcc count the multiplicities per n4
 *  (memory O(dmax^2)); hcp stores every distance within dmax (O(dmax^3)).
 *  Callers bound dmax (HPO RHOBARGATE: at most 20 lattice constants). */
inline std::vector<Shell> shells(const std::string &lattice, double dmax) {
  std::string lat = lattice;
  for (auto &ch : lat)
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  if (!supported(lat) || !core::is_finite(dmax))
    throw std::runtime_error(
        "eam_lattice::shells: needs lattice bcc, fcc or hcp and a finite "
        "radius (got lattice '" + lattice + "', dmax " +
        std::to_string(dmax) + ").");
  std::vector<Shell> out;
  if (!(dmax > 0.0)) return out;
  if (lat == "hcp") {
    std::vector<double> d = neighbour_distances(lat, 1.0, dmax);
    std::sort(d.begin(), d.end());
    for (const double x : d) {
      if (!out.empty() && x - out.back().d <= 1e-12 * out.back().d)
        ++out.back().m;
      else
        out.push_back({x, 1});
    }
    return out;
  }
  // bcc/fcc: 2R/a = (2i + bx, 2j + by, 2k + bz) with the doubled basis
  // offsets, so n4 = |2R/a|^2 is an exact integer label of the shell; the
  // points are counted per n4, which also sorts the shells.
  const std::vector<std::array<int, 3>> basis =
      lat == "fcc"
          ? std::vector<std::array<int, 3>>{{0, 0, 0}, {1, 1, 0},
                                            {1, 0, 1}, {0, 1, 1}}
          : std::vector<std::array<int, 3>>{{0, 0, 0}, {1, 1, 1}};
  const long N = static_cast<long>(std::ceil(dmax)) + 1;
  const double n4max = 4.0 * dmax * dmax;
  std::vector<int> count(static_cast<std::size_t>(n4max) + 1, 0);
  for (long i = -N; i <= N; ++i)
    for (long j = -N; j <= N; ++j)
      for (long k = -N; k <= N; ++k)
        for (const auto &b : basis) {
          const long x = 2 * i + b[0], y = 2 * j + b[1], z = 2 * k + b[2];
          const long n4 = x * x + y * y + z * z;
          if (n4 == 0 || static_cast<double>(n4) > n4max) continue;
          ++count[static_cast<std::size_t>(n4)];
        }
  for (std::size_t n4 = 1; n4 < count.size(); ++n4)
    if (count[n4] > 0)
      out.push_back({std::sqrt(static_cast<double>(n4)) / 2.0, count[n4]});
  return out;
}

}  // namespace eam_lattice
}  // namespace models
}  // namespace tadah
#endif  // TADAH_MODELS_EAM_LATTICE_H
