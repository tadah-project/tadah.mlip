// SPDX-License-Identifier: LGPL-2.1-or-later
// test_posterior.cpp
//
// The posterior of the linear parameters that an evidence fit (LAMBDA -1,
// OALGO 3) keeps with POSTERIOR true: its predictive variance of a weighted
// row x is 1/beta + x^T Sigma x with Sigma = (alpha I + beta A^T A)^-1, A
// the weighted design matrix, computed here with dense algebra; its mean is
// the weights of the fit; the weights FIXINDEX pins have no variance; and a
// fit that gives no posterior refuses POSTERIOR true.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/models/functions/basis_functions/bf_linear.h>
#include <tadah/models/linear_regressor.h>
#include <tadah/models/m_blr_train.h>
#include <tadah/models/memory/models_workspace_manager.h>
#include <tadah/models/posterior.h>

#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

using namespace tadah::core;
using namespace tadah::models;

namespace {

/* A dense n x n matrix, row-major, and its inverse by Gauss-Jordan
 * elimination with partial pivoting. */
using Dense = std::vector<std::vector<double>>;

Dense inverse(Dense a) {
  const std::size_t n = a.size();
  Dense inv(n, std::vector<double>(n, 0.0));
  for (std::size_t i = 0; i < n; ++i) inv[i][i] = 1.0;
  for (std::size_t c = 0; c < n; ++c) {
    std::size_t p = c;
    for (std::size_t r = c + 1; r < n; ++r)
      if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
    std::swap(a[c], a[p]);
    std::swap(inv[c], inv[p]);
    const double d = a[c][c];
    for (std::size_t j = 0; j < n; ++j) {
      a[c][j] /= d;
      inv[c][j] /= d;
    }
    for (std::size_t r = 0; r < n; ++r) {
      if (r == c) continue;
      const double f = a[r][c];
      for (std::size_t j = 0; j < n; ++j) {
        a[r][j] -= f * a[c][j];
        inv[r][j] -= f * inv[c][j];
      }
    }
  }
  return inv;
}

/* The weighted problem of a fit: m data rows of a smooth design, each
 * multiplied by its own factor (unequal error scales and priorities: the
 * factors span two orders of magnitude), then one zero ridge row per
 * column, as DesignMatrix lays it out; the targets a linear function of
 * the columns plus a perturbation, times the same factors. */
struct Problem {
  phi_type A;
  t_type T;
  std::size_t m = 0;
};

Problem weighted_problem(std::size_t m, std::size_t n) {
  Problem p;
  p.m = m;
  p.A = phi_type(m + n, n);
  p.A.set_zero();
  p.T = t_type(m + n);
  for (std::size_t i = 0; i < m + n; ++i) p.T[i] = 0.0;
  for (std::size_t i = 0; i < m; ++i) {
    const double factor = std::pow(10.0, 2.0 * static_cast<double>(i % 5) / 4.0) /
                          (1.0 + 0.3 * static_cast<double>(i % 3));
    double t = 0.0;
    for (std::size_t j = 0; j < n; ++j) {
      const double v = std::cos(0.7 * static_cast<double>(i) *
                                static_cast<double>(j + 1)) +
                       (i % n == j ? 1.5 : 0.0);
      p.A(i, j) = factor * v;
      t += v * (0.4 + 0.3 * static_cast<double>(j)) * (j % 2 ? -1.0 : 1.0);
    }
    t += 0.03 * std::sin(2.3 * static_cast<double>(i) + 0.1);
    p.T[i] = factor * t;
  }
  return p;
}

Context evidence(bool posterior) {
  Context c;
  c.add("VERBOSE", "0");
  c.add("LAMBDA", "-1");
  c.add("OALGO", "3");
  c.add("ALPHA", "1.0");
  c.add("BETA", "1.0");
  if (posterior) c.add("POSTERIOR", "true");
  return c;
}

/* Sigma = (alpha I + beta A^T A)^-1 over the data rows of @p p. */
Dense dense_sigma(const Problem &p, double alpha, double beta) {
  const std::size_t n = p.A.cols();
  Dense h(n, std::vector<double>(n, 0.0));
  for (std::size_t a = 0; a < n; ++a)
    for (std::size_t b = 0; b < n; ++b) {
      double s = 0.0;
      for (std::size_t i = 0; i < p.m; ++i) s += p.A(i, a) * p.A(i, b);
      h[a][b] = beta * s + (a == b ? alpha : 0.0);
    }
  return inverse(h);
}

double quadratic(const Dense &sigma, const std::vector<double> &x) {
  double q = 0.0;
  for (std::size_t a = 0; a < x.size(); ++a)
    for (std::size_t b = 0; b < x.size(); ++b) q += x[a] * sigma[a][b] * x[b];
  return q;
}

}  // namespace

