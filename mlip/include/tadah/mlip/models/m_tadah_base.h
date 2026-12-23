// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef M_TADAH_BASE_H
#define M_TADAH_BASE_H

#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/st_descriptors.h>
#include <tadah/mlip/st_descriptors_db.h>
#include <tadah/mlip/normaliser.h>
#include <tadah/mlip/descriptors_calc_base.h>
#include <tadah/mlip/design_matrix/design_matrix_size.h>
#include <tadah/mlip/fit_balance.h>
#include <tadah/core/core_types.h>
#include <tadah/models/m_core.h>
#include <tadah/models/m_predict.h>
#include <tadah/models/functions/function_base.h>

#include <cstddef>
#include <iosfwd>
#include <string>
namespace tadah {
namespace mlip {

/** This interface provides functionality required from all models.
 */
class M_Tadah_Base:
    public virtual tadah::models::M_Core,
    public virtual tadah::models::M_Predict
{

public:

  Normaliser norm;    // TODO?
  virtual ~M_Tadah_Base() {};

  /** \brief Predict total energy for a set of atoms. */
  using tadah::models::M_Predict::epredict;
  using tadah::models::M_Predict::fpredict;
  using tadah::models::M_Core::predict;
  double epredict(const StDescriptors &std);

  ///** \brief Predict force between a pair of atoms in a k-direction. */
  //virtual double fpredict(const tadah::core::fd_type &fdij, const tadah::core::aed_type &aedi, size_t k)=0;

  ///** \brief Predict force between a pair of atoms. */
  //virtual tadah::core::force_type fpredict(const tadah::core::fd_type &fdij,
  //        const tadah::core::aed_type &aedi)=0;

  /** \brief Predict total force on an atom a. */
  virtual void fpredict(const size_t a, tadah::core::force_type &v,
                        const StDescriptors &std, const Structure &stOrig);

  /** \brief Predict total force on an atom a. */
  virtual tadah::core::force_type fpredict(const size_t a, const StDescriptors &std,
                              const Structure &stOrig);

  /** \brief Whether the model predicts from descriptors normalised with
   *  norm: NORM true in @p c and weights that act on the normalised
   *  descriptors (not weights_on_raw_descriptors()). */
  virtual bool predicts_from_normalised(const tadah::core::Context &c) const;

  /** \brief Makes the descriptors @p std, computed for this model alone,
   *  those it predicts from, in place: normalises them when
   *  predicts_from_normalised() and they are not normalised yet, after
   *  require_weights_fit(). epredict, fpredict, spredict and
   *  stress_force_predict take a StDescriptors as it is: this comes before
   *  them. */
  void prepare_descriptors(const tadah::core::Context &c, StDescriptors &std);

  /** \brief Predict energy, forces and stresses for the Structure stOrig.
   *
   *  @p std stays as it is: a model that predicts from normalised
   *  descriptors normalises a copy of them, unless they are normalised
   *  already. */
  virtual Structure predict(const tadah::core::Context &c,
                            const StDescriptors &std, const Structure &stOrig);

  /** \brief Predict energy, forces and stresses for a set of Structures.
         *
         * Use precalculated descriptors, which stay as they are.
         */
  virtual StructureDB predict(const tadah::core::Context &c,
                              const StDescriptorsDB &st_desc_db,
                              const StructureDB &stdb);

  /** \brief Predict energy, forces and stresses for a set of Structures. */
  virtual StructureDB predict(tadah::core::Context &c, const StructureDB &stdb, DC_Base &dc);

  /** \brief Predict energy, forces and stresses for a set of Structures. */
  virtual Structure predict(tadah::core::Context &c, const Structure &st, DC_Base &dc);

  /** \brief Predict the stress (Cauchy, eV/A^3, positive under tension) of a Structure stOrig. */
  virtual tadah::core::stress_type spredict(const StDescriptors &std, const Structure &stOrig);

  /** \brief Predict virial stresses in all Structures. */
  virtual tadah::core::stress_type spredict(const size_t a, const StDescriptors &std,
                               const Structure &stOrig);

  /** \brief Predict both virial stresses and forces for a Structure */
  virtual void stress_force_predict(const StDescriptors &std, Structure &stPred, const Structure &stOrig);

  /** \brief Predict virial stress for atom a in a Structure stOrig. */
  virtual void spredict(const size_t a, tadah::core::stress_type &s,
                        const StDescriptors &std, const Structure &stOrig);

  /** \brief Compute ∂E/∂W for a Structure.
   *
   *  Linear-model contract (BF_Linear / Kern_Linear): the total energy is
   *  E = W · Σ_a aed_a, so ∂E/∂W = Σ_a aed_a (size = descriptor dim).
   *
   *  Nonlinear model classes (Kern_RBF, KAN, ...) must override.
   *
   *  Used by the typed PC_OBSERVABLE path to compose closed-form dO/dW
   *  contributions without finite differences in W-space.
   *
   *  @param std Precomputed descriptors for stOrig.
   *  @param stOrig The Structure.
   *  @param out Output vector; resized to descriptor dim, zero-initialised.
   */
  virtual void predict_dE_dW(const StDescriptors &std,
                             const Structure &stOrig,
                             tadah::core::t_type &out);

  /** \brief Compute the VJP ∂(λᵀ·F)/∂W for a Structure.
   *
   *  Linear-model contract (BF_Linear / Kern_Linear): walks every
   *  (atom, neighbour) pair the way fpredict does and contracts
   *      out[c] += Σ_a Σ_k λ_a[k] · (−fd_ij(c,k) + fd_ji(c,k)).
   *
   *  Nonlinear model classes must override with their own reverse-mode pass.
   *
   *  Used by the IFT-adjoint pipeline once an observable's λ has been
   *  obtained from the adjoint solve. The mixed partial ∂²E/∂x∂W is never
   *  materialised — only its contraction with λ.
   *
   *  @param std Precomputed descriptors for stOrig.
   *  @param stOrig The Structure.
   *  @param lambda Force-shaped multiplier, one Vec3d per atom.
   *  @param out Output vector; resized to descriptor dim, zero-initialised.
   */
  virtual void vjp_force(const StDescriptors &std,
                         const Structure &stOrig,
                         const std::vector<tadah::core::force_type> &lambda,
                         tadah::core::t_type &out);


  /** Return potential file. */
  virtual tadah::core::Context get_param_file()=0;

  /** \brief The basis function or kernel the weights act through. */
  virtual const tadah::models::Function_Base &function() const=0;

  /** \brief Refuses weights that do not fit a descriptor of @p dsize
   *  entries: the WEIGHTS count, with NORM true the NMEAN/NSTDEV sizes,
   *  and a kernel's basis vectors (models::require_weights_fit, whose
   *  message names WEIGHTS, DSIZE, BIAS and ATOM of @p c, and says to
   *  retrain a multi-species BIAS potential trained before 2.0.0 with one
   *  shared intercept column). Every prediction from descriptors calls it
   *  first; training never does (a training configuration may carry stale
   *  WEIGHTS, which the fit replaces; Trainer builds the model to be
   *  fitted without them). */
  void require_weights_fit(const tadah::core::Context &c, std::size_t dsize) const;

  // TRAINING

  /** This will fit a model without precalculated StDescriptorsDB object.
         *
         * Structure stdb object must have all nearest neighbours calculated
         * with NN_Finder.
         *
         * @param dc is a DescriptorCalc object
         */
  virtual void train(const StructureDB &, DC_Base &) {};


  /** This will fit a model with precalculated StDescriptorsDB object.
         *
         * Structure stdb object must have all nearest neighbours calculated
         * with NN_Finder.
         *
         * The descriptors stay as they are, with NORM true too: they can be
         * predicted from and fitted to again.
         */
  virtual void train(const StDescriptorsDB &, const StructureDB &) {};

  /** \brief Where the fits that follow print the progress of the part
   *  that takes most of their time, at most ten lines each; nullptr, the
   *  default, prints none. M_KRR implementation 1 with a non-linear kernel
   *  prints the progress of its design matrix
   *  (DesignMatrix::report_progress), and M_KRR with a kernel that has
   *  parameters (Kern_RBF, Kern_Polynomial, Kern_Sigmoid) the scale of its
   *  descriptors before it (descriptor_scale.h); the other models print
   *  none. */
  virtual void report_progress(std::ostream *out) { (void)out; }

  /** \brief The design matrix that a fit of this model, train(stdb, dc),
   *  builds with @p cols columns (model_weight_count(), the number of its
   *  linear parameters), as DesignMatrix::size_of_build() gives it: the
   *  rows that FORCE and STRESS add and the matrices that the fit holds,
   *  without the rows of the structures, which DesignMatrixSize::add()
   *  adds. A model whose fit builds none, the default, holds 0 matrices. */
  virtual DesignMatrixSize design_matrix_size(std::size_t cols) const {
    DesignMatrixSize none;
    none.cols = cols;
    return none;
  }

  /** \brief The sentence on the model's parameters and the scale of the
   *  descriptors of its last fit that the warning of a fit worse than the
   *  mean of its data adds (fit_balance_warning()): of M_KRR with a kernel
   *  that has parameters, fitted while it printed its progress
   *  (report_progress()), "MPARAMS gives Kern_RBF sigma 0.01, and the
   *  median of |x - b| of its training descriptors and basis vectors is
   *  1.41." (descriptor_scale_note()); "", the default, for the others. */
  virtual std::string descriptor_scale_note() const { return ""; }

  virtual StructureDB predict(StructureDB &stdb)=0;

  /** \brief The balance table of the model's last fit (fit_balance.h): how
   *  its minimised sum and its effective parameters are shared among the
   *  energies, forces and stresses of each dataset. One O(n p^2) pass over
   *  the n rows and p coefficients of the fit, from the design matrix the
   *  fit keeps, read in blocks (no copy of it): call it right after the
   *  fit, before the model fits again. A model without a fit of its own
   *  (built from a potential's WEIGHTS), a fit without a design matrix of
   *  its observations and a fit whose FIXINDEX pins every coefficient have
   *  none (FitBalance::none says why), as has a fit whose table cannot be
   *  computed (its memory, an SVD that does not converge): it throws no
   *  std::exception, so a fit is never lost to its table. */
  virtual FitBalance fit_balance() const {
    return no_fit_balance("the model has no fit of its own: its "
                          "coefficients are a potential's WEIGHTS");
  }

protected:
  /** \brief The descriptors of @p stdb without their derivatives, from
   *  which a fit learns NMEAN and NSTDEV and draws its basis vectors. With
   *  NORM true norm learns them; they are returned as computed, not
   *  normalised.
   *
   *  @p dc reads FORCE and STRESS from @p c, the model's context: they are
   *  false for this call only, and as they were after it, also when it
   *  throws (a structure without a neighbour list). */
  StDescriptorsDB energy_descriptors(tadah::core::Context &c,
                                     const StructureDB &stdb, DC_Base &dc);
};
//template<> inline Registry<M_Tadah_Base,DM_Function_Base&,tadah::core::Context&>::Map Registry<M_Tadah_Base,DM_Function_Base&,tadah::core::Context&>::registry{};
} // namespace mlip
} // namespace tadah
#endif
