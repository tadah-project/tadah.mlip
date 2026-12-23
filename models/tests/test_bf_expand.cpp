// SPDX-License-Identifier: LGPL-2.1-or-later
// test_bf_expand.cpp
//
// BF_Expand, MODEL M_BLR BF_Expand with MPARAMS 2: each descriptor component
// x_p and its square, E = sum_p (c_p1 x_p + c_p2 x_p^2). Its values against
// BF_Linear on the descriptor extended by hand by the squares of the
// components past the intercept components (BIAS), its gradient against
// finite differences of its energy, and the MPARAMS it takes.

#include "catch2/catch.hpp"
#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/models/functions/basis_functions/bf_expand.h>
#include <tadah/models/functions/basis_functions/bf_linear.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

using namespace tadah::core;
using namespace tadah::models;

namespace {

/* MPARAMS @p mparams (none for ""), BIAS @p bias with ATOM @p atoms. */
Context expand_context(const std::string &mparams, bool bias,
                       const std::vector<std::string> &atoms) {
  Context c;
  for (const std::string &a : atoms) c.add("ATOM", a);
  c.add("BIAS", bias ? "true" : "false");
  if (!mparams.empty()) c.add("MPARAMS", mparams);
  return c;
}

/* The message the construction of BF_Expand from @p c throws; "" when it
 * does not throw. */
std::string refusal(const Context &c) {
  try {
    BF_Expand f(c);
  } catch (const std::runtime_error &e) {
    return e.what();
  }
  return "";
}

/* A descriptor of D components whose first n are one-hot intercept
 * components (component 1 set: an atom of the second species), the
 * others arbitrary numbers of both signs. */
aed_type descriptor(std::size_t D, std::size_t n) {
  aed_type x(D);
  for (std::size_t p = 0; p < D; ++p)
    x(p) = p < n ? (p == 1 ? 1.0 : 0.0) : 0.7 * std::sin(1.9 * p + 0.4) + 0.3;
  if (n == 1) x(0) = 1.0;
  return x;
}

}  // namespace

/* Pins: with MPARAMS 2, BIAS false (N = 0) and BIAS true with ATOM Nb Ta
 * (N = 2), for D = 5: weights_count is 2D - N (10, 8); intercept_columns is
 * 0 .. N-1; epredict, both fpredict and egradient equal those of BF_Linear
 * on the descriptor extended by hand by the squares x_p^2 of p >= N (force
 * descriptor rows 2 x_p fd(p, k)) to 1e-13 relative.
 * Before the fix: does not compile (BF_Expand is new). */
TEST_CASE("BF_Expand with K = 2 is BF_Linear on the descriptor extended by "
          "the squares of its components past the intercepts",
          "[basis_functions][bf_expand]") {
  const std::size_t D = 5;
  for (const bool bias : {false, true}) {
    DYNAMIC_SECTION("BIAS " << (bias ? "true" : "false")) {
      const Context c = expand_context("2", bias, {"Nb", "Ta"});
      const BF_Expand f(c);
      const std::size_t N = bias ? 2 : 0;
      REQUIRE(f.weights_count(D) == 2 * D - N);
      std::vector<std::size_t> cols;
      for (std::size_t k = 0; k < N; ++k) cols.push_back(k);
      CHECK(f.intercept_columns(c) == cols);

      const std::size_t n_w = 2 * D - N;
      t_type w(n_w);
      for (std::size_t j = 0; j < n_w; ++j) w(j) = std::cos(1.3 * j + 0.4);
      const aed_type x = descriptor(D, N);
      fd_type fd(D);
      for (std::size_t p = 0; p < D; ++p)
        for (std::size_t k = 0; k < 3; ++k)
          fd(p, k) = std::sin(0.8 * p + 1.7 * k + 0.2);

      // The extended descriptor and its force descriptor, by hand.
      aed_type xe(n_w);
      fd_type fde(n_w);
      for (std::size_t p = 0; p < D; ++p) {
        xe(p) = x(p);
        for (std::size_t k = 0; k < 3; ++k) fde(p, k) = fd(p, k);
      }
      for (std::size_t p = N; p < D; ++p) {
        xe(D + p - N) = x(p) * x(p);
        for (std::size_t k = 0; k < 3; ++k)
          fde(D + p - N, k) = 2.0 * x(p) * fd(p, k);
      }
      const BF_Linear lin;
      CHECK(f.epredict(w, x) == Approx(lin.epredict(w, xe)).epsilon(1e-13));
      const force_type fv = f.fpredict(w, fd, x);
      const force_type lv = lin.fpredict(w, fde, xe);
      for (std::size_t k = 0; k < 3; ++k) {
        INFO("component " << k);
        CHECK(fv(k) == Approx(lv(k)).epsilon(1e-13));
        CHECK(f.fpredict(w, fd, x, k) == Approx(lv(k)).epsilon(1e-13));
      }
      // fpredict(w, fd, x)(k) = -sum_p grad(p) fd(p, k)
      aed_type g(D);
      f.egradient(w, x, g);
      for (std::size_t k = 0; k < 3; ++k) {
        double v = 0.0;
        for (std::size_t p = 0; p < D; ++p) v -= g(p) * fd(p, k);
        CHECK(v == Approx(lv(k)).epsilon(1e-13));
      }
    }
  }
}

