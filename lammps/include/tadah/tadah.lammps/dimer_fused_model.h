// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_LAMMPS_DIMER_FUSED_MODEL_H
#define TADAH_LAMMPS_DIMER_FUSED_MODEL_H

#include <tadah/tadah.lammps/molecular_pair.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tadah {

/** The model of a DIMER potential of one functional form, evaluated in one
 *  pass: the same energies and forces as DimerModel (to round-off), without
 *  its calls of the descriptors and of the trained function.
 *
 *  The form: the two-body descriptor D2_Blip and the many-body descriptor
 *  DM_Blip with L at most 1 (each of them, or one of them), both with the
 *  cutoff Cut_Cos, and the model M_BLR with BF_Linear or BF_Polynomial2
 *  without NORM; BIAS and several species are taken. covers() checks each.
 *
 *  For each of the six distances of a pair of molecules the cutoff function
 *  and the blips are computed once; then the descriptor of each atom, its
 *  energy and its gradient: the energy of an atom is a polynomial of degree
 *  at most 2 in its descriptor a, E = c_t + l_t . a + a . S a / 2, whose
 *  coefficients are taken from the model at construction (its energy and
 *  gradient at a = 0 and at each unit vector, exact for such a polynomial),
 *  c_t and l_t with the intercept of the atom's type t; then the force of
 *  each distance from the gradients of its two atoms. The cutoff function,
 *  the blips and the descriptors take the operations of Cut_Cos, D2_Blip
 *  and DM_Blip, and the energy of BF_Polynomial2 is summed in the order of
 *  its epredict(), so that the round-off differs from DimerModel's only in
 *  the gradient. */
class DimerFusedModel final : public MolecularPairModel {
public:
  /** Empty when this model evaluates @p lt; otherwise what of the
   *  potential it does not take, for the pair style's log. */
  static std::string not_covered(const LammpsTadah &lt);
  static bool covers(const LammpsTadah &lt) { return not_covered(lt).empty(); }
  static std::unique_ptr<MolecularPairModel> make(LammpsTadah &lt);

  /** Throws std::logic_error when !covers(@p lt). Keeps no reference to
   *  @p lt: a pair_coeff that maps the types again makes a new model. */
  explicit DimerFusedModel(const LammpsTadah &lt);

  const MoleculeKind &kind() const override { return kind_; }
  double rcut_centre() const override { return rcut_centre_; }
  const std::vector<std::pair<int, int>> &site_pairs() const override {
    return pairs_;
  }
  std::string description() const override;
  bool compute(const double *x, const int *type, double *e,
               double *f) override;

private:
  // The two-body and many-body blips and cutoff functions of one distance.
  void radial(double r, double *t, double *g) const;

  DiatomicKind kind_;
  double rcut_centre_;
  std::vector<std::pair<int, int>> pairs_;   // as DimerModel's
  int first_pair_;                           // 0, or 2 without the bonds
  std::string form_;                         // for description()

  int n2_ = 0;      // two-body blips
  int nm_ = 0;      // many-body blips
  int lmax_ = 0;    // 0 or 1
  int dsize_ = 0;   // n2 + nm (lmax + 1): the descriptor without intercepts
  double rc2_ = 0.0, rcm_ = 0.0;     // cutoff radii (0: no descriptor)
  double rc2_inv_ = 0.0, rcm_inv_ = 0.0;
  double w2_ = 0.0, wm_ = 0.0;       // the weights of the Z = 1 pair
  double fac1_ = 0.0;                // the L = 1 orbital factor
  std::vector<double> mu2_, eta2_, mum_, etam_;
  std::vector<double> S_;            // dsize x dsize
  std::vector<double> c_;            // per type
  std::vector<double> l_;            // per type, dsize each
  bool poly2_ = false;               // BF_Polynomial2
  std::vector<double> wtri_;         // its weights, i <= j, row by row

  // Scratch of compute(): per distance t, dt (2 n2) and g, dg (2 nm); per
  // atom the descriptor and gradient (dsize), the densities (nm) and the
  // L = 1 vectors (3 nm).
  std::vector<double> rad2_, radm_, a_, grad_, rho_, P_;
};

}  // namespace tadah
#endif
