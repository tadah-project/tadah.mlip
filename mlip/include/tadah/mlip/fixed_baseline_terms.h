// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIXED_BASELINE_TERMS_H
#define TADAH_MLIP_FIXED_BASELINE_TERMS_H

/* The fixed baseline of a potential (models::FixedBaseline, the CORE
 * lines) on structures: its energy, forces and stress, the fit's
 * subtraction from the data and the additions to a prediction. Each
 * structure gets a neighbour list of its own up to the baseline's largest
 * radius, so the baseline needs no list of the model's. */

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/models/fixed_baseline.h>

#include <string>
#include <vector>

namespace tadah {
namespace mlip {

/** The energy, the force on each atom and the stress (the convention of
 *  Structure::stress) of a baseline on one structure. */
struct BaselineValues {
  double energy = 0.0;
  std::vector<tadah::core::Vec3d> forces;  // empty unless asked for
  tadah::core::stress_type stress;         // 0 unless asked for
};

/** The baseline @p b on the structure @p st: its energy, its forces when
 *  @p forces, its stress when @p stress (a structure of volume 0 has
 *  none). Every periodic image closer than a term's r2 counts. */
BaselineValues baseline_values(const Structure &st,
                               const models::FixedBaseline &b, bool forces,
                               bool stress);

/** Subtracts the baseline @p b from the energy, the forces and the stress
 *  of every structure of @p stdb (the data less the core, which a fit
 *  fits), once: a structure whose Structure::baseline is the text of @p b
 *  holds it already and is left as it is. A structure marked with another
 *  baseline is refused, and with an empty @p b (a fit without CORE lines)
 *  every marked structure is: its data are not those measured. */
void subtract_baseline(StructureDB &stdb, const models::FixedBaseline &b);

/** True when every structure of @p stdb holds the data a fit with the
 *  baseline @p b fits: Structure::baseline is the text of @p b (empty for
 *  an empty @p b). */
bool holds_data_less(const StructureDB &stdb, const models::FixedBaseline &b);

/** Refuses, naming @p who (the fit, such as "M_BLR::train"), data that a
 *  fit of the context @p c would fit with a core other than that of its
 *  potential: with CORE lines, a structure that does not hold the data
 *  less them (mlip::Trainer::train subtracts them, as tadah train does);
 *  without, a structure that holds data less a core. Every model's train()
 *  calls it. */
void require_data_of_the_core(const StructureDB &stdb, const core::Context &c,
                              const std::string &who);

/** Adds the baseline @p b on each structure of @p stdb to the prediction
 *  of the same index in @p pred: its energy, and its forces and stress
 *  when @p forces and @p stress. Nothing for an empty baseline. */
void add_baseline(const StructureDB &stdb, StructureDB &pred,
                  const models::FixedBaseline &b, bool forces, bool stress);

}  // namespace mlip
}  // namespace tadah

#endif
