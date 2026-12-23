// SPDX-License-Identifier: LGPL-2.1-or-later
// DescriptorsCalc: the DIMER path (DIMER true <bond length> <bond flag>).
//
// A DIMER model describes a pair of diatomic molecules, stored as four
// atoms: molecule I is atoms 0 and 1, molecule J is atoms 2 and 3. Each
// atom's descriptors are built from its distances to the atoms of the other
// molecule and, when the bond flag is true, to its bonded partner as well.
// The published Tadah!N2 potential is such a model.
//
// The expected descriptors are assembled here from the descriptor objects
// themselves, pair by pair, with the displacement vectors computed from the
// atom positions: the test checks that the DIMER path feeds the real
// geometry to the descriptors, not how the descriptors are defined.
//
// The DIMER path reads four atoms and no other, without periodic images:
// a structure of another number of atoms, a molecule whose bond is not the
// bond length, and a periodic image within the cutoff are refused, with a
// message that names the structure.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/descriptors_calc.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/st_descriptors.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/models/dc_selector.h>

#include <cmath>
#include <string>
#include <utility>
#include <vector>

using namespace tadah::core;
using namespace tadah::mlip;
using tadah::models::DC_Selector;

namespace {

constexpr double kBond = 1.1;
constexpr double kRcut = 6.0;

/* A two-body (D2_Blip) and a many-body (DM_Blip, Lmax 1) descriptor, for
 * the element pairs `pairs2b` and `pairsmb`; DIMER on or off. */
Context descriptor_context(bool dimer, bool bond, const std::string &pairs2b,
                           const std::string &pairsmb) {
  return CoreUserConfigParser().parse(std::vector<std::string>{
      "ATOM N", "BIAS false", "INIT2B true", "INITMB true",
      "TYPE2B D2_Blip 2 2 " + pairs2b, "CGRID2B 2.0 3.5", "SGRID2B 0.8 0.5",
      "TYPEMB DM_Blip 1 2 2 " + pairsmb, "CGRIDMB 1.5 3.0", "SGRIDMB 0.6 0.4",
      "RCTYPE2B Cut_Cos", "RCTYPEMB Cut_Cos",
      "RCUT2B " + std::to_string(kRcut), "RCUTMB " + std::to_string(kRcut),
      std::string("DIMER ") + (dimer ? "true " : "false ") +
          std::to_string(kBond) + (bond ? " true" : " false")});
}

/* Both descriptors for every element pair, as in the published Tadah!N2
 * potential. */
Context dimer_context(bool bond) {
  return descriptor_context(true, bond, "* *", "* *");
}

/* Two N2 molecules whose centres of mass are `d` apart along x. Molecule J
 * is tilted, so that no two displacement vectors are parallel. */
Structure n2_pair(double d) {
  PeriodicTable::initialize();
  Structure st;
  st.cell.load(40.0, 0.0, 0.0, 0.0, 40.0, 0.0, 0.0, 0.0, 40.0);
  const double c = 20.0;
  const double h = 0.5 * kBond;
  const Vec3d u(0.3, 0.1, std::sqrt(1.0 - 0.3 * 0.3 - 0.1 * 0.1));
  const Element N = PeriodicTable::find_by_symbol("N");
  st.add_atom(Atom(N, c, c, c - h, 0, 0, 0));
  st.add_atom(Atom(N, c, c, c + h, 0, 0, 0));
  st.add_atom(Atom(N, c + d - h * u[0], c - h * u[1], c - h * u[2], 0, 0, 0));
  st.add_atom(Atom(N, c + d + h * u[0], c + h * u[1], c + h * u[2], 0, 0, 0));
  return st;
}

/* Atoms whose distances enter the descriptors of atom a. */
std::vector<size_t> partners(size_t a, bool bond) {
  std::vector<size_t> p;
  for (size_t b = 0; b < 4; ++b) {
    if (b == a) continue;
    const bool bonded = (a / 2) == (b / 2);
    if (bonded && !bond) continue;
    p.push_back(b);
  }
  return p;
}

struct DimerDescriptors {
  Context ctx;
  DC_Selector dcs;
  DescriptorsCalc<> dc;

