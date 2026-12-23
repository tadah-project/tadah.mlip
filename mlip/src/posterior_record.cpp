// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/posterior_record.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {

const char *const kPosteriorKey = "POSTERIOR_SVD";

double EnergyPosterior::energy_variance(const double *x,
                                        std::size_t natoms) const {
  const double noise = e * std::pow(static_cast<double>(natoms), q);
  return posterior.quadratic(x) + noise * noise / posterior.beta;
}

void add_posterior_line(core::Context &pot, const models::Posterior &p,
                        const ErrorScales &scales) {
  if (pot.has_stored(kPosteriorKey)) pot.remove(kPosteriorKey);
  pot.add(kPosteriorKey, p.alpha);
  pot.add(kPosteriorKey, p.beta);
  pot.add(kPosteriorKey, scales.esigma);
  pot.add(kPosteriorKey, scales.sqrt_norm ? 0.5 : 1.0);
  pot.add(kPosteriorKey, p.directions());
  if (!p.s.empty()) pot.add(kPosteriorKey, p.s);
  if (!p.v.empty()) pot.add(kPosteriorKey, p.v);
}

namespace {

// True for a value that is not NaN or +-inf; a test on the bits, which
// -ffast-math does not optimise away.
bool finite_bits(double v) {
  std::uint64_t u = 0;
  std::memcpy(&u, &v, sizeof u);
  return (u & UINT64_C(0x7ff0000000000000)) != UINT64_C(0x7ff0000000000000);
}

// The value of a token of the line, or the refusal naming it.
double number_of(const std::string &token, std::size_t at,
                 const std::string &where) {
  char *end = nullptr;
  const double v = std::strtod(token.c_str(), &end);
  if (token.empty() || end != token.c_str() + token.size() ||
      !finite_bits(v))
    throw std::runtime_error(where + ": value " + std::to_string(at + 1) +
                             ", " + token + ", is not a finite number");
  return v;
}

}  // namespace

EnergyPosterior read_energy_posterior(const core::Context &pot,
                                      const std::string &file) {
  const std::string what = "tadah predict --std: ";
  if (!pot.has_stored(kPosteriorKey))
    throw std::runtime_error(
        what + file + " has no " + kPosteriorKey +
        " line, the posterior of its linear parameters, from which the "
        "standard deviations are computed. A fit writes it under FIT LAMBDA "
        "with POSTERIOR true in the SOLVER block of its stage.");
  const std::string model = pot.get<std::string>("MODEL", 0);
  if (model != "M_BLR")
    throw std::runtime_error(what + file + " is a potential of the model " +
                             model + "; the standard deviations are those "
                             "of a model M_BLR.");
  const std::vector<std::string> &values = pot(kPosteriorKey);
  const std::string where = "the " + std::string(kPosteriorKey) +
                            " line of " + file;
  const std::size_t n = pot.size("WEIGHTS");
  if (values.size() < 5)
    throw std::runtime_error(what + where + " has " +
                             std::to_string(values.size()) +
                             " values, fewer than the 5 that begin it");
  EnergyPosterior out;
  out.posterior.alpha = number_of(values[0], 0, what + where);
  out.posterior.beta = number_of(values[1], 1, what + where);
  out.e = number_of(values[2], 2, what + where);
  out.q = number_of(values[3], 3, what + where);
  const double kd = number_of(values[4], 4, what + where);
  if (!(out.posterior.alpha > 0.0) || !(out.posterior.beta > 0.0) ||
      !(out.e > 0.0) || !(out.q == 1.0 || out.q == 0.5) || kd < 0.0 ||
      kd != std::floor(kd) || kd > static_cast<double>(n))
    throw std::runtime_error(
        what + where + " begins " + values[0] + " " + values[1] + " " +
        values[2] + " " + values[3] + " " + values[4] +
        ": alpha, beta and the energy error scale are above 0, the exponent "
        "of the atoms is 1 or 0.5, and the number of directions is an "
        "integer from 0 to the " + std::to_string(n) + " values of WEIGHTS");
  const std::size_t k = static_cast<std::size_t>(kd);
  const std::size_t expected = 5 + k + k * n;
  if (values.size() != expected)
    throw std::runtime_error(
        what + where + " has " + std::to_string(values.size()) +
        " values, and a posterior of " + std::to_string(k) +
        " directions over the " + std::to_string(n) +
        " values of WEIGHTS has " + std::to_string(expected) + " (5, then " +
        std::to_string(k) + " singular values and " + std::to_string(k) +
        " x " + std::to_string(n) + " direction values)");
  out.posterior.n = n;
  out.posterior.s.reserve(k);
  for (std::size_t i = 0; i < k; ++i)
    out.posterior.s.push_back(number_of(values[5 + i], 5 + i, what + where));
  out.posterior.v.reserve(k * n);
  for (std::size_t i = 0; i < k * n; ++i)
    out.posterior.v.push_back(
        number_of(values[5 + k + i], 5 + k + i, what + where));
  return out;
}

}  // namespace mlip
}  // namespace tadah
