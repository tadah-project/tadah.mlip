// SPDX-License-Identifier: LGPL-2.1-or-later
// A smooth single-element EAM table of a bcc "Ta" written by the tests of
// tadah expand (models, mlip and lammps), so that they need no data file:
//   rho(r) = 10 (1 - r/rc)^4,
//   phi(r) = (1 - r/rc)^3 ((2.4/r)^8 - 0.3)   (or -(1 - r/rc)^3: attractive;
//            phi(r) = phi(1) below r = 1 A, far below the fitted range),
//   F(rho) = 8 - 2 sqrt(rho + 16) + kink |rho - 6| + runaway (rho - 8)_+^8
//            + shift,
// rc = 5 A, 2000 points per table, rho up to 30 (or rho_end), element line
// "73 180.95 3.3 bcc". Only + - * / and sqrt, written to 12 significant
// digits, so every build writes the same file.
#ifndef TADAH_TESTS_SYNTHETIC_SETFL_H
#define TADAH_TESTS_SYNTHETIC_SETFL_H

#include <cmath>
#include <fstream>
#include <iomanip>
#include <string>

namespace synthetic_setfl {

struct Options {
  std::string record = "73 180.95 3.3 bcc";  ///< the element line
  int ntypes = 1;            ///< element types on the element line
  bool funcfl = false;       ///< write the DYNAMO funcfl layout instead
  bool attractive = false;   ///< phi = -(1 - r/rc)^3
  double F_shift = 0.0;      ///< added to F
  double kink = 0.0;         ///< a kink of F at rho = 6: a jump 2 kink of F'
  double runaway = 0.0;      ///< a steep rise of F above rho = 8
  double rho_end = 30.0;     ///< the last density of the F table
  int points = 2000;         ///< points per table
};

constexpr double kRcut = 5.0;

inline double rho(double r) {
  if (r >= kRcut) return 0.0;
  const double u = 1.0 - r / kRcut, u2 = u * u;
  return 10.0 * u2 * u2;
}

inline double phi(double r, bool attractive = false) {
  if (r >= kRcut) return 0.0;
  const double u = 1.0 - r / kRcut, u3 = u * u * u;
  if (attractive) return -u3;
  if (r < 1.0) return phi(1.0);
  const double s = 2.4 / r, s2 = s * s, s4 = s2 * s2;
  return u3 * (s4 * s4 - 0.3);
}

inline double F(double q, double shift = 0.0, double kink = 0.0,
                double runaway = 0.0) {
  const double x = q > 8.0 ? q - 8.0 : 0.0, x2 = x * x, x4 = x2 * x2;
  return 8.0 - 2.0 * std::sqrt(q + 16.0) + kink * std::fabs(q - 6.0) +
         runaway * x4 * x4 + shift;
}

inline void write(const std::string &path, const Options &o = Options()) {
  const int n = o.points;
  const double dr = kRcut / (n - 1), drho = o.rho_end / (n - 1);
  std::ofstream os(path);
  os << std::setprecision(12);
  const auto table = [&](auto f, double step) {
    for (int i = 0; i < n; ++i)
      os << f(i * step) << ((i % 5 == 4 || i == n - 1) ? "\n" : " ");
  };
  if (o.funcfl) {
    // DYNAMO funcfl: comment, "Z mass a lattice", "nrho drho nr dr rcut",
    // F(rho), Z(r), rho(r).
    os << "synthetic funcfl\n73 180.95 3.3 bcc\n"
       << n << " " << drho << " " << n << " " << dr << " " << kRcut << "\n";
    table([&](double q) { return F(q, o.F_shift, o.kink, o.runaway); }, drho);
    table([](double r) { return 0.1 * rho(r); }, dr);
    table([](double r) { return rho(r); }, dr);
    return;
  }
  os << "# synthetic single-element setfl (tests of tadah expand)\n"
     << "# comment 2\n# comment 3\n"
     << o.ntypes;
  for (int t = 0; t < o.ntypes; ++t) os << (t == 0 ? " Ta" : " Nb");
  os << "\n"
     << n << " " << drho << " " << n << " " << dr << " " << kRcut << "\n"
     << o.record << "\n";
  table([&](double q) { return F(q, o.F_shift, o.kink, o.runaway); }, drho);
  table([](double r) { return rho(r); }, dr);
  table([&](double r) { return r * phi(r, o.attractive); }, dr);
}

}  // namespace synthetic_setfl

#endif  // TADAH_TESTS_SYNTHETIC_SETFL_H
