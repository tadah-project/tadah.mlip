// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_POSTERIOR_H
#define TADAH_MODELS_POSTERIOR_H

#include <tadah/core/context.h>
#include <tadah/models/lambda_cv.h>
#include <tadah/models/ols.h>
#include <tadah/models/svd.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace models {

/**
 * @brief The Gaussian posterior of the linear parameters w of a fit by the
 *        evidence approximation (LAMBDA -1, OALGO 3), in the SVD
 *        A = U S V^T of the weighted design matrix A the fit solved:
 *
 *            Sigma = sum_i v_i v_i^T / (alpha + beta s_i^2),
 *
 *        over the k directions that the solve keeps (s_i above
 *        OLS::pseudoinverse_threshold), which is (alpha I + beta A^T A)^-1
 *        when it keeps every direction, truncated as the weights are. alpha
 *        and beta are the precisions of the prior of w and of the noise of
 *        a weighted row; the variance of the prediction of a weighted row x
 *        is 1/beta + x^T Sigma x (predictive_variance()).
 *
 *        The mean of the posterior, sum_i v_i s_i / (s_i^2 + alpha/beta)
 *        u_i^T t, is the weights the fit solves for.
 */
struct Posterior {
  double alpha = 0.0;     ///< the precision of the prior of w
  double beta = 0.0;      ///< the precision of the noise of a weighted row
  std::size_t n = 0;      ///< the parameters: the length of each direction
  std::vector<double> s;  ///< the k kept singular values
  /** The k directions v_i, n values each, one after another. */
  std::vector<double> v;

  /** Whether it holds no posterior (no fit gave one). */
  bool empty() const { return n == 0; }
  /** The kept directions, k. */
  std::size_t directions() const { return s.size(); }

  /** The posterior of the fit whose SVD is @p svd (of an m x n weighted
   *  design matrix), rank threshold @p rcond (OALGO's second value), and
   *  precisions @p alpha and @p beta of the evidence approximation. */
  static Posterior of(const SVD &svd, double rcond, double alpha,
                      double beta) {
    Posterior p;
    p.alpha = alpha;
    p.beta = beta;
    p.n = static_cast<std::size_t>(svd.cols());
    const int k = std::min(svd.rows(), svd.cols());
    const double *S = svd.getS();
    const double *VT = svd.getVT();  // k x n, column-major
    const double thresh = OLS::pseudoinverse_threshold(S, k, rcond);
    for (int i = 0; i < k; ++i) {
      if (!(S[i] > thresh)) continue;
      p.s.push_back(S[i]);
      for (std::size_t j = 0; j < p.n; ++j)
        p.v.push_back(VT[static_cast<std::size_t>(i) +
                         j * static_cast<std::size_t>(k)]);
    }
    return p;
  }

  /** x^T Sigma x for the n values of @p x. */
  double quadratic(const double *x) const {
    double q = 0.0;
    for (std::size_t i = 0; i < s.size(); ++i) {
      const double *vi = v.data() + i * n;
      double d = 0.0;
      for (std::size_t j = 0; j < n; ++j) d += vi[j] * x[j];
      q += d * d / (alpha + beta * s[i] * s[i]);
    }
    return q;
  }

  /** 1/beta + x^T Sigma x: the variance of the prediction of a weighted
   *  row @p x (n values). */
  double predictive_variance(const double *x) const {
    return 1.0 / beta + quadratic(x);
  }

  /** This posterior of the n free parameters of a fit, of which free
   *  parameter j is parameter @p move_map[j] of @p n_full: each direction
   *  over the n_full parameters, 0 for those held fixed, which have no
   *  variance. */
  Posterior scattered(const std::vector<std::size_t> &move_map,
                      std::size_t n_full) const {
    Posterior p = *this;
    p.n = n_full;
    p.v.assign(s.size() * n_full, 0.0);
    for (std::size_t i = 0; i < s.size(); ++i)
      for (std::size_t j = 0; j < n && j < move_map.size(); ++j)
        p.v[i * n_full + move_map[j]] = v[i * n + j];
    return p;
  }
};

/** Whether the Context @p c asks a fit to keep its posterior: POSTERIOR
 *  true (a setting of the solver TADAH:SVD_EVIDENCE). Read without
 *  inserting a default. */
inline bool posterior_requested(const tadah::core::Context &c) {
  return c.has_stored("POSTERIOR") && c.get<bool>("POSTERIOR");
}

/** Refuses POSTERIOR true in a fit that gives no posterior: one with a
 *  LAMBDA other than -1, whose noise has no scale (only the ratio of the
 *  precisions is known), one whose FIT LAMBDA chooses LAMBDA by
 *  cross-validation (LAMBDA_CRITERION GCV or LOO), which estimates no
 *  precisions either, one of a model other than M_BLR, and one of
 *  M_BLR BF_Linear with NORM true, whose weights are converted to the raw
 *  descriptors after the fit while its posterior is that of the normalised
 *  ones, and one with ENERGY false, which estimates no noise of the
 *  energies (the record would hold an ESIGMA that the fit did not use).
 *  @throws std::runtime_error naming LAMBDA, LAMBDA_CRITERION, the model,
 *  NORM or ENERGY. */
inline void require_posterior_request(const tadah::core::Context &c) {
  if (!posterior_requested(c)) return;
  const double lambda = c.get<double>("LAMBDA", 0);
  if (!(std::abs(lambda + 1) < std::numeric_limits<double>::min()))
    throw std::runtime_error(
        "POSTERIOR true keeps the posterior of the evidence approximation "
        "(FIT LAMBDA), and the fit has a fixed LAMBDA " +
        c.get<std::string>("LAMBDA", 0) +
        ": with a fixed LAMBDA the noise has no scale. FIT LAMBDA fits with "
        "the posterior; without the POSTERIOR line the fit keeps none.");
  if (lambda_criterion(c) != LambdaCriterion::Evidence)
    throw std::runtime_error(
        "POSTERIOR true keeps the posterior of the evidence approximation, "
        "and FIT LAMBDA chooses LAMBDA by LAMBDA_CRITERION " +
        c.get<std::string>("LAMBDA_CRITERION", 0) +
        ", which estimates no noise of the data. Without the "
        "LAMBDA_CRITERION line FIT LAMBDA fits with the posterior; without "
        "the POSTERIOR line the fit keeps none.");
  if (c.has_stored("MODEL") && c.get<std::string>("MODEL", 0) != "M_BLR")
    throw std::runtime_error(
        "POSTERIOR true: a model " + c.get<std::string>("MODEL", 0) +
        " keeps no posterior of its linear parameters; a model M_BLR "
        "does.");
  if (c.has_stored("NORM") && c.get<bool>("NORM") && c.size("MODEL") > 1 &&
      c.get<std::string>("MODEL", 1) == "BF_Linear")
    throw std::runtime_error(
        "POSTERIOR true: a model M_BLR BF_Linear with NORM true keeps no "
        "posterior of its linear parameters; with NORM false it does.");
  if (c.has_stored("ENERGY") && !c.get<bool>("ENERGY"))
    throw std::runtime_error(
        "POSTERIOR true: a fit with ENERGY false estimates no noise of the "
        "energies, from which tadah predict --std computes the standard "
        "deviations; a fit with ENERGY true does.");
}

}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_POSTERIOR_H
