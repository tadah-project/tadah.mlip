// SPDX-License-Identifier: LGPL-2.1-or-later
// The expansion of a setfl EAM table in Blip5 bumps (models::eam_expand),
// what tadah expand writes, on the synthetic bcc table of
// synthetic_setfl.h: its accuracy, the checks of its shape outside the
// fitted range, the ladder of sizes (a larger MAXBASIS never gives a larger
// error) and its coefficients, the same in every build.
#include "catch2/catch.hpp"

#include "synthetic_setfl.h"

#include <tadah/models/eam/eam_expand.h>
#include <tadah/models/eam/eam_setfl_io.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

namespace ex = tadah::models::eam_expand;
using tadah::models::EAMSetflIO;

namespace {

/* The synthetic table, written with @p o and read. */
EAMSetflIO table_of(const synthetic_setfl::Options &o =
                        synthetic_setfl::Options()) {
  const std::string path =
      "eam_expand_synthetic_" + std::to_string(::getpid()) + ".eam.alloy";
  synthetic_setfl::write(path, o);
  EAMSetflIO t;
  t.read_setfl(path, "EAM");
  t.build_splines();
  std::remove(path.c_str());
  return t;
}

ex::Settings bcc(double e = 1e-4, double f = 1e-3, int maxbasis = 128) {
  ex::Settings s;
  s.lattice = "bcc";
  s.a0 = 3.3;
  s.energy_tolerance = e;
  s.force_tolerance = f;
  s.maxbasis = maxbasis;
  return s;
}

const ex::Curve kCurves[] = {ex::Curve::Phi, ex::Curve::Rho, ex::Curve::F};

}  // namespace

TEST_CASE("eam_expand: the ladder of sizes is 8, 12, 16, 24, ... up to "
          "MAXBASIS",
          "[eam_expand]") {
  CHECK(ex::ladder_sizes(8) == std::vector<int>{8});
  CHECK(ex::ladder_sizes(100) ==
        std::vector<int>{8, 12, 16, 24, 32, 48, 64, 96});
  CHECK(ex::ladder_sizes(128) ==
        std::vector<int>{8, 12, 16, 24, 32, 48, 64, 96, 128});
  CHECK(ex::ladder_sizes(4096).back() == 4096);
}

/* Pins: with the default settings each function of the synthetic table
 * meets its value and derivative targets at a size of the ladder, its
 * largest errors on the fitted range agree with a check on a grid of its
 * own, and the scan's energy error is within the energy tolerance.
 * Before the change: there is no expansion. */
TEST_CASE("eam_expand: the synthetic table is expanded within its targets",
          "[eam_expand][accuracy]") {
  const EAMSetflIO t = table_of();
  const ex::Expansion e(t, bcc());
  const ex::Region &g = e.region();
  CHECK(g.r_min == Approx(0.75 * 3.3 * std::sqrt(3.0) / 2.0).epsilon(1e-5));
  CHECK(g.rcut == 5.0);
  CHECK(g.shell == 12);
  const ex::Result r = e.run();
  for (ex::Curve c : kCurves) {
    const ex::CurveFit &f = r.curve(c);
    INFO(ex::curve_name(c) << " n " << f.n << " value " << f.value_error
                           << " / " << f.value_target << " derivative "
                           << f.derivative_error << " / "
                           << f.derivative_target);
    CHECK(f.met());
    CHECK(f.n <= 128);
    // An independent check on a grid of 997 points of the fitted range.
    const double lo = c == ex::Curve::F ? g.rho_low : g.r_min;
    const double hi = c == ex::Curve::F ? g.rho_check : g.rcut * 0.999;
    for (int j = 0; j <= 996; ++j) {
      const double x = lo + (hi - lo) * j / 996.0;
      double fv, fd, tv, td;
      f.eval(x, fv, fd);
      e.table(c, x, tv, td);
      REQUIRE(std::fabs(fv - tv) <= f.value_target);
      REQUIRE(std::fabs(fd - td) <= f.derivative_target);
    }
  }
  // The table's own functions: phi at r_min and F at rho_low.
  double v, d;
  e.table(ex::Curve::Phi, g.r_min, v, d);
  CHECK(v == Approx(synthetic_setfl::phi(g.r_min)).epsilon(1e-6));
  e.table(ex::Curve::F, g.rho_low, v, d);
  CHECK(v == Approx(synthetic_setfl::F(g.rho_low)).epsilon(1e-6));
  CHECK(r.scan_energy_error < 1e-4);
  CHECK(r.scan_pressure_error < 0.05);
}

