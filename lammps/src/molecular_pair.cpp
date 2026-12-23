// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/tadah.lammps/molecular_pair.h>
#include <tadah/tadah.lammps/dimer_fused_model.h>
#include <tadah/tadah.lammps/dimer_model.h>

#include <cmath>
#include <iomanip>
#include <sstream>

namespace tadah {

void MoleculeKind::centre(const double *x, double *c) const
{
  const int n = nsites();
  for (int k = 0; k < 3; ++k) {
    double s = 0.0;
    for (int i = 0; i < n; ++i) s += x[3 * i + k];
    c[k] = s * (1.0 / n);
  }
}

std::string DiatomicKind::check(const double *x) const
{
  const double d[3] = {x[0] - x[3], x[1] - x[4], x[2] - x[5]};
  const double r = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
  if (std::fabs(r - bond_) <= tolerance_) return {};
  std::ostringstream o;
  o << std::setprecision(6) << "the bond is " << r << " A long, more than "
    << tolerance_ << " A from the bond length " << bond_ << " A";
  return o.str();
}

/* One line per model; the pair style takes the first that evaluates the
 * potential: the fused kernel of DIMER potentials of its form, then the
 * general one. */
const std::vector<MolecularPairModelEntry> &molecular_pair_models()
{
  static const std::vector<MolecularPairModelEntry> models = {
      {"DIMER, fused", &DimerFusedModel::covers, &DimerFusedModel::make},
      {"DIMER", &DimerModel::evaluates, &DimerModel::make},
  };
  return models;
}

namespace {
// The entries of the ScopedMolecularPairModel objects alive, the latest last.
std::vector<MolecularPairModelEntry> &scoped_models()
{
  static std::vector<MolecularPairModelEntry> models;
  return models;
}
}  // namespace

ScopedMolecularPairModel::ScopedMolecularPairModel(
    const MolecularPairModelEntry &entry)
{
  scoped_models().push_back(entry);
}

ScopedMolecularPairModel::~ScopedMolecularPairModel()
{
  scoped_models().pop_back();
}

std::unique_ptr<MolecularPairModel> make_molecular_pair_model(LammpsTadah &lt)
{
  const auto &scoped = scoped_models();
  for (auto m = scoped.rbegin(); m != scoped.rend(); ++m)
    if (m->evaluates(lt)) return m->make(lt);
  for (const MolecularPairModelEntry &m : molecular_pair_models())
    if (m.evaluates(lt)) return m.make(lt);
  return nullptr;
}

}  // namespace tadah
