// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_LAMBDA_CV_H
#define TADAH_MODELS_LAMBDA_CV_H

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/models/lambda_criterion.h>
#include <tadah/models/ols.h>
#include <tadah/models/svd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace models {

/** The ridge parameter that a cross-validation criterion chose, and its
 *  error there. */
struct LambdaChoice {
  double lambda = 0.0;  ///< the LAMBDA of the minimum
  /** The root mean square of the cross-validation residuals of the
   *  weighted rows at @c lambda: sqrt(GCV) or sqrt(PRESS / N). */
  double rms = 0.0;
  /** Where @c lambda lies in the searched range: -1 at its low end
   *  (1e-16 s_min^2), 1 at its high end (1e16 s_max^2), where the error
   *  still falls towards that end; 0 inside. */
  int end = 0;
};

/**
 * @class LambdaCV
 * @brief The cross-validation errors of the ridge solve of OALGO 3 as
 *        functions of LAMBDA, from the SVD A = U S V^T of the weighted
 *        design matrix A that the fit computes anyway, and their minimum.
 *
 * The solve keeps the directions of singular value above
 * OLS::pseudoinverse_threshold (the rank threshold, RANK_TOL), with the
 * filter factors f_j = s_j^2 / (s_j^2 + lambda); a dropped direction has
 * f_j = 0 at every lambda, as in the solve. The hat matrix is
 * H = U F U^T, the residual r = t - H t. Over the N observations (the rows
 * the caller marks: the data rows that are not zero in every column,
 * zero_rows()):
 *
 *   GCV(lambda)   = N |r|^2 / (N - tr H)^2,         O(k) per lambda;
 *   PRESS(lambda) = sum_i (r_i / (1 - h_ii))^2,      O(N k) per lambda,
 *
 * with h_ii = sum_j U_ij^2 f_j and tr H = sum_j f_j: r_i / (1 - h_ii) is
 * the residual of row i of the fit without that row, exactly, for a ridge
 * solve. The rows are left out one at a time: a force row of a structure
 * is left out while the other rows of that structure stay in.
 * |r|^2 = |t_perp|^2 + sum_j (1 - f_j)^2 c_j^2, with c = U^T t and t_perp
 * the part of t outside the kept directions, computed once: no
 * cancellation for a fit that reproduces its targets closely.
 *
 * choose() evaluates the criterion on a grid of log10(lambda),
 * points_per_decade points per decade from 1e-3 s_min^2 to 1e3 s_max^2
 * (s_min the smallest kept singular value; the lower end at least
 * 1e-30 s_max^2), the range over which the filter factors go from nearly 1
 * to nearly 0. While the best point is an end of the grid, the grid grows
 * by a decade past that end, down to 1e-16 s_min^2 and up to 1e16 s_max^2,
 * where every filter factor is 1, or 0, to double precision: the minimum
 * is bracketed unless the criterion falls on to that bound. The best point
 * is then refined by golden section between its neighbours to 1e-6 in
 * log10(lambda).
 */
class LambdaCV {
 public:
  /** The points of the grid of choose() per decade of lambda. */
  static constexpr int points_per_decade = 8;

  /** @param svd the SVD of the m x n weighted design matrix of the fit,
   *  whose U the object reads while it lives;
   *  @param T its m targets; @param observation m flags: the rows that
   *  are observations; @param rcond the rank threshold (OALGO's second
   *  value). */
  LambdaCV(const SVD &svd, const tadah::core::t_type &T,
           const std::vector<char> &observation, double rcond)
      : U_(svd.getU()), m_(static_cast<std::size_t>(svd.rows())) {
    const int k = std::min(svd.rows(), svd.cols());
    const double *S = svd.getS();
    const double thresh = OLS::pseudoinverse_threshold(S, k, rcond);
    for (std::size_t i = 0; i < m_; ++i)
      if (i < observation.size() && observation[i]) rows_.push_back(i);
    t_perp_.assign(rows_.size(), 0.0);
    for (std::size_t r = 0; r < rows_.size(); ++r) t_perp_[r] = T[rows_[r]];
    for (int j = 0; j < k; ++j) {
      if (!(S[j] > thresh)) continue;
      const double *u = column(static_cast<std::size_t>(j));
      double c = 0.0;
      for (std::size_t i = 0; i < m_; ++i) c += u[i] * T[i];
      kept_.push_back(static_cast<std::size_t>(j));
      s2_.push_back(S[j] * S[j]);
      c_.push_back(c);
      for (std::size_t r = 0; r < rows_.size(); ++r)
        t_perp_[r] -= u[rows_[r]] * c;
    }
    for (double v : t_perp_) perp2_ += v * v;
  }