/* Pins: on the synthetic table every check of the shape holds: rho >= 0 on
 * the fitted range within its target; below r_min phi falls and is convex
 * and rho is non-negative and monotone; above rho_max F is finite with a
 * slope of one sign. On a table whose phi rises with r (attractive at
 * r_min), the check of phi below r_min fails and the others hold.
 * Before the change: there is no expansion and no check. */
TEST_CASE("eam_expand: the checks of the shape outside the fitted range",
          "[eam_expand][outside]") {
  {
    const EAMSetflIO t = table_of();
    const ex::Result r = ex::Expansion(t, bcc()).run();
    REQUIRE(r.checks.size() == 4);
    for (const ex::Check &k : r.checks) {
      INFO(k.what);
      CHECK(k.held);
    }
    // phi grows towards r = 0 and F levels off beyond 1.5 rho_max.
    double v0, d0, v1, d1;
    r.phi.eval(0.0, v0, d0);
    r.phi.eval(r.region.r_min, v1, d1);
    CHECK(v0 > v1);
    r.F.eval(r.region.rho_end, v0, d0);
    r.F.eval(3.0 * r.region.rho_max, v1, d1);
    CHECK(v0 == v1);
    CHECK(d1 == 0.0);
  }
  {
    synthetic_setfl::Options o;
    o.attractive = true;
    const EAMSetflIO t = table_of(o);
    const ex::Result r = ex::Expansion(t, bcc()).run();
    REQUIRE(r.checks.size() == 4);
    CHECK(r.checks[0].held);
    CHECK(r.checks[1].what == "phi falls and is convex below r_min");
    CHECK_FALSE(r.checks[1].held);
    CHECK(r.checks[2].held);
    CHECK(r.checks[3].held);
  }
}

/* Pins: the stated rule. A larger MAXBASIS never turns a function that
 * meets its targets into one that misses them: from the first MAXBASIS at
 * which the largest counted ratio M is at most 1, it stays so, with the
 * default targets (phi meets them first at n = 128, between MAXBASIS 96
 * and 128) and with a force tolerance that no size up to 128 meets, so
 * that the derivative ratio starts to count at MAXBASIS 192. When a
 * function meets no target set, a larger MAXBASIS never gives it a larger
 * largest ratio (here the value ratio, no target being met). With the
 * default targets a MAXBASIS above the size chosen chooses the same size
 * and coefficients.
 * Before the fix: M was the sum of the ratios, which can exceed 1 at a
 * size that meets both targets. */
