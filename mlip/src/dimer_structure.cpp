// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/dimer_structure.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/models/descriptors/dimer_element_pairs.h>

#include <cmath>
#include <cstddef>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>

namespace tadah {
namespace mlip {

namespace {

std::string num(double x) {
  std::ostringstream o;
  o << std::setprecision(6) << x;
  return o.str();
}

const char *molecule_name(std::size_t m) {
  return m == 0 ? "molecule 1 (atoms 1 and 2)" : "molecule 2 (atoms 3 and 4)";
}

/* The bond of each molecule, within kDimerBondTolerance of @p bond. */
void require_bonds(const Structure &st, const std::string &where,
                   double bond) {
  for (std::size_t m = 0; m < 2; ++m) {
    const tadah::core::Vec3d d =
        st.atoms[2 * m].position - st.atoms[2 * m + 1].position;
    const double r = std::sqrt(d * d);
    if (std::fabs(r - bond) <= models::kDimerBondTolerance) continue;
    throw std::runtime_error(
        "In " + where + ", atoms " + std::to_string(2 * m + 1) + " and " +
        std::to_string(2 * m + 2) + " are " + num(r) +
        " A apart: a DIMER potential describes molecules whose bond is "
        "within " + num(models::kDimerBondTolerance) +
        " A of its bond length, " + num(bond) +
        " A. Outside LAMMPS it describes two such molecules, four atoms: "
        "atoms 1 and 2, then atoms 3 and 4.");
  }
}

/* No pair of molecule centres within @p rcut_centre through the periodic
 * cell but the two molecules as stored. NNFinder lists every image of the
 * two centres within the cutoff (and a band above it); the distance is
 * then computed as calc_dimer computes that of the stored pair, and a pair
 * is within the cutoff when calc_dimer would evaluate it. */
void require_no_images(const Structure &st, const std::string &where,
                       double rcut_centre) {
  if (!(rcut_centre > 0.0)) return;  // no pair is evaluated
  Structure centres;
  centres.cell = st.cell;
  for (std::size_t m = 0; m < 2; ++m) {
    Atom a = st.atoms[2 * m];
    a.position = 0.5 * (st.atoms[2 * m].position + st.atoms[2 * m + 1].position);
    centres.atoms.push_back(a);
  }
  const NNTablePtr tbl =
      NNFinder().list_coincident(true).build(
          static_cast<const Structure &>(centres), rcut_centre);
  const double rc_sq = rcut_centre * rcut_centre;
  bool found = false;
  std::size_t from = 0, to = 0;
  double best_sq = 0.0;
  for (std::size_t i = 0; i < 2; ++i)
    for (std::size_t k = 0; k < tbl->idx[i].size(); ++k) {
      const std::size_t j = tbl->idx[i][k];
      const tadah::core::Vec3d &s = tbl->shift[i][k];
      if (s[0] == 0.0 && s[1] == 0.0 && s[2] == 0.0)
        continue;  // the two molecules as stored
      const tadah::core::Vec3d d = centres.atoms[i].position -
                                   (centres.atoms[j].position + tbl->disp[i][k]);
      const double r_sq = d * d;
      if (r_sq > rc_sq || (found && !(r_sq < best_sq))) continue;
      found = true;
      from = i;
      to = j;
      best_sq = r_sq;
    }
  if (!found) return;
  // A cell more than 2 rcut_centre wide in every direction keeps a molecule
  // beyond the cutoff of its own images, and of every image of the other
  // molecule but the stored one when the stored pair is at their nearest
  // images: within the cutoff, |d + T| >= |T| - |d| > rcut_centre; beyond
  // it, no image is nearer than the stored pair. A stored pair beyond the
  // cutoff with an image of the other molecule within it is refused in any
  // cell.
  const tadah::core::Vec3d d = centres.atoms[0].position - centres.atoms[1].position;
  const double stored_sq = d * d;
  const bool stored_beyond = stored_sq > rc_sq;
  const std::string image =
      from == to ? std::string("its own periodic image")
                 : std::string("a periodic image of ") + molecule_name(to);
  const std::string head =
      "In " + where + ", the centre of " + molecule_name(from) + " is " +
      num(std::sqrt(best_sq)) + " A from that of " + image +
      ", within the cutoff less the bond length, " + num(rcut_centre) + " A" +
      (stored_beyond ? ", while the two molecules as stored are " +
                           num(std::sqrt(stored_sq)) + " A apart"
                     : std::string()) +
      ". Outside LAMMPS a DIMER potential describes one pair of molecules";
  const std::string tail =
      " In LAMMPS, pair_style tadah evaluates periodic systems of molecules.";
  if (from != to && stored_beyond)
    throw std::runtime_error(
        head + " as stored, with no periodic image within that distance: "
        "the two molecules are to be stored as the pair that interacts, at "
        "their nearest images." + tail);
  throw std::runtime_error(
      head + ", with no periodic image within that distance: a cell more "
      "than twice that distance wide in every direction, " +
      num(2.0 * rcut_centre) + " A, has none" +
      (stored_beyond ? " when the two molecules are stored at their nearest "
                       "images"
                     : "") +
      "." + tail);
}

}  // namespace

void require_dimer_structure(const Structure &st, const std::string &where,
                             double bond, double rcut_centre) {
  const std::size_t n = st.natoms();
  if (n != 4)
    throw std::runtime_error(
        where + " has " + std::to_string(n) + (n == 1 ? " atom" : " atoms") +
        ", which a DIMER potential does not describe. Outside LAMMPS it "
        "describes two diatomic molecules, four atoms: atoms 1 and 2, then "
        "atoms 3 and 4. In LAMMPS, pair_style tadah evaluates systems of "
        "more molecules.");
  require_bonds(st, where, bond);
  require_no_images(st, where, rcut_centre);
}

void require_dimer_structure(const tadah::core::Context &ctx,
                             const Structure &st, const std::string &where) {
  const double bond = ctx.get<double>("DIMER", 1);
  require_dimer_structure(st, where, bond, ctx.get<double>("RCUTMAX") - bond);
}

void require_dimer_structures(const tadah::core::Context &ctx,
                              const StructureDB &stdb) {
  if (!ctx.get<bool>("DIMER", 0)) return;
  for (std::size_t i = 0; i < stdb.size(); ++i)
    require_dimer_structure(
        ctx, stdb(i),
        "structure " + std::to_string(i + 1) +
            (stdb(i).label.empty() ? std::string()
                                   : " ('" + stdb(i).label + "')"));
}

void require_dimer_energy_only(const tadah::core::Context &ctx, bool forces,
                               bool stresses,
                               const std::string &forces_request,
                               const std::string &stresses_request) {
  if (!(forces || stresses) || !ctx.get<bool>("DIMER", 0)) return;
  const std::string requests =
      forces && stresses ? forces_request + " and " + stresses_request
      : forces           ? forces_request
                         : stresses_request;
  throw std::runtime_error(
      requests +
      ": outside LAMMPS a DIMER potential gives the energy alone. In LAMMPS, "
      "pair_style tadah gives its forces and stresses.");
}

void require_dimer_energy_only(const tadah::core::Context &ctx) {
  if (!ctx.get<bool>("DIMER", 0)) return;
  require_dimer_energy_only(ctx, ctx.get<bool>("FORCE"),
                            ctx.get<bool>("STRESS"), "FORCE true",
                            "STRESS true");
}

}  // namespace mlip
}  // namespace tadah
