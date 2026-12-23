// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/tadah.lammps/dimer_fused_model.h>
#include <tadah/tadah.lammps/dimer_model.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <cmath>
#include <stdexcept>

namespace tadah {

bool DimerModel::evaluates(const LammpsTadah &lt) { return lt.dimer; }

std::unique_ptr<MolecularPairModel> DimerModel::make(LammpsTadah &lt)
{
  return std::make_unique<DimerModel>(lt);
}

DimerModel::DimerModel(LammpsTadah &lt)
    : lt_(lt),
      kind_(lt.dimer_r, kBondTolerance),
      // Truncation at the centre distance cutoff - bond length: the energy
      // steps to zero there (Tadah!N2: 3.6e-5 eV at 10.899 Å). An exact
      // selection would reach cutoff + bond length. The step stays until
      // the DIMER interface is reworked.
      rcut_centre_(lt.cutoff_max - lt.dimer_r),
      pairs_{{0, 1}, {2, 3}, {0, 2}, {1, 3}, {0, 3}, {1, 2}},
      first_pair_(lt.dimer_bond_bool ? 0 : 2),
      aed_(lt.S.descriptor_size(), 4),
      grad_(lt.S.descriptor_size(), 4),
      fd_a_(lt.S.descriptor_size()),
      fd_b_(lt.S.descriptor_size())
{
  if (!lt.dimer)
    throw std::logic_error("DimerModel: the potential is not a DIMER potential");
  if (lt.initmb)
    rho_.resize(lt.S.dmb->rhoi_size() + lt.S.dmb->rhoip_size(), 4);
}

std::string DimerModel::description() const
{
  const std::string why = DimerFusedModel::not_covered(lt_);
  return "general kernel (the descriptors and the gradient of the model" +
         (why.empty() ? std::string(")")
                      : "; the fused exact kernel does not take this "
                        "potential: " + why + ")");
}

bool DimerModel::compute(const double *x, const int *type, double *e,
                         double *f)
{
  const LammpsTadah &lt = lt_;
  const auto &d2b = *lt.S.d2b;
  const auto &dmb = *lt.S.dmb;
  const auto &model = *lt.model;
  const std::size_t npairs = pairs_.size();
  const std::size_t bias = lt.bias;
  const std::size_t d2_end = bias + d2b.size();   // the two-body rows
  const std::size_t dsize = aed_.rows();

  double del[6][3], rsq[6], r[6];
  for (std::size_t p = 0; p < npairs; ++p) {
    const double *xa = x + 3 * pairs_[p].first;
    const double *xb = x + 3 * pairs_[p].second;
    for (int k = 0; k < 3; ++k) del[p][k] = xa[k] - xb[k];
    rsq[p] = del[p][0] * del[p][0] + del[p][1] * del[p][1] +
             del[p][2] * del[p][2];
    if (rsq[p] == 0.0) return false;
    r[p] = std::sqrt(rsq[p]);
  }

  // Descriptors: the densities and two-body terms of every pair, then the
  // many-body terms of every atom.
  aed_.set_zero();
  if (lt.initmb) rho_.set_zero();
  if (bias > 0)
    for (int s = 0; s < 4; ++s) {
      const int k = lt.species_intercept_idx_per_type[type[s] - 1];
      if (k >= 0) aed_(static_cast<std::size_t>(k), s) = 1.0;
    }
  for (std::size_t p = first_pair_; p < npairs; ++p) {
    const int a = pairs_[p].first, b = pairs_[p].second;
    if (lt.initmb && dmb.get_rcut() >= r[p]) {
      const core::Vec3d d(del[p][0], del[p][1], del[p][2]);
      dmb.calc_rho(1, 1, r[p], rsq[p], d, rho_.col(a));
      dmb.calc_rho(1, 1, r[p], rsq[p], -d, rho_.col(b));
    }
    if (lt.init2b && d2b.get_rcut() >= r[p]) {
      d2b.calc_aed(1, 1, r[p], rsq[p], aed_.col(a));
      d2b.calc_aed(1, 1, r[p], rsq[p], aed_.col(b));
    }
  }

  // Energy and gradient of each atom; with NORM the force descriptors are
  // divided by the standard deviations (Normaliser_Core), so the gradient
  // that contracts the raw ones is divided by them.
  for (int s = 0; s < 4; ++s) {
    if (lt.initmb) dmb.calc_aed(rho_.col(s), aed_.col(s));
    if (lt.norm) lt.model->norm.normalise(aed_.col(s));
    e[s] = model.epredict(aed_.col(s));
    model.egradient(aed_.col(s), grad_.col(s));
    if (lt.norm)
      for (std::size_t c = bias; c < dsize; ++c)
        grad_(c, s) /= lt.model->norm.std_dev[c];
  }

  // The force of each pair: -dE/d(x_a) through the descriptors of a and b,
  // the only two that depend on their distance.
  for (std::size_t p = 0; p < npairs; ++p) {
    double *fp = f + 3 * p;
    fp[0] = fp[1] = fp[2] = 0.0;
    if (p < first_pair_) continue;
    const int a = pairs_[p].first, b = pairs_[p].second;
    const double *ga = &grad_(0, a);
    const double *gb = &grad_(0, b);
    if (lt.init2b && d2b.get_rcut() > r[p]) {
      // d(descriptor)/dr of the two-body terms, the same for a and b; the
      // force on a is -(ga + gb) . dX/dr times the unit vector a - b.
      fd_a_.set_zero();
      d2b.calc_dXijdri(1, 1, r[p], rsq[p], fd_a_);
      double s = 0.0;
      for (std::size_t c = bias; c < d2_end; ++c)
        s += (ga[c] + gb[c]) * fd_a_(c, 0);
      s /= r[p];
      for (int k = 0; k < 3; ++k) fp[k] -= s * del[p][k];
    }
    if (lt.initmb && dmb.get_rcut() > r[p]) {
      const core::Vec3d d(del[p][0], del[p][1], del[p][2]);
      fd_a_.set_zero();
      fd_b_.set_zero();
      dmb.calc_dXijdri(1, 1, r[p], rsq[p], d, rho_.col(a), fd_a_);
      dmb.calc_dXijdri(1, 1, r[p], rsq[p], -d, rho_.col(b), fd_b_);
      for (int k = 0; k < 3; ++k) {
        double s = 0.0;
        for (std::size_t c = d2_end; c < dsize; ++c)
          s += gb[c] * fd_b_(c, k) - ga[c] * fd_a_(c, k);
        fp[k] += s;
      }
    }
  }
  return true;
}

}  // namespace tadah