TEST_CASE("eam_expand: a larger MAXBASIS never misses targets it met",
          "[eam_expand][maxbasis]") {
  const EAMSetflIO t = table_of();
  const std::vector<int> maxbasis = {8, 12, 16, 24, 32, 48, 64, 96, 128,
                                     192, 256};
  const std::vector<std::pair<double, double>> meeting = {
      {1e-4, 1e-3}, {7.57e-6, 7.57e-5}};
  for (const auto &tol : meeting)
    for (ex::Curve c : kCurves) {
      bool met = false;
      for (int m : maxbasis) {
        const ex::CurveFit f =
            ex::Expansion(t, bcc(tol.first, tol.second, m)).ladder(c);
        INFO("TOLERANCE " << tol.first << " " << tol.second << " "
                          << ex::curve_name(c) << " MAXBASIS " << m << " n "
                          << f.n << " M " << f.measure());
        CHECK(f.n <= m);
        if (met) CHECK(f.measure() <= 1.0);
        met = met || f.measure() <= 1.0;
      }
    }
  for (ex::Curve c : kCurves) {
    double last = HUGE_VAL;
    for (int m : maxbasis) {
      const ex::CurveFit f =
          ex::Expansion(t, bcc(1e-12, 1e-12, m)).ladder(c);
      INFO(ex::curve_name(c) << " MAXBASIS " << m << " n " << f.n << " M "
                             << f.measure());
      CHECK_FALSE(f.value_met_by_some);
      CHECK_FALSE(f.derivative_met_by_some);
      CHECK(f.measure() <= last);
      last = f.measure();
    }
  }
  for (ex::Curve c : kCurves) {
    const ex::CurveFit chosen = ex::Expansion(t, bcc()).ladder(c);
    REQUIRE(chosen.met());
    const ex::CurveFit larger =
        ex::Expansion(t, bcc(1e-4, 1e-3, 1024)).ladder(c);
    CHECK(larger.n == chosen.n);
    CHECK(larger.c == chosen.c);
  }
  // No size meets either target: M is the value ratio, and the size of the
  // smallest value error is taken.
  const ex::Expansion none(t, bcc(1e-12, 1e-12, 96));
  for (ex::Curve c : kCurves) {
    const ex::CurveFit f = none.ladder(c);
    CHECK(f.measure() == f.value_error / f.value_target);
    for (int n : ex::ladder_sizes(96))
      CHECK(f.value_error <= none.fit(c, n).value_error);
  }
}

/* Pins: a function that meets both targets at a smaller size keeps that
 * size: with the default targets rho meets them first at n = 32 (value and
 * derivative ratios about 0.54 and 0.79) and takes 32 at MAXBASIS 128.
 * Before the fix: M was the sum of the ratios, 1.33 at 32, and rho took
 * 48, whose sum is below 1. */
TEST_CASE("eam_expand: a function keeps the first size that meets both "
          "targets",
          "[eam_expand][maxbasis][first]") {
  const EAMSetflIO t = table_of();
  const ex::Expansion e(t, bcc());
  const ex::CurveFit f = e.ladder(ex::Curve::Rho);
  CHECK(f.met());
  CHECK(f.n == 32);
  CHECK(f.value_error / f.value_target +
            f.derivative_error / f.derivative_target > 1.0);
  CHECK_FALSE(e.fit(ex::Curve::Rho, 24).met());
}

/* Pins: a ratio that starts to count at a larger MAXBASIS. With the
 * default tolerances scaled by 0.0757 (the same fits, smaller targets),
 * phi meets its value target from n = 128 and its derivative target only
 * at n = 192 (ratio about 0.99, with a value ratio about 0.09): at MAXBASIS
 * 128 the derivative ratio is left out and phi takes 128; at 192 and 256
 * it counts, and phi takes 192, which meets both.
 * Before the fix: the sum of the ratios at 192, about 1.08, made phi miss
 * its targets at MAXBASIS 192 after meeting them at 128. */
TEST_CASE("eam_expand: a ratio that starts to count at a larger MAXBASIS",
          "[eam_expand][maxbasis][counts]") {
  const EAMSetflIO t = table_of();
  const ex::CurveFit at128 =
      ex::Expansion(t, bcc(7.57e-6, 7.57e-5, 128)).ladder(ex::Curve::Phi);
  CHECK_FALSE(at128.derivative_met_by_some);
  CHECK(at128.n == 128);
  CHECK(at128.measure() <= 1.0);
  for (int m : {192, 256}) {
    const ex::CurveFit f =
        ex::Expansion(t, bcc(7.57e-6, 7.57e-5, m)).ladder(ex::Curve::Phi);
    INFO("MAXBASIS " << m << " value " << f.value_error / f.value_target
                     << " derivative "
                     << f.derivative_error / f.derivative_target);
    CHECK(f.derivative_met_by_some);
    CHECK(f.n == 192);
    CHECK(f.met());
    CHECK(f.measure() <= 1.0);
    CHECK(f.value_error / f.value_target +
              f.derivative_error / f.derivative_target > 1.0);
  }
}

