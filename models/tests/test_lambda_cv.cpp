// SPDX-License-Identifier: LGPL-2.1-or-later
// test_lambda_cv.cpp
//
// FIT LAMBDA by cross-validation (LAMBDA -1, OALGO 3, LAMBDA_CRITERION GCV
// or LOO): the generalised cross-validation error and the leave-one-out
// error that the fit computes from its SVD equal, on a small weighted design
// matrix, a direct GCV formula with the hat matrix of dense algebra and a
// loop that refits without each row in turn; the LAMBDA it chooses is the
// minimum of those direct errors; its weights are those of a fit at that
// LAMBDA; the evidence approximation is unchanged by the key; and a fit
// refuses LAMBDA_CRITERION with a fixed LAMBDA, and POSTERIOR true with a
// cross-validation criterion.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/models/lambda_cv.h>
#include <tadah/models/linear_regressor.h>
#include <tadah/models/memory/models_workspace_manager.h>
#include <tadah/models/svd.h>

#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

using namespace tadah::core;
using namespace tadah::models;

namespace {

using Dense = std::vector<std::vector<double>>;

/* The solution x of a x = b, Gauss elimination with partial pivoting. */
std::vector<double> solve(Dense a, std::vector<double> b) {
  const std::size_t n = a.size();
  for (std::size_t c = 0; c < n; ++c) {
    std::size_t p = c;
    for (std::size_t r = c + 1; r < n; ++r)
      if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
    std::swap(a[c], a[p]);
    std::swap(b[c], b[p]);
    for (std::size_t r = c + 1; r < n; ++r) {
      const double f = a[r][c] / a[c][c];
      for (std::size_t j = c; j < n; ++j) a[r][j] -= f * a[c][j];
      b[r] -= f * b[c];
    }
  }
  std::vector<double> x(n);
  for (std::size_t c = n; c-- > 0;) {
    double s = b[c];
    for (std::size_t j = c + 1; j < n; ++j) s -= a[c][j] * x[j];
    x[c] = s / a[c][c];
  }
  return x;
}

/* A weighted problem as a fit lays it out: m data rows of a smooth design,
 * each times its own factor (two orders of magnitude apart), of which row
 * @c zero is a row of priority 0 (zero, target 0), then one zero ridge row
 * per column; the targets a linear function of the columns plus a
 * perturbation of amplitude @p noise that the model cannot follow, times
 * the same factors. */
struct Problem {
  phi_type A;
  t_type T;
  std::size_t m = 0;
  std::size_t zero = 0;
};

Problem weighted_problem(std::size_t m, std::size_t n, double noise = 0.3) {
  Problem p;
  p.m = m;
  p.zero = 11;
  p.A = phi_type(m + n, n);
  p.A.set_zero();
  p.T = t_type(m + n);
  for (std::size_t i = 0; i < m + n; ++i) p.T[i] = 0.0;
  for (std::size_t i = 0; i < m; ++i) {
    if (i == p.zero) continue;
    const double factor =
        std::pow(10.0, 2.0 * static_cast<double>(i % 5) / 4.0) /
        (1.0 + 0.3 * static_cast<double>(i % 3));
    double t = 0.0;
    for (std::size_t j = 0; j < n; ++j) {
      const double v = std::cos(0.7 * static_cast<double>(i) *
                                static_cast<double>(j + 1)) +
                       (i % n == j ? 1.5 : 0.0);
      p.A(i, j) = factor * v;
      t += v * (0.4 + 0.3 * static_cast<double>(j)) * (j % 2 ? -1.0 : 1.0);
    }
    t += noise * std::sin(2.3 * static_cast<double>(i) + 0.1);
    p.T[i] = factor * t;
  }
  return p;
}

/* The observations of @p p: its data rows but the zero one. */
std::vector<std::size_t> observations(const Problem &p) {
  std::vector<std::size_t> rows;
  for (std::size_t i = 0; i < p.m; ++i)
    if (i != p.zero) rows.push_back(i);
  return rows;
}

/* The ridge weights of the rows @p rows of @p p at @p lambda:
 * (A^T A + lambda I) w = A^T t. */
std::vector<double> ridge(const Problem &p, const std::vector<std::size_t> &rows,
                          double lambda) {
  const std::size_t n = p.A.cols();
  Dense h(n, std::vector<double>(n, 0.0));
  std::vector<double> b(n, 0.0);
  for (std::size_t i : rows)
    for (std::size_t a = 0; a < n; ++a) {
      b[a] += p.A(i, a) * p.T[i];
      for (std::size_t c = 0; c < n; ++c) h[a][c] += p.A(i, a) * p.A(i, c);
    }
  for (std::size_t a = 0; a < n; ++a) h[a][a] += lambda;
  return solve(h, b);
}

double predict(const Problem &p, std::size_t i, const std::vector<double> &w) {
  double y = 0.0;
  for (std::size_t j = 0; j < w.size(); ++j) y += p.A(i, j) * w[j];
  return y;
}

/* GCV by the hat matrix H = A (A^T A + lambda I)^-1 A^T of dense algebra:
 * N |t - H t|^2 / (N - tr H)^2 over the observations. */
double direct_gcv(const Problem &p, double lambda) {
  const std::vector<std::size_t> rows = observations(p);
  const std::size_t n = p.A.cols();
  const std::vector<double> w = ridge(p, rows, lambda);
  Dense h(n, std::vector<double>(n, 0.0));
  for (std::size_t i : rows)
    for (std::size_t a = 0; a < n; ++a)
      for (std::size_t c = 0; c < n; ++c) h[a][c] += p.A(i, a) * p.A(i, c);
  for (std::size_t a = 0; a < n; ++a) h[a][a] += lambda;
  double rss = 0.0, trace = 0.0;
  for (std::size_t i : rows) {
    const double r = p.T[i] - predict(p, i, w);
    rss += r * r;
    std::vector<double> x(n);
    for (std::size_t j = 0; j < n; ++j) x[j] = p.A(i, j);
    const std::vector<double> z = solve(h, x);  // h_ii = x^T h^-1 x
    for (std::size_t j = 0; j < n; ++j) trace += x[j] * z[j];
  }
  const double N = static_cast<double>(rows.size());
  return N * rss / ((N - trace) * (N - trace));
}

/* PRESS by brute force: each observation predicted by the fit of the
 * others. */
double brute_press(const Problem &p, double lambda) {
  const std::vector<std::size_t> rows = observations(p);
  double press = 0.0;
  for (std::size_t k = 0; k < rows.size(); ++k) {
    std::vector<std::size_t> others;
    for (std::size_t i : rows)
      if (i != rows[k]) others.push_back(i);
    const double e = p.T[rows[k]] - predict(p, rows[k], ridge(p, others, lambda));
    press += e * e;
  }
  return press;
}

/* The minimum of @p f over log10(lambda) in [lo, hi]: a grid of 2000
 * points, then golden section between the neighbours of its best. */
template <typename F>
double minimum(F f, double lo, double hi) {
  const int n = 2000;
  int best = 0;
  double fb = f(std::pow(10.0, lo));
  for (int i = 1; i < n; ++i) {
    const double v = f(std::pow(10.0, lo + (hi - lo) * i / (n - 1)));
    if (v < fb) { fb = v; best = i; }
  }
  double a = lo + (hi - lo) * std::max(best - 1, 0) / (n - 1);
  double b = lo + (hi - lo) * std::min(best + 1, n - 1) / (n - 1);
  const double g = 0.5 * (std::sqrt(5.0) - 1.0);
  while (b - a > 1e-9) {
    const double c = b - g * (b - a), d = a + g * (b - a);
    if (f(std::pow(10.0, c)) < f(std::pow(10.0, d))) b = d; else a = c;
  }
  return std::pow(10.0, 0.5 * (a + b));
}

Context cv_context(const std::string &criterion) {
  Context c;
  c.add("VERBOSE", "0");
  c.add("LAMBDA", "-1");
  c.add("OALGO", "3");
  c.add("ALPHA", "1.0");
  c.add("BETA", "1.0");
  if (!criterion.empty()) c.add("LAMBDA_CRITERION", criterion);
  return c;
}

/* The fit of @p p under @p c: its weights (and the Context it writes). */
t_type fit(Context &c, const Problem &p) {
  phi_type A = p.A;
  t_type T = p.T;
  t_type w;
  tadah::models::memory::ModelsWorkspaceManager wsm;
  LinearRegressor::train(c, A, T, w, wsm, {}, p.m - 1,
                         LinearRegressor::Layout::of(p.A));
  return w;
}

}  // namespace

