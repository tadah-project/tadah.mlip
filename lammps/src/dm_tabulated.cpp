// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/tadah.lammps/dm_tabulated.h>

#include <stdexcept>

namespace tadah {

DM_Tabulated::DM_Tabulated(const models::DM_Base &d, const RadialKernel kernel)
    : label_(d.label()), kernel_(kernel) {
  const int m = static_cast<int>(d.radial_size());
  if (m == 0)
    throw std::runtime_error("the many-body descriptor " + label_ +
                             " has no radial functions to tabulate");
  const auto f = [&](const double r, double *v, double *dv) {
    d.radial_functions(r, v, dv);
  };
  RadialTable tab;
  const RadialTableCheck chk =
      build_radial_table(tab, m, d.get_rcut(), f, kernel_);
  if (!chk.ok)
    throw std::runtime_error("the radial table of " + label_ +
                             " has no certified range at " +
                             std::to_string(chk.nr) + " nodes: " + chk.why);
  tables_.push_back(std::move(tab));
  checks_.push_back(chk);
  buf_.assign(2 * static_cast<std::size_t>(tables_[0].mpad), 0.0);
}

void DM_Tabulated::use_kernel(const RadialKernel k) {
  kernel_ = k;
  tables_[0].use_kernel(k);
}

void DM_Tabulated::eval(const double r, const double s, double *g) const {
  const RadialTable &t = tables_[0];
  double *v = buf_.data();
  t.eval_val(r, v);
  for (int c = 0; c < t.m; ++c) g[c] = s * v[c];
}

void DM_Tabulated::eval(const double r, const double s, double *g,
                        double *dg) const {
  const RadialTable &t = tables_[0];
  double *v = buf_.data(), *d = v + t.mpad;
  t.eval_all(r, v, d);
  for (int c = 0; c < t.m; ++c) {
    g[c] = s * v[c];
    dg[c] = s * d[c];
  }
}

std::string DM_Tabulated::report() const {
  return radial_tables_report(label_, static_cast<std::size_t>(tables_[0].m),
                              tables_, checks_, kernel_);
}

} // namespace tadah