/* Pins: the transition between MAXBASIS values around the first size that
 * meets both targets. On the synthetic table phi meets its default targets
 * first at n = 128: with MAXBASIS 96 it misses them and takes the size of
 * the smallest M, above 1; with MAXBASIS 128, 192 and 256 it meets
 * them, at n = 128 and the same coefficients.
 * Before the fix: the help promised a sum that never grows, which a
 * meeting size (a sum up to 2) need not keep against a missing one (a sum
 * above 1). */
TEST_CASE("eam_expand: a larger MAXBASIS keeps a function that meets its "
          "targets",
          "[eam_expand][maxbasis][transition]") {
  const EAMSetflIO t = table_of();
  const ex::CurveFit below =
      ex::Expansion(t, bcc(1e-4, 1e-3, 96)).ladder(ex::Curve::Phi);
  CHECK_FALSE(below.met());
  CHECK(below.n <= 96);
  CHECK(below.score() > 1.0);
  const ex::CurveFit first =
      ex::Expansion(t, bcc(1e-4, 1e-3, 128)).ladder(ex::Curve::Phi);
  REQUIRE(first.met());
  CHECK(first.n == 128);
  CHECK(first.score() <= 2.0);
  for (int m : {192, 256}) {
    const ex::CurveFit f =
        ex::Expansion(t, bcc(1e-4, 1e-3, m)).ladder(ex::Curve::Phi);
    INFO("MAXBASIS " << m);
    CHECK(f.met());
    CHECK(f.n == first.n);
    CHECK(f.c == first.c);
  }
}

/* Pins: a ratio that no size meets is left out of the measure. On a table
 * whose F has a kink (a jump of F' at rho = 6) no size meets F's
 * derivative target, and with an energy tolerance of 1e-3 eV/atom the
 * sizes 96 and 128 meet its value target: M is the value ratio, at most 1
 * at both, and F takes the smaller, 96.
 * Before the fix: a target no size met made the value ratio rank the
 * sizes alone, and F took 128, the smallest value ratio. */
TEST_CASE("eam_expand: a ratio no size meets is left out",
          "[eam_expand][maxbasis][rank]") {
  synthetic_setfl::Options o;
  o.kink = 0.02;
  const EAMSetflIO t = table_of(o);
  const ex::Expansion e(t, bcc(1e-3, 1e-3, 128));
  const ex::CurveFit f = e.ladder(ex::Curve::F);
  CHECK(f.value_met_by_some);
  CHECK_FALSE(f.derivative_met_by_some);
  CHECK(f.measure() == f.value_error / f.value_target);
  CHECK(f.n == 96);
  for (int n : ex::ladder_sizes(128)) {
    const ex::CurveFit g = e.fit(ex::Curve::F, n);
    INFO("n " << n << " value " << g.value_error << " derivative "
              << g.derivative_error);
    CHECK(g.derivative_error > g.derivative_target);
  }
  CHECK(e.fit(ex::Curve::F, 64).value_error > f.value_target);
}

/* Pins: the range where an error exceeds its target. On the table whose F
 * has a kink at rho = 6, F's derivative error exceeds its target on a
 * range around 6, inside F's fitted range: at both ends of the range, and
 * at no point of a grid of its own over F's fitted range farther than a
 * step of the error grid outside it. F's value, phi and rho meet their
 * targets: no range.
 * Before the change: the expansion gave no range. */
