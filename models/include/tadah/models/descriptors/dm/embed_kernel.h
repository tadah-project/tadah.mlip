// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <memory>
#include <tadah/core/core_types.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/descriptors/poly4_basis.h>
#include <tadah/models/descriptors/bessel_basis.h>

namespace tadah {
namespace models {

/** Base values and first two q derivatives. Parameter evaluations expose
 * value and deriv; their second field is unused and zero. */
struct EmbedJet {
  double value = 0, deriv = 0, second = 0;
  double centre = 0, scale = 0, deriv_centre = 0, deriv_scale = 0;
};

/** The embedding functions first to last - 1. */
struct EmbedRange {
  std::size_t first = 0, last = 0;
};

/** The evaluations of the embedding counted by EmbedEvaluator::probe: the
 * index of each function the kernel ran for, in order, and the number of
 * envelope evaluations. */
struct EmbedProbe {
  std::vector<std::size_t> kernels;
  std::size_t envelopes = 0;
};

class EmbedEvaluator {
  struct Atom {
    double centre = 0, eta = 1, sqrt_eta = 1, jacobian = 1;
    int degree = 5;
  };
  using Kernel = EmbedJet (*)(const Atom &, double);
  EmbedSpec spec_;
  std::vector<Atom> density_, embedding_;
  Kernel density_kernel_ = nullptr, embedding_kernel_ = nullptr;
  Kernel embedding_parameter_kernel_ = nullptr;
  using DensityKernel = EmbedJet (EmbedEvaluator::*)(double, char,
                                                     std::size_t) const;
  using EmbeddingSumKernel = void (EmbedEvaluator::*)(const core::t_type &,
                                                      std::size_t, double,
                                                      double &, double &) const;
  using EmbeddingValuesKernel = EmbedRange (EmbedEvaluator::*)(
      double, core::aed_type &, std::size_t, core::rho_type &,
      std::size_t) const;
  using DensityValueKernel = void (EmbedEvaluator::*)(double, double &,
                                                      double &) const;
  DensityKernel density_component_kernel_ = nullptr;
  DensityValueKernel density_value_kernel_ = nullptr;
  EmbeddingSumKernel embedding_sum_kernel_ = nullptr;
  EmbeddingValuesKernel embedding_values_kernel_ = nullptr;
  template <EmbedBasis K, bool Monotone>
  EmbedJet density_component(double, char, std::size_t) const;
  template <EmbedBasis K, bool Probed>
  void embedding_sum_component(const core::t_type &, std::size_t, double,
                               double &, double &) const;
  template <EmbedBasis K, bool Probed>
  EmbedRange embedding_values_component(double, core::aed_type &, std::size_t,
                                        core::rho_type &, std::size_t) const;
  template <EmbedBasis K, bool Monotone>
  void density_value_component(double, double &, double &) const;
  static DensityKernel select_density(EmbedBasis, bool);
  static DensityValueKernel select_density_value(EmbedBasis, bool);
  static EmbeddingSumKernel select_embedding_sum(EmbedBasis, bool);
  static EmbeddingValuesKernel select_embedding_values(EmbedBasis, bool);
  std::unique_ptr<Cut_Base> cutoff_;
  std::vector<double> zero_;
  // The supports of the embedding functions, [lo_[i], hi_[i]]; the minimum
  // of the lower ends of functions i to the last (support_lo_) and the
  // maximum of the upper ends of the first to i (support_hi_), both
  // nondecreasing in i, so that two binary searches give a range holding
  // every function whose support contains q, whatever the order of the
  // centres. Not used for Gaussian functions (compact_ false).
  std::vector<double> lo_, hi_, support_lo_, support_hi_;
  bool supports(std::size_t i, double q) const {
    return !compact_ || (lo_[i] <= q && q <= hi_[i]);
  }
  bool compact_ = true;
  // The functions whose F_i(0) (zero_) is not 0.
  EmbedRange zero_range_;
  EmbedProbe *probe_ = nullptr;
  /** The functions of a Poly4 density (INNER to RADIUS); empty otherwise. */
  Poly4Basis poly4_;
  /** The functions of a Bessel density (to RADIUS); empty otherwise. */
  BesselBasis bessel_;
  EmbedJet density_poly4(double, char, std::size_t) const;
  void density_value_poly4(double, double &, double &) const;
  EmbedJet density_bessel(double, char, std::size_t) const;
  void density_value_bessel(double, double &, double &) const;
  template <class Basis>
  EmbedJet density_of(const Basis &, double, char, std::size_t) const;
  template <class Basis>
  void density_value_of(const Basis &, double, double &, double &) const;
  template <class Basis>
  static EmbedJet density_function(const Basis &, std::size_t, double);
  /** The envelope at a density: 0 below 0, 1 from its CUTOFF on; OFF: 1 at
   * every density. */
  EmbedJet envelope(double) const;
  template <EmbedBasis K, bool Monotone, bool Left, bool Parameters>
  static EmbedJet kernel(const Atom &, double);
  static Kernel select(EmbedBasis, bool, bool, bool);

public:
  explicit EmbedEvaluator(const EmbedSpec &);
  const EmbedSpec &spec() const { return spec_; }
  /** density, optionally differentiated with respect to one atom's centre,
   * scale or amplitude, or the spatial radius (field 'r'). */
  EmbedJet density(double q, char field = ' ', std::size_t index = 0) const;
  /** The value and the derivative of density(q), without its second
   * derivative. */
  void density_value(double q, double &value, double &deriv) const {
    (this->*density_value_kernel_)(q, value, deriv);
  }
  /** density function @p index at @p q, without its amplitude or the
   * spatial cutoff. */
  EmbedJet density_atom(std::size_t index, double q) const;
  /** The spatial cutoff the density is tapered with: f_c(q) and f_c'(q)
   * (CUTOFF TYPE at RADIUS; NONE is 1 inside RADIUS), 0 from RADIUS on. */
  EmbedJet spatial_cutoff(double q) const;
  EmbedJet embedding(std::size_t, double q, char field = ' ',
                     std::size_t index = 0) const;
  /** Weight-collapsed embedding value and first derivative. The family is
   * dispatched once for the complete sum, including one envelope evaluation. */
  void embedding_sum(const core::t_type &, std::size_t, double, double &,
                     double &) const;
  /** The embedding functions whose support (the closed interval outside
   * which a function is 0) contains q: every one for Gaussian functions.
   * When the supports are not in the order of the functions, the range
   * also holds functions whose support does not contain q. */
  EmbedRange embedding_support(double q) const;
  /** Every embedding function at q, as embedding(i, q) gives it: adds its
   * value to aed(offset + i) and writes its derivative to rho(doffset + i).
   * The kernel runs only for the functions whose support contains q, all
   * in embedding_support(q), which it returns, and the envelope once;
   * every other function is 0 at q (-F_i(0) under REFERENCE ZERO) with a
   * derivative of 0. */
  EmbedRange embedding_values(double q, core::aed_type &aed,
                              std::size_t offset, core::rho_type &rho,
                              std::size_t doffset) const;
  /** Counts the kernel and envelope evaluations of embedding_values and
   * embedding_sum into *p from now on; nullptr stops. For tests. */
  void probe(EmbedProbe *p);
  double raw_zero(std::size_t i) const { return zero_.at(i); }
};
} // namespace models
} // namespace tadah
