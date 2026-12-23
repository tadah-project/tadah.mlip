// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#ifndef TADAH_LAMMPS_D2_TABULATED_H
#define TADAH_LAMMPS_D2_TABULATED_H

/* A two-body descriptor evaluated from radial tables (RADTABLES).
 *
 * D2_Tabulated stands in for an analytic two-body descriptor in the
 * kernels of pair_style tadah: one RadialTable (radial_table.h) of all its
 * functions for each ordered pair of the potential's elements, sampled
 * from the descriptor's own calc_all() with its cutoff and pair weight
 * folded in, so that calc_aed(), calc_dXijdri() and calc_all() write what
 * the analytic descriptor writes, to the tables' tolerance, from one
 * lookup. The tables of (Zi, Zj) and (Zj, Zi) are one when they are the
 * same; a pair for which the descriptor writes nothing has none. Training
 * and tadah predict never build one: the descriptor of the potential
 * (DC_Selector) stays analytic, and this object refers to it.
 *
 * The constructor throws std::runtime_error, naming the pair of elements
 * and why, when a table does not certify (build_radial_table()), and when
 * a descriptor of one or more functions ends with no table at all. */

#include <tadah/tadah.lammps/radial_table.h>
#include <tadah/models/descriptors/d2/d2_base.h>

#include <string>
#include <vector>

namespace tadah {

class D2_Tabulated : public models::D2_Base {
public:
  /* The tables of `d` for every ordered pair of the atomic numbers Z (the
   * potential's elements), evaluated by `kernel`. `d` outlives this. */
  D2_Tabulated(const models::D2_Base &d, const std::vector<int> &Z,
               RadialKernel kernel = best_radial_kernel());

  void calc_aed(const int Zi, const int Zj, const double rij,
                const double rij_sq, tadah::core::aed_type &aed,
                const double scale = 1) const override;
  void calc_dXijdri(const int Zi, const int Zj, const double rij,
                    const double rij_sq, tadah::core::fd_type &fd_ij,
                    const double scale = 1) const override;
  void calc_all(const int Zi, const int Zj, const double rij,
                const double rij_sq, tadah::core::aed_type &aed,
                tadah::core::fd_type &fd_ij,
                const double scale = 1) const override;

  std::string label() const override { return inner_.label(); }
  void init() override {}
  std::vector<std::string>
  get_init_atoms(const tadah::core::Context &) override { return {}; }
  bool is_init_for_atoms(int Zi, int Zj) const override {
    return inner_.is_init_for_atoms(Zi, Zj);
  }

  /* The table of the pair (Zi, Zj), nullptr for a pair the descriptor
   * does not describe or an element not in Z. */
  const RadialTable *table(const int Zi, const int Zj) const {
    if (Zi < 0 || Zi > 118 || Zj < 0 || Zj > 118) return nullptr;
    const int a = zidx_[Zi], b = zidx_[Zj];
    if (a < 0 || b < 0) return nullptr;
    const int k = pair_[static_cast<std::size_t>(a) * nz_ + b];
    return k < 0 ? nullptr : &tables_[k];
  }
  /* Evaluate every table with kernel k. */
  void use_kernel(RadialKernel k);
  RadialKernel kernel() const { return kernel_; }
  /* The distinct tables and what certified them. */
  const std::vector<RadialTable> &tables() const { return tables_; }
  const std::vector<RadialTableCheck> &checks() const { return checks_; }
  /* The log line of pair_coeff: the descriptor, its functions, the tables'
   * nodes, memory and errors, and the kernel. */
  std::string report() const;

private:
  const models::D2_Base &inner_;
  RadialKernel kernel_;
  int nz_ = 0;
  int zidx_[119];
  std::vector<int> pair_;              // nz_ * nz_ indices of tables_, or -1
  std::vector<RadialTable> tables_;
  std::vector<RadialTableCheck> checks_;
  /* Values and derivatives of one lookup: the kernels of pair_style tadah
   * are serial, as for the rest of the scratch of LammpsTadah. */
  mutable std::vector<double, collapse_detail::CacheLineAllocator<double>>
      buf_;
};

} // namespace tadah
#endif
