// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_TRAINER_H
#define TADAH_MLIP_TRAINER_H
#include <tadah/mlip/descriptors_calc.h>
#include <tadah/mlip/fixed_baseline_terms.h>
#include <tadah/mlip/intercepts.h>
#include <tadah/mlip/design_matrix/design_matrix.h>
#include <tadah/mlip/design_matrix/functions/dm_function_base.h>
#include <tadah/mlip/models/m_tadah_base.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/weight_provisioning.h>
#include <tadah/core/context.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/fixed_baseline.h>
#include <tadah/mlip/memory/imlip_workspace_manager.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>

#include <iostream>
#include <memory>
namespace tadah {
namespace mlip {

class Trainer {
  public:
    /** \brief The configuration @p c without what a fit writes: WEIGHTS,
     *  BASIS (the basis vectors of a non-linear kernel), NMEAN and NSTDEV
     *  (and SIGMA, a key a program may still add, which a parse never
     *  stores). A training configuration may be a potential (`tadah train
     *  -c pot.tadah`, a `tadah hpo -c` seed); the fit replaces all of
     *  these, so a model built for training reads none of them. */
    static tadah::core::Context training_context(const tadah::core::Context &c) {
      tadah::core::Context t = c;
      for (const char *key : {"WEIGHTS", "BASIS", "NMEAN", "NSTDEV", "SIGMA"})
        if (t.has_stored(key)) t.remove(key);
      return t;
    }

    tadah::core::Context context;
    tadah::models::DC_Selector DCS; // const
    DescriptorsCalc<> dc; // modifies Context at init only
    NNFinder nnf; // const
  private:
    // What fb and model point to. The model refers to the function, so it
    // is declared after it and freed before it.
    std::unique_ptr<DM_Function_Base> own_fb_;
    std::unique_ptr<M_Tadah_Base> own_model_;
  public:
    DM_Function_Base *const fb; // the Trainer's own, as the model
    M_Tadah_Base *const model;
    tadah::mlip::memory::IMLIPWorkspaceManager* workspaceManager_ = nullptr;
    /* The fixed baseline of the configuration (its CORE lines), which the
     * fit takes from the data once and the potential records. */
    tadah::models::FixedBaseline core;

    /* dc and the model refer to the context and the descriptors of this
     * object, so it is neither copied nor moved. */
    Trainer(const Trainer &) = delete;
    Trainer &operator=(const Trainer &) = delete;

    Trainer (tadah::core::Context &c, tadah::mlip::memory::IMLIPWorkspaceManager& workspaceManager):
      context(training_context(c)), // a copy, without the fit's arrays
      DCS(context), // const, initialized with context
      dc(context,*DCS.d2b,*DCS.dmb,
          *DCS.c2b,*DCS.cmb), // modifies context at init only
      own_fb_(tadah::core::factory<DM_Function_Base,const tadah::core::Context&>(
            context.get<std::string>("MODEL",1),context)),
      own_model_(tadah::core::factory<M_Tadah_Base,DM_Function_Base&,tadah::core::Context&,tadah::mlip::memory::IMLIPWorkspaceManager&>
          (context.get<std::string>("MODEL",0),*own_fb_,context,workspaceManager)),  // MODIFIES CONTEXT ON TRAINING
      fb(own_fb_.get()),
      model(own_model_.get()),
      workspaceManager_(&workspaceManager),
      core(context)
  {
    // The descriptor of training (dc, DSIZE) is the descriptor of
    // pair_style tadah (DC_Selector): the trained weights fit both.
    require_descriptor_layout(DCS, context, "Trainer");
  }

    /** Fits the model to @p stdb less the fixed baseline: the baseline is
     *  subtracted here, in place, from each structure that does not hold
     *  the data less it already (subtract_baseline). */
    void train(StructureDB &stdb) {
      nnf.calc(stdb, context);
      subtract_baseline(stdb, core);
      model->train(stdb,dc);
    }

    /** As train(StructureDB &) on structures whose neighbours are found
     *  already: data that do not hold the data less the baseline are
     *  copied, and the copy less the baseline is fitted. */
    void train(const StructureDB &stdb) {
      if (holds_data_less(stdb, core)) {
        model->train(stdb,dc);
        return;
      }
      StructureDB less = stdb;
      subtract_baseline(less, core);
      model->train(less,dc);
    }

    /** Set the model weights directly from FIXINDEX/FIXWEIGHT without any
     *  training data. Requires FIXINDEX to cover every model weight; see
     *  weight_provisioning.h for the contract. */
    void provision_fixed_weights() {
      tadah::mlip::provision_fixed_weights(*model, context,
                                           fb->get_phi_cols(context));
    }

    tadah::core::Context get_param_file() {
      return model->get_param_file();
    }

};
} // namespace mlip
} // namespace tadah
#endif  // TADAH_MLIP_TRAINER_H
