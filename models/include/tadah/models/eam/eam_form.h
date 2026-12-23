// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_EAM_FORM_H
#define TADAH_MODELS_EAM_FORM_H

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/fixed_baseline.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace tadah {
namespace models {

/** \brief The EAM functions of a linear potential, for every pair of the
 *  elements of its ATOM key.
 *
 *  A potential has the EAM form when its model is linear (BF_Linear or
 *  Kern_Linear), it has no DIMER and its many-body term, if any, is one
 *  block of the EAM form (DM_Base::eam_form()). Its energy is then
 *    E = sum_i F_i(rho_i) + 1/2 sum_i sum_{j != i} phi(i, j, r_ij),
 *    rho_i = sum_{j != i} rho(i, j, r_ij),
 *  with, for elements i and j (indices of elements(), ATOM order):
 *  - phi(i, j, r): the energy of a pair of an atom of i and one of j, the
 *    mean of the pair term w . B(Z_i, Z_j, r) and w . B(Z_j, Z_i, r) (both
 *    halves of the pair), 0 from the cutoff of the pair term on, plus the
 *    term of the pair of the potential's fixed baseline (CORE lines);
 *  - rho(i, j, r): the density at an atom of i from a neighbour of j, the
 *    many-body term's eam_density() (WATOM included), 0 from its cutoff on
 *    and without a many-body term;
 *  - embed(i, x): F_i(x), the many-body term's eam_embed() with the WEIGHTS
 *    plus the BIAS energy of element i (its intercept weight), which an
 *    atom has at every density, 0 included.
 *  NORM changes nothing: a linear model's WEIGHTS act on the raw
 *  descriptors.
 *
 *  These are the functions that `tadah export` samples onto the grids of
 *  a setfl file. phi() reuses descriptor scratch: an object serves one
 *  thread at a time. */
class EamForm {
public:
  /** @throws std::runtime_error naming the cause, for a potential without
   *  the EAM form: DIMER true; a model other than BF_Linear and
   *  Kern_Linear; TYPEMB joining several many-body blocks; a many-body
   *  term not of the EAM form (naming its descriptor); no ATOM key; WEIGHTS
   *  that do not fit the descriptor (require_weights_fit). */
  explicit EamForm(const core::Context &potential);
  ~EamForm();
  EamForm(const EamForm &) = delete;
  EamForm &operator=(const EamForm &) = delete;

  /** The elements, as ATOM lists them. */
  const std::vector<std::string> &elements() const { return symbols_; }
  /** The atomic number of element @p i. */
  int atomic_number(std::size_t i) const { return Z_[i]; }
  /** Whether the potential has a many-body term (INITMB). */
  bool has_density() const { return mb_; }
  /** The largest cutoff of the pair term and the many-body term. */
  double cutoff() const { return std::max(rc2b_, rcmb_); }
  /** The descriptor of the many-body term ("DM_Embed"), empty without. */
  std::string density_label() const;
  /** The density from which every F_i is constant, when the embedding
   *  function has a compact support (DM_Base::eam_embed_support());
   *  nullopt without a many-body term or for a non-compact embedding. */
  std::optional<double> embedding_support() const;

  void phi(std::size_t i, std::size_t j, double r, double &v,
           double &d) const;
  void rho(std::size_t i, std::size_t j, double r, double &v,
           double &d) const;
  void embed(std::size_t i, double x, double &v, double &d) const;

private:
  core::Context c_;
  DC_Selector S_;
  FixedBaseline core_;
  core::t_type w_;
  std::vector<std::string> symbols_;
  std::vector<int> Z_;
  std::vector<double> bias_;
  bool p2b_ = false, mb_ = false;
  double rc2b_ = 0.0, rcmb_ = 0.0;
  mutable core::aed_type aed_;
  mutable core::fd_type fd_;
};

}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_EAM_FORM_H
