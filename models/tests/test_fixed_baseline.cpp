// SPDX-License-Identifier: LGPL-2.1-or-later
// test_fixed_baseline.cpp
//
// The core of the CORE lines (models::FixedBaseline): the screened nuclear
// repulsion of Ziegler, Biersack and Littmark, written out here from its
// published constants, at distances below r1, zero from r2 on, its
// derivative that of the energy, and smooth to the third derivative at
// both radii; the lines a context may not hold.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/fixed_baseline.h>

#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using tadah::core::Context;
using tadah::models::BaselineTerm;
using tadah::models::FixedBaseline;

/* E(r) of ZBL for Zi, Zj: 14.399645 Zi Zj / r phi(r / a). */
double zbl(int Zi, int Zj, double r) {
  const double a = 0.46850 / (std::pow(Zi, 0.23) + std::pow(Zj, 0.23));
  const double x = r / a;
  const double phi = 0.18175 * std::exp(-3.19980 * x) +
                     0.50986 * std::exp(-0.94229 * x) +
                     0.28022 * std::exp(-0.40290 * x) +
                     0.02817 * std::exp(-0.20162 * x);
  return 14.399645 * Zi * Zj / r * phi;
}

/* A context of ATOM Ta Nb, RCUT2B 5 and the CORE lines @p lines (five
 * values each). */
Context context(const std::vector<std::vector<std::string>> &lines,
                bool dimer = false) {
  tadah::core::PeriodicTable::initialize();
  Context c;
  c.add("ATOM", "Nb");
  c.add("ATOM", "Ta");
  c.add("RCUT2B", 5.0);
  c.add("DIMER", dimer ? "true" : "false");
  c.add("DIMER", 0.0);
  c.add("DIMER", "false");
  for (const auto &l : lines)
    for (const auto &v : l) c.add("CORE", v);
  return c;
}

std::string refusal(const Context &c) {
  try {
    FixedBaseline b(c);
  } catch (const std::runtime_error &e) {
    return e.what();
  }
  return "";
}

double v_of(const BaselineTerm &t, double r) {
  double v = 0.0, d = 0.0;
  t.eval(r, v, d);
  return v;
}
double d_of(const BaselineTerm &t, double r) {
  double v = 0.0, d = 0.0;
  t.eval(r, v, d);
  return d;
}

/* The k-th derivative of V (k = 1, 2, 3) at r: dV/dr itself, then central
 * differences of it of step h. */
double derivative(const BaselineTerm &t, int k, double r, double h) {
  if (k == 1) return d_of(t, r);
  if (k == 2) return (d_of(t, r + h) - d_of(t, r - h)) / (2 * h);
  return (d_of(t, r + h) - 2 * d_of(t, r) + d_of(t, r - h)) / (h * h);
}

}  // namespace

TEST_CASE("CORE ZBL: the screened nuclear repulsion below r1, 0 from r2 on",
          "[fixed_baseline]") {
  const FixedBaseline b(context({{"ZBL", "Ta", "Nb", "1.2", "1.6"},
                                 {"ZBL", "Ta", "Ta", "0.8", "1.0"}}));
  REQUIRE(b.terms().size() == 2);
  CHECK(b.rmax() == 1.6);
  const BaselineTerm *tn = b.term(73, 41);
  REQUIRE(tn != nullptr);
  CHECK(b.term(41, 73) == tn);
  CHECK(b.term(41, 41) == nullptr);
  for (double r : {0.3, 1.1}) {
    INFO("r = " << r);
    CHECK(v_of(*tn, r) == Approx(zbl(41, 73, r)).epsilon(1e-12));
  }
  for (double r : {1.6, 1.7, 4.0}) {
    CHECK(v_of(*tn, r) == 0.0);
    CHECK(d_of(*tn, r) == 0.0);
  }
  // dV/dr is the derivative of V, in and out of the switch.
  for (double r : {0.5, 1.1, 1.3, 1.45, 1.59}) {
    const double h = 1e-6;
    INFO("r = " << r);
    CHECK(d_of(*tn, r) ==
          Approx((v_of(*tn, r + h) - v_of(*tn, r - h)) / (2 * h))
              .epsilon(1e-7));
  }
  CHECK(b.text() == "CORE ZBL Ta Nb 1.2 1.6; CORE ZBL Ta Ta 0.8 1.0");
}

