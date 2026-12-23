// SPDX-License-Identifier: LGPL-2.1-or-later
// The setfl files of tadah export (models::eam_export::write_setfl) of the
// potentials of eam_form_potentials.h: the written tables hold the
// potential's functions at their nodes (BIAS in F), the density grid ends
// where the embedding function becomes constant, and the errors the
// report gives are those of LAMMPS's interpolation of the written tables
// against the potential, measured here from the file.
#include "catch2/catch.hpp"

#include "eam_form_potentials.h"

#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/eam/eam_form.h>
#include <tadah/models/eam/eam_setfl_io.h>
#include <tadah/models/eam/eam_setfl_write.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

namespace ee = tadah::models::eam_export;
namespace pots = eam_form_potentials;
using Fn = std::function<void(double, double &, double &)>;

tadah::core::Context load(const pots::Knobs &k = pots::Knobs()) {
  tadah::core::PeriodicTable::initialize();
  const std::string path =
      "eam_setfl_write_" + std::to_string(::getpid()) + ".tadah";
  pots::write(path, k);
  tadah::core::Context c = tadah::core::parse_potential_file(path);
  std::remove(path.c_str());
  return c;
}

/* A setfl file of N elements, read as LAMMPS reads it. */
struct Setfl {
  int n = 0, nrho = 0, nr = 0;
  double drho = 0, dr = 0, rc = 0;
  std::vector<std::vector<double>> F;                 // [element]
  std::vector<std::vector<std::vector<double>>> rho;  // [block][sub]
  std::vector<std::vector<std::vector<double>>> z2r;  // [i][j <= i]
};

Setfl parse(const std::string &text, bool fs) {
  std::istringstream is(text);
  std::string line;
  for (int i = 0; i < 3; ++i) std::getline(is, line);
  Setfl s;
  is >> s.n;
  std::getline(is, line);
  is >> s.nrho >> s.drho >> s.nr >> s.dr >> s.rc;
  auto table = [&](int m) {
    std::vector<double> t(m);
    for (double &x : t) is >> x;
    return t;
  };
  for (int e = 0; e < s.n; ++e) {
    std::string z, mass, a0, lattice;
    is >> z >> mass >> a0 >> lattice;
    s.F.push_back(table(s.nrho));
    s.rho.emplace_back();
    for (int b = 0; b < (fs ? s.n : 1); ++b) s.rho.back().push_back(table(s.nr));
  }
  for (int i = 0; i < s.n; ++i) {
    s.z2r.emplace_back();
    for (int j = 0; j <= i; ++j) s.z2r.back().push_back(table(s.nr));
  }
  return s;
}

/* max |spline' - f'| / max |f'| over segments [s0, s1), 31 points each. */
double rel_error(const std::vector<double> &t, double delta, int s0, int s1,
                 bool z2r, const Fn &f) {
  const int n = static_cast<int>(t.size());
  std::vector<std::vector<double>> sp(n + 1, std::vector<double>(7, 0.0));
  tadah::models::EAMSetflIO::gen_spline(n, delta, t, sp);
  double e = 0, m = 0;
  for (int s = s0; s < s1; ++s)
    for (int i = 1; i < 32; ++i) {
      const double x = (s + i / 32.0) * delta;
      double v, d, sv, sd;
      f(x, v, d);
      tadah::models::EAMSetflIO::eval_spline(sp, x, 1.0 / delta, n, sv, sd);
      if (z2r) sd = (sd - sv / x) / x;
      e = std::max(e, std::fabs(sd - d));
      m = std::max(m, std::fabs(d));
    }
  return e / m;
}

bool same(double reported, double measured) {
  return std::fabs(reported - measured) <= 1e-9 * measured;
}

}  // namespace

/* Pins: the file holds phi, rho and F (with BIAS) at their nodes, its grid
 * ends at the end of the embedding's support, and each reported error is
 * that of the interpolation of the written table, for eam/fs and
 * eam/alloy. Before the change: there is no writer. */
