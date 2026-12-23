// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/tadah.lammps/d2_tabulated.h>

#include <tadah/core/periodic_table.h>
#include <tadah/models/cutoffs.h>

#include <algorithm>
#include <stdexcept>

namespace tadah {

namespace {

std::string pair_name(const int Zi, const int Zj) {
  return core::PeriodicTable::find_by_Z(Zi).symbol + "-" +
         core::PeriodicTable::find_by_Z(Zj).symbol;
}

} // namespace

D2_Tabulated::D2_Tabulated(const models::D2_Base &d,
                           const std::vector<int> &Z,
                           const RadialKernel kernel)
    : inner_(d), kernel_(kernel) {
  std::fill_n(zidx_, 119, -1);
  for (const int z : Z) {
    if (z < 1 || z > 118 || zidx_[z] >= 0) continue;
    zidx_[z] = nz_++;
  }
  std::vector<int> elems(nz_);
  for (int z = 1; z < 119; ++z)
    if (zidx_[z] >= 0) elems[zidx_[z]] = z;

  s = d.size();
  set_fidx(d.get_fidx());
  set_fcut(new models::Cut_Dummy(d.get_rcut()), true);
  const int m = static_cast<int>(s);
  const double rc = d.get_rcut();
  const std::size_t first = d.get_fidx();

  /* The analytic functions of (Zi, Zj): the descriptor's calc_all on a
   * zeroed aed and fd, read at its own indices. Every pair of elements is
   * sampled, as a descriptor may write for pairs it does not hold itself
   * (D2_mJoin holds none: its joined descriptors do); a pair for which it
   * writes nothing on [0, rc] takes no table, and the decorator writes
   * nothing for it either. */
  tadah::core::aed_type aed(first + s);
  tadah::core::fd_type fd(first + s);
  pair_.assign(static_cast<std::size_t>(nz_) * nz_, -1);
  for (int a = 0; a < nz_; ++a) {
    for (int b = 0; b < nz_; ++b) {
      const int Zi = elems[a], Zj = elems[b];
      if (m == 0) continue;
      const auto f = [&](const double r, double *v, double *dv) {
        aed.set_zero();
        fd.set_zero();
        d.calc_all(Zi, Zj, r, r * r, aed, fd, 1.0);
        for (int j = 0; j < m; ++j) {
          v[j] = aed(first + j);
          dv[j] = fd(first + j, 0);
        }
      };
      RadialTable tab;
      const RadialTableCheck chk = build_radial_table(tab, m, rc, f, kernel_);
      if (!chk.ok)
        throw std::runtime_error(
            "the radial table of " + d.label() + " for " + pair_name(Zi, Zj) +
            " has no certified range at " + std::to_string(chk.nr) +
            " nodes: " + chk.why);
      if (std::all_of(tab.c.begin(), tab.c.end(),
                      [](const double c) { return c == 0.0; }))
        continue;   // the descriptor writes nothing for this pair
      // the table of (Zj, Zi), when it is the same
      int same = -1;
      if (b < a) {
        const int k = pair_[static_cast<std::size_t>(b) * nz_ + a];
        if (k >= 0 && tables_[k].same_as(tab)) same = k;
      }
      if (same >= 0) {
        pair_[static_cast<std::size_t>(a) * nz_ + b] = same;
        continue;
      }
      pair_[static_cast<std::size_t>(a) * nz_ + b] =
          static_cast<int>(tables_.size());
      tables_.push_back(std::move(tab));
      checks_.push_back(chk);
    }
  }
  if (m > 0 && tables_.empty()) {
    std::string names;
    for (const int z : elems)
      names += (names.empty() ? "" : " ") + core::PeriodicTable::find_by_Z(z).symbol;
    throw std::runtime_error("the two-body descriptor " + d.label() +
                             " has no radial table: it is zero for every "
                             "pair of the elements " + names);
  }
  std::size_t mpad = 0;
  for (const RadialTable &t : tables_)
    mpad = std::max(mpad, static_cast<std::size_t>(t.mpad));
  buf_.assign(2 * mpad, 0.0);
}

void D2_Tabulated::use_kernel(const RadialKernel k) {
  kernel_ = k;
  for (RadialTable &t : tables_) t.use_kernel(k);
}

void D2_Tabulated::calc_aed(const int Zi, const int Zj, const double rij,
                            const double, tadah::core::aed_type &aed,
                            const double scale) const {
  if (rij > get_rcut()) return;
  const RadialTable *t = table(Zi, Zj);
  if (!t) return;
  double *v = buf_.data();
  t->eval_val(rij, v);
  const std::size_t first = fidx;
  for (int j = 0; j < t->m; ++j) aed(first + j) += scale * v[j];
}

void D2_Tabulated::calc_dXijdri(const int Zi, const int Zj, const double rij,
                                const double, tadah::core::fd_type &fd_ij,
                                const double scale) const {
  if (rij > get_rcut()) return;
  const RadialTable *t = table(Zi, Zj);
  if (!t) return;
  double *v = buf_.data(), *d = v + t->mpad;
  t->eval_all(rij, v, d);
  const std::size_t first = fidx;
  for (int j = 0; j < t->m; ++j) fd_ij(first + j, 0) = scale * d[j];
}

void D2_Tabulated::calc_all(const int Zi, const int Zj, const double rij,
                            const double, tadah::core::aed_type &aed,
                            tadah::core::fd_type &fd_ij,
                            const double scale) const {
  if (rij > get_rcut()) return;
  const RadialTable *t = table(Zi, Zj);
  if (!t) return;
  double *v = buf_.data(), *d = v + t->mpad;
  t->eval_all(rij, v, d);
  const std::size_t first = fidx;
  for (int j = 0; j < t->m; ++j) {
    aed(first + j) += scale * v[j];
    fd_ij(first + j, 0) = scale * d[j];
  }
}

std::string D2_Tabulated::report() const {
  return radial_tables_report(label(), size(), tables_, checks_, kernel_);
}

} // namespace tadah