/* Pins: on a 40 x 6 weighted design matrix with unequal row factors, one
 * zero data row (priority 0) and six zero ridge rows, the GCV error and
 * the PRESS sum of the SVD of the fit equal those of the direct GCV
 * formula (dense hat matrix) and of a loop that refits without each
 * observation, to round-off, over five decades of lambda; the zero rows
 * are no observations (N = 39).
 * Before the fix: fails to compile: no fit computes them. */
TEST_CASE("The GCV and leave-one-out errors of the SVD equal the direct "
          "formula and a brute-force loop",
          "[lambda][cv]") {
  const Problem p = weighted_problem(40, 6);
  phi_type A = p.A;
  std::vector<char> observation(A.rows(), 0);
  for (std::size_t i : observations(p)) observation[i] = 1;
  SVD svd;
  svd.compute(A);
  const LambdaCV cv(svd, p.T, observation, 1e-8);
  REQUIRE(cv.observations() == 39);
  REQUIRE(cv.directions() == 6);
  for (double lambda : {1e-2, 1e-1, 1.0, 10.0, 100.0, 1e3}) {
    const double gcv = cv.gcv(lambda), dgcv = direct_gcv(p, lambda);
    const double press = cv.press(lambda), bpress = brute_press(p, lambda);
    INFO("lambda " << lambda << ": GCV " << gcv << " against " << dgcv
                   << ", PRESS " << press << " against " << bpress);
    CHECK(std::fabs(gcv - dgcv) <= 1e-10 * dgcv);
    CHECK(std::fabs(press - bpress) <= 1e-10 * bpress);
  }
}