TEST_CASE("CORE ZBL is smooth to the third derivative at r1 and r2",
          "[fixed_baseline]") {
  const FixedBaseline b(context({{"ZBL", "Ta", "Ta", "1.2", "1.6"}}));
  const BaselineTerm &t = b.terms().front();
  // The step and its first three derivatives at both ends: 1, 0, 0, 0 at
  // t = 0 and 0, 0, 0, 0 at t = 1, from inside.
  for (double end : {0.0, 1.0}) {
    const double e = 1e-3, in = end == 0.0 ? e : 1.0 - e;
    double s = 0.0, ds = 0.0;
    FixedBaseline::step(in, s, ds);
    CHECK(std::fabs(s - (end == 0.0 ? 1.0 : 0.0)) < 1e-9);
    CHECK(std::fabs(ds) < 1e-6);
  }
  // The derivatives of orders 1 to 3 have no jump at either radius: the
  // difference between their values at r0 + delta and r0 - delta shrinks
  // with delta (tenfold for a tenfold smaller delta, but for a jump it
  // stays).
  for (double r0 : {1.2, 1.6}) {
    for (int k = 1; k <= 3; ++k) {
      const double h = 1e-5;
      const auto jump = [&](double delta) {
        return std::fabs(derivative(t, k, r0 + delta, h) -
                         derivative(t, k, r0 - delta, h));
      };
      const double wide = jump(1e-3), narrow = jump(1e-4);
      const double scale = std::fabs(derivative(t, k, 1.15, h));
      INFO("r0 = " << r0 << ", order " << k << ": " << wide << " at 1e-3 A, "
                   << narrow << " at 1e-4 A");
      CHECK(narrow < 0.2 * wide + 1e-7 * scale);
    }
  }
}

TEST_CASE("A context without CORE lines has an empty baseline",
          "[fixed_baseline]") {
  const FixedBaseline b(context({}));
  CHECK(b.empty());
  CHECK(b.rmax() == 0.0);
  CHECK(!tadah::models::has_fixed_baseline(context({})));
}

TEST_CASE("CORE lines that a context may not hold are refused, naming them",
          "[fixed_baseline]") {
  const auto has = [](const std::string &msg, const std::string &part) {
    INFO(msg);
    return msg.find(part) != std::string::npos;
  };
  CHECK(has(refusal(context({{"LJ", "Ta", "Ta", "1.2", "1.6"}})),
            "CORE LJ Ta Ta 1.2 1.6: unknown form LJ"));
  CHECK(has(refusal(context({{"ZBL", "Ta", "W", "1.2", "1.6"}})),
            "the ATOM line does not list W"));
  CHECK(has(refusal(context({{"ZBL", "Ta", "Xx", "1.2", "1.6"}})),
            "Xx is not an element"));
  CHECK(has(refusal(context({{"ZBL", "Ta", "Ta", "1.6", "1.2"}})),
            "r2 must be larger than r1"));
  CHECK(has(refusal(context({{"ZBL", "Ta", "Ta", "0", "1.2"}})),
            "r1 must be larger than 0"));
  CHECK(has(refusal(context({{"ZBL", "Ta", "Ta", "1.2", "5.5"}})),
            "r2 must not exceed the largest cutoff of the potential, 5 A"));
  CHECK(has(refusal(context({{"ZBL", "Ta", "Nb", "1.2", "1.6"},
                             {"ZBL", "Nb", "Ta", "1.0", "1.4"}})),
            "has a CORE line already (CORE ZBL Ta Nb 1.2 1.6)"));
  CHECK(has(refusal(context({{"ZBL", "Ta", "Ta", "1.2", "1.6"}}, true)),
            "DIMER true"));
}