  /** N, the observations. */
  std::size_t observations() const { return rows_.size(); }
  /** k, the kept directions. */
  std::size_t directions() const { return s2_.size(); }

  /** tr H at @p lambda. */
  double trace(double lambda) const {
    double t = 0.0;
    for (double s2 : s2_) t += s2 / (s2 + lambda);
    return t;
  }

  /** |r|^2 over the observations at @p lambda. */
  double rss(double lambda) const {
    double r = perp2_;
    for (std::size_t j = 0; j < s2_.size(); ++j) {
      const double g = lambda / (s2_[j] + lambda);  // 1 - f_j
      r += g * g * c_[j] * c_[j];
    }
    return r;
  }

  /** GCV(lambda) = N |r|^2 / (N - tr H)^2; +inf when tr H is not below
   *  N. */
  double gcv(double lambda) const {
    const double n = static_cast<double>(rows_.size());
    const double d = n - trace(lambda);
    if (!(d > 0.0)) return std::numeric_limits<double>::infinity();
    return n * rss(lambda) / (d * d);
  }

  /** PRESS(lambda) = sum_i (r_i / (1 - h_ii))^2 over the observations;
   *  +inf when a row has h_ii of 1 or more (a row that the fit reproduces
   *  whatever its target). */
  double press(double lambda) const {
    std::vector<double> r(t_perp_), h(rows_.size(), 0.0);
    for (std::size_t j = 0; j < s2_.size(); ++j) {
      const double f = s2_[j] / (s2_[j] + lambda);
      const double a = (1.0 - f) * c_[j];
      const double *u = column(kept_[j]);
      for (std::size_t i = 0; i < r.size(); ++i) {
        const double v = u[rows_[i]];
        r[i] += v * a;
        h[i] += v * v * f;
      }
    }
    double p = 0.0;
    for (std::size_t i = 0; i < r.size(); ++i) {
      const double d = 1.0 - h[i];
      if (!(d > 0.0)) return std::numeric_limits<double>::infinity();
      const double e = r[i] / d;
      p += e * e;
    }
    return p;
  }

  /** The value that choose() minimises for criterion @p k: GCV, or PRESS
   *  for LOO. */
  double score(LambdaCriterion k, double lambda) const {
    return k == LambdaCriterion::LOO ? press(lambda) : gcv(lambda);
  }

  /** The root mean square of the cross-validation residuals that the
   *  @p score of criterion @p k gives: sqrt(GCV), sqrt(PRESS / N). */
  double rms(LambdaCriterion k, double score) const {
    return k == LambdaCriterion::LOO
               ? std::sqrt(score / static_cast<double>(rows_.size()))
               : std::sqrt(score);
  }

