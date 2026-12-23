// SPDX-License-Identifier: LGPL-2.1-or-later
#include "catch2/catch.hpp"
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <tadah/core/registry.h>
#include <tadah/models/cutoffs.h>
#include <string>

using namespace tadah::core;
using namespace tadah::models;
TEST_CASE( "Testing Cutoffs: Cut_Dummy", "[Cut_Dummy]" ) {

    REQUIRE_NOTHROW(Cut_Dummy());

    double rcut2b = 6.2;
    double rcut2bsq = rcut2b*rcut2b;
    using Cut = Cut_Dummy;
    std::string cuttype = "Cut_Dummy";
    Cut_Base *c2b = new Cut( rcut2b );

    REQUIRE( c2b->label() == cuttype );

    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

    // cutoff cannot be negative
    double temp = -0.1;
    REQUIRE_THROWS(Cut( temp ));
    REQUIRE_THROWS_AS(c2b->set_rcut(temp), std::runtime_error);
    REQUIRE_THROWS_AS(c2b->test_rcut(temp), std::runtime_error);

    // recheck after resetting cutoff
    rcut2b=3.4;
    rcut2bsq=rcut2b*rcut2b;
    c2b->set_rcut(100000);
    c2b->set_rcut(rcut2b);
    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

    delete c2b;
}
TEST_CASE( "Testing Cutoffs: Cut_Cos", "[Cut_Cos]" ) {

    REQUIRE_NOTHROW(Cut_Cos());
    double rcut2b = 6.2;
    double rcut2bsq = rcut2b*rcut2b;
    using Cut = Cut_Cos;
    std::string cuttype = "Cut_Cos";
    Cut_Base *c2b = new Cut( rcut2b );

    REQUIRE( c2b->label() == cuttype );

    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc(0) == 1);
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

  REQUIRE_THAT(c2b->calc(2.0),
               Catch::Matchers::WithinAbs(0.76448200516348, 1e-12));
  REQUIRE_THAT(c2b->calc_prime(2.0),
               Catch::Matchers::WithinAbs(-0.21500762619812, 1e-12));


    // cutoff cannot be negative
    double temp = -0.1;
    REQUIRE_THROWS(Cut( temp ));
    REQUIRE_THROWS_AS(c2b->set_rcut(temp), std::runtime_error);
    REQUIRE_THROWS_AS(c2b->test_rcut(temp), std::runtime_error);

    // recheck after resetting cutoff
    rcut2b=3.4;
    rcut2bsq=rcut2b*rcut2b;
    c2b->set_rcut(100000);
    c2b->set_rcut(rcut2b);
    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

    delete c2b;
}
TEST_CASE( "Testing Cutoffs: Cut_Tanh", "[Cut_Tanh]" ) {
    REQUIRE_NOTHROW(Cut_Tanh());

    double rcut2b = 6.2;
    double rcut2bsq = rcut2b*rcut2b;
    using Cut = Cut_Tanh;
    std::string cuttype = "Cut_Tanh";
    Cut_Base *c2b = new Cut( rcut2b );

    REQUIRE( c2b->label() == cuttype );


    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );
  REQUIRE_THAT(c2b->calc(2.0),
               Catch::Matchers::WithinAbs(0.20521106432925, 1e-12));
  REQUIRE_THAT(c2b->calc_prime(2.0),
               Catch::Matchers::WithinAbs(-0.1097751763050810, 1e-12));

    // cutoff cannot be negative
    double temp = -0.1;
    REQUIRE_THROWS(Cut( temp ));
    REQUIRE_THROWS_AS(c2b->set_rcut(temp), std::runtime_error);
    REQUIRE_THROWS_AS(c2b->test_rcut(temp), std::runtime_error);

    // recheck after resetting cutoff
    rcut2b=3.4;
    rcut2bsq=rcut2b*rcut2b;
    c2b->set_rcut(100000);
    c2b->set_rcut(rcut2b);
    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

    delete c2b;
}
TEST_CASE( "Testing Cutoffs: Cut_PolyS", "[Cut_PolyS]" ) {

    REQUIRE_NOTHROW(Cut_PolyS());
    double rcut2b = 6.2;
    double rcut2bsq = rcut2b*rcut2b;
    using Cut = Cut_PolyS;
    std::string cuttype = "Cut_PolyS";
    Cut_Base *c2b = new Cut( rcut2b );

    REQUIRE( c2b->label() == cuttype );

    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

    // cutoff cannot be negative
    double temp = -0.1;
    REQUIRE_THROWS(Cut( temp ));
    REQUIRE_THROWS_AS(c2b->set_rcut(temp), std::runtime_error);
    REQUIRE_THROWS_AS(c2b->test_rcut(temp), std::runtime_error);

    // recheck after resetting cutoff
    rcut2b=3.4;
    rcut2bsq=rcut2b*rcut2b;
    c2b->set_rcut(100000);
    c2b->set_rcut(rcut2b);
    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

  REQUIRE_THAT(c2b->calc(2.0),
               Catch::Matchers::WithinAbs(1, 1e-12));
  REQUIRE_THAT(c2b->calc_prime(2.0),
               Catch::Matchers::WithinAbs(0, 1e-12));

  REQUIRE_THAT(c2b->calc(3.0),
               Catch::Matchers::WithinAbs(0.31744, 1e-12));
  REQUIRE_THAT(c2b->calc_prime(3.0),
               Catch::Matchers::WithinAbs(-1.728, 1e-12));
    delete c2b;
}
TEST_CASE( "Testing Cutoffs: Cut_CosS", "[Cut_CosS]" ) {

    REQUIRE_NOTHROW(Cut_CosS());
    double rcut2b = 6.2;
    double rcut2bsq = rcut2b*rcut2b;
    using Cut = Cut_CosS;
    std::string cuttype = "Cut_CosS";
    Cut_Base *c2b = new Cut( rcut2b );

    REQUIRE( c2b->label() == cuttype );

    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

    // cutoff cannot be negative
    double temp = -0.1;
    REQUIRE_THROWS(Cut( temp ));
    REQUIRE_THROWS_AS(c2b->set_rcut(temp), std::runtime_error);
    REQUIRE_THROWS_AS(c2b->test_rcut(temp), std::runtime_error);

    // recheck after resetting cutoff
    rcut2b=3.4;
    rcut2bsq=rcut2b*rcut2b;
    c2b->set_rcut(100000);
    c2b->set_rcut(rcut2b);
    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

  REQUIRE_THAT(c2b->calc(2.0),
               Catch::Matchers::WithinAbs(1, 1e-12));
  REQUIRE_THAT(c2b->calc_prime(2.0),
               Catch::Matchers::WithinAbs(0, 1e-12));

  REQUIRE_THAT(c2b->calc(3.0),
               Catch::Matchers::WithinAbs(0.3454915028, 1e-10));
  REQUIRE_THAT(c2b->calc_prime(3.0),
               Catch::Matchers::WithinAbs(-1.4939160824, 1e-10));
    delete c2b;
}
TEST_CASE( "Testing Cutoffs: Cut_PT", "[Cut_PT]" ) {

    REQUIRE_NOTHROW(Cut_PT());
    double rcut2b = 6.2;
    double rcut2bsq = rcut2b*rcut2b;
    using Cut = Cut_PT;
    std::string cuttype = "Cut_PT";
    Cut_Base *c2b = new Cut( rcut2b );

    REQUIRE( c2b->label() == cuttype );

    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

    // cutoff cannot be negative
    double temp = -0.1;
    REQUIRE_THROWS(Cut( temp ));
    REQUIRE_THROWS_AS(c2b->set_rcut(temp), std::runtime_error);
    REQUIRE_THROWS_AS(c2b->test_rcut(temp), std::runtime_error);

    // recheck after resetting cutoff
    rcut2b=3.4;
    rcut2bsq=rcut2b*rcut2b;
    c2b->set_rcut(100000);
    c2b->set_rcut(rcut2b);
    REQUIRE( c2b->calc(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( c2b->calc_prime(rcut2b) < std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut()-rcut2b)<std::numeric_limits<double>::min() );
    REQUIRE( std::abs(c2b->get_rcut_sq()-rcut2bsq)<std::numeric_limits<double>::min() );

  REQUIRE_THAT(c2b->calc(2.0),
               Catch::Matchers::WithinAbs(0.2475729061984162, 1e-12));
  REQUIRE_THAT(c2b->calc_prime(2.0),
               Catch::Matchers::WithinAbs(-0.4020924339864764, 1e-12));

  REQUIRE_THAT(c2b->calc(3.0),
               Catch::Matchers::WithinAbs(0.0005734995495457, 1e-10));
  REQUIRE_THAT(c2b->calc_prime(3.0),
               Catch::Matchers::WithinAbs(-0.0122699895740221, 1e-10));
    delete c2b;
}

/* Pins: f(0) and f(r_cut) of every cutoff are the values of the
 * documentation's cutoff table (Tadah.MLIP docs, cutoffs.rst): 1 and 0 for
 * the spatial tapers, tanh(1)^3 (about 0.442) and 0 for Cut_Tanh (the
 * documented normalisation), 1 and 0 for the normalised Cut_PT, and 0 and
 * 1 for the inverse envelope Cut_SinInv. The documentation was corrected,
 * not the code: this pins the code to it (no test checked f(0) before). */
TEST_CASE("Cutoff values at the origin and the radius are those of the "
          "cutoff table",
          "[cutoffs][unified-dm]") {
  const double rc = 5.0;
  const double tanh3 = std::pow(std::tanh(1.0), 3);
  const struct { const char *name; double f0, frc; } table[] = {
      {"Cut_Cos", 1, 0},   {"Cut_CosS", 1, 0}, {"Cut_Poly", 1, 0},
      {"Cut_Poly7", 1, 0}, {"Cut_PolyS", 1, 0}, {"Cut_PT", 1, 0},
      {"Cut_Tanh", tanh3, 0},
      {"Cut_Dummy", 1, 0}, {"Cut_SinInv", 0, 1}};
  for (const auto &row : table) {
    CAPTURE(row.name);
    double r = rc;
    std::unique_ptr<Cut_Base> c(
        tadah::core::factory<Cut_Base, double &>(row.name, r));
    REQUIRE(c);
    CHECK(c->calc(0.0) == Approx(row.f0).margin(1e-14));
    CHECK(c->calc(rc) == Approx(row.frc).margin(1e-14));
  }
}

namespace {
std::unique_ptr<Cut_Base> make_poly7(double rc) {
  double r = rc;
  return std::unique_ptr<Cut_Base>(
      tadah::core::factory<Cut_Base, double &>("Cut_Poly7", r));
}
/* The five-point central difference of g at x, step h: its error is
 * h^4 g^(5)/30 plus the rounding of g times 3/(2h). */
template <class G> double fd5(G g, double x, double h) {
  return (g(x - 2 * h) - 8 * g(x - h) + 8 * g(x + h) - g(x + 2 * h)) /
         (12 * h);
}
/* Cut_Poly7 at r below rc in long double: (1-x)^4 (1 + 4x + 10x^2 + 20x^3),
 * and its first and second derivatives in r. */
struct Poly7Ref {
  long double f, fp, fpp;
};
Poly7Ref poly7_ref(double r, double rc) {
  const long double R = r, RC = rc;
  const long double x = R / RC, u = (RC - R) / RC;
  Poly7Ref p;
  p.f = u * u * u * u * (1 + x * (4 + x * (10 + 20 * x)));
  p.fp = -140 * x * x * x * u * u * u / RC;
  p.fpp = -420 * x * x * u * u * (1 - 2 * x) / (RC * RC);
  return p;
}
}  // namespace

/* Pins: Cut_Poly7 is 1 at r = 0 and 0 at and beyond r_cut, and its zero
 * at r_cut has order 4: from below, f, f', f'' and f''' fall as h^4, h^3,
 * h^2 and h with the distance h to r_cut, so each is 0 there (C^3).
 * Cut_Poly's f''' is -60/r_cut^3 there.
 * Before the fix: no cutoff of that name. */
TEST_CASE("Cut_Poly7: f(0) = 1 and a zero of order 4 at the cutoff radius",
          "[cutoffs][Cut_Poly7]") {
  for (double rc : {3.0, 5.0, 6.2}) {
    CAPTURE(rc);
    auto c = make_poly7(rc);
    REQUIRE(c->label() == "Cut_Poly7");
    CHECK(c->kind() == Cut_Base::Kind::Standard);
    CHECK(c->calc(0.0) == 1.0);
    CHECK(c->calc_prime(0.0) == 0.0);
    for (double r : {rc, 1.1 * rc}) {
      CHECK(c->calc(r) == 0.0);
      CHECK(c->calc_prime(r) == 0.0);
      CHECK(c->calc_double_prime(r) == 0.0);
      CHECK(c->calc_drcut(r) == 0.0);
      CHECK(c->calc_prime_drcut(r) == 0.0);
    }
    // f''' by a central difference of f'' (a quadratic in rc - r near rc)
    auto f3 = [&](double r) {
      const double s = 1e-6 * rc;
      return (c->calc_double_prime(r + s) - c->calc_double_prime(r - s)) /
             (2 * s);
    };
    const double h = 1e-4 * rc;
    CHECK(c->calc(rc - 2 * h) / c->calc(rc - h) == Approx(16).epsilon(1e-3));
    CHECK(c->calc_prime(rc - 2 * h) / c->calc_prime(rc - h) ==
          Approx(8).epsilon(1e-3));
    CHECK(c->calc_double_prime(rc - 2 * h) / c->calc_double_prime(rc - h) ==
          Approx(4).epsilon(1e-3));
    CHECK(f3(rc - 2 * h) / f3(rc - h) == Approx(2).epsilon(1e-3));
    // the leading terms: 35 u^4, -140 u^3/rc, 420 u^2/rc^2, -840 u/rc^3
    const double u = h / rc;
    CHECK(c->calc(rc - h) == Approx(35 * std::pow(u, 4)).epsilon(1e-2));
    CHECK(f3(rc - h) == Approx(-840 * u / std::pow(rc, 3)).epsilon(1e-2));
  }
}

/* Pins: Cut_Poly7's calc_prime, calc_double_prime (in r) and calc_drcut,
 * calc_prime_drcut (in r_cut, at fixed r) are the five-point central
 * differences of calc and calc_prime, to 1e-10 relative.
 * Before the fix: no cutoff of that name. */
TEST_CASE("Cut_Poly7: its derivatives are those of its value",
          "[cutoffs][Cut_Poly7]") {
  const double h = 1e-3;
  for (double rc : {3.0, 5.0, 6.2}) {
    auto c = make_poly7(rc);
    for (double x : {0.15, 0.3, 0.45, 0.65, 0.8, 0.92}) {
      const double r = x * rc;
      CAPTURE(rc, x);
      const double fp = fd5([&](double s) { return c->calc(s); }, r, h);
      const double fpp =
          fd5([&](double s) { return c->calc_prime(s); }, r, h);
      const double frc = fd5(
          [&](double s) { return make_poly7(s)->calc(r); }, rc, h);
      const double fprc = fd5(
          [&](double s) { return make_poly7(s)->calc_prime(r); }, rc, h);
      CHECK(std::fabs(c->calc_prime(r) - fp) <=
            1e-10 * std::fabs(c->calc_prime(r)));
      CHECK(std::fabs(c->calc_double_prime(r) - fpp) <=
            1e-10 * std::fabs(c->calc_double_prime(r)));
      CHECK(std::fabs(c->calc_drcut(r) - frc) <=
            1e-10 * std::fabs(c->calc_drcut(r)));
      CHECK(std::fabs(c->calc_prime_drcut(r) - fprc) <=
            1e-10 * std::fabs(c->calc_prime_drcut(r)));
    }
  }
}

/* Pins: near r_cut (x = 1 - 1e-4, f about 3.5e-15) Cut_Poly7's value,
 * first and second derivatives are those of a long double reference to
 * 1e-12 relative. The expanded polynomial 1 - 35x^4 + 84x^5 - 70x^6 +
 * 20x^7, in double, misses it: its terms cancel to the rounding of 1.
 * Before the fix: no cutoff of that name. */
TEST_CASE("Cut_Poly7 keeps its relative precision near the cutoff radius",
          "[cutoffs][Cut_Poly7]") {
  for (double rc : {3.0, 5.0, 5.3, 6.2}) {
    CAPTURE(rc);
    auto c = make_poly7(rc);
    const double r = rc * (1.0 - 1e-4);
    const Poly7Ref ref = poly7_ref(r, rc);
    const double f = static_cast<double>(ref.f);
    const double fp = static_cast<double>(ref.fp);
    const double fpp = static_cast<double>(ref.fpp);
    CHECK(std::fabs(c->calc(r) - f) <= 1e-12 * f);
    CHECK(std::fabs(c->calc_prime(r) - fp) <= 1e-12 * std::fabs(fp));
    CHECK(std::fabs(c->calc_double_prime(r) - fpp) <= 1e-12 * std::fabs(fpp));
    const double x = r / rc;
    const double expanded =
        1.0 - x * x * x * x * (35.0 - x * (84.0 - x * (70.0 - 20.0 * x)));
    CHECK(std::fabs(expanded - f) > 1e-12 * f);
  }
}

/* Pins: Cut_Poly and Cut_PolyS are at least 0 at each of the 2000 largest
 * doubles below the radius, for the radii 2.00, 2.01, ..., 10.00 Å, so a
 * density of non-negative terms under one of them is not negative there
 * (tadah export samples it at the last double below the radius); and a
 * distance that is not a number gives a value that is not one, not 0.
 * Before the fix: fails in a build with FMA and in one without. The
 * expanded polynomials cancel there to rounding noise of either sign: at
 * the last double below 5.5 Å Cut_Poly is -2.2e-16 with FMA, and Cut_PolyS
 * is -8.9e-16 without it. */
TEST_CASE("Cut_Poly and Cut_PolyS are not negative below the cutoff radius",
          "[cutoffs][Cut_Poly][Cut_PolyS]") {
  for (const char *name : {"Cut_Poly", "Cut_PolyS"}) {
    CAPTURE(name);
    std::size_t negative = 0;
    double lowest = 0.0, lowest_r = 0.0, lowest_rc = 0.0;
    for (int i = 200; i <= 1000; ++i) {
      double rc = i / 100.0;
      std::unique_ptr<Cut_Base> c(
          tadah::core::factory<Cut_Base, double &>(name, rc));
      REQUIRE(c);
      double r = rc;
      for (int k = 0; k < 2000; ++k) {
        r = std::nextafter(r, 0.0);
        const double f = c->calc(r);
        if (f >= 0.0) continue;
        ++negative;
        if (f < lowest) {
          lowest = f;
          lowest_r = r;
          lowest_rc = rc;
        }
      }
    }
    CAPTURE(lowest, lowest_r, lowest_rc);
    CHECK(negative == 0u);
    double rc = 5.5;
    std::unique_ptr<Cut_Base> c(
        tadah::core::factory<Cut_Base, double &>(name, rc));
    CHECK(std::isnan(c->calc(std::numeric_limits<double>::quiet_NaN())));
  }
}