  explicit DimerDescriptors(bool bond)
      : ctx(dimer_context(bond)), dcs(ctx),
        dc(ctx, *dcs.d2b, *dcs.dmb, *dcs.c2b, *dcs.cmb) {}

  StDescriptors calc(Structure st) {
    NNFinder().calc(st, kRcut);
    return dc.calc(st);
  }

  /* Descriptors of atom a, summed pair by pair over its partners. */
  aed_type expected(const Structure &st, size_t a, bool bond, size_t dim) {
    aed_type aed(dim);
    aed.set_zero();
    rho_type rho(dcs.dmb->rhoi_size() + dcs.dmb->rhoip_size());
    rho.set_zero();
    const Vec3d &pa = st.atoms[a].position;
    const int Za = st.atoms[a].Z;
    for (size_t b : partners(a, bond)) {
      const Vec3d &pb = st.atoms[b].position;
      const int Zb = st.atoms[b].Z;
      Vec3d del;
      for (size_t k = 0; k < 3; ++k) del[k] = pa[k] - pb[k];
      const double rsq = del[0] * del[0] + del[1] * del[1] + del[2] * del[2];
      const double r = std::sqrt(rsq);
      dcs.d2b->calc_aed(Za, Zb, r, rsq, aed);
      dcs.dmb->calc_rho(Za, Zb, r, rsq, del, rho);
    }
    dcs.dmb->calc_aed(rho, aed);
    return aed;
  }
};

} // namespace

TEST_CASE("DescriptorsCalc DIMER: each atom's descriptors come from its "
          "distances to its partner atoms",
          "[descriptors_calc][dimer]") {
  for (const bool bond : {true, false}) {
    for (const double d : {3.2, 4.5}) {
      INFO("bond included: " << bond << ", separation: " << d);
      DimerDescriptors dd(bond);
      const Structure st = n2_pair(d);
      const StDescriptors st_d = dd.calc(st);
      REQUIRE(st_d.naed() == 4);
      for (size_t a = 0; a < 4; ++a) {
        INFO("atom " << a);
        const aed_type &got = st_d.get_aed(a);
        const aed_type want = dd.expected(st, a, bond, got.size());
        bool nonzero = false;
        for (size_t k = 0; k < got.size(); ++k) {
          INFO("descriptor " << k);
          CHECK(got(k) == Approx(want(k)).epsilon(1e-12).margin(1e-14));
          nonzero = nonzero || want(k) != 0.0;
        }
        CHECK(nonzero);
      }
    }
  }
}

TEST_CASE("DescriptorsCalc DIMER: the descriptors follow the separation of "
          "the molecules",
          "[descriptors_calc][dimer]") {
  DimerDescriptors dd(true);
  const StDescriptors near = dd.calc(n2_pair(3.2));
  const StDescriptors far = dd.calc(n2_pair(4.5));
  for (size_t a = 0; a < 4; ++a) {
    INFO("atom " << a);
    double diff = 0.0;
    for (size_t k = 0; k < near.dim(); ++k)
      diff += std::fabs(near.get_aed(a)(k) - far.get_aed(a)(k));
    CHECK(diff > 1e-3);
  }
}

