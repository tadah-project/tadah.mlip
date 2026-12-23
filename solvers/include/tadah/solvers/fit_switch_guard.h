// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/*
 * fit_switch_guard -- what a prediction computes, set for one scope.
 *
 * FORCE and STRESS in a trainer's context say what training fits. The same
 * switches decide what a prediction computes: the descriptor calculator
 * reads them from the trainer's context (force/stress descriptor parts),
 * M_Tadah_Base::predict from the context it is given (forces, stress). HPO
 * validation predicts what its metrics measure instead: forces whenever
 * PC_FRMSE is set, stresses whenever PC_SRMSE_GPA is set, whatever training
 * fitted. ScopedFitSwitches sets the switches for the validation prediction
 * and restores the trainer's own afterwards; validation_switches() is the
 * one rule for both call sites (NFP_Host::operator() and the analytical
 * gradient). HPO's trainers are per thread (tls_trainer_cache_), so a guard
 * changes no context that another thread reads.
 */

#include <tadah/mlip/detail/fit_switch_guard.h>
#include <tadah/solvers/nfp_targets.h>

namespace tadah::solvers::detail {

/* FORCE and STRESS for a validation prediction: what the metrics measure. */
struct FitSwitches {
    bool force;
    bool stress;
};

inline FitSwitches validation_switches(const NFPTargets& trg)
{
    return {trg.use_frmse, trg.use_srmse};
}

/* The guard and its setter are the library's, which its own fits use too. */
using mlip::detail::ScopedFitSwitches;
using mlip::detail::set_fit_switch;

}  // namespace tadah::solvers::detail