/* Pins: egradient of BF_Expand (MPARAMS 2, BIAS false, D = 4) equals the
 * central difference of epredict in each descriptor component (h = 1e-6)
 * to 1e-8 absolute, and is not 0 everywhere.
 * Before the fix: does not compile (BF_Expand is new). */
TEST_CASE("BF_Expand: the gradient is the derivative of the energy",
          "[basis_functions][bf_expand]") {
  const BF_Expand f(expand_context("2", false, {"Ta"}));
  const std::size_t D = 4;
  t_type w(2 * D);
  for (std::size_t j = 0; j < w.size(); ++j) w(j) = std::cos(0.9 * j + 0.1);
  const aed_type x = descriptor(D, 0);
  aed_type g(D);
  f.egradient(w, x, g);
  const double h = 1e-6;
  double gmax = 0.0;
  for (std::size_t p = 0; p < D; ++p) {
    aed_type xp = x, xm = x;
    xp(p) += h;
    xm(p) -= h;
    const double d = (f.epredict(w, xp) - f.epredict(w, xm)) / (2 * h);
    INFO("component " << p);
    CHECK(g(p) == Approx(d).margin(1e-8));
    gmax = std::max(gmax, std::fabs(g(p)));
  }
  CHECK(gmax > 0.1);
}

/* Pins: BF_Expand reads one MPARAMS value, K, an integer > 0; its
 * construction refuses a context without MPARAMS, with K = 3 and with
 * K = 2.5, each message naming BF_Expand and MPARAMS; with K = 2 (also
 * written 2.0) it builds.
 * Before the fix: does not compile (BF_Expand is new). */
TEST_CASE("BF_Expand reads K from MPARAMS and takes 2",
          "[basis_functions][bf_expand][mparams]") {
  const std::vector<MParamSlot> slots = BF_Expand().mparams();
  REQUIRE(slots.size() == 1);
  CHECK(slots[0].name == "K");
  CHECK(slots[0].integer);
  CHECK(slots[0].positive);

  CHECK(refusal(expand_context("", false, {"Ta"})) ==
        "BF_Expand needs MPARAMS 2: K, the number of terms of each "
        "descriptor component (2: the component and its square)");
  CHECK(refusal(expand_context("3", false, {"Ta"})) ==
        "BF_Expand: MPARAMS (1), the number of terms K of each descriptor "
        "component, is 3; BF_Expand takes 2 (the component and its square)");
  const std::string frac = refusal(expand_context("2.5", false, {"Ta"}));
  INFO(frac);
  CHECK(frac.rfind("BF_Expand: MPARAMS (1), the number of terms K of each "
                   "descriptor component: ",
                   0) == 0);
  CHECK(refusal(expand_context("2", false, {"Ta"})).empty());
  CHECK(refusal(expand_context("2.0", false, {"Ta"})).empty());
}