/* Pins: the LAMBDA that LambdaCV chooses for GCV and for LOO is the
 * minimum of the direct GCV formula and of the brute-force PRESS sum
 * (found here on a grid of 2000 points refined by golden section) within
 * 1e-5 in log10(lambda), each criterion's own minimum lies inside the
 * range searched, and the error reported is the root mean square of the
 * direct one at the chosen LAMBDA: sqrt(GCV), sqrt(PRESS / N).
 * Before the fix: fails to compile: no fit chooses LAMBDA so. */
TEST_CASE("The LAMBDA chosen by GCV and leave-one-out is the minimum of the "
          "direct errors",
          "[lambda][cv]") {
  const Problem p = weighted_problem(40, 6);
  phi_type A = p.A;
  std::vector<char> observation(A.rows(), 0);
  for (std::size_t i : observations(p)) observation[i] = 1;
  SVD svd;
  svd.compute(A);
  const LambdaCV cv(svd, p.T, observation, 1e-8);

  const LambdaChoice g = cv.choose(LambdaCriterion::GCV);
  const double gd = minimum([&](double l) { return direct_gcv(p, l); }, -4, 5);
  INFO("GCV: chose " << g.lambda << ", direct minimum " << gd);
  CHECK(std::fabs(std::log10(g.lambda) - std::log10(gd)) < 1e-5);
  CHECK(std::fabs(g.rms - std::sqrt(direct_gcv(p, g.lambda))) <=
        1e-10 * g.rms);
  // An interior minimum, well inside the range of the search.
  CHECK(g.end == 0);
  CHECK(direct_gcv(p, gd) < direct_gcv(p, 1e-4));
  CHECK(direct_gcv(p, gd) < direct_gcv(p, 1e5));

  const LambdaChoice l = cv.choose(LambdaCriterion::LOO);
  const double ld = minimum([&](double x) { return brute_press(p, x); }, -4, 5);
  INFO("LOO: chose " << l.lambda << ", brute-force minimum " << ld);
  CHECK(std::fabs(std::log10(l.lambda) - std::log10(ld)) < 1e-5);
  CHECK(std::fabs(l.rms - std::sqrt(brute_press(p, l.lambda) / 39.0)) <=
        1e-10 * l.rms);
  CHECK(l.end == 0);
  CHECK(brute_press(p, ld) < brute_press(p, 1e-4));
  CHECK(brute_press(p, ld) < brute_press(p, 1e5));
}