TEST_CASE("eam_expand: the range where an error exceeds its target",
          "[eam_expand][over]") {
  synthetic_setfl::Options o;
  o.kink = 0.02;
  const EAMSetflIO t = table_of(o);
  const ex::Expansion e(t, bcc(1e-3, 1e-3, 128));
  const ex::Region &g = e.region();
  const ex::Result r = e.run();
  const ex::CurveFit &f = r.F;
  const double low = f.derivative_over_low, high = f.derivative_over_high;
  INFO("F n " << f.n << " derivative error over its target from " << low
              << " to " << high << " of " << g.rho_low << " to "
              << g.rho_check);
  REQUIRE(f.derivative_error > f.derivative_target);
  CHECK(low > g.rho_low);
  CHECK(low < 6.0);
  CHECK(high > 6.0);
  CHECK(high < g.rho_check);
  double fv, fd, tv, td;
  for (double x : {low, high}) {
    f.eval(x, fv, fd);
    e.table(ex::Curve::F, x, tv, td);
    CHECK(std::fabs(fd - td) > f.derivative_target);
  }
  const double step = (g.rho_check - g.rho_low) / 4000.0;
  for (int j = 0; j <= 996; ++j) {
    const double x = g.rho_low + (g.rho_check - g.rho_low) * j / 996.0;
    f.eval(x, fv, fd);
    e.table(ex::Curve::F, x, tv, td);
    if (std::fabs(fd - td) > f.derivative_target) {
      INFO("x " << x);
      CHECK(x >= low - step);
      CHECK(x <= high + step);
    }
  }
  CHECK(f.value_error <= f.value_target);
  CHECK(f.value_over_low == 0.0);
  CHECK(f.value_over_high == 0.0);
  for (const ex::CurveFit *c : {&r.phi, &r.rho}) {
    INFO(ex::curve_name(c->curve));
    CHECK(c->met());
    CHECK(c->value_over_low == 0.0);
    CHECK(c->value_over_high == 0.0);
    CHECK(c->derivative_over_low == 0.0);
    CHECK(c->derivative_over_high == 0.0);
  }
}

/* Pins: the a/a0 of the scan where the energy error per atom exceeds the
 * energy tolerance: with MAXBASIS 32 on the synthetic table, a part of the
 * scan from its smallest a/a0; with the default MAXBASIS, none.
 * Before the fix: no such range was found. */
TEST_CASE("eam_expand: the a/a0 where the energy error exceeds TOLERANCE",
          "[eam_expand][scan]") {
  const EAMSetflIO t = table_of();
  {
    const ex::Result r = ex::Expansion(t, bcc()).run();
    CHECK(r.scan_energy_over_low == 0.0);
    CHECK(r.scan_energy_over_high == 0.0);
  }
  const ex::Expansion e(t, bcc(1e-4, 1e-3, 32));
  const ex::Result r = e.run();
  INFO("from " << r.scan_energy_over_low << " to "
               << r.scan_energy_over_high);
  CHECK(r.scan_energy_error > 1e-4);
  CHECK(r.scan_energy_over_low >= 0.75);
  CHECK(r.scan_energy_over_high >= r.scan_energy_over_low);
  CHECK(r.scan_energy_over_high < 1.1);
  double e0, p0, e1, p1;
  e.scan_point(r.scan_energy_over_low, e0, p0);
  e.scan_point(r, r.scan_energy_over_low, e1, p1);
  CHECK(std::fabs(e1 - e0) > 1e-4);
}

/* Pins: the coefficients of each function at n = 12 on the synthetic
 * table, as one build computed them, within 1e-10 of their largest
 * magnitude in every build (compiler, optimisation, -march=native, fast
 * math): the expansion has no search and no iteration, and its solve the
 * same order of operations everywhere.
 * Before the change: there is no expansion. */
TEST_CASE("eam_expand: the coefficients are the same in every build",
          "[eam_expand][regression]") {
  const std::vector<std::vector<double>> stored = {
      // phi
      {70.243110581184155, 66.778384832013685, 44.561096235206442,
       29.237415924597649, 15.847513559725932, 7.4649091865389563,
       0.94307052657521584, 0.066308978284574743, 0.020741636697158117,
       -0.017258213021788409, 0.00071641051088614633,
       -0.0046259427384971316},
      // rho
      {7.1896541229423754, 5.8871814729528733, 4.5536610136960629,
       3.4233683949801468, 2.4512497254922101, 1.6648397013669587,
       1.0372820641761265, 0.59770696610562135, 0.31528135944831115,
       0.14639074489970355, 0.054795145931177971, 0.015469133041624469},
      // F
      {2.283938078986496, 2.2403771721081585, 1.9806513906054737,
       1.7572745523052866, 1.5359838945079261, 1.3307505555899379,
       1.1257992984227623, 0.93953432037977802, 0.74204980205233684,
       0.57904638315791657, 0.37439167942524837, 0.25268667616433432}};
  const EAMSetflIO t = table_of();
  const ex::Expansion e(t, bcc());
  for (ex::Curve c : kCurves) {
    const ex::CurveFit f = e.fit(c, 12);
    const std::vector<double> &want = stored[static_cast<int>(c)];
    INFO(ex::curve_name(c));
    std::string got;
    for (double x : f.c) {
      char buf[40];
      std::snprintf(buf, sizeof buf, "%.17g, ", x);
      got += buf;
    }
    INFO("computed: " << got);
    REQUIRE(want.size() == f.c.size());
    double scale = 0.0;
    for (double x : want) scale = std::max(scale, std::fabs(x));
    for (std::size_t k = 0; k < want.size(); ++k)
      CHECK(std::fabs(f.c[k] - want[k]) <= 1e-10 * scale);
  }
}