TEST_CASE("DescriptorsCalc DIMER: descriptors that name specific element "
          "pairs are refused", "[descriptors_calc][dimer]") {
  /* calc_dimer evaluates every atom as Z = 1, whatever its element. A
   * descriptor declared for specific element pairs (`N N`) applies to no
   * pair of Z = 1 atoms, so every descriptor of every atom was zero and
   * the model predicted from zero descriptors without a word. Every
   * DescriptorsCalc constructor -- the one `tadah train` (Trainer) and
   * `tadah predict` (PredictEngine) use, with the descriptors of a
   * DC_Selector, and the one that builds its own -- refuses it. */
  const std::string msg =
      "DIMER evaluates every atom as Z=1; declare TYPE2B/TYPEMB with * * "
      "element pairs";
  PeriodicTable::initialize();
  for (const auto &pairs : {std::make_pair("N N", "N N"),
                            std::make_pair("N N", "* *"),
                            std::make_pair("* *", "N N"),
                            std::make_pair("* N", "* *"),
                            std::make_pair("* *", "N *")}) {
    INFO("TYPE2B ... " << pairs.first << ", TYPEMB ... " << pairs.second);
    Context ctx = descriptor_context(true, true, pairs.first, pairs.second);
    DC_Selector dcs(ctx);
    CHECK_THROWS_WITH(
        (DescriptorsCalc<>(ctx, *dcs.d2b, *dcs.dmb, *dcs.c2b, *dcs.cmb)),
        Catch::Contains(msg));
    Context own = descriptor_context(true, true, pairs.first, pairs.second);
    CHECK_THROWS_WITH((DescriptorsCalc<tadah::models::D2_Blip,
                                       tadah::models::DM_Blip,
                                       tadah::models::Cut_Cos,
                                       tadah::models::Cut_Cos>(own)),
                      Catch::Contains(msg));
  }

  /* `* *` is accepted, and so are specific pairs without DIMER. */
  for (const bool dimer : {true, false}) {
    INFO("DIMER " << dimer);
    const std::string pairs = dimer ? "* *" : "N N";
    Context ctx = descriptor_context(dimer, true, pairs, pairs);
    DC_Selector dcs(ctx);
    CHECK_NOTHROW(
        DescriptorsCalc<>(ctx, *dcs.d2b, *dcs.dmb, *dcs.c2b, *dcs.cmb));
  }
}

namespace {

/* `molecules` N2 molecules along x, 4 A apart, and `extra` single N atoms
 * after them; a 40 A cell. */
Structure n2_row(size_t molecules, size_t extra, const std::string &label) {
  PeriodicTable::initialize();
  const Element N = PeriodicTable::find_by_symbol("N");
  Structure st;
  st.label = label;
  st.cell.load(40.0, 0.0, 0.0, 0.0, 40.0, 0.0, 0.0, 0.0, 40.0);
  const double h = 0.5 * kBond;
  for (size_t m = 0; m < molecules; ++m) {
    st.add_atom(Atom(N, 10.0 + 4.0 * m, 10.0, 10.0 - h, 0, 0, 0));
    st.add_atom(Atom(N, 10.0 + 4.0 * m, 10.0, 10.0 + h, 0, 0, 0));
  }
  for (size_t e = 0; e < extra; ++e)
    st.add_atom(Atom(N, 10.0 + 4.0 * (molecules + e), 10.0, 10.0, 0, 0, 0));
  return st;
}

/* The refusal of a structure of `n` atoms, named `where`. */
std::string not_described(const std::string &where, size_t n) {
  return where + " has " + std::to_string(n) + (n == 1 ? " atom" : " atoms") +
         ", which a DIMER potential does not describe. Outside LAMMPS it "
         "describes two diatomic molecules, four atoms: atoms 1 and 2, then "
         "atoms 3 and 4. In LAMMPS, pair_style tadah evaluates systems of "
         "more molecules.";
}

} // namespace