/* Pins: with a perturbation of 1e-3 the minima of GCV and of PRESS lie
 * below 1e-3 s_min^2, the low end of the first grid (GCV four decades
 * below): LambdaCV extends the grid downward and returns each minimum,
 * inside the range searched (end 0). The PRESS minimum is that of the
 * brute-force loop within 1e-5 in log10(lambda). GCV changes by 1e-12 of
 * itself over 0.01 in log10(lambda) there, so its minimum is that of a
 * dense scan of the same GCV within 1e-3 (round-off moves it 1e-4), and
 * the direct formula is no larger there than at its own scanned minimum,
 * to 1e-10 of itself.
 * Before the fix: the low end of the first grid is returned, decades
 * above the minimum. */
TEST_CASE("The LAMBDA chosen by GCV and leave-one-out is the minimum when "
          "it lies below the square of the smallest singular value",
          "[lambda][cv]") {
  const Problem p = weighted_problem(40, 6, 1e-3);
  phi_type A = p.A;
  std::vector<char> observation(A.rows(), 0);
  for (std::size_t i : observations(p)) observation[i] = 1;
  SVD svd;
  svd.compute(A);
  double s_min = svd.getS()[0];
  for (int j = 1; j < 6; ++j) s_min = std::min(s_min, svd.getS()[j]);
  const double first_low = 1e-3 * s_min * s_min;
  const LambdaCV cv(svd, p.T, observation, 1e-8);

  const LambdaChoice g = cv.choose(LambdaCriterion::GCV);
  const double gs = minimum([&](double l) { return cv.gcv(l); }, -10, 8);
  const double gd =
      minimum([&](double l) { return direct_gcv(p, l); }, -10, 8);
  INFO("GCV: chose " << g.lambda << ", scanned minimum " << gs
                     << ", direct minimum " << gd << ", 1e-3 s_min^2 "
                     << first_low);
  REQUIRE(gs < 1e-2 * first_low);
  CHECK(std::fabs(std::log10(g.lambda) - std::log10(gs)) < 1e-3);
  CHECK(direct_gcv(p, g.lambda) <= direct_gcv(p, gd) * (1.0 + 1e-10));
  CHECK(g.end == 0);

  const LambdaChoice l = cv.choose(LambdaCriterion::LOO);
  const double ld =
      minimum([&](double x) { return brute_press(p, x); }, -10, 8);
  INFO("LOO: chose " << l.lambda << ", brute-force minimum " << ld);
  REQUIRE(ld < first_low);
  CHECK(std::fabs(std::log10(l.lambda) - std::log10(ld)) < 1e-5);
  CHECK(l.end == 0);
}

/* Pins: targets with no part in the span of the columns give errors that
 * fall towards a large LAMBDA until they no longer change: LambdaCV
 * returns the high end of the range searched, 1e16 s_max^2 (end 1), under
 * GCV and under LOO.
 * Before the fix: an end of the range is returned as an interior
 * minimum, with nothing to tell them apart. */
TEST_CASE("A LAMBDA at the high end of the range of the search is marked",
          "[lambda][cv]") {
  Problem p = weighted_problem(40, 6);
  const std::vector<std::size_t> rows = observations(p);
  const std::vector<double> w = ridge(p, rows, 0.0);
  std::vector<char> observation(p.A.rows(), 0);
  for (std::size_t i : rows) observation[i] = 1;
  for (std::size_t i : rows) p.T[i] -= predict(p, i, w);
  phi_type A = p.A;
  SVD svd;
  svd.compute(A);
  double s_max = svd.getS()[0];
  for (int j = 1; j < 6; ++j) s_max = std::max(s_max, svd.getS()[j]);
  const LambdaCV cv(svd, p.T, observation, 1e-8);
  for (LambdaCriterion k : {LambdaCriterion::GCV, LambdaCriterion::LOO}) {
    const LambdaChoice choice = cv.choose(k);
    INFO(lambda_criterion_name(k) << ": LAMBDA " << choice.lambda);
    CHECK(choice.end == 1);
    CHECK(std::fabs(std::log10(choice.lambda) -
                    std::log10(1e16 * s_max * s_max)) < 1e-9);
  }
}

