// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_POSTERIOR_RECORD_H
#define TADAH_MLIP_POSTERIOR_RECORD_H

#include <tadah/core/context.h>
#include <tadah/mlip/row_weights.h>
#include <tadah/models/posterior.h>

#include <cstddef>
#include <string>

namespace tadah {
namespace mlip {

/** The key of the line of a potential that holds the posterior of its
 *  linear parameters (posterior_line()). */
extern const char *const kPosteriorKey;

/**
 * @brief The posterior of the linear parameters of a potential and the
 *        noise of an energy of the fit that gave it: what the variance of
 *        a predicted energy needs.
 *
 * The line POSTERIOR_SVD of a potential holds, in this order: alpha and
 * beta of the evidence approximation, the energy error scale e in eV
 * (ESIGMA / 1000) and the exponent q of its atoms (1 under ENORM ATOM, 1/2
 * under ENORM SQRT), the number k of kept singular directions, their k
 * singular values s_i, then the k directions v_i, each with one value per
 * weight of WEIGHTS. A fit weights the energy row of a structure of N atoms
 * and priority p by sqrt(p) / (e N^q), so the noise variance of its
 * unweighted energy is (e N^q)^2 / (p beta); a predicted energy is taken as
 * one of priority 1.
 */
struct EnergyPosterior {
  models::Posterior posterior;
  double e = 0.0;  ///< the energy error scale, eV
  double q = 1.0;  ///< the exponent of the atoms of the energy error scale

  /** The variance of the energy, eV^2, of a structure of @p natoms atoms
   *  whose unweighted energy row (the sum of its atoms' rows of the
   *  model's function) is @p x: x^T Sigma x + (e N^q)^2 / beta. */
  double energy_variance(const double *x, std::size_t natoms) const;
};

/** Adds to @p pot the line POSTERIOR_SVD of the posterior @p p of its
 *  WEIGHTS, with the energy error scale of @p scales (EnergyPosterior),
 *  in place of a line it has. */
void add_posterior_line(core::Context &pot, const models::Posterior &p,
                        const ErrorScales &scales);

/** The posterior of the potential @p pot (its file @p file) for
 *  tadah predict --std, from its POSTERIOR_SVD line.
 *  @throws std::runtime_error for a potential without the line, naming
 *          what writes it; for a model other than M_BLR; and for a line
 *          whose values do not form a posterior of the WEIGHTS of the
 *          potential, naming the numbers. */
EnergyPosterior read_energy_posterior(const core::Context &pot,
                                      const std::string &file);

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_POSTERIOR_RECORD_H