/* Pins: the predictive variance of the posterior that an evidence fit
 * keeps with POSTERIOR true, for weighted rows x of a 30 x 5 weighted
 * design matrix with unequal row factors (rows of the data and others),
 * equals 1/beta + x^T Sigma x with Sigma = (alpha I + beta A^T A)^-1 of
 * dense algebra, to round-off, with the alpha and beta that the fit writes
 * into the Context; the mean of the posterior, beta Sigma A^T t, is the
 * weights of the fit; and every direction is kept.
 * Before the fix: fails to compile: no fit keeps a posterior. */
TEST_CASE("The posterior of an evidence fit gives the predictive variance "
          "of dense algebra",
          "[posterior][evidence]") {
  const std::size_t m = 30, n = 5;
  const Problem p = weighted_problem(m, n);
  Context c = evidence(true);
  phi_type A = p.A;
  t_type T = p.T;
  t_type w;
  tadah::models::memory::ModelsWorkspaceManager wsm;
  Posterior post;
  LinearRegressor::train(c, A, T, w, wsm, {}, m,
                         LinearRegressor::Layout::of(p.A), &post);

  REQUIRE(post.n == n);
  REQUIRE(post.directions() == n);
  const double alpha = c.get<double>("ALPHA");
  const double beta = c.get<double>("BETA");
  CHECK(post.alpha == alpha);
  CHECK(post.beta == beta);
  REQUIRE(alpha > 0.0);
  REQUIRE(beta > 0.0);

  const Dense sigma = dense_sigma(p, alpha, beta);
  // Rows of the data and rows that no datum resembles.
  std::vector<std::vector<double>> rows;
  for (std::size_t i : {0u, 7u, 19u}) {
    std::vector<double> x(n);
    for (std::size_t j = 0; j < n; ++j) x[j] = p.A(i, j);
    rows.push_back(x);
  }
  rows.push_back({3.0, -2.0, 0.5, 4.0, -1.0});
  rows.push_back({0.0, 0.0, 0.0, 0.0, 1e-3});
  for (const std::vector<double> &x : rows) {
    const double dense = 1.0 / beta + quadratic(sigma, x);
    const double got = post.predictive_variance(x.data());
    INFO("predictive variance " << got << " against " << dense);
    CHECK(std::fabs(got - dense) <= 1e-11 * dense);
  }

  // The mean beta Sigma A^T t is the weights.
  for (std::size_t a = 0; a < n; ++a) {
    double mean = 0.0;
    for (std::size_t b = 0; b < n; ++b) {
      double at = 0.0;
      for (std::size_t i = 0; i < m; ++i) at += p.A(i, b) * p.T[i];
      mean += beta * sigma[a][b] * at;
    }
    INFO("weight " << a << ": " << w[a] << " against the mean " << mean);
    CHECK(std::fabs(w[a] - mean) <= 1e-10 * (1.0 + std::fabs(mean)));
  }
}

/* Pins: a fit of M_BLR_Train<BF_Linear> with POSTERIOR true and FIXINDEX
 * keeps the posterior over every weight: the pinned weight has no variance
 * (its value in each direction is 0), and the variance of a row is that of
 * the dense posterior of the free columns; without POSTERIOR the fit keeps
 * none.
 * Before the fix: fails to compile: no fit keeps a posterior. */
