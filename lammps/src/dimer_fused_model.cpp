// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/tadah.lammps/dimer_fused_model.h>
#include <tadah/tadah.lammps/dimer_model.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <tadah/models/descriptors/d2/d2_blip.h>
#include <tadah/models/descriptors/dm/dm_blip.h>

#include <cmath>
#include <stdexcept>

namespace tadah {

namespace {

const models::D2_Blip *d2_blip(const LammpsTadah &lt)
{
  return dynamic_cast<const models::D2_Blip *>(lt.S.d2b);
}
const models::DM_Blip *dm_blip(const LammpsTadah &lt)
{
  return dynamic_cast<const models::DM_Blip *>(lt.S.dmb);
}

/* The blip times a cutoff value f, B(x) f, and its derivative in r,
 * f eta dB/dx + fp B(x), with the operations of models::B(x, f) and
 * models::dB(x, eta, f, fp), so that the descriptors equal those of
 * D2_Blip and DM_Blip bit for bit. */
inline void blip(double x, double eta, double f, double fp, double &b,
                 double &db)
{
  if (-2.0 < x && x <= -1.0) {
    const double u = 2.0 + x;
    b = 0.25 * u * u * u * f;
    db = f * (0.75 * eta * u * u) + fp * (0.25 * u * u * u);
  } else if (-1.0 < x && x <= 1.0) {
    const double x2 = x * x;
    const double x3 = x2 * x;
    b = f * (1.0 - 1.5 * x2 + 0.75 * std::fabs(x3));
    db = f * (-3.0 * eta * x + 2.25 * eta * x * std::fabs(x)) +
         fp * (1.0 - 1.5 * x * x + 0.75 * std::fabs(x * x * x));
  } else if (1.0 < x && x < 2.0) {
    const double u = 2.0 - x;
    b = f * (0.25 * u * u * u);
    db = f * (-0.75 * eta * u * u) + fp * (0.25 * u * u * u);
  } else {
    b = 0.0;
    db = 0.0;
  }
}

/* Cut_Cos below its radius, with its operations (rc_inv = 1/rc): the value
 * and the derivative. */
inline void cut_cos(double r, double rc_inv, double &fc, double &fcp)
{
  fc = 0.5 * (std::cos(M_PI * r * rc_inv) + 1.0);
  const double t = M_PI * rc_inv;
  fcp = -0.5 * t * std::sin(t * r);
}

}  // namespace

std::string DimerFusedModel::not_covered(const LammpsTadah &lt)
{
  if (!lt.dimer) return "not a DIMER potential";
  const std::string m0 = lt.c.get<std::string>("MODEL", 0);
  const std::string m1 = lt.fb ? lt.fb->get_label() : std::string();
  if (m0 != "M_BLR" || (m1 != "BF_Linear" && m1 != "BF_Polynomial2"))
    return "the model is " + m0 + " " + m1 +
           ", not M_BLR BF_Linear or BF_Polynomial2";
  if (lt.norm) return "NORM is true";
  if (!lt.model) return "the potential has no model";
  if (lt.init2b) {
    if (!d2_blip(lt))
      return "the two-body descriptor is " + lt.S.d2b->label() +
             ", not D2_Blip";
    if (lt.S.d2b->cutoff_label() != "Cut_Cos")
      return "the two-body cutoff is " + lt.S.d2b->cutoff_label() +
             ", not Cut_Cos";
    if (!lt.S.d2b->is_init_for_atoms(1, 1))
      return "the two-body descriptor is not declared for every element "
             "pair";
  }
  if (lt.initmb) {
    const models::DM_Blip *dm = dm_blip(lt);
    if (!dm)
      return "the many-body descriptor is " + lt.S.dmb->label() +
             ", not DM_Blip";
    if (dm->lmax() > 1)
      return "the many-body descriptor DM_Blip has L up to " +
             std::to_string(dm->lmax()) + ", not at most 1";
    if (lt.S.dmb->cutoff_label() != "Cut_Cos")
      return "the many-body cutoff is " + lt.S.dmb->cutoff_label() +
             ", not Cut_Cos";
    if (!lt.S.dmb->is_init_for_atoms(1, 1))
      return "the many-body descriptor is not declared for every element "
             "pair";
  }
  const std::size_t n2 = lt.init2b ? d2_blip(lt)->centres().size() : 0;
  const std::size_t nm = lt.initmb ? dm_blip(lt)->centres().size() : 0;
  const std::size_t L = lt.initmb ? dm_blip(lt)->lmax() : 0;
  if ((lt.init2b && lt.S.d2b->size() != n2) ||
      (lt.initmb && lt.S.dmb->size() != nm * (L + 1)) ||
      lt.S.descriptor_size() != lt.bias + n2 + nm * (L + 1))
    return "the descriptor has another layout";
  return {};
}

std::unique_ptr<MolecularPairModel> DimerFusedModel::make(LammpsTadah &lt)
{
  return std::make_unique<DimerFusedModel>(lt);
}

DimerFusedModel::DimerFusedModel(const LammpsTadah &lt)
    : kind_(lt.dimer_r, DimerModel::kBondTolerance),
      // Truncation at the centre distance cutoff - bond length: the energy
      // steps to zero there (Tadah!N2: 3.6e-5 eV at 10.899 Å). An exact
      // selection would reach cutoff + bond length. The step stays until
      // the DIMER interface is reworked.
      rcut_centre_(lt.cutoff_max - lt.dimer_r),
      pairs_{{0, 1}, {2, 3}, {0, 2}, {1, 3}, {0, 3}, {1, 2}},
      first_pair_(lt.dimer_bond_bool ? 0 : 2)
{
  const std::string why = not_covered(lt);
  if (!why.empty())
    throw std::logic_error("DimerFusedModel: the potential is not of its "
                           "form: " + why);
  if (lt.init2b) {
    const models::D2_Blip &d2 = *d2_blip(lt);
    mu2_.assign(d2.centres().begin(), d2.centres().end());
    eta2_.assign(d2.inverse_widths().begin(), d2.inverse_widths().end());
    n2_ = static_cast<int>(mu2_.size());
    rc2_ = d2.get_rcut();
    rc2_inv_ = rc2_ <= 0.0 ? 0.0 : 1.0 / rc2_;   // as Cut_Cos
    w2_ = d2.get_weight(1, 1);
    form_ = "D2_Blip";
  }
  if (lt.initmb) {
    const models::DM_Blip &dm = *dm_blip(lt);
    mum_.assign(dm.centres().begin(), dm.centres().end());
    etam_.assign(dm.inverse_widths().begin(), dm.inverse_widths().end());
    nm_ = static_cast<int>(mum_.size());
    lmax_ = dm.lmax();
    rcm_ = dm.get_rcut();
    rcm_inv_ = rcm_ <= 0.0 ? 0.0 : 1.0 / rcm_;
    wm_ = dm.get_weight(1, 1);
    // The three orbitals of L = 1 share one factor, 1/(4 RCUTMBMAX).
    if (lmax_ == 1) fac1_ = dm.orbital_factor(1, 0);
    form_ += std::string(form_.empty() ? "" : ", ") + "DM_Blip L " +
             std::to_string(lmax_);
  }
  form_ += ", Cut_Cos, M_BLR " + lt.fb->get_label();
  if (lt.bias) form_ += ", BIAS";
  dsize_ = n2_ + nm_ * (lmax_ + 1);

  /* The model as a polynomial of the whole descriptor (the intercept
   * columns first): c0 + g0 . a + a . H a / 2, from its energy and gradient
   * at 0 and its gradient at each unit vector. */
  const std::size_t bias = lt.bias;
  const std::size_t D = static_cast<std::size_t>(dsize_);
  const std::size_t full = bias + D;
  core::aed_type a(full), g0(full), g(full);
  a.set_zero();
  const double c0 = lt.model->epredict(a);
  lt.model->egradient(a, g0);
  std::vector<double> H(full * full);
  for (std::size_t j = 0; j < full; ++j) {
    a.set_zero();
    a[j] = 1.0;
    lt.model->egradient(a, g);
    for (std::size_t i = 0; i < full; ++i) H[i * full + j] = g[i] - g0[i];
  }
  S_.assign(D * D, 0.0);
  for (std::size_t i = 0; i < D; ++i)
    for (std::size_t j = 0; j < D; ++j)
      S_[i * D + j] = H[(bias + i) * full + bias + j];

  // Per LAMMPS type: the intercept column of its species, if any, is 1.
  const std::size_t ntypes = lt.Z.size();
  c_.assign(ntypes, c0);
  l_.assign(ntypes * D, 0.0);
  for (std::size_t t = 0; t < ntypes; ++t) {
    const int k = bias > 0 && t < lt.species_intercept_idx_per_type.size()
                      ? lt.species_intercept_idx_per_type[t]
                      : -1;
    for (std::size_t i = 0; i < D; ++i) {
      double v = g0[bias + i];
      if (k >= 0) v += H[(bias + i) * full + static_cast<std::size_t>(k)];
      l_[t * D + i] = v;
    }
    if (k >= 0) {
      const std::size_t kk = static_cast<std::size_t>(k);
      c_[t] = c0 + g0[kk] + 0.5 * H[kk * full + kk];
    }
  }

  /* BF_Polynomial2: the weights of the descriptor's products a_i a_j,
   * i <= j, row by row as BF_Polynomial2::epredict() takes them (w_ii =
   * H_ii / 2, w_ij = H_ij), so that compute() sums the energy in its order:
   * the products of an atom's descriptor cancel to 1e-4 of their size, and
   * another order changes the energy of a box by 1e-11 relative. */
  poly2_ = lt.fb->get_label() == "BF_Polynomial2";
  wtri_.clear();
  if (poly2_)
    for (std::size_t i = 0; i < D; ++i)
      for (std::size_t j = i; j < D; ++j)
        wtri_.push_back(i == j ? 0.5 * S_[i * D + i] : S_[i * D + j]);

  rad2_.assign(6 * 2 * static_cast<std::size_t>(n2_), 0.0);
  radm_.assign(6 * 2 * static_cast<std::size_t>(nm_), 0.0);
  a_.assign(4 * D, 0.0);
  grad_.assign(4 * D, 0.0);
  rho_.assign(4 * static_cast<std::size_t>(nm_), 0.0);
  P_.assign(4 * 3 * static_cast<std::size_t>(nm_), 0.0);
}

std::string DimerFusedModel::description() const
{
  return "fused exact kernel (" + form_ + ")";
}

void DimerFusedModel::radial(double r, double *t, double *g) const
{
  // t: the n2 two-body terms, then their derivatives in r; g: the nm
  // many-body blips, then theirs. 0 at and beyond a cutoff. The weights
  // multiply as D2_Blip and DM_Blip apply them.
  double fc2 = 0.0, fcp2 = 0.0, fcm = 0.0, fcpm = 0.0;
  if (n2_ && r < rc2_) cut_cos(r, rc2_inv_, fc2, fcp2);
  if (nm_ && r < rcm_) {
    if (n2_ && rcm_ == rc2_) {
      fcm = fc2;
      fcpm = fcp2;
    } else {
      cut_cos(r, rcm_inv_, fcm, fcpm);
    }
  }
  for (int c = 0; c < n2_; ++c) {
    double b, db;
    blip(eta2_[c] * (r - mu2_[c]), eta2_[c], fc2, fcp2, b, db);
    t[c] = w2_ * b;
    t[n2_ + c] = w2_ * db;
  }
  fcm *= wm_;
  fcpm *= wm_;
  for (int c = 0; c < nm_; ++c)
    blip(etam_[c] * (r - mum_[c]), etam_[c], fcm, fcpm, g[c], g[nm_ + c]);
}

bool DimerFusedModel::compute(const double *x, const int *type, double *e,
                              double *f)
{
  static constexpr int PA[6] = {0, 2, 0, 1, 0, 1};
  static constexpr int PB[6] = {1, 3, 2, 3, 3, 2};
  const int n2 = n2_, nm = nm_, D = dsize_;
  const int m0 = n2;        // the L = 0 many-body terms
  const int m1 = n2 + nm;   // the L = 1 many-body terms
  const bool l1 = lmax_ == 1;
  double d[6][3], r[6];
  for (int p = 0; p < 6; ++p) {
    const double *xa = x + 3 * PA[p];
    const double *xb = x + 3 * PB[p];
    for (int k = 0; k < 3; ++k) d[p][k] = xa[k] - xb[k];
    const double rsq =
        d[p][0] * d[p][0] + d[p][1] * d[p][1] + d[p][2] * d[p][2];
    if (rsq == 0.0) return false;
    r[p] = std::sqrt(rsq);
  }

  double *a = a_.data();
  double *G = grad_.data();
  double *rho = rho_.data();
  double *P = P_.data();
  for (double &v : a_) v = 0.0;
  for (double &v : rho_) v = 0.0;
  for (double &v : P_) v = 0.0;

  // The two-body terms and the densities of each distance.
  for (int p = first_pair_; p < 6; ++p) {
    double *t = &rad2_[static_cast<std::size_t>(p * 2 * n2)];
    double *g = &radm_[static_cast<std::size_t>(p * 2 * nm)];
    radial(r[p], t, g);
    const int n = PA[p], m = PB[p];
    double *an = a + n * D, *am = a + m * D;
    for (int c = 0; c < n2; ++c) {
      an[c] += t[c];
      am[c] += t[c];
    }
    double *rn = rho + n * nm, *rm = rho + m * nm;
    double *Pn = P + 3 * n * nm, *Pm = P + 3 * m * nm;
    for (int c = 0; c < nm; ++c) {
      rn[c] += g[c];
      rm[c] += g[c];
      for (int k = 0; k < 3; ++k) {
        Pn[3 * c + k] += g[c] * d[p][k];
        Pm[3 * c + k] -= g[c] * d[p][k];
      }
    }
  }

  // The energy of each atom and its gradient with respect to the descriptor.
  const double *S = S_.data();
  for (int s = 0; s < 4; ++s) {
    double *as = a + s * D;
    double *Gs = G + s * D;
    const double *rs = rho + s * nm;
    const double *Ps = P + 3 * s * nm;
    for (int c = 0; c < nm; ++c) {
      as[m0 + c] = rs[c] * rs[c];
      // The orbitals of L = 1 in DM_Blip's order: z, y, x.
      if (l1)
        as[m1 + c] = fac1_ * Ps[3 * c + 2] * Ps[3 * c + 2] +
                     fac1_ * Ps[3 * c + 1] * Ps[3 * c + 1] +
                     fac1_ * Ps[3 * c] * Ps[3 * c];
    }
    const std::size_t ty = static_cast<std::size_t>(type[s] - 1);
    const double *l = &l_[ty * static_cast<std::size_t>(D)];
    double es = c_[ty];
    for (int i = 0; i < D; ++i) {
      const double *Si = S + i * D;
      double sa = 0.0;
      for (int j = 0; j < D; ++j) sa += Si[j] * as[j];
      Gs[i] = l[i] + sa;
      if (!poly2_) es += as[i] * (l[i] + 0.5 * sa);
    }
    e[s] = es;
  }
  if (poly2_) {
    /* The energy as BF_Polynomial2::epredict() sums it: the intercept's
     * products (w_kk, then w_kj a_j: l_ of the type), then w_ij a_i a_j,
     * i <= j; the four atoms side by side. */
    for (int s = 0; s < 4; ++s) {
      const double *l = &l_[static_cast<std::size_t>(type[s] - 1) *
                            static_cast<std::size_t>(D)];
      const double *as = a + s * D;
      for (int j = 0; j < D; ++j) e[s] += l[j] * as[j];
    }
    double e0 = e[0], e1 = e[1], e2 = e[2], e3 = e[3];
    const double *w = wtri_.data();
    const double *a0 = a, *a1 = a + D, *a2 = a + 2 * D, *a3 = a + 3 * D;
    for (int i = 0; i < D; ++i) {
      const double b0 = a0[i], b1 = a1[i], b2 = a2[i], b3 = a3[i];
      for (int j = i; j < D; ++j, ++w) {
        const double wv = *w;
        e0 += wv * b0 * a0[j];
        e1 += wv * b1 * a1[j];
        e2 += wv * b2 * a2[j];
        e3 += wv * b3 * a3[j];
      }
    }
    e[0] = e0;
    e[1] = e1;
    e[2] = e2;
    e[3] = e3;
  }

  // The force of each distance: minus the derivative of the energy with
  // respect to d = x_a - x_b, through the descriptors of a and b.
  for (int p = 0; p < 6; ++p) {
    double *fp = f + 3 * p;
    if (p < first_pair_) {
      fp[0] = fp[1] = fp[2] = 0.0;
      continue;
    }
    const int n = PA[p], m = PB[p];
    const double *t = &rad2_[static_cast<std::size_t>(p * 2 * n2)];
    const double *g = &radm_[static_cast<std::size_t>(p * 2 * nm)];
    const double *Gn = G + n * D, *Gm = G + m * D;
    const double *rn = rho + n * nm, *rm = rho + m * nm;
    const double *Pn = P + 3 * n * nm, *Pm = P + 3 * m * nm;
    double s = 0.0;   // the part along d, as dE/dr
    double v[3] = {0.0, 0.0, 0.0};
    for (int c = 0; c < n2; ++c) s += (Gn[c] + Gm[c]) * t[n2 + c];
    for (int c = 0; c < nm; ++c) {
      const double dg = g[nm + c];
      s += 2.0 * dg * (Gn[m0 + c] * rn[c] + Gm[m0 + c] * rm[c]);
      if (l1) {
        const double An = 2.0 * fac1_ * Gn[m1 + c];
        const double Am = 2.0 * fac1_ * Gm[m1 + c];
        const double *pn = Pn + 3 * c, *pm = Pm + 3 * c;
        const double dPn = d[p][0] * pn[0] + d[p][1] * pn[1] + d[p][2] * pn[2];
        const double dPm = d[p][0] * pm[0] + d[p][1] * pm[1] + d[p][2] * pm[2];
        s += dg * (An * dPn - Am * dPm);
        for (int k = 0; k < 3; ++k)
          v[k] += g[c] * (An * pn[k] - Am * pm[k]);
      }
    }
    const double sr = s / r[p];
    for (int k = 0; k < 3; ++k) fp[k] = -(sr * d[p][k] + v[k]);
  }
  return true;
}

}  // namespace tadah
