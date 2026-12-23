// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/eam/eam_setfl_write.h>

#include <tadah/core/number_format.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/eam/eam_setfl_io.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace tadah {
namespace models {
namespace eam_export {

namespace {

using Table = std::vector<double>;

std::string g4(double x) {
  char b[32];
  std::snprintf(b, sizeof b, "%.4g", x);
  return b;
}

/* f(r) at the nodes k dr of [0, rc], times r for z2r: the last node at the
 * limit from below, node 0 extrapolated from nodes 1 and 2. */
template <class F>
Table sample_r(int nr, double dr, double rc, bool times_r, F &&f) {
  Table t(nr, 0.0);
  for (int k = 1; k < nr; ++k) {
    const double r = k == nr - 1 ? std::nextafter(rc, 0.0) : k * dr;
    double v = 0.0, d = 0.0;
    f(r, v, d);
    t[k] = times_r ? r * v : v;
  }
  t[0] = 2.0 * t[1] - t[2];
  return t;
}

/* The derivative error of LAMMPS's spline of @p t (spacing @p delta)
 * against f on segments [s0, s1), relative to max |f'| there, and the
 * largest error on segments [h0, h1) relative to the same magnitude. */
template <class F>
void spline_error(const Table &t, double delta, int s0, int s1, bool z2r,
                  F &&f, double &rel, int h0, int h1, double &head) {
  const int n = static_cast<int>(t.size());
  std::vector<std::vector<double>> sp(n + 1, std::vector<double>(7, 0.0));
  EAMSetflIO::gen_spline(n, delta, t, sp);
  const double rdx = 1.0 / delta;
  auto err = [&](int lo, int hi, double &emax, double &dmax) {
    emax = dmax = 0.0;
    for (int s = lo; s < hi; ++s)
      for (int i = 1; i < 32; ++i) {
        const double x = (s + i / 32.0) * delta;
        double v = 0.0, d = 0.0, sv = 0.0, sd = 0.0;
        f(x, v, d);
        EAMSetflIO::eval_spline(sp, x, rdx, n, sv, sd);
        if (z2r) sd = (sd - sv / x) / x;   // (r phi)' -> phi'
        emax = std::max(emax, std::fabs(sd - d));
        dmax = std::max(dmax, std::fabs(d));
      }
  };
  double e = 0.0, m = 0.0, eh = 0.0, mh = 0.0;
  err(s0, s1, e, m);
  err(h0, h1, eh, mh);
  rel = m > 0.0 ? e / m : 0.0;
  head = m > 0.0 ? eh / m : 0.0;
}

void put(std::ostream &os, const Table &t) {
  char b[40];
  for (std::size_t i = 0; i < t.size(); ++i) {
    std::snprintf(b, sizeof b, "%.17g", t[i]);
    os << b << ((i % 5 == 4 || i + 1 == t.size()) ? '\n' : ' ');
  }
}

}  // namespace

const char *style_name(Style s) {
  return s == Style::Alloy ? "eam/alloy" : "eam/fs";
}

Report write_setfl(const EamForm &f, const Settings &s, std::ostream &out) {
  const std::vector<std::string> &el = f.elements();
  const std::size_t N = el.size();
  const bool alloy = s.style == Style::Alloy;
  const bool mb = f.has_density();
  if (s.nr < 5 || s.nrho < 5)
    throw std::invalid_argument("a grid needs at least 5 nodes");

  Report rep;
  rep.nr = s.nr;
  rep.nrho = s.nrho;
  rep.rc = f.cutoff();
  rep.dr = rep.rc / (s.nr - 1);
  const double rc = rep.rc, dr = rep.dr;
  const int nr = s.nr;

  // The densities rho(i, j, r) at an atom of i from a neighbour of j.
  std::vector<std::vector<Table>> g(N, std::vector<Table>(N));
  if (mb)
    for (std::size_t i = 0; i < N; ++i)
      for (std::size_t j = 0; j < N; ++j) {
        g[i][j] = sample_r(nr, dr, rc, false,
                           [&](double r, double &v, double &d) {
                             f.rho(i, j, r, v, d);
                           });
        for (int k = 1; k < nr; ++k)
          if (g[i][j][k] < 0.0)
            throw std::runtime_error(
                "the density at an atom of " + el[i] +
                " from a neighbour of " + el[j] + " is negative at r = " +
                g4(k * dr) +
                " A (a density of FORM SIGNED or a negative WATOM can be): "
                "the EAM styles of LAMMPS tabulate F from density 0 up");
      }

  // eam/alloy: rho(i, j, r) = c_i rho(a, j, r), a the element that
  // receives the most (c_a = 1, the largest factor).
  std::vector<double> c(N, 1.0);
  std::size_t a = 0;
  if (alloy && mb) {
    std::vector<double> norm(N, 0.0);
    double gmax = 0.0;
    for (std::size_t i = 0; i < N; ++i)
      for (std::size_t j = 0; j < N; ++j)
        for (int k = 1; k < nr; ++k) {
          norm[i] += g[i][j][k] * g[i][j][k];
          gmax = std::max(gmax, std::fabs(g[i][j][k]));
        }
    a = static_cast<std::size_t>(
        std::max_element(norm.begin(), norm.end()) - norm.begin());
    if (norm[a] > 0.0) {
      for (std::size_t i = 0; i < N; ++i) {
        double dot = 0.0;
        for (std::size_t j = 0; j < N; ++j)
          for (int k = 1; k < nr; ++k) dot += g[i][j][k] * g[a][j][k];
        c[i] = dot / norm[a];
      }
      double worst = 0.0;
      std::size_t wi = 0, wj = 0;
      for (std::size_t i = 0; i < N; ++i)
        for (std::size_t j = 0; j < N; ++j)
          for (int k = 1; k < nr; ++k) {
            const double e = std::fabs(g[i][j][k] - c[i] * g[a][j][k]);
            if (e > worst) { worst = e; wi = i; wj = j; }
          }
      if (worst > 1e-12 * gmax)
        throw std::runtime_error(
            "pair_style eam/alloy holds one density per neighbour element, "
            "the same at an atom of every element up to a factor of that "
            "element, and the density at an atom of " + el[wi] +
            " from a neighbour of " + el[wj] +
            " is not such a multiple of the density at an atom of " + el[a] +
            " (WATOM by element pair need not factor): STYLE fs (--style "
            "fs) writes the density of each pair of elements");
    }
  }

  // The density grid.
  if (s.rhomax) {
    rep.rhomax = *s.rhomax;
  } else if (!mb) {
    rep.rhomax = 1.0;
  } else if (auto end = f.embedding_support()) {
    double cmin = 1.0;
    for (double ci : c)
      if (ci > 0.0) cmin = std::min(cmin, ci);
    rep.rhomax = *end / cmin;
  } else {
    throw std::runtime_error(
        "the embedding function of " + f.density_label() +
        " is not constant above any density (its basis is Gaussian or "
        "Knot5), so no density ends the grid: RHOMAX <density> "
        "(--rhomax) gives the last density of the grid");
  }
  if (!(rep.rhomax > 0.0))
    throw std::runtime_error("the last density of the grid, " +
                             g4(rep.rhomax) + ", is not positive");
  rep.drho = rep.rhomax / (s.nrho - 1);
  const double drho = rep.drho;

  auto F = [&](std::size_t i, double x, double &v, double &d) {
    f.embed(i, c[i] * x, v, d);
    d *= c[i];
  };
  std::vector<Table> Ft(N, Table(s.nrho));
  for (std::size_t i = 0; i < N; ++i)
    for (int k = 0; k < s.nrho; ++k) {
      double d = 0.0;
      F(i, k == s.nrho - 1 ? rep.rhomax : k * drho, Ft[i][k], d);
    }
  std::vector<std::vector<Table>> z2r(N);
  for (std::size_t i = 0; i < N; ++i)
    for (std::size_t j = 0; j <= i; ++j)
      z2r[i].push_back(sample_r(nr, dr, rc, true,
                                [&](double r, double &v, double &d) {
                                  f.phi(i, j, r, v, d);
                                }));

  // The file.
  std::string names;
  for (const auto &e : el) names += " " + e;
  out << "Tadah! potential " << s.source << ", written by tadah export for "
      << "pair_style " << style_name(s.style) << "\n";
  out << "Nr " << nr << " dr " << core::format_roundtrip(dr) << " rc "
      << core::format_roundtrip(rc) << "; Nrho " << s.nrho << " drho "
      << core::format_roundtrip(drho) << " rhomax "
      << core::format_roundtrip(rep.rhomax) << "\n";
  out << "Energies in eV, distances in Angstrom\n";
  out << N << names << "\n";
  out << s.nrho << " " << core::format_roundtrip(drho) << " " << nr << " "
      << core::format_roundtrip(dr) << " " << core::format_roundtrip(rc)
      << "\n";
  const Table zero(nr, 0.0);
  for (std::size_t j = 0; j < N; ++j) {
    const int Z = f.atomic_number(j);
    out << Z << " "
        << core::format_roundtrip(core::PeriodicTable::get_mass(Z)) << " "
        << core::format_roundtrip(s.a0) << " " << s.lattice << "\n";
    put(out, Ft[j]);
    if (alloy) {
      put(out, mb ? g[a][j] : zero);
    } else {
      for (std::size_t i = 0; i < N; ++i) put(out, mb ? g[i][j] : zero);
    }
  }
  for (std::size_t i = 0; i < N; ++i)
    for (std::size_t j = 0; j <= i; ++j) put(out, z2r[i][j]);

  // The errors of LAMMPS's interpolation of the written tables.
  const int s0 = static_cast<int>(std::ceil(kReportRFraction * rc / dr));
  const double rlo = s0 * dr;
  for (std::size_t i = 0; i < N; ++i)
    for (std::size_t j = 0; j <= i; ++j) {
      CurveError e{"phi " + el[i] + "-" + el[j], 0.0, rlo, rc, 0.0};
      double h = 0.0;
      spline_error(z2r[i][j], dr, s0, nr - 1, true,
                   [&](double r, double &v, double &d) {
                     f.phi(i, j, r, v, d);
                   },
                   e.rel, 0, 0, h);
      rep.phi.push_back(e);
    }
  if (mb) {
    for (std::size_t j = 0; j < N; ++j)
      for (std::size_t i = 0; i < N; ++i) {
        if (alloy && i != a) continue;
        CurveError e{alloy ? "rho from " + el[j]
                           : "rho " + el[i] + " from " + el[j],
                     0.0, rlo, rc, 0.0};
        double h = 0.0;
        spline_error(g[i][j], dr, s0, nr - 1, false,
                     [&](double r, double &v, double &d) {
                       f.rho(i, j, r, v, d);
                     },
                     e.rel, 0, 0, h);
        rep.rho.push_back(e);
      }
    for (std::size_t i = 0; i < N; ++i) {
      CurveError e{"F " + el[i], 0.0, 2.0 * drho, rep.rhomax, 0.0};
      spline_error(Ft[i], drho, 2, s.nrho - 1, false,
                   [&](double x, double &v, double &d) { F(i, x, v, d); },
                   e.rel, 0, 2, e.head);
      rep.F.push_back(e);
    }
  }
  return rep;
}

}  // namespace eam_export
}  // namespace models
}  // namespace tadah
