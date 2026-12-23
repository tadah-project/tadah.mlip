// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/functions/basis_functions/bf_expand.h>
#include <tadah/core/intercept_layout.h>

#include <stdexcept>
#include <string>
#include <vector>
namespace tadah {
namespace models {

namespace {
// K, MPARAMS (1): an exact integer (Context's integer read), and 2, the one
// value BF_Expand takes.
int terms_per_component(const tadah::core::Context &c) {
  const std::string what =
      "BF_Expand: MPARAMS (1), the number of terms K of each descriptor "
      "component";
  if (!c.has_stored("MPARAMS"))
    throw std::runtime_error(
        "BF_Expand needs MPARAMS 2: K, the number of terms of each "
        "descriptor component (2: the component and its square)");
  int K = 0;
  try {
    K = c.get<int>("MPARAMS", 0);
  } catch (const std::exception &e) {
    throw std::runtime_error(what + ": " + e.what());
  }
  if (K != 2)
    throw std::runtime_error(
        what + ", is " + std::to_string(K) +
        "; BF_Expand takes 2 (the component and its square)");
  return K;
}
}  // namespace

BF_Expand::BF_Expand() {}
BF_Expand::BF_Expand(const tadah::core::Context &c):
  Function_Base(c),
  BF_Base(c),
  K(terms_per_component(c)),
  n_int(tadah::core::n_intercept_columns(c))
{}
std::string BF_Expand::get_label() const
{
  return label;
}
std::vector<MParamSlot> BF_Expand::mparams() const
{
  return {{"K", true, true}};
}
std::size_t BF_Expand::weights_count(std::size_t dsize) const
{
  // dsize linear terms; K - 1 more of each component but the intercepts
  const std::size_t k = static_cast<std::size_t>(K);
  return dsize < n_int ? dsize : k*dsize - (k - 1)*n_int;
}
double BF_Expand::epredict(const tadah::core::t_type &weights,
                           const tadah::core::aed_type &aed) const
{
  const size_t D = aed.size();
  double res = 0.0;
  for (size_t p=0; p<D; ++p) res += weights(p)*aed(p);
  for (size_t p=n_int; p<D; ++p) res += weights(D+p-n_int)*aed(p)*aed(p);
  return res;
}
double BF_Expand::fpredict(const tadah::core::t_type &weights, const tadah::core::fd_type &fdij,
                           const tadah::core::aed_type &aedi, const size_t k) const
{
  const size_t D = fdij.rows();
  double res = 0.0;
  for (size_t p=0; p<n_int && p<D; ++p) res -= weights(p)*fdij(p,k);
  for (size_t p=n_int; p<D; ++p)
    res -= (weights(p) + 2.0*weights(D+p-n_int)*aedi(p))*fdij(p,k);
  return res;
}
tadah::core::force_type BF_Expand::fpredict(const tadah::core::t_type &weights,
                                            const tadah::core::fd_type &fdij,
                                            const tadah::core::aed_type &aedi) const
{
  const size_t D = fdij.rows();
  tadah::core::force_type v;
  for (size_t p=0; p<D; ++p) {
    const double g = p < n_int ? weights(p)
                               : weights(p) + 2.0*weights(D+p-n_int)*aedi(p);
    for (size_t k=0; k<3; ++k) v(k) -= g*fdij(p,k);
  }
  return v;
}
std::vector<size_t> BF_Expand::intercept_columns(const tadah::core::Context &c) const
{
  // The linear weights come first, in descriptor order: the intercept
  // columns are the descriptor's, 0 .. N-1, as BF_Linear's.
  std::vector<size_t> cols(tadah::core::n_intercept_columns(c));
  for (size_t k = 0; k < cols.size(); ++k) cols[k] = k;
  return cols;
}
void BF_Expand::egradient(const tadah::core::t_type &weights,
                          const tadah::core::aed_type &aed,
                          tadah::core::aed_type &grad) const
{
  const size_t D = aed.size();
  for (size_t p=0; p<n_int && p<D; ++p) grad[p] = weights(p);
  for (size_t p=n_int; p<D; ++p)
    grad[p] = weights(p) + 2.0*weights(D+p-n_int)*aed(p);
}

} // namespace models
} // namespace tadah
