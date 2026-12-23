// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_LAMMPS_MOLECULAR_PAIR_H
#define TADAH_LAMMPS_MOLECULAR_PAIR_H

/* Two-body interactions between small molecules: the interface through which
 * pair_style tadah evaluates a potential whose energy is a sum over pairs of
 * molecules (a DIMER potential).
 *
 * Two units, independent of LAMMPS:
 *  - MoleculeKind: how many atoms (sites) a molecule has, the largest
 *    distance between two of its sites, how its geometry is checked and
 *    where its centre is.
 *  - MolecularPairModel: the energy of each site and the forces of one pair
 *    of molecules, given as the positions of their sites in one periodic
 *    image, and the cutoff on the distance between their centres.
 *
 * The pair style's part (lammps/ML-TADAH/pair_tadah.cpp) is the same for
 * every model: it finds the molecules (bonds or molecule IDs), forms every
 * pair of molecules whose centres are within the model's cutoff, periodic
 * images included, once per pair with newton pair on and once per side
 * with newton pair off, and adds the energies, forces and virial. A new
 * model (another molecule, another functional form) is a class derived
 * from MolecularPairModel, with its own MoleculeKind when the molecule is
 * not diatomic, and one entry in molecular_pair_models()
 * (molecular_pair.cpp). A model that evaluates one functional form faster
 * than a general one has its entry before the general one's
 * (DimerFusedModel before DimerModel).
 */

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tadah {

class LammpsTadah;

/** A kind of molecule: its number of sites and its geometry. */
class MoleculeKind {
public:
  virtual ~MoleculeKind() = default;

  /** The name used in messages, e.g. "diatomic molecule". */
  virtual std::string name() const = 0;

  /** The number of atoms of one molecule. */
  virtual int nsites() const = 0;

  /** The largest distance between two sites of one molecule that check()
   *  accepts: the pair style adds it to the ghost-atom cutoff, so that
   *  every molecule within the cutoff is whole on each processor. */
  virtual double max_extent() const = 0;

  /** The largest distance between a site and the centre() of a molecule
   *  that check() accepts. */
  virtual double max_site_to_centre() const = 0;

  /** Checks one molecule: @p x the positions of its nsites() sites (3
   *  values each) as one periodic image, in the order of their atom IDs.
   *  Empty when it is a molecule of this kind; otherwise what is wrong,
   *  for a message that the pair style completes with the atom IDs. */
  virtual std::string check(const double *x) const = 0;

  /** The centre of one molecule (@p x as for check()), for the cutoff on
   *  centres. The default is the mean of the site positions. */
  virtual void centre(const double *x, double *c) const;
};

/** Two atoms at a given distance (the bond length) within a tolerance. */
class DiatomicKind final : public MoleculeKind {
public:
  DiatomicKind(double bond, double tolerance)
      : bond_(bond), tolerance_(tolerance) {}
  std::string name() const override { return "diatomic molecule"; }
  int nsites() const override { return 2; }
  double max_extent() const override { return bond_ + tolerance_; }
  double max_site_to_centre() const override {
    return 0.5 * (bond_ + tolerance_);
  }
  std::string check(const double *x) const override;
  double bond() const { return bond_; }
  double tolerance() const { return tolerance_; }

private:
  double bond_;
  double tolerance_;
};

/** The energy and forces of pairs of molecules of one kind.
 *
 *  The pair style calls compute() for a pair of molecules A and B as one
 *  periodic image: the sites of A (in the order of their atom IDs), then
 *  those of B. The model gives each site its energy, and the forces as
 *  pairwise terms over site_pairs(): the force F_p of pair p = (a, b) acts
 *  on site a and -F_p on site b. Every translation-invariant cluster force
 *  has such a form (with N sites, F_ab = (f_a - f_b) / N for every pair);
 *  the pairwise form gives the per-atom virial of each site pair, as
 *  LAMMPS tallies it for pair styles. A pair whose centres (kind().centre())
 *  are farther apart than rcut_centre() is not evaluated: its energy and
 *  forces are 0. */
class MolecularPairModel {
public:
  virtual ~MolecularPairModel() = default;

  /** The kind of both molecules of a pair. */
  virtual const MoleculeKind &kind() const = 0;

  /** The cutoff on the distance between the centres of two molecules. */
  virtual double rcut_centre() const = 0;

  /** The largest distance between a site of one molecule and a site of
   *  another whose centres are within rcut_centre(): the neighbour-list
   *  cutoff the pair style asks for. */
  double rcut_site() const {
    return rcut_centre() + 2.0 * kind().max_site_to_centre();
  }

  /** The pairs of sites (indices into the 2 nsites() sites of a pair of
   *  molecules) whose forces compute() writes, in its order. */
  virtual const std::vector<std::pair<int, int>> &site_pairs() const = 0;

  /** How the model evaluates the potential, for the pair style's log. */
  virtual std::string description() const = 0;

  /** One pair of molecules: @p x the 2 nsites() site positions (3 values
   *  each), @p type the LAMMPS atom type of each site (1-based, as
   *  pair_coeff maps the types to the potential's elements). Writes the
   *  energy of each site to @p e (2 nsites() values) and the force of each
   *  pair of site_pairs() to @p f (3 values each). Returns false, writing
   *  nothing, when two sites are at one position. */
  virtual bool compute(const double *x, const int *type, double *e,
                       double *f) = 0;
};

/** A model the pair style can select: its name, whether it evaluates a
 *  given potential, and how it is made for it. */
struct MolecularPairModelEntry {
  const char *name;
  bool (*evaluates)(const LammpsTadah &);
  std::unique_ptr<MolecularPairModel> (*make)(LammpsTadah &);
};

/** Every model the pair style can select, in the order it asks them. */
const std::vector<MolecularPairModelEntry> &molecular_pair_models();

/** The model of the first entry that evaluates @p lt, made for it (it
 *  keeps a reference to @p lt): of the entries a ScopedMolecularPairModel
 *  adds, the latest first, then of molecular_pair_models(); nullptr when
 *  none does (a potential of atoms, not of molecules). */
std::unique_ptr<MolecularPairModel> make_molecular_pair_model(LammpsTadah &lt);

/** An entry that make_molecular_pair_model() asks before those of
 *  molecular_pair_models() while this object lives: a model that the
 *  program does not list, such as a test's. */
class ScopedMolecularPairModel {
public:
  explicit ScopedMolecularPairModel(const MolecularPairModelEntry &entry);
  ~ScopedMolecularPairModel();
  ScopedMolecularPairModel(const ScopedMolecularPairModel &) = delete;
  ScopedMolecularPairModel &operator=(const ScopedMolecularPairModel &) = delete;
};

}  // namespace tadah
#endif