TEST_CASE("DescriptorsCalc DIMER: a structure that does not hold four atoms "
          "is refused", "[descriptors_calc][dimer]") {
  /* calc_dimer reads atoms 1 to 4 and no other. Given one, two or three
   * atoms it read past them (a segmentation fault with the published
   * Tadah!N2 and one molecule); given six or eight it returned the
   * descriptors of the first four, so the energy of a structure of three
   * or four molecules was that of its first two, without a word. */
  DimerDescriptors dd(true);
  const std::vector<std::pair<size_t, size_t>> shapes = {
      {0, 1}, {1, 0}, {1, 1}, {2, 1}, {3, 0}, {4, 0}};
  for (const auto &shape : shapes) {
    const size_t n = 2 * shape.first + shape.second;
    INFO(n << " atoms");
    CHECK_THROWS_WITH(dd.calc(n2_row(shape.first, shape.second, "row")),
                      Catch::Equals(not_described("structure 'row'", n)));
    CHECK_THROWS_WITH(dd.calc(n2_row(shape.first, shape.second, "")),
                      Catch::Equals(not_described("a structure", n)));
  }
  CHECK_THROWS_AS(dd.calc(n2_row(3, 0, "row")), std::runtime_error);
  CHECK_NOTHROW(dd.calc(n2_row(2, 0, "row")));

  /* A dataset: the first such structure is named by its number and label,
   * whatever the thread order. */
  StructureDB stdb;
  for (const size_t molecules : std::vector<size_t>{2, 2, 3, 1}) {
    Structure st = n2_row(molecules, 0, "row" + std::to_string(molecules));
    NNFinder().calc(st, kRcut);
    stdb.add(st);
  }
  CHECK_THROWS_WITH(dd.dc.calc(stdb),
                    Catch::Equals(not_described("structure 3 ('row3')", 6)));
  stdb.structures.resize(2);
  CHECK_NOTHROW(dd.dc.calc(stdb));

  /* Without DIMER the same structures are evaluated as any other. */
  Context ctx = descriptor_context(false, true, "* *", "* *");
  DC_Selector dcs(ctx);
  DescriptorsCalc<> dc(ctx, *dcs.d2b, *dcs.dmb, *dcs.c2b, *dcs.cmb);
  Structure st = n2_row(3, 0, "row");
  NNFinder().calc(st, kRcut);
  CHECK(dc.calc(st).naed() == 6);
}