TEST_CASE("tadah export reports the interpolation error of the grids it "
          "writes",
          "[eam_export]") {
  const tadah::models::EamForm f(load());
  REQUIRE(f.elements() == std::vector<std::string>{"Ta", "W"});
  REQUIRE(f.embedding_support().has_value());
  CHECK(*f.embedding_support() == Approx(6.0 + 3.0 / 0.8));

  for (const bool fs : {true, false}) {
    INFO((fs ? "eam/fs" : "eam/alloy"));
    ee::Settings s;
    s.style = fs ? ee::Style::FS : ee::Style::Alloy;
    s.nr = 2000;
    s.nrho = 3000;
    s.source = "test.tadah";
    std::ostringstream os;
    const ee::Report rep = ee::write_setfl(f, s, os);
    const Setfl t = parse(os.str(), fs);
    REQUIRE(t.n == 2);
    REQUIRE(t.nr == 2000);
    REQUIRE(t.nrho == 3000);
    CHECK(t.rc == Approx(5.5));
    CHECK(rep.rhomax == Approx(t.drho * (t.nrho - 1)));
    if (fs) CHECK(rep.rhomax == Approx(6.0 + 3.0 / 0.8));

    // The nodes hold the potential's functions; F(0) is the BIAS energy
    // (REFERENCE ZERO).
    CHECK(t.F[0][0] == Approx(-1.5));
    CHECK(t.F[1][0] == Approx(-2.5));
    for (int k : {1, 777, 1999 - 1}) {
      const double r = k * t.dr;
      double v, d;
      f.phi(1, 0, r, v, d);
      CHECK(t.z2r[1][0][k] == Approx(r * v).epsilon(1e-14));
      if (fs) {
        f.rho(0, 1, r, v, d);   // at Ta from W: block W, Ta's entry
        CHECK(t.rho[1][0][k] == Approx(v).epsilon(1e-14));
      }
    }
    if (fs)
      for (int k : {0, 1000, 2999}) {
        double v, d;
        f.embed(1, k * t.drho, v, d);
        CHECK(t.F[1][k] == Approx(v).epsilon(1e-14));
      }

    const int s0 = static_cast<int>(std::ceil(0.25 * t.rc / t.dr));
    REQUIRE(rep.phi.size() == 3);
    std::size_t p = 0;
    for (int i = 0; i < 2; ++i)
      for (int j = 0; j <= i; ++j, ++p) {
        const double m = rel_error(
            t.z2r[i][j], t.dr, s0, t.nr - 1, true,
            [&](double r, double &v, double &d) { f.phi(i, j, r, v, d); });
        INFO(rep.phi[p].name << " reported " << rep.phi[p].rel
                             << ", measured " << m);
        CHECK(same(rep.phi[p].rel, m));
        CHECK(m < 1e-6);
        CHECK(rep.phi[p].low == Approx(s0 * t.dr));
      }
    if (fs) {
      REQUIRE(rep.rho.size() == 4);
      std::size_t q = 0;
      for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i, ++q) {
          const double m = rel_error(
              t.rho[j][i], t.dr, s0, t.nr - 1, false,
              [&](double r, double &v, double &d) { f.rho(i, j, r, v, d); });
          INFO(rep.rho[q].name << " reported " << rep.rho[q].rel
                               << ", measured " << m);
          CHECK(same(rep.rho[q].rel, m));
        }
    } else {
      REQUIRE(rep.rho.size() == 2);
    }
    REQUIRE(rep.F.size() == 2);
    for (int i = 0; i < 2; ++i) {
      CHECK(rep.F[i].rel < 1e-6);
      CHECK(rep.F[i].low == Approx(2.0 * t.drho));
      if (!fs) continue;   // eam/alloy's F_i(x) = F(c_i x) + bias_i
      const Fn Fi = [&](double x, double &v, double &d) {
        f.embed(i, x, v, d);
      };
      const double m = rel_error(t.F[i], t.drho, 2, t.nrho - 1, false, Fi);
      INFO(rep.F[i].name << " reported " << rep.F[i].rel << ", measured "
                         << m);
      CHECK(same(rep.F[i].rel, m));
      CHECK(rep.F[i].head > rep.F[i].rel);
    }
  }
}

