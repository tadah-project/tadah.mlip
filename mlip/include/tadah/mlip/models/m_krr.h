// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef M_KRR_H
#define M_KRR_H

#include <tadah/mlip/fixed_baseline_terms.h>
#include <tadah/mlip/models/m_tadah_base.h>
#include <tadah/mlip/raw_descriptor_weights.h>
#include <tadah/mlip/weight_provisioning.h>
#include <tadah/mlip/descriptors_calc.h>
#include <tadah/mlip/design_matrix/design_matrix.h>
#include <tadah/mlip/design_matrix/functions/dm_function_base.h>
#include <tadah/mlip/normaliser.h>
#include <tadah/mlip/posterior_record.h>
#include <tadah/models/m_krr_train.h>
#include <tadah/core/context.h>
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/descriptors/dm/rhoform.h>
#include <tadah/mlip/models/basis.h>
#include <tadah/mlip/models/descriptor_scale.h>
#include <tadah/core/intercept_layout.h>
#include <tadah/mlip/intercepts.h>
#include <tadah/mlip/row_weights.h>
#include <tadah/mlip/memory/imlip_workspace_manager.h>
#include <tadah/mlip/training_datasets.h>
#include <tadah/mlip/data_weights.h>
#include <tadah/core/number_format.h>

#include <limits>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <iostream>
namespace tadah {
namespace mlip {

/**
 * @class M_KRR
 * @brief Kernel Ridge Regression (KRR) on a set of basis vectors.
 *
 * `MODEL M_KRR <kernel> [1|2]`: the third token selects the
 * implementation (1, the default, or 2).
 *
 * **Implementation 1** fits energies, and forces and stresses when FORCE and
 * STRESS are true. With Kern_Linear the model is linear in the descriptor
 * (one weight per descriptor component, as M_BLR BF_Linear). With a
 * non-linear kernel the atomic energy is
 * \f$ E_i = \sum_{j} w_j K(\mathbf{b}_j, \mathbf{x}_i) \f$ over SBASIS
 * basis vectors \f$ \mathbf{b}_j \f$: columns 0 .. n0-1 are the
 * intercept vectors e_0 .. e_{n0-1} (n0 = N, one per ATOM species, with
 * BIAS true; e0 alone, n0 = 1, otherwise) and the other SBASIS-n0 are
 * atomic energy descriptors of the training set drawn by a fixed, portable
 * draw (Basis), so training is reproducible.
 * The design-matrix column j is K(b_j, x) summed over the atoms (and its
 * derivatives for the force and stress rows), and the weights solve the
 * least-squares problem of those columns (OALGO, LAMBDA). The potential
 * records SBASIS and BASIS with the weights.
 *
 * **Implementation 2** fits energies only, by solving
 * \f$ (K + \lambda \sigma^2 I) w = T \f$ on SBASIS basis vectors (the n0
 * intercept vectors, with target 0, and the mean descriptors of drawn
 * structures, with their energies per atom), \f$ \sigma \f$ = ESIGMA in
 * eV: the residuals of the energies per atom over ESIGMA, as every fit
 * weighs them (row_weights.h). No priority of the data enters this solve:
 * a fit that asks for forces, stresses, priorities or ENORM SQRT is
 * refused (refuse_what_train2_ignores()). A non-linear kernel's weights
 * are w, and its potential records SBASIS and BASIS. Kern_Linear's are the
 * descriptor weights of its basis vectors, \f$ \sum_j w_j \mathbf{b}_j \f$
 * (converted to the raw descriptors with NORM, as implementation 1's): its
 * potential has DSIZE WEIGHTS and no BASIS, as implementation 1's.
 *
 * **Configuration options**:
 * - **MPARAMS**: the kernel's parameters: sigma for Kern_RBF
 *   (\f$ \gamma = 1/\sigma^2 \f$), d gamma c for Kern_Polynomial, gamma c
 *   for Kern_Sigmoid; Kern_Linear, Kern_Quadratic and Kern_LQ take none.
 * - **SBASIS**: the number of basis vectors of a non-linear kernel, at least
 *   n0 + 1 and at most the number of training AEDs (structures for
 *   implementation 2) plus n0.
 * - **LAMBDA**: Controls regularization. Use `0` for ordinary least squares,
 *   positive values for manual setting, or `-1` for automatic tuning
 *   (OALGO 3). The kernel's intercept columns
 *   (Function_Base::intercept_columns()) are not penalised.
 *
 * @tparam K DM_Kern_Base child, Kernel function
 */
template
<class K=DM_Function_Base&>
class M_KRR: public M_Tadah_Base,
  public tadah::models::M_KRR_Train<K>
{

public:

  /** 
     * @brief Initializes for training or prediction using a configuration.
     * 
   * **Example**:
   * \code{.cpp}
   * tadah::core::Context context("tadah::core::Context");
   * M_KRR<tadah::models::Kern_Linear> krr(context);
   * \endcode
   *
     * @param c Contexturation object.
     */
  M_KRR(tadah::core::Context &c):
    tadah::models::M_KRR_Train<K>(c),
    basis(c),
    desmat(kernel,c)
  {
    norm = Normaliser(c);
  }

  /** 
   * @brief Initializes for training or prediction using a kernel and configuration.
   * 
   * @param kernel Kernel function.
   * @param c Contexturation object.
   */
  M_KRR(K &kernel, tadah::core::Context &c):
    tadah::models::M_KRR_Train<K>(kernel,c),
    basis(c),
    desmat(kernel,c)
  {
    norm = Normaliser(c);
  }

  M_KRR(K &kernel, tadah::core::Context &c, tadah::mlip::memory::IMLIPWorkspaceManager& workspaceManager):
    tadah::models::M_KRR_Train<K>(kernel,c,workspaceManager),
    basis(c),
    desmat(kernel,c,workspaceManager)
  {
    norm = Normaliser(c);
  }
  double epredict(const tadah::core::aed_type &aed) const {
    return kernel.epredict(weights,aed);
  };

  double fpredict(const tadah::core::fd_type &fdij, const tadah::core::aed_type &aedi, const size_t k) const {
    return kernel.fpredict(weights,fdij,aedi,k);
  }

  tadah::core::force_type fpredict(const tadah::core::fd_type &fdij, const tadah::core::aed_type &aedi) const {
    return kernel.fpredict(weights,fdij,aedi);
  }

  void train(const StDescriptorsDB &st_desc_db, const StructureDB &stdb) {
    scale_note_.clear();
    // The settings of the fit first (retired keys, error scales), then the
    // priorities of the data: the checks below read them.
    require_fit_settings(context, "M_KRR::train");
    require_data_of_the_core(stdb, context, "M_KRR::train");
    require_valid_weights(stdb, context);
    check_bias_constraints(context);

    // Precomputed descriptors run implementation 1, whatever MODEL's third
    // value: implementation 2 fits the mean descriptors of whole structures,
    // which train(StructureDB, DescriptorsCalc) computes. The refusal names
    // implementation 2 as a configuration gives it, with FORM KERNEL.
    if (krr_implementation(context)!=1)
      throw std::runtime_error(
          "MODEL M_KRR " + kernel.get_label() +
          (is_krr_implementation_2(context)
               ? std::string(" with FORM KERNEL")
               : " " + context.template get<std::string>("MODEL",2)) +
          ": the fit of precomputed descriptors (train(StDescriptorsDB, "
          "StructureDB)) runs without FORM KERNEL only (MODEL M_KRR " +
          kernel.get_label() + "); FORM KERNEL fits the mean descriptors of "
          "whole structures, which train(StructureDB, DescriptorsCalc) "
          "computes.");

    // Precomputed descriptors: no basis is drawn on this path, so a
    // non-linear kernel would fit no column (or the columns of a basis
    // left over from a potential).
    if (kernel.get_label()!="Kern_Linear")
      throw std::runtime_error(
          "M_KRR " + kernel.get_label() + ": training from precomputed "
          "descriptors (train(StDescriptorsDB, StructureDB)) draws no basis "
          "vectors; train a non-linear kernel with train(StructureDB, "
          "DescriptorsCalc), which draws them.");
    require_intercepts_determined(stdb, context, kernel);

    // The caller's descriptors stay as they were computed.
    const bool normalise_rows = context.template get<bool>("NORM");
    if (normalise_rows) {
      norm = Normaliser(context);
      norm.learn(st_desc_db);
    }

    desmat.build(st_desc_db, stdb, kKeepsRows,
                 normalise_rows ? &norm : nullptr);
    train(desmat);
  }
  void train(const StructureDB &stdb, DC_Base &dc) {
    // The settings of the fit first (retired keys, error scales), whatever
    // the implementation.
    require_fit_settings(context, "M_KRR::train");
    require_data_of_the_core(stdb, context, "M_KRR::train");
    check_bias_constraints(context);
    // MODEL without its third value: implementation 1, the default.
    if (context.contains("MODEL") && context.size("MODEL")!=3)
      context.add("MODEL", 1);
    require_krr_implementation(context);
    if (fit_builds_design_matrix())
      train1(stdb,dc);
    else
      train2(stdb,dc);
  }

  /** Implementation 1 builds its design matrix with SBASIS columns for a
   *  non-linear kernel (@p cols, model_weight_count()); implementation 2
   *  builds none. */
  DesignMatrixSize design_matrix_size(std::size_t cols) const override {
    if (!fit_builds_design_matrix())
      return M_Tadah_Base::design_matrix_size(cols);
    return desmat.size_of_build(cols, kKeepsRows);
  }
  void train1(const StructureDB &stdb, DC_Base &dc) {
    scale_note_.clear();
    // The weights first: the intercept check below reads them.
    require_valid_weights(stdb, context);
    // KRR on the design matrix: for a non-linear kernel the columns are
    // its basis vectors, drawn here from the (normalised) training AEDs
    if(context.template get<bool>("NORM") || kernel.get_label()!="Kern_Linear") {
      // either build basis or prep normaliser
      StDescriptorsDB st_desc_db_temp = energy_descriptors(context, stdb, dc);
      if(context.template get<bool>("NORM"))
        norm.normalise(st_desc_db_temp);

      if (kernel.get_label()!="Kern_Linear") {
        basis.build_random_basis(context.template get<size_t>("SBASIS"),st_desc_db_temp);
        desmat.f.set_basis(basis.b);
        kernel.set_basis(basis.b);
        // The scale of the descriptors the kernel meets, as the design
        // matrix computes it: each training descriptor (normalised) with
        // each drawn basis vector.
        if (progress_ && scale_measure() != tadah::models::ScaleMeasure::None) {
          std::vector<const tadah::core::aed_type *> x;
          for (size_t st = 0; st < st_desc_db_temp.size(); ++st)
            for (size_t a = 0; a < st_desc_db_temp(st).naed(); ++a)
              x.push_back(&st_desc_db_temp(st).get_aed(a));
          report_scale(descriptor_scale(scale_measure(), x, basis.b,
                                        basis.n_intercept_vectors()));
        }
      }
    }
    // The kernel's intercept columns (with BIAS true those of the intercept
    // basis vectors, drawn above, or Kern_Linear's) must be determined by
    // the energy-weighted compositions.
    require_intercepts_determined(stdb, context, kernel);
    // The rows of a non-linear kernel take most of the time of its fit:
    // their build prints its progress where report_progress() asks.
    desmat.report_progress(kernel.get_label() != "Kern_Linear" ? progress_
                                                               : nullptr);
    desmat.build(stdb, norm, dc, kKeepsRows);
    train(desmat);
  }

  /** The fits of implementation 1 with a non-linear kernel that follow
   *  print the progress of their design matrix on @p out (nullptr: none,
   *  the default); a fit of Kern_Linear or of implementation 2 prints
   *  none. A fit of a kernel with parameters (Kern_RBF, Kern_Polynomial,
   *  Kern_Sigmoid), of either implementation, prints the scale of its
   *  descriptors there first (descriptor_scale_line()). */
  void report_progress(std::ostream *out) override { progress_ = out; }

  /** See M_Tadah_Base::descriptor_scale_note(): of the last fit, one that
   *  printed the scale of its descriptors. */
  std::string descriptor_scale_note() const override { return scale_note_; }

  /** Refuses what implementation 2 would ignore, before it fits
   *  (refuse_what_krr_implementation2_ignores of its context: FORCE,
   *  STRESS, the weights of the configuration, and a structure whose
   *  eweight is not 1).
   *  @throws std::runtime_error naming the key and its values (or the
   *  structure and its eweight) and `MODEL M_KRR <kernel> 1`. */
  void refuse_what_train2_ignores(const StructureDB &stdb) const {
    refuse_what_krr_implementation2_ignores(context, stdb);
  }

  void train2(const StructureDB &stdb, DC_Base &dc) {
    scale_note_.clear();
    require_valid_weights(stdb, context);
    refuse_what_train2_ignores(stdb);
    fit_rows_ = false;  // implementation 2 fits no design matrix
    fit_by_train2_ = false;

    // NEW (BASIC) IMPLEMENTATION OF KRR //
    StDescriptorsDB st_desc_db_temp = energy_descriptors(context, stdb, dc);
    if(context.template get<bool>("NORM"))
      norm.normalise(st_desc_db_temp);
    basis.prep_basis_for_krr(st_desc_db_temp,stdb);
    // A non-linear kernel predicts with the basis vectors; Kern_Linear's
    // weights are the descriptor weights they make (M_KRR_Train::train2),
    // so it keeps no basis.
    if (kernel.get_label()!="Kern_Linear")
      kernel.set_basis(basis.b);
    // The scale of the descriptors the kernel meets: its kernel matrix
    // pairs the drawn basis vectors.
    if (progress_ && scale_measure() != tadah::models::ScaleMeasure::None)
      report_scale(descriptor_scale_of_basis(scale_measure(), basis.b,
                                             basis.n_intercept_vectors()));
    // The energies per atom over ESIGMA, as every fit weighs them
    // (ENORM ATOM: implementation 2 refuses SQRT).
    tadah::models::M_KRR_Train<K>::train2(basis.b, basis.T,
                                          ErrorScales::of(context).esigma);
    fit_by_train2_ = true;
    // With NORM the basis vectors are normalised descriptors: Kern_Linear's
    // weights go to the raw descriptors, as implementation 1's do
    // (train(desmat)), since its prediction does not normalise.
    if (weights_on_raw_descriptors(context, kernel))
      to_raw_descriptors(*this, norm,
                         tadah::core::n_intercept_columns(context));
    tadah::core::Logger::instance().log(tadah::core::LogLevel::INFO,
                                        fit_scales_info(context));
  }

  /** Every prediction from descriptors (also through predict(c, stdb, dc)
   *  and predict(c, st, dc)) comes here: the potential's fit to these
   *  descriptors (WEIGHTS, the basis vectors' length, NMEAN/NSTDEV of a
   *  non-linear NORM model: models::require_weights_fit) is checked first,
   *  before they are normalised. */
  Structure predict(const tadah::core::Context &c, const StDescriptors &std, const Structure &st) {
    return M_Tadah_Base::predict(c,std,st);
  }

  /** By the context of the model or @p c, whichever has NORM true. */
  bool predicts_from_normalised(const tadah::core::Context &c) const override {
    return M_Tadah_Base::predicts_from_normalised(context) ||
           M_Tadah_Base::predicts_from_normalised(c);
  }

  StructureDB predict(tadah::core::Context &c, const StructureDB &stdb, DC_Base &dc) {
    return M_Tadah_Base::predict(c,stdb,dc);
  }

  const tadah::models::Function_Base &function() const override {
    return kernel;
  }

tadah::core::Context get_param_file() {
    tadah::core::Context c = context;
    // DM_REAM potentials always carry explicit EMBF0 and RHOFORM lines (also
    // for a DM_mJoin parent, whose children read copies of the context); any
    // other potential never does. RHOFORM is never supplied: a DM_REAM
    // context without it throws (the DM_REAM ctor refused it already).
    tadah::models::normalise_embf0_key(c);
    tadah::models::normalise_rhoform_key(c);
    // The model's settings and its fit, not the training data, as M_BLR's:
    // no DBFILE; ALPHA and BETA (the evidence approximation's starting
    // guesses, or the values a LAMBDA -1 fit found) stay, and so do FORCE
    // and STRESS, settings of the fit that a potential file leaves out
    // (keep_architecture_keys; tadah predict's -F/-S and pair_style tadah
    // do not read them).
    remove_training_datasets(c);

    c.remove("MODEL");
    c.add("MODEL", label);
    c.add("MODEL", kernel.get_label());
    // 1 for a MODEL line of two values: only train(StructureDB, DC_Base)
    // adds the third.
    c.add("MODEL", krr_implementation(context));

    // The error scales and switches of the fit, the defaults included.
    write_fit_scales(c);
    if (c.contains("WEIGHTS")) {
      c.remove("WEIGHTS");
    }
    for (size_t i=0;i<weights.size();++i) {
      c.add("WEIGHTS", weights(i));
    }

    // A kernel fit keeps no posterior: a training configuration may include
    // a potential of a model M_BLR that has one.
    if (c.has_stored(kPosteriorKey)) c.remove(kPosteriorKey);

    // NMEAN and NSTDEV of this fit only: a training configuration may carry
    // those of another potential (tadah train -c pot.tadah).
    if (c.has_stored("NMEAN")) c.remove("NMEAN");
    if (c.has_stored("NSTDEV")) c.remove("NSTDEV");
    if(context.template get<bool>("NORM")) {
      for (size_t i=0;i<norm.mean.size();++i) {
        c.add("NMEAN", norm.mean[i]);
      }
      for (size_t i=0;i<norm.std_dev.size();++i) {
        c.add("NSTDEV", norm.std_dev[i]);
      }
    }
    if (kernel.get_label()!="Kern_Linear") {
      // dump basis to the context file file
      // make sure keys are not accidentally assigned
      if (c.contains("SBASIS"))
        c.remove("SBASIS");
      if (c.contains("BASIS"))
        c.remove("BASIS");
      // The kernel's basis: the one training drew (set_basis) or the one
      // a potential loaded (BASIS), the vectors the weights belong to.
      const tadah::core::Matrix &b =
          dynamic_cast<const tadah::models::Kern_Base&>(kernel).get_basis();
      c.add("SBASIS", b.cols());
      for (size_t i=0;i<b.cols();++i) {
        for (size_t j=0;j<b.rows();++j) {
          c.add("BASIS", b(j,i));
        }
      }
    }
    return c;
  }
  /** The values the last fit of this model predicts for the structures
   *  it was fitted to, @p stdb, from the rows of its design matrix without
   *  the row factors, as M_BLR::predict(StructureDB&).
   *  @throws std::runtime_error for a model without a fit of a design
   *  matrix of its own (one built from a potential's WEIGHTS, or a fit of
   *  implementation 2, which builds none), and for a StructureDB with other
   *  structures than the fit's. */
  StructureDB predict(StructureDB &stdb) {
    if (!fit_rows_)
      throw std::runtime_error(
          "M_KRR::predict(StructureDB&) predicts the structures of the "
          "model's last fit from its design matrix: this model has no fit "
          "of its own (it was built from a potential's WEIGHTS, or fitted "
          "with FORM KERNEL, which builds no design matrix); "
          "predict(Context, StructureDB, DescriptorsCalc) predicts any "
          "structures.");
    try {
      return desmat.predict_built(stdb, fit_weights_);
    } catch (const std::runtime_error &e) {
      throw std::runtime_error(std::string("M_KRR::predict(StructureDB&): ") +
                               e.what());
    }
  }

  /** The balance table of the last fit (fit_balance.h), from the rows of
   *  its design matrix and the coefficients it solved for; none for a fit
   *  of implementation 2, which solves a kernel matrix of the mean
   *  descriptors of structures it draws, not the rows of the observations
   *  of the fit; none, saying why, when it cannot be computed (its
   *  memory, an SVD that does not converge): it never throws a
   *  std::exception, so the fit is kept. */
  FitBalance fit_balance() const override {
    if (fit_by_train2_)
      return no_fit_balance(
          "MODEL M_KRR " + kernel.get_label() + " with FORM KERNEL solves a "
          "kernel matrix of the mean descriptors of the structures it draws, "
          "not the observations of a fit");
    if (!fit_rows_) return M_Tadah_Base::fit_balance();
    // The table is a diagnostic of a fit that is done: whatever stops it
    // (its memory, an SVD that does not converge) is its none, so the fit
    // is still written.
    try {
      return desmat.balance(fit_weights_, kernel.intercept_columns(context));
    } catch (const std::bad_alloc &) {
      return no_fit_balance("it could not be computed: not enough memory");
    } catch (const std::exception &e) {
      return no_fit_balance(std::string("it could not be computed: ") +
                            e.what());
    }
  }

private:
  std::string label="M_KRR";
  Basis<K> basis;
  DesignMatrix<K> desmat;
  /** A fit of implementation 1 builds its design matrix with the copy of
   *  the rows without the row factors (wcopy true), which
   *  predict(StructureDB&) and fit_balance() read. */
  static constexpr bool kKeepsRows = true;
  /** Whether train(stdb, dc) runs implementation 1 (train1()), which
   *  builds a design matrix, by the third value of MODEL (1 without it);
   *  implementation 2 (train2()) builds none. */
  bool fit_builds_design_matrix() const {
    return krr_implementation(context) == 1;
  }
  /** The weights of the last fit of the design matrix as it solved them
   *  (before Kern_Linear's NORM weights are converted to the raw
   *  descriptors): predict(StructureDB&) multiplies its rows by them. */
  tadah::core::t_type fit_weights_;
  /** Whether this object fitted a design matrix (predict(StructureDB&)). */
  bool fit_rows_ = false;
  /** Whether the last fit was one of implementation 2 (fit_balance()). */
  bool fit_by_train2_ = false;
  /** Where a fit prints the progress of its design matrix
   *  (report_progress()); nullptr: nowhere. */
  std::ostream *progress_ = nullptr;
  /** The descriptor_scale_note() of the last fit; "" without one. */
  std::string scale_note_;

  /** What the kernel's parameters are compared with
   *  (Kern_Base::scale_measure()); ScaleMeasure::None for a function that
   *  is no kernel. */
  tadah::models::ScaleMeasure scale_measure() const {
    const auto *k = dynamic_cast<const tadah::models::Kern_Base *>(&kernel);
    return k ? k->scale_measure() : tadah::models::ScaleMeasure::None;
  }

  /** Prints the line of the scale @p s on progress_ and keeps its sentence
   *  for the warning of a fit worse than the mean (scale_note_). */
  void report_scale(const DescriptorScale &s) {
    if (!s.computed()) return;
    *progress_ << descriptor_scale_line(s, kernel.get_label()) << std::endl;
    scale_note_ = tadah::mlip::descriptor_scale_note(
        s, kernel.get_label(), kernel_parameters_text(kernel, context));
  }

  template <typename D>
  void train(D &desmat) {
    // The solve overwrites the weighted rows it is given (see M_BLR).
    tadah::core::phi_type &Phi = desmat.getPhi();
    tadah::core::t_type T = desmat.getT();
    fit_rows_ = false;
    fit_by_train2_ = false;
    tadah::models::M_KRR_Train<K>::train(Phi, T, desmat.n_observations());
    fit_weights_ = weights;
    fit_rows_ = desmat.hasCopy();

    if (weights_on_raw_descriptors(context, kernel))
      to_raw_descriptors(*this, norm,
                         tadah::core::n_intercept_columns(context));
    tadah::core::Logger::instance().log(tadah::core::LogLevel::INFO,
                                        fit_scales_info(context));
  }

  // Do we want to confuse user with those and make them public?
  // Either way they must be stated as below to silence clang warning
  using tadah::models::M_KRR_Train<K>::predict;
  using tadah::models::M_KRR_Train<K>::train;
  using tadah::models::M_KRR_Train<K>::trained;
  using tadah::models::M_KRR_Train<K>::weights;
  using tadah::models::M_KRR_Train<K>::context;
  using tadah::models::M_KRR_Train<K>::kernel;
};
} // namespace mlip
} // namespace tadah
#endif