namespace {

/* Molecule 1 (bond b1) centred at (10, 10, 10) along z; molecule 2 (bond
 * b2) centred `sep` A further along x, along z; a cubic cell of edge `a`
 * (a thin one along z when `az` > 0). */
Structure n2_cell(double sep, double a, double b1 = kBond, double b2 = kBond,
                  double az = 0.0) {
  PeriodicTable::initialize();
  const Element N = PeriodicTable::find_by_symbol("N");
  Structure st;
  st.label = "pair";
  st.cell.load(a, 0.0, 0.0, 0.0, a, 0.0, 0.0, 0.0, az > 0.0 ? az : a);
  st.add_atom(Atom(N, 10.0, 10.0, 10.0 - 0.5 * b1, 0, 0, 0));
  st.add_atom(Atom(N, 10.0, 10.0, 10.0 + 0.5 * b1, 0, 0, 0));
  st.add_atom(Atom(N, 10.0 + sep, 10.0, 10.0 - 0.5 * b2, 0, 0, 0));
  st.add_atom(Atom(N, 10.0 + sep, 10.0, 10.0 + 0.5 * b2, 0, 0, 0));
  return st;
}

/* The refusal of a bond of `r` A between atoms `first` and `first` + 1 of
 * the structure named `where`, for the bond length kBond. */
std::string bond_refusal(const std::string &where, int first,
                         const std::string &r) {
  return "In " + where + ", atoms " + std::to_string(first) + " and " +
         std::to_string(first + 1) + " are " + r +
         " A apart: a DIMER potential describes molecules whose bond is "
         "within 0.1 A of its bond length, 1.1 A. Outside LAMMPS it "
         "describes two such molecules, four atoms: atoms 1 and 2, then "
         "atoms 3 and 4.";
}

/* The refusal of an image `r` A from the centre of molecule `from`, the
 * image of molecule `to`, in the structure named `where`; the centre
 * cutoff is kRcut - kBond = 4.9 A, and a cell more than 9.8 A wide in
 * every direction has no such image. */
std::string image_refusal(const std::string &where, int from, int to,
                          const std::string &r) {
  const auto name = [](int m) {
    return m == 1 ? std::string("molecule 1 (atoms 1 and 2)")
                  : std::string("molecule 2 (atoms 3 and 4)");
  };
  return "In " + where + ", the centre of " + name(from) + " is " + r +
         " A from that of " +
         (from == to ? std::string("its own periodic image")
                     : "a periodic image of " + name(to)) +
         ", within the cutoff less the bond length, 4.9 A. Outside LAMMPS a "
         "DIMER potential describes one pair of molecules, with no periodic "
         "image within that distance: a cell more than twice that distance "
         "wide in every direction, 9.8 A, has none. In LAMMPS, pair_style "
         "tadah evaluates periodic systems of molecules.";
}

/* The refusal of an image of molecule 2 `r` A from the centre of molecule
 * 1 when the molecules are stored `stored` A apart, beyond the centre
 * cutoff of 4.9 A: no cell helps, the molecules are to be stored as the
 * pair that interacts. */
std::string stored_far_refusal(const std::string &where, const std::string &r,
                               const std::string &stored) {
  return "In " + where + ", the centre of molecule 1 (atoms 1 and 2) is " +
         r + " A from that of a periodic image of molecule 2 (atoms 3 and "
         "4), within the cutoff less the bond length, 4.9 A, while the two "
         "molecules as stored are " + stored + " A apart. Outside LAMMPS a "
         "DIMER potential describes one pair of molecules as stored, with no "
         "periodic image within that distance: the two molecules are to be "
         "stored as the pair that interacts, at their nearest images. In "
         "LAMMPS, pair_style tadah evaluates periodic systems of molecules.";
}

/* The refusal of an image of molecule 1 itself `r` A from its centre when
 * the molecules are stored `stored` A apart, beyond the centre cutoff of
 * 4.9 A: a cell more than 9.8 A wide has no such image only with the
 * molecules stored at their nearest images. */
std::string own_image_stored_far_refusal(const std::string &where,
                                         const std::string &r,
                                         const std::string &stored) {
  return "In " + where + ", the centre of molecule 1 (atoms 1 and 2) is " +
         r + " A from that of its own periodic image, within the cutoff "
         "less the bond length, 4.9 A, while the two molecules as stored are " +
         stored + " A apart. Outside LAMMPS a DIMER potential describes one "
         "pair of molecules, with no periodic image within that distance: a "
         "cell more than twice that distance wide in every direction, 9.8 A, "
         "has none when the two molecules are stored at their nearest images. "
         "In LAMMPS, pair_style tadah evaluates periodic systems of molecules.";
}

} // namespace

TEST_CASE("DescriptorsCalc DIMER: a molecule whose bond is not the bond "
          "length is refused", "[descriptors_calc][dimer]") {
  /* calc_dimer took atoms 1 and 2, then 3 and 4, as molecules whatever
   * their distance, and gave any four atoms an energy. pair_style tadah
   * refuses a bond more than 0.1 A from the bond length of the DIMER key;
   * so do tadah train and tadah predict. */
  DimerDescriptors dd(true);
  CHECK_THROWS_WITH(dd.calc(n2_cell(3.5, 40.0, 1.3)),
                    Catch::Equals(bond_refusal("structure 'pair'", 1, "1.3")));
  CHECK_THROWS_WITH(dd.calc(n2_cell(3.5, 40.0, kBond, 0.9)),
                    Catch::Equals(bond_refusal("structure 'pair'", 3, "0.9")));
  // Four atoms in a row along z, 1.1 A apart, the outer two stored
  // first: atoms 1 and 2 are 3.3 A apart, not a molecule.
  CHECK_THROWS_WITH(dd.calc(n2_cell(0.0, 40.0, 3.3)),
                    Catch::Equals(bond_refusal("structure 'pair'", 1, "3.3")));
  Structure unnamed = n2_cell(3.5, 40.0, 1.25);
  unnamed.label.clear();
  CHECK_THROWS_WITH(dd.calc(unnamed),
                    Catch::Equals(bond_refusal("a structure", 1, "1.25")));
  // Within 0.1 A of the bond length on either side: evaluated.
  CHECK_NOTHROW(dd.calc(n2_cell(3.5, 40.0, kBond + 0.09, kBond - 0.09)));

  /* A dataset: the structure is named by its number and label. */
  StructureDB stdb;
  for (const double b : {kBond, kBond, 1.5}) {
    Structure st = n2_cell(3.5, 40.0, kBond, b);
    NNFinder().calc(st, kRcut);
    stdb.add(st);
  }
  CHECK_THROWS_WITH(dd.dc.calc(stdb),
                    Catch::Equals(bond_refusal("structure 3 ('pair')", 3, "1.5")));
}