/* Pins: a potential without a many-body term writes densities of 0 and F
 * of its BIAS energy alone, on a density grid ending at 1. */
TEST_CASE("tadah export writes a pair potential with F of its BIAS energy",
          "[eam_export]") {
  pots::Knobs k;
  k.many_body = false;
  const tadah::core::Context c = load(k);
  const tadah::models::EamForm f(c);
  REQUIRE_FALSE(f.has_density());
  ee::Settings s;
  s.style = ee::Style::FS;
  s.nr = 100;
  s.nrho = 50;
  std::ostringstream os;
  const ee::Report rep = ee::write_setfl(f, s, os);
  const Setfl t = parse(os.str(), true);
  CHECK(rep.rhomax == 1.0);
  CHECK(rep.rho.empty());
  CHECK(rep.F.empty());
  for (int e = 0; e < 2; ++e) {
    for (double x : t.F[e]) CHECK(x == (e == 0 ? -1.5 : -2.5));
    for (const auto &r : t.rho[e])
      for (double x : r) CHECK(x == 0.0);
  }
}

/* Pins: the density grid of a DM_REAM potential of Blip or Blip5 bumps
 * ends where its embedding function becomes constant, and the file holds
 * its rho and F at their nodes, with the reported error of F that of the
 * written table. Before the change: the grid of DM_REAM needed RHOMAX. */
TEST_CASE("tadah export ends the density grid of DM_REAM at the end of its "
          "embedding bumps",
          "[eam_export]") {
  {
    pots::Knobs k;
    k.ream_basis = "0";   // Blip: half-width 2
    const tadah::models::EamForm f(load(k));
    REQUIRE(f.embedding_support().has_value());
    CHECK(*f.embedding_support() == Approx(6.0 + 2.0 / 0.8));
  }
  pots::Knobs k;
  k.ream_basis = "3";     // Blip5: half-width 3
  const tadah::models::EamForm f(load(k));
  REQUIRE(f.density_label() == "DM_REAM");
  ee::Settings s;
  s.style = ee::Style::FS;
  s.nr = 2000;
  s.nrho = 3000;
  std::ostringstream os;
  const ee::Report rep = ee::write_setfl(f, s, os);
  const Setfl t = parse(os.str(), true);
  CHECK(rep.rhomax == Approx(6.0 + 3.0 / 0.8));
  CHECK(t.drho * (t.nrho - 1) == Approx(rep.rhomax));
  for (int k2 : {1, 777, 1998}) {
    double v, d;
    f.rho(0, 1, k2 * t.dr, v, d);
    CHECK(t.rho[1][0][k2] == Approx(v).epsilon(1e-14));
  }
  REQUIRE(rep.F.size() == 2);
  for (int i = 0; i < 2; ++i) {
    for (int k2 : {0, 1000, 2999}) {
      double v, d;
      f.embed(i, k2 * t.drho, v, d);
      CHECK(t.F[i][k2] == Approx(v).epsilon(1e-14));
    }
    // Constant from the end of the bumps on.
    double v, d;
    f.embed(i, rep.rhomax * 1.5, v, d);
    CHECK(d == 0.0);
    CHECK(t.F[i][t.nrho - 1] == Approx(v).epsilon(1e-14));
    const double m = rel_error(
        t.F[i], t.drho, 2, t.nrho - 1, false,
        [&](double x, double &vv, double &dd) { f.embed(i, x, vv, dd); });
    INFO(rep.F[i].name << " reported " << rep.F[i].rel << ", measured "
                       << m);
    CHECK(same(rep.F[i].rel, m));
  }
}
