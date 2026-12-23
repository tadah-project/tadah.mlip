// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef DM_BF_EXPAND_H
#define DM_BF_EXPAND_H

#include <tadah/mlip/design_matrix/functions/basis_functions/dm_bf_base.h>
#include <tadah/models/functions/basis_functions/bf_expand.h>
namespace tadah {
namespace mlip {

/** The design-matrix rows of BF_Expand: the descriptor's columns (those of
 *  BF_Linear), then the square of each component past the intercept
 *  components. */
struct DM_BF_Expand: public DM_BF_Base, public tadah::models::BF_Expand
{
    DM_BF_Expand();
    DM_BF_Expand(const tadah::core::Context &c);
    size_t get_phi_cols(const tadah::core::Context &context) override;
    /** The descriptor layout, then one "BF" block of the squares. */
    ColumnLayout phi_layout(const ColumnLayout &descriptor_layout,
                            const tadah::core::Context &context) const override;
    void  calc_phi_energy_row(tadah::core::phi_type &Phi, size_t &row,
            const Structure &st, const StDescriptors &st_d) override;
    void  calc_phi_force_rows(tadah::core::phi_type &Phi, size_t &row,
            const Structure &st, const StDescriptors &st_d) override;
    void  calc_phi_stress_rows(tadah::core::phi_type &Phi, size_t &row,
            const Structure &st, const StDescriptors &st_d) override;
};
} // namespace mlip
} // namespace tadah
#endif
