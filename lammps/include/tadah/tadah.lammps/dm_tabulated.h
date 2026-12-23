// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#ifndef TADAH_LAMMPS_DM_TABULATED_H
#define TADAH_LAMMPS_DM_TABULATED_H

/* The radial functions of a many-body descriptor from a radial table
 * (RADTABLES).
 *
 * DM_Tabulated is the radial source (models::DM_RadialSource) that
 * pair_style tadah gives a many-body descriptor of radial functions
 * (DM_Base::radial_size() > 0: DM_Poly, DM_mEAD): one RadialTable
 * (radial_table.h) of all of them, sampled from the descriptor's own
 * radial_functions() with its cutoff function folded in, banded where the
 * functions have compact support. The functions are the same for every
 * pair of elements (the descriptor multiplies them by the pair weight), so
 * one table serves every pair. The descriptor evaluates its angular parts
 * and embedding as before; training and tadah predict never set a source.
 *
 * The constructor throws std::runtime_error, naming the descriptor and
 * why, when the table does not certify (build_radial_table()). */

#include <tadah/tadah.lammps/radial_table.h>
#include <tadah/models/descriptors/dm/dm_base.h>

#include <string>
#include <vector>

namespace tadah {

class DM_Tabulated : public models::DM_RadialSource {
public:
  /* The table of the radial functions of `d`, evaluated by `kernel`. */
  explicit DM_Tabulated(const models::DM_Base &d,
                        RadialKernel kernel = best_radial_kernel());

  void eval(double r, double s, double *g) const override;
  void eval(double r, double s, double *g, double *dg) const override;

  const RadialTable &table() const { return tables_[0]; }
  const RadialTableCheck &check() const { return checks_[0]; }
  /* Evaluate the table with kernel k. */
  void use_kernel(RadialKernel k);
  RadialKernel kernel() const { return kernel_; }
  /* The log line of pair_coeff (radial_tables_report()). */
  std::string report() const;

private:
  std::string label_;
  RadialKernel kernel_;
  std::vector<RadialTable> tables_;        // one
  std::vector<RadialTableCheck> checks_;   // its certification
  /* Values and derivatives of one lookup: the kernels of pair_style tadah
   * are serial, as for the rest of the scratch of LammpsTadah. */
  mutable std::vector<double, collapse_detail::CacheLineAllocator<double>>
      buf_;
};

} // namespace tadah
#endif
