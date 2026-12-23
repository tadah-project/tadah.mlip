// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fixed_baseline_terms.h>

#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/parallel.h>

#include <cmath>
#include <stdexcept>
#include <string>

namespace tadah {
namespace mlip {

BaselineValues baseline_values(const Structure &st,
                               const models::FixedBaseline &b, bool forces,
                               bool stress) {
  BaselineValues out;
  out.stress.set_zero();
  const std::size_t n = st.natoms();
  if (forces) out.forces.assign(n, tadah::core::Vec3d(0.0, 0.0, 0.0));
  if (b.empty() || n == 0) return out;
  const double volume = st.get_volume();
  stress = stress && volume > 0.0;
  const NNTablePtr nn = NNFinder().build(st, b.rmax());
  // Every ordered pair (a, j): half the pair's energy, the force on a and
  // half the pair's stress, so that each pair counts once in all.
  for (std::size_t a = 0; a < n; ++a) {
    const int Za = st.atoms[a].Z;
    const tadah::core::Vec3d &ra = st.atoms[a].position;
    for (std::size_t k = 0; k < nn->idx[a].size(); ++k) {
      const std::size_t j = nn->idx[a][k];
      const models::BaselineTerm *t = b.term(Za, st.atoms[j].Z);
      if (!t) continue;
      const tadah::core::Vec3d &rj = st.atoms[j].position;
      const tadah::core::Vec3d &s = nn->disp[a][k];
      const double d[3] = {ra[0] - rj[0] - s[0], ra[1] - rj[1] - s[1],
                           ra[2] - rj[2] - s[2]};
      const double r = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
      if (r >= t->r2) continue;
      double v = 0.0, dv = 0.0;
      t->eval(r, v, dv);
      out.energy += 0.5 * v;
      if (!forces && !stress) continue;
      // The force on a from j: -dV/dr along d / r.
      const double f = -dv / r;
      if (forces)
        for (int x = 0; x < 3; ++x) out.forces[a][x] += f * d[x];
      if (stress)
        for (int x = 0; x < 3; ++x)
          for (int y = 0; y < 3; ++y)
            out.stress(x, y) -= 0.5 * d[x] * f * d[y] / volume;
    }
  }
  return out;
}

namespace {

/* The refusal of a structure marked with the core @p held by a fit with
 * the core @p text ("" none). */
std::string other_core(const Structure &st, const std::string &held,
                       const std::string &text) {
  return "structure '" + st.label + "' holds its data less the core " + held +
         (text.empty() ? std::string(", and a potential without CORE lines "
                                     "is fitted to the data as measured")
                       : ", not less " + text);
}

}  // namespace

void subtract_baseline(StructureDB &stdb, const models::FixedBaseline &b) {
  const std::string text = b.empty() ? std::string() : b.text();
  for (std::size_t i = 0; i < stdb.size(); ++i) {
    const std::string &held = stdb(i).baseline;
    if (!held.empty() && held != text)
      throw std::runtime_error(other_core(stdb(i), held, text));
  }
  if (b.empty()) return;
  parallel_for(stdb.size(), [&](std::size_t i) {
    Structure &st = stdb(i);
    if (st.baseline == text) return;
    const BaselineValues v = baseline_values(st, b, true, true);
    st.energy -= v.energy;
    for (std::size_t a = 0; a < st.natoms(); ++a)
      for (int x = 0; x < 3; ++x) st.atoms[a].force[x] -= v.forces[a][x];
    for (int x = 0; x < 3; ++x)
      for (int y = 0; y < 3; ++y) st.stress(x, y) -= v.stress(x, y);
    st.baseline = text;
  });
}

bool holds_data_less(const StructureDB &stdb, const models::FixedBaseline &b) {
  const std::string text = b.empty() ? std::string() : b.text();
  for (std::size_t i = 0; i < stdb.size(); ++i)
    if (stdb(i).baseline != text) return false;
  return true;
}

void require_data_of_the_core(const StructureDB &stdb, const core::Context &c,
                              const std::string &who) {
  bool marked = false;
  for (std::size_t i = 0; i < stdb.size() && !marked; ++i)
    marked = !stdb(i).baseline.empty();
  if (!marked && !models::has_fixed_baseline(c)) return;
  const models::FixedBaseline b(c);
  const std::string text = b.empty() ? std::string() : b.text();
  for (std::size_t i = 0; i < stdb.size(); ++i) {
    const std::string &held = stdb(i).baseline;
    if (held == text) continue;
    if (held.empty())
      throw std::runtime_error(
          who + ": structure '" + stdb(i).label + "' holds the data as "
          "measured, which hold the core " + text + " of the potential; "
          "mlip::Trainer::train subtracts it, as tadah train does");
    throw std::runtime_error(who + ": " + other_core(stdb(i), held, text));
  }
}

void add_baseline(const StructureDB &stdb, StructureDB &pred,
                  const models::FixedBaseline &b, bool forces, bool stress) {
  if (b.empty()) return;
  parallel_for(stdb.size(), [&](std::size_t i) {
    const BaselineValues v = baseline_values(stdb(i), b, forces, stress);
    Structure &p = pred(i);
    p.energy += v.energy;
    if (forces)
      for (std::size_t a = 0; a < p.natoms() && a < v.forces.size(); ++a)
        for (int x = 0; x < 3; ++x) p.atoms[a].force[x] += v.forces[a][x];
    if (stress)
      for (int x = 0; x < 3; ++x)
        for (int y = 0; y < 3; ++y) p.stress(x, y) += v.stress(x, y);
  });
}

}  // namespace mlip
}  // namespace tadah