TEST_CASE("The posterior of a fit with FIXINDEX covers every weight",
          "[posterior][evidence]") {
  const std::size_t m = 30, n = 5;
  const Problem p = weighted_problem(m, n);
  const std::size_t pinned = 2;  // 0-based; FIXINDEX 3
  const double value = 0.25;

  Context c = evidence(true);
  c.add("FIXINDEX", "3");
  c.add("FIXWEIGHT", "0.25");
  BF_Linear f;
  M_BLR_Train<BF_Linear> model(f, c);
  phi_type A = p.A;
  t_type T = p.T;
  model.train(A, T, m);
  const Posterior &post = model.posterior();
  REQUIRE(post.n == n);
  REQUIRE(post.directions() == n - 1);
  for (std::size_t i = 0; i < post.directions(); ++i)
    CHECK(post.v[i * n + pinned] == 0.0);

  // The free problem: the free columns, the targets less the pinned part.
  Problem free;
  free.m = m;
  free.A = phi_type(m + n - 1, n - 1);
  free.A.set_zero();
  free.T = t_type(m + n - 1);
  for (std::size_t i = 0; i < m + n - 1; ++i) free.T[i] = 0.0;
  for (std::size_t i = 0; i < m; ++i) {
    for (std::size_t j = 0, k = 0; j < n; ++j)
      if (j != pinned) free.A(i, k++) = p.A(i, j);
    free.T[i] = p.T[i] - p.A(i, pinned) * value;
  }
  const Dense sigma = dense_sigma(free, post.alpha, post.beta);
  const std::vector<double> x = {3.0, -2.0, 0.5, 4.0, -1.0};
  std::vector<double> xf;
  for (std::size_t j = 0; j < n; ++j)
    if (j != pinned) xf.push_back(x[j]);
  const double dense = 1.0 / post.beta + quadratic(sigma, xf);
  const double got = post.predictive_variance(x.data());
  INFO("predictive variance " << got << " against " << dense);
  CHECK(std::fabs(got - dense) <= 1e-11 * dense);

  Context c0 = evidence(false);
  BF_Linear f0;
  M_BLR_Train<BF_Linear> model0(f0, c0);
  phi_type A0 = p.A;
  t_type T0 = p.T;
  model0.train(A0, T0, m);
  CHECK(model0.posterior().empty());
}

/* Pins: POSTERIOR true is refused, before anything is solved, with a fixed
 * LAMBDA (only the ratio of the precisions is known: the noise has no
 * scale), for a model other than M_BLR, for M_BLR BF_Linear with NORM
 * true and for a fit with ENERGY false, each message naming what it needs.
 * Before the fix: fails to compile: no fit takes POSTERIOR. */
TEST_CASE("POSTERIOR true is refused by a fit that gives no posterior",
          "[posterior][evidence]") {
  Context fixed;
  fixed.add("LAMBDA", "0.01");
  fixed.add("OALGO", "3");
  fixed.add("POSTERIOR", "true");
  CHECK_THROWS_WITH(LinearRegressor::require_lambda_for_oalgo(fixed),
                    Catch::Contains("fixed LAMBDA 0.01") &&
                        Catch::Contains("FIT LAMBDA"));

  Context krr = evidence(true);
  krr.add("MODEL", "M_KRR");
  krr.add("MODEL", "Kern_Linear");
  CHECK_THROWS_WITH(LinearRegressor::require_lambda_for_oalgo(krr),
                    Catch::Contains("M_KRR") && Catch::Contains("M_BLR"));

  Context blr = evidence(true);
  blr.add("MODEL", "M_BLR");
  blr.add("MODEL", "BF_Linear");
  CHECK_NOTHROW(LinearRegressor::require_lambda_for_oalgo(blr));

  // The weights of M_BLR BF_Linear with NORM true act on the raw
  // descriptors, its posterior on the normalised ones.
  Context norm = blr;
  norm.add("NORM", "true");
  CHECK_THROWS_WITH(LinearRegressor::require_lambda_for_oalgo(norm),
                    Catch::Contains("NORM true") &&
                        Catch::Contains("NORM false"));

  // A fit without energies estimates no noise of the energies.
  Context forces = blr;
  forces.add("ENERGY", "false");
  forces.add("FORCE", "true");
  CHECK_THROWS_WITH(LinearRegressor::require_lambda_for_oalgo(forces),
                    Catch::Contains("ENERGY false") &&
                        Catch::Contains("ENERGY true"));
}