/* Pins: a fit with LAMBDA -1 and LAMBDA_CRITERION GCV or LOO (any letter
 * case) writes LAMBDA_CV, the LAMBDA that LambdaCV chooses and its error,
 * and its weights are those of a fit at that LAMBDA, bit for bit; a fit
 * with LAMBDA_CRITERION EVIDENCE gives the weights, ALPHA and BETA of one
 * without the key, bit for bit.
 * Before the fix: fails to compile (no LambdaCV); without it, the key is
 * read by no fit, which runs the evidence approximation. */
TEST_CASE("A fit with LAMBDA_CRITERION solves at the LAMBDA it chooses",
          "[lambda][cv]") {
  const Problem p = weighted_problem(40, 6);
  phi_type A = p.A;
  std::vector<char> observation(A.rows(), 0);
  for (std::size_t i : observations(p)) observation[i] = 1;
  SVD svd;
  svd.compute(A);
  const LambdaCV cv(svd, p.T, observation, 1e-8);

  for (const std::string criterion : {"GCV", "loo"}) {
    Context c = cv_context(criterion);
    const t_type w = fit(c, p);
    const LambdaChoice want = cv.choose(lambda_criterion(c));
    REQUIRE(c.size("LAMBDA_CV") == 3);
    CHECK(c.get<double>("LAMBDA_CV", 0) == want.lambda);
    CHECK(c.get<double>("LAMBDA_CV", 1) == want.rms);
    CHECK(c.get<double>("LAMBDA_CV", 2) == want.end);

    Context fixed;
    fixed.add("VERBOSE", "0");
    fixed.add("OALGO", "3");
    fixed.add("LAMBDA", want.lambda);
    const t_type wf = fit(fixed, p);
    REQUIRE(w.size() == wf.size());
    for (std::size_t j = 0; j < w.size(); ++j) CHECK(w[j] == wf[j]);
  }

  Context ea = cv_context(""), ea_key = cv_context("EVIDENCE");
  const t_type w0 = fit(ea, p), w1 = fit(ea_key, p);
  for (std::size_t j = 0; j < w0.size(); ++j) CHECK(w0[j] == w1[j]);
  CHECK(ea.get<double>("ALPHA") == ea_key.get<double>("ALPHA"));
  CHECK(ea.get<double>("BETA") == ea_key.get<double>("BETA"));
  CHECK_FALSE(ea_key.has_stored("LAMBDA_CV"));
}

/* Pins: LAMBDA_CRITERION is refused, before anything is solved, with a
 * fixed LAMBDA, naming the criterion, the LAMBDA and FIT LAMBDA; POSTERIOR
 * true is refused with LAMBDA_CRITERION GCV or LOO, which estimate no
 * noise, and accepted with EVIDENCE.
 * Before the fix: LAMBDA_CRITERION is no key of a Context. */
TEST_CASE("LAMBDA_CRITERION is refused with a fixed LAMBDA, POSTERIOR with "
          "cross-validation",
          "[lambda][cv][posterior]") {
  Context fixed;
  fixed.add("LAMBDA", "0.01");
  fixed.add("OALGO", "3");
  fixed.add("LAMBDA_CRITERION", "GCV");
  CHECK_THROWS_WITH(LinearRegressor::require_lambda_for_oalgo(fixed),
                    Catch::Contains("LAMBDA_CRITERION GCV") &&
                        Catch::Contains("fixed LAMBDA 0.01") &&
                        Catch::Contains("FIT LAMBDA"));

  for (const char *criterion : {"GCV", "LOO"}) {
    Context post = cv_context(criterion);
    post.add("POSTERIOR", "true");
    CHECK_THROWS_WITH(LinearRegressor::require_lambda_for_oalgo(post),
                      Catch::Contains("POSTERIOR true") &&
                          Catch::Contains(std::string("LAMBDA_CRITERION ") +
                                          criterion));
  }
  Context evidence = cv_context("EVIDENCE");
  evidence.add("POSTERIOR", "true");
  CHECK_NOTHROW(LinearRegressor::require_lambda_for_oalgo(evidence));
}