TEST_CASE("DescriptorsCalc DIMER: a periodic image within the cutoff is "
          "refused", "[descriptors_calc][dimer]") {
  /* calc_dimer evaluates the two molecules as stored, without periodic
   * images. pair_style tadah evaluates every pair of molecules whose
   * centres are within the cutoff less the bond length (here 6 - 1.1 =
   * 4.9 A), images included, so in a small cell it gives another energy:
   * calc_dimer's number was that of an isolated pair, without a word. */
  DimerDescriptors dd(true);
  // An image of molecule 2 at 8 - 3.2 = 4.8 A from molecule 1.
  CHECK_THROWS_WITH(dd.calc(n2_cell(3.2, 8.0)),
                    Catch::Equals(image_refusal("structure 'pair'", 1, 2, "4.8")));
  // Molecule 2 stored 36 A away (beyond the cutoff), its image 4 A away:
  // refused in a 40 A cell, wider than 9.8 A, so the message asks for the
  // molecules to be stored as the interacting pair, not for a wider cell.
  CHECK_THROWS_WITH(dd.calc(n2_cell(36.0, 40.0)),
                    Catch::Equals(stored_far_refusal("structure 'pair'", "4", "36")));
  // The same pair in a cell 3 A thick along z: each molecule's own image
  // (3 A) is nearer than that of molecule 2 (4 A). A wider cell holds no
  // image within the cutoff only with the molecules stored at their
  // nearest images: n2_cell(36.0, 40.0) above is such a cell.
  CHECK_THROWS_WITH(dd.calc(n2_cell(36.0, 40.0, kBond, kBond, 3.0)),
                    Catch::Equals(own_image_stored_far_refusal(
                        "structure 'pair'", "3", "36")));
  // A cell 4.5 A thick along z: each molecule meets its own image.
  CHECK_THROWS_WITH(dd.calc(n2_cell(3.2, 40.0, kBond, kBond, 4.5)),
                    Catch::Equals(image_refusal("structure 'pair'", 1, 1, "4.5")));
  // The nearest image is named: in a cell 4.6 A thick along z, the image
  // of molecule 1 (4.6 A) is closer than that of molecule 2 (4.8 A).
  CHECK_THROWS_WITH(dd.calc(n2_cell(3.2, 8.0, kBond, kBond, 4.6)),
                    Catch::Equals(image_refusal("structure 'pair'", 1, 1, "4.6")));

  // Every image beyond 4.9 A: evaluated, also in a cell smaller than
  // twice the cutoff, and with molecule 2 stored beyond the cutoff.
  CHECK_NOTHROW(dd.calc(n2_cell(3.2, 8.2)));
  CHECK_NOTHROW(dd.calc(n2_cell(3.2, 40.0, kBond, kBond, 5.0)));
  CHECK_NOTHROW(dd.calc(n2_cell(30.0, 40.0)));
  // Images within RCUTMAX but beyond the centre cutoff: evaluated.
  CHECK_NOTHROW(dd.calc(n2_cell(3.0, 8.0)));

  /* A dataset: the structure is named by its number and label. */
  StructureDB stdb;
  for (const double a : {40.0, 8.0}) {
    Structure st = n2_cell(3.2, a);
    NNFinder().calc(st, kRcut);
    stdb.add(st);
  }
  CHECK_THROWS_WITH(dd.dc.calc(stdb),
                    Catch::Equals(image_refusal("structure 2 ('pair')", 1, 2, "4.8")));
}
