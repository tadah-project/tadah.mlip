// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_DIMER_STRUCTURE_H
#define TADAH_MLIP_DIMER_STRUCTURE_H

#include <tadah/core/context.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>

#include <string>

namespace tadah {
namespace mlip {

/** \file dimer_structure.h
 *  \brief The structures a DIMER potential describes outside LAMMPS.
 *
 *  DescriptorsCalc evaluates a DIMER potential (the key DIMER) for one pair
 *  of diatomic molecules: four atoms, molecule 1 atoms 1 and 2, molecule 2
 *  atoms 3 and 4, at the positions stored, without periodic images. It
 *  reads those four atoms and no other. A structure is refused when that
 *  evaluation is not what pair_style tadah gives the same periodic system:
 *  - it does not hold four atoms: with fewer the evaluation would read past
 *    the atoms, with more it would give the energy of the first four;
 *  - a molecule's bond is more than models::kDimerBondTolerance from the
 *    bond length of the key (the rule of pair_style tadah);
 *  - a pair of molecule centres other than the two molecules as stored is
 *    within the centre cutoff (RCUTMAX less the bond length; the pair is
 *    evaluated when its centres are at most that far apart) through the
 *    periodic cell: a molecule and its own image, or one molecule and an
 *    image of the other.
 *  It gives the energy of those four atoms alone: a request for their
 *  forces or stresses is refused (require_dimer_energy_only). */

/** \brief Refuses a structure that a DIMER potential of bond length
 *  @p bond and centre cutoff @p rcut_centre does not describe (see the
 *  file), naming @p where (e.g. "structure 2 ('label')" or "a
 *  structure"). The cell must be one NNFinder accepts.
 *  @throws std::runtime_error */
void require_dimer_structure(const Structure &st, const std::string &where,
                             double bond, double rcut_centre);

/** \brief require_dimer_structure with the bond length (DIMER, second
 *  value) and the centre cutoff (RCUTMAX less the bond length) of @p ctx.
 *  @throws std::runtime_error */
void require_dimer_structure(const tadah::core::Context &ctx,
                             const Structure &st, const std::string &where);

/** \brief require_dimer_structure for every structure of @p stdb, in
 *  order, when DIMER is on in @p ctx; a no-op otherwise. Called before a
 *  parallel loop over the structures, so that the message names the first
 *  such structure by its number (from 1) and its label.
 *  @throws std::runtime_error */
void require_dimer_structures(const tadah::core::Context &ctx,
                              const StructureDB &stdb);

/** \brief Refuses a request for the forces (@p forces) or the stresses
 *  (@p stresses) of a DIMER potential, when DIMER is on in @p ctx; a no-op
 *  otherwise. Outside LAMMPS a DIMER potential gives the energy alone:
 *  DescriptorsCalc computes no force descriptor of it. The message names
 *  each request made as the user made it, @p forces_request and
 *  @p stresses_request ("tadah predict -F (--force)", "PC_FRMSE"), and
 *  says that pair_style tadah gives the forces and stresses.
 *  @throws std::runtime_error */
void require_dimer_energy_only(const tadah::core::Context &ctx, bool forces,
                               bool stresses,
                               const std::string &forces_request,
                               const std::string &stresses_request);

/** \brief require_dimer_energy_only of the keys FORCE and STRESS of
 *  @p ctx, named "FORCE true" and "STRESS true".
 *  @throws std::runtime_error */
void require_dimer_energy_only(const tadah::core::Context &ctx);

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_DIMER_STRUCTURE_H