  /** The lambda of the minimum of criterion @p k (GCV or LOO) and its
   *  rms().
   *  @throws std::runtime_error without a kept direction or an
   *  observation, and when the criterion is not finite at any lambda of
   *  the grid (no more observations than kept directions). */
  LambdaChoice choose(LambdaCriterion k) const {
    const std::string name = lambda_criterion_name(k);
    if (s2_.empty() || rows_.empty())
      throw std::runtime_error(
          "FIT LAMBDA with LAMBDA_CRITERION " + name + ": the fit has " +
          std::to_string(rows_.size()) + " observations and " +
          std::to_string(s2_.size()) + " singular directions above the "
          "rank threshold, and no LAMBDA to choose.");
    double s2max = s2_.front(), s2min = s2_.front();
    for (double s2 : s2_) {
      s2max = std::max(s2max, s2);
      s2min = std::min(s2min, s2);
    }
    const double lo = std::log10(std::max(1e-3 * s2min, 1e-30 * s2max));
    const double hi = std::log10(1e3 * s2max);
    // The bounds of the search: past them every filter factor is 1, or 0,
    // to double precision, and the criterion no longer changes.
    const double bottom = std::min(lo, std::log10(1e-16 * s2min));
    const double top = std::log10(1e16 * s2max);
    const int n = std::max(
        2, static_cast<int>(std::ceil((hi - lo) * points_per_decade)) + 1);
    const double step = (hi - lo) / (n - 1);
    std::vector<double> x(n), y(n);
    for (int i = 0; i < n; ++i) {
      x[i] = lo + step * i;
      y[i] = score(k, std::pow(10.0, x[i]));
    }
    // The best finite point of the grid, the first of equal ones.
    auto best_of = [&]() {
      int b = -1;
      for (int i = 0; i < static_cast<int>(x.size()); ++i)
        if (std::isfinite(y[i]) && (b < 0 || y[i] < y[b])) b = i;
      return b;
    };
    int best = best_of();
    // A best point at an end of the grid, or one that end equals: a decade
    // more past that end, until the criterion rises again or the bound is
    // reached.
    while (best >= 0 && y.front() <= y[best] && x.front() > bottom) {
      std::vector<double> nx, ny;
      for (int i = 1; i <= points_per_decade; ++i) {
        const double xi = std::max(x.front() - step * i, bottom);
        nx.insert(nx.begin(), xi);
        ny.insert(ny.begin(), score(k, std::pow(10.0, xi)));
        if (xi == bottom) break;
      }
      x.insert(x.begin(), nx.begin(), nx.end());
      y.insert(y.begin(), ny.begin(), ny.end());
      best = best_of();
    }
    while (best >= 0 && y.back() <= y[best] && x.back() < top) {
      for (int i = 1; i <= points_per_decade; ++i) {
        const double xi = std::min(x.back() + step, top);
        x.push_back(xi);
        y.push_back(score(k, std::pow(10.0, xi)));
        if (xi == top) break;
      }
      best = best_of();
    }
    if (best < 0)
      throw std::runtime_error(
          "FIT LAMBDA with LAMBDA_CRITERION " + name + ": the " + name +
          " error is not finite at any LAMBDA, as the fit has " +
          std::to_string(rows_.size()) + " observations for " +
          std::to_string(s2_.size()) + " singular directions above the rank "
          "threshold; it needs more observations than directions.");
    const int n_grid = static_cast<int>(x.size());
    // Golden section between the neighbours of the best grid point.
    double a = x[std::max(best - 1, 0)],
           b = x[std::min(best + 1, n_grid - 1)];
    double bx = x[best], by = y[best];
    const double g = 0.5 * (std::sqrt(5.0) - 1.0);
    double c = b - g * (b - a), d = a + g * (b - a);
    double fc = score(k, std::pow(10.0, c)), fd = score(k, std::pow(10.0, d));
    if (fc < by) { by = fc; bx = c; }
    if (fd < by) { by = fd; bx = d; }
    while (b - a > 1e-6) {
      if (fc < fd) {
        b = d;
        d = c;
        fd = fc;
        c = b - g * (b - a);
        fc = score(k, std::pow(10.0, c));
        if (fc < by) { by = fc; bx = c; }
      } else {
        a = c;
        c = d;
        fc = fd;
        d = a + g * (b - a);
        fd = score(k, std::pow(10.0, d));
        if (fd < by) { by = fd; bx = d; }
      }
    }
    LambdaChoice choice;
    choice.lambda = std::pow(10.0, bx);
    choice.rms = rms(k, by);
    // The error falls on to a bound of the search, or no longer changes
    // up to it: the bound.
    if (x.front() == bottom && y.front() <= by) {
      choice.lambda = std::pow(10.0, bottom);
      choice.rms = rms(k, y.front());
      choice.end = -1;
    } else if (x.back() == top && y.back() <= by) {
      choice.lambda = std::pow(10.0, top);
      choice.rms = rms(k, y.back());
      choice.end = 1;
    }
    return choice;
  }

 private:
  /* Column j of U (m values). */
  const double *column(std::size_t j) const { return U_ + j * m_; }

  const double *U_;                     // U of the SVD, m x k, column-major
  std::size_t m_;                       // the rows of the design matrix
  std::vector<std::size_t> rows_;       // the observations
  std::vector<std::size_t> kept_;       // the kept directions j
  std::vector<double> s2_;              // s_j^2 of the kept directions
  std::vector<double> c_;               // u_j^T t
  std::vector<double> t_perp_;          // t - sum_j u_j c_j, observations
  double perp2_ = 0.0;                  // |t_perp|^2
};

}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_LAMBDA_CV_H