/* Pins: the embedding function of the expansion is 0 at density 0: of a
 * table whose F(0) is not 0, the expansion is that of F - F(0), so the
 * potential's energies are the table's less F(0) per atom.
 * Before the change: there is no expansion. */
TEST_CASE("eam_expand: the embedding function is zero-referenced",
          "[eam_expand][reference]") {
  synthetic_setfl::Options o;
  o.F_shift = 1.5;
  const EAMSetflIO shifted = table_of(o), plain = table_of();
  const ex::Expansion es(shifted, bcc()), ep(plain, bcc());
  CHECK(es.region().F0 == Approx(1.5).margin(1e-9));
  CHECK(ep.region().F0 == Approx(0.0).margin(1e-9));
  const ex::CurveFit fs = es.ladder(ex::Curve::F);
  const ex::CurveFit fp = ep.ladder(ex::Curve::F);
  REQUIRE(fs.n == fp.n);
  double v, d;
  fs.eval(0.0, v, d);
  CHECK(v == Approx(0.0).margin(1e-12));
  for (int j = 0; j <= 100; ++j) {
    const double q = es.region().rho_low +
                     (es.region().rho_check - es.region().rho_low) * j / 100.0;
    double vs, ds, vp, dp;
    fs.eval(q, vs, ds);
    fp.eval(q, vp, dp);
    CHECK(vs == Approx(vp).margin(1e-8));
    CHECK(vs == Approx(synthetic_setfl::F(q)).margin(fs.value_target));
  }
}

/* Pins: the embedding function of a table whose F ends below the host
 * densities of the scan is that of LAMMPS (pair_style eam/alloy), which
 * continues F linearly past the table's last density with the slope of its
 * last interval: on the fitted range up to rho_max the expansion with 128
 * functions follows it within twice its targets.
 * Before the fix: past the table's end the expansion levelled F off, and
 * its error range ended at the table's end. */
TEST_CASE("eam_expand: F past the end of the table is LAMMPS's linear "
          "continuation",
          "[eam_expand][table_end]") {
  synthetic_setfl::Options o;
  o.rho_end = 10.0;
  const EAMSetflIO t = table_of(o);
  const ex::Expansion e(t, bcc());
  const ex::Region &g = e.region();
  REQUIRE(g.table_rho_end == Approx(10.0));
  REQUIRE(g.rho_max > 12.0);
  CHECK(g.rho_check == g.rho_max);
  const ex::CurveFit f = e.fit(ex::Curve::F, 128);
  CHECK(f.value_error <= f.value_target);
  const double drho = 10.0 / (o.points - 1);
  const double end = synthetic_setfl::F(10.0);
  const double slope = (end - synthetic_setfl::F(10.0 - drho)) / drho;
  for (int j = 0; j <= 100; ++j) {
    const double q = 10.0 + (g.rho_max - 10.0) * j / 100.0;
    double v, d;
    f.eval(q, v, d);
    INFO("rho " << q);
    CHECK(std::fabs(v - (end + slope * (q - 10.0))) <= 2 * f.value_target);
    CHECK(std::fabs(d - slope) <= 2 * f.derivative_target);
  }
}
