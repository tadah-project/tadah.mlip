// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_LAMMPS_DIMER_MODEL_H
#define TADAH_LAMMPS_DIMER_MODEL_H

#include <tadah/core/core_types.h>
#include <tadah/models/descriptors/dimer_element_pairs.h>
#include <tadah/tadah.lammps/molecular_pair.h>

#include <memory>
#include <utility>
#include <vector>

namespace tadah {

/** The model of a DIMER potential (the key DIMER: two molecules of two
 *  atoms, the bond length): each of the four atoms of a pair of molecules
 *  gets the descriptor of its three partners (the bond included when the
 *  third value of DIMER is true), every atom as Z = 1, with the intercept of
 *  its own species when BIAS is true, and the energy the trained function
 *  gives it. Pairs whose centres are farther apart than RCUTMAX minus the
 *  bond length are not evaluated.
 *
 *  The forces are those of the descriptors' derivatives contracted with the
 *  gradient of the trained function at each atom's descriptor, computed
 *  once per atom (models::M_Predict::egradient()).
 *
 *  It evaluates every DIMER potential; the pair style takes it for those
 *  that DimerFusedModel does not cover. */
class DimerModel final : public MolecularPairModel {
public:
  /** The bond lengths accepted: within this distance of the DIMER bond,
   *  the rule tadah train and tadah predict apply too. */
  static constexpr double kBondTolerance = models::kDimerBondTolerance;

  explicit DimerModel(LammpsTadah &lt);

  /** Whether @p lt is a DIMER potential. */
  static bool evaluates(const LammpsTadah &lt);
  static std::unique_ptr<MolecularPairModel> make(LammpsTadah &lt);

  const MoleculeKind &kind() const override { return kind_; }
  double rcut_centre() const override { return rcut_centre_; }
  const std::vector<std::pair<int, int>> &site_pairs() const override {
    return pairs_;
  }
  std::string description() const override;
  bool compute(const double *x, const int *type, double *e,
               double *f) override;

private:
  LammpsTadah &lt_;
  DiatomicKind kind_;
  double rcut_centre_;
  // The six pairs of the four sites (molecule A: 0 1, B: 2 3), the two
  // bonds first; with the third value of DIMER false the bonds are not in
  // the descriptors and their forces are 0.
  std::vector<std::pair<int, int>> pairs_;
  std::size_t first_pair_;   // 0, or 2 without the bonds
  // Per atom of the pair: descriptor, density and gradient of the energy
  // with respect to the descriptor (one column each).
  core::aeds_type2 aed_;
  core::rhos_type rho_;
  core::aeds_type2 grad_;
  core::fd_type fd_a_, fd_b_;
};

}  // namespace tadah
#endif
