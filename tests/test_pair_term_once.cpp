// SPDX-License-Identifier: LGPL-2.1-or-later
// test_pair_term_once.cpp
//
// The two-body block of the analytic many-body kernel of pair_style tadah
// (a linear model with a many-body descriptor: compute_2b_mb_half). For two
// atoms of one species the pair term of the two-body descriptor is the same
// for both atoms, and the kernel evaluates it once and adds it to both; a
// pair of two species, and a pair with a ghost atom under newton off (the
// term is added to the local atom only), keep one evaluation per atom.
//
// Every case runs `run 0` in an in-process LAMMPS (LammpsRunner) on 54
// atoms of bcc Ta at 3.30 A (3x3x3 cells), every atom moved by up to
// 0.05 A (displace_atoms, a fixed seed); with two LAMMPS types, the atoms
// of even ID are type 2.
//
// The potentials (each written to a file by the case):
//   A   the key lines of an earlier Quick Start potential (kPotA): D2_Blip +
//       DM_mBlipEnv, one species;
//   C   the weights of A with ATOM Ta Nb, both descriptors for every element
//       pair and WATOM 0.309 (Ta), 0.25 (Nb);
//   CB  C with BIAS true: an intercept column for each species;
//   J   C with the two-body block a D2_mJoin of two D2_Blip lines with their
//       own cutoffs (5.3 A and 4.2 A), two more weights for the second.
//
// It needs pair_style tadah, so a build without TADAH_ENABLE_SOLVERS skips it.

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/core/periodic_table.h>
#include <tadah/models/descriptors/d2/d2_blip.h>
#include <tadah/solvers/runners.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <atom.h>
#include <compute.h>
#include <domain.h>
#include <force.h>
#include <input.h>
#include <modify.h>
#include <pair_tadah.h>
#endif

#include <cmath>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <unistd.h>

#ifdef TADAH_ENABLE_SOLVERS
namespace {

using LMPPtr = LammpsRunner::LMPPtr;

/* A: the key lines of the Quick Start potential of an earlier release
 * (docs/source/quickstart/pot.tadah before its refit with forms smooth to
 * the third derivative), a D2_Blip pair term and a DM_mBlipEnv embedding,
 * which pair_style tadah evaluates in the analytic many-body kernel. */
const char* const kPotA =
    "POTENTIAL_FORMAT 1\n"
    "ATOM              Ta\n"
    "BIAS              false\n"
    "CEMBFUNC          0.5   0.75   1   1.25   1.5\n"
    "CGRID2B           1   2.43333333333333357   3.8666666666666667   "
    "5.29999999999999982\n"
    "CGRIDMB           2.87999999999999989\n"
    "DIMER             false   0   false\n"
    "INIT2B            true\n"
    "INITMB            true\n"
    "LSCALE            1\n"
    "MODEL             M_KRR   Kern_Linear\n"
    "NORM              false\n"
    "RCTYPE2B          Cut_Cos\n"
    "RCTYPEMB          Cut_Cos\n"
    "RCUT2B            5.29999999999999982\n"
    "RCUTENV           0.599999999999999978\n"
    "RCUTMB            5\n"
    "SEMBFUNC          2   2   2   2   2\n"
    "SGRID2B           0.100000000000000033   0.21544346900318842   "
    "0.464158883361277919   0.999999999999999889\n"
    "SGRIDMB           8\n"
    "TYPE2B            D2_Blip   4   4   Ta   Ta\n"
    "TYPEMB            DM_mBlipEnv   0   1   1   5   5   Ta   Ta\n"
    "WATOM             0.308999999999999997\n"
    "WEIGHTS           128.441605991076017   -118.600493614759188   "
    "-11.0582909459722956   -17.9987811128053998   -6.3038533235616665   "
    "4.39701415657593486   -8.74520841312229891   4.7126505333007529   "
    "-6.61135576033234429\n";

/* The key lines of C after its ATOM and BIAS lines and before WEIGHTS. */
const char* const kTaNbKeys =
    "CEMBFUNC          0.5   0.75   1   1.25   1.5\n"
    "CGRIDMB           2.87999999999999989\n"
    "DIMER             false   0   false\n"
    "INIT2B            true\n"
    "INITMB            true\n"
    "MODEL             M_KRR   Kern_Linear\n"
    "NORM              false\n"
    "RCTYPEMB          Cut_Cos\n"
    "RCUTENV           0.599999999999999978\n"
    "RCUTMB            5\n"
    "SEMBFUNC          2   2   2   2   2\n"
    "SGRIDMB           8\n"
    "TYPEMB            DM_mBlipEnv   0   1   1   5   5   *   *\n"
    "WATOM             0.309   0.25\n";

/* The two-body lines of C, CB: D2_Blip with four functions. */
const char* const kBlipLines =
    "CGRID2B           1   2.43333333333333357   3.8666666666666667   "
    "5.29999999999999982\n"
    "RCTYPE2B          Cut_Cos\n"
    "RCUT2B            5.29999999999999982\n"
    "SGRID2B           0.100000000000000033   0.21544346900318842   "
    "0.464158883361277919   0.999999999999999889\n"
    "TYPE2B            D2_Blip   4   4   *   *\n";

/* The weights of C after any intercept weights. */
const char* const kTaNbWeights =
    "133.357774127816555   -123.755171524655708   "
    "-10.4804763244958963   -18.0240635733812411   -6.3685917658913116   "
    "4.13446130558423164   -8.25236089850869803   3.95181987589451467   "
    "-6.04877887227442557";

std::string pot_c() {
  return std::string("POTENTIAL_FORMAT 1\nATOM              Ta   Nb\n"
                     "BIAS              false\n") +
         kTaNbKeys + kBlipLines + "WEIGHTS           " + kTaNbWeights + "\n";
}

std::string pot_cb() {
  return std::string("POTENTIAL_FORMAT 1\nATOM              Ta   Nb\n"
                     "BIAS              true\n") +
         kTaNbKeys + kBlipLines + "WEIGHTS           -1.5   -2.25   " +
         kTaNbWeights + "\n";
}

std::string pot_j() {
  return std::string("POTENTIAL_FORMAT 1\nATOM              Ta   Nb\n"
                     "BIAS              false\n") +
         kTaNbKeys +
         "CGRID2B           1   2.43333333333333357   3.8666666666666667   "
         "5.29999999999999982   2.5   3.5\n"
         "RCTYPE2B          Cut_Cos   Cut_Cos\n"
         "RCUT2B            5.29999999999999982   4.2\n"
         "SGRID2B           0.100000000000000033   0.21544346900318842   "
         "0.464158883361277919   0.999999999999999889   1.5   2\n"
         "TYPE2B            D2_mJoin\n"
         "TYPE2B            D2_Blip   4   4   *   *\n"
         "TYPE2B            D2_Blip   2   2   *   *\n"
         "WEIGHTS           133.357774127816555   -123.755171524655708   "
         "-10.4804763244958963   -18.0240635733812411   0.75   -0.5   "
         "-6.3685917658913116   4.13446130558423164   -8.25236089850869803   "
         "3.95181987589451467   -6.04877887227442557\n";
}

/* A potential file written for the test case, removed however it ends. */
struct PotFile {
  std::string path;
  PotFile(const std::string& tag, const std::string& text)
      : path("pair_term_once_" + std::to_string(::getpid()) + "_" + tag +
             ".tadah") {
    std::ofstream(path) << text;
  }
  ~PotFile() { std::remove(path.c_str()); }
  PotFile(const PotFile&) = delete;
  PotFile& operator=(const PotFile&) = delete;
};

/* Executes one LAMMPS command, which must run. */
void ok(const LMPPtr& lmp, const std::string& line) {
  std::string what;
  try {
    lmp->input->one(line);
  } catch (const std::exception& e) {
    what = e.what();
  }
  INFO("LAMMPS: '" << line << "'");
  REQUIRE(what == "");
}

/* An instance with the cell of 54 atoms, @p ntypes LAMMPS types, newton
 * @p newton and `pair_coeff * * <pot> <species>`. */
LMPPtr make_cell(const std::string& pot, const std::string& species,
                 int ntypes, bool newton) {
  LMPPtr lmp = LammpsRunner().create_instance(
      {"lmp", "-log", "none", "-screen", "none"});
  REQUIRE(lmp != nullptr);
  for (const std::string& line :
       {std::string(newton ? "newton on" : "newton off"),
        std::string("units metal"), std::string("atom_style atomic"),
        std::string("atom_modify map array sort 0 0.0"),
        std::string("boundary p p p"), std::string("lattice bcc 3.30"),
        std::string("region box block 0 3 0 3 0 3"),
        "create_box " + std::to_string(ntypes) + " box",
        std::string("create_atoms 1 box"),
        std::string("displace_atoms all random 0.05 0.05 0.05 4711 units box"),
        std::string("mass * 180.94788")})
    ok(lmp, line);
  if (ntypes == 2) {
    ok(lmp, "group even id 2:54:2");
    ok(lmp, "set group even type 2");
    ok(lmp, "mass 2 92.90637");
  }
  ok(lmp, "neighbor 1.0 bin");
  ok(lmp, "pair_style tadah");
  ok(lmp, "pair_coeff * * " + pot + " " + species);
  return lmp;
}

tadah::LammpsTadah* potential_of(const LMPPtr& lmp) {
  auto* pt = dynamic_cast<LAMMPS_NS::PairTadah*>(lmp->force->pair);
  REQUIRE(pt != nullptr);
  tadah::LammpsTadah* lt = pt->lammps_tadah();
  REQUIRE(lt != nullptr);
  // The analytic many-body kernel runs: a linear model, a many-body
  // descriptor, no collapsed tables.
  REQUIRE(lt->linear);
  REQUIRE(lt->initmb);
  REQUIRE_FALSE(lt->eam_fast);
  REQUIRE_FALSE(lt->dimer);
  return lt;
}

/* D2_Blip that counts its pair-term evaluations (calc_aed), for pairs of
 * one species and of two. */
class CountingBlip : public tadah::models::D2_Blip {
 public:
  using tadah::models::D2_Blip::D2_Blip;
  mutable long same = 0;
  mutable long mixed = 0;
  void calc_aed(const int Zi, const int Zj, const double rij,
                const double rij_sq, tadah::core::aed_type& aed,
                const double scale = 1) const override {
    ++(Zi == Zj ? same : mixed);
    tadah::models::D2_Blip::calc_aed(Zi, Zj, rij, rij_sq, aed, scale);
  }
};

/* Puts a CountingBlip, built from the potential's keys, in place of the
 * potential's two-body descriptor; the descriptor is put back however the
 * case ends. */
struct CountingSwap {
  tadah::LammpsTadah* lt;
  tadah::models::D2_Base* saved;
  std::unique_ptr<CountingBlip> counting;
  explicit CountingSwap(tadah::LammpsTadah* lt_)
      : lt(lt_), saved(lt_->S.d2b),
        counting(std::make_unique<CountingBlip>(lt_->c)) {
    counting->set_fidx(saved->get_fidx());
    lt->S.d2b = counting.get();
  }
  ~CountingSwap() { lt->S.d2b = saved; }
  CountingSwap(const CountingSwap&) = delete;
  CountingSwap& operator=(const CountingSwap&) = delete;
};

/* The pairs of atoms closer than @p rcut, counted from the positions: of
 * one species and of two, each split into the pairs of two atoms in the
 * cell (no periodic image between them: the neighbour list holds them as
 * two local atoms) and the pairs of an atom and a periodic image of
 * another (a local and a ghost atom). */
struct PairCounts {
  long same_local = 0, same_image = 0, mixed_local = 0, mixed_image = 0;
};

PairCounts count_pairs(const LMPPtr& lmp, const std::vector<int>& Z,
                       double rcut) {
  const auto* atom = lmp->atom;
  const auto* domain = lmp->domain;
  const double L[3] = {domain->xprd, domain->yprd, domain->zprd};
  REQUIRE(rcut < L[0]);
  REQUIRE(rcut < L[1]);
  REQUIRE(rcut < L[2]);
  PairCounts c;
  const int n = atom->nlocal;
  for (int i = 0; i < n; ++i)
    for (int j = i + 1; j < n; ++j) {
      const bool same = Z[atom->type[i] - 1] == Z[atom->type[j] - 1];
      for (int a = -1; a <= 1; ++a)
        for (int b = -1; b <= 1; ++b)
          for (int d = -1; d <= 1; ++d) {
            const double dx = atom->x[i][0] - atom->x[j][0] + a * L[0];
            const double dy = atom->x[i][1] - atom->x[j][1] + b * L[1];
            const double dz = atom->x[i][2] - atom->x[j][2] + d * L[2];
            if (dx * dx + dy * dy + dz * dz >= rcut * rcut) continue;
            const bool local = a == 0 && b == 0 && d == 0;
            ++(same ? (local ? c.same_local : c.same_image)
                    : (local ? c.mixed_local : c.mixed_image));
          }
    }
  return c;
}

/* The weight of entry @p k of a checksum: 1 to 2, irregular in k. */
double weight(long k) {
  return 1.0 + static_cast<double>((k * 37) % 101) / 101.0;
}

/* One quantity of a run as a weighted sum over atoms (by atom ID) and
 * components, and the weighted sum of the absolute values (its scale). */
struct Sum {
  double value = 0.0;
  double scale = 0.0;
  void add(long k, double x) {
    value += weight(k) * x;
    scale += weight(k) * std::fabs(x);
  }
};

/* The results of one `run 0`: the energy, the per-atom energies, the
 * forces, the per-atom virials, the descriptors of the atoms (the kernel's
 * aeds) and, under the adjoint capture, its snapshot. */
struct Sums {
  Sum pe, e, f, v, aed, snap;
};

std::string num(double v) {
  std::ostringstream o;
  o << std::setprecision(17) << v;
  return o.str();
}

/* `run 0` of the cell with the potential and its per-atom energies and
 * virials (compute pe/atom, compute stress/atom), the adjoint capture on
 * when @p adjoint (box_dofs 6). */
Sums run_case(const std::string& pot, const std::string& species,
              int ntypes, bool newton, bool adjoint) {
  LMPPtr lmp = make_cell(pot, species, ntypes, newton);
  tadah::LammpsTadah* lt = potential_of(lmp);
  if (adjoint) {
    lt->adjoint_snapshot.box_dofs = 6;
    lt->capture_adjoint_state = true;
  }
  const std::string dump =
      "pair_term_once_" + std::to_string(::getpid()) + ".dump";
  struct Remove {
    std::string p;
    ~Remove() { std::remove(p.c_str()); }
  } remove{dump};
  ok(lmp, "compute pea all pe/atom pair");
  ok(lmp, "compute sa all stress/atom NULL virial");
  ok(lmp, "dump d all custom 1 " + dump + " id c_pea c_sa[*]");
  ok(lmp, "run 0 post no");

  const auto* atom = lmp->atom;
  const auto* pea = lmp->modify->get_compute_by_id("pea");
  const auto* sa = lmp->modify->get_compute_by_id("sa");
  REQUIRE(pea != nullptr);
  REQUIRE(sa != nullptr);
  REQUIRE(atom->nlocal == 54);
  const long D = static_cast<long>(lt->S.descriptor_size());
  Sums s;
  s.pe.add(0, lmp->force->pair->eng_vdwl);
  for (int i = 0; i < atom->nlocal; ++i) {
    const long t = atom->tag[i];
    s.e.add(t, pea->vector_atom[i]);
    for (int k = 0; k < 3; ++k) s.f.add(3 * t + k, atom->f[i][k]);
    for (int k = 0; k < 6; ++k) s.v.add(6 * t + k, sa->array_atom[i][k]);
    for (long c = 0; c < D; ++c)
      s.aed.add(D * t + c, lt->aeds(static_cast<std::size_t>(c), i));
    if (adjoint)
      for (int k = 0; k < 3; ++k) {
        const double* row = lt->adjoint_snapshot.row_ptr(
            static_cast<std::size_t>(i), static_cast<std::size_t>(k));
        for (long c = 0; c < D; ++c) s.snap.add((3 * t + k) * D + c, row[c]);
      }
  }
  if (adjoint) {
    REQUIRE(lt->adjoint_snapshot.valid);
    for (int a = 0; a < 6; ++a) {
      const double* row =
          lt->adjoint_snapshot.box_row_ptr(static_cast<std::size_t>(a));
      for (long c = 0; c < D; ++c) s.snap.add(a * D + c, row[c]);
    }
  }
  return s;
}

/* The weighted sums of `run_case` for the kernel that evaluated each pair
 * term once for each atom (before the pair term of one species was
 * evaluated once). The same sums with newton on and off, whose kernels add
 * the terms in other orders, differ by less than 1e-15 of their scale. The
 * snapshot's are those of this kernel, which test_pair_capture_derivatives.cpp
 * compares with central differences. */
struct Reference {
  const char* name;
  double pe, e, f, v, aed, snap;
};

const Reference kReference[] = {
    {"A newton on",
     -437.0439670108309, -655.66802598089839,
     -0.095340122954865103, 49092785.111751378,
     434.6795546241982, 0},
    {"A newton off",
     -437.04396701083118, -655.66802598089896,
     -0.095340122954937268, 49092785.111751199,
     434.67955462419826, 0},
    {"A newton on adjoint",
     -437.0439670108309, -655.66802598089839,
     -0.095340122954865103, 49092785.111751378,
     434.6795546241982, 497.4941207680852},
    {"A newton off adjoint",
     -437.04396701083118, -655.66802598089896,
     -0.095340122954937268, 49092785.111751199,
     434.67955462419826, 497.4941207680852},
    {"C newton on",
     -424.19382315747197, -636.31786058254465,
     -0.098143502625836543, 45811235.600647792,
     415.84910802441755, 0},
    {"C newton off",
     -424.19382315747254, -636.31786058254534,
     -0.098143502625869572, 45811235.600648031,
     415.84910802441755, 0},
    {"CB newton on",
     -525.44382315747202, -788.54558335482216,
     -0.098143502625847368, 45811235.600647837,
     496.14012768723234, 0},
    {"CB newton off",
     -525.44382315747237, -788.5455833548225,
     -0.098143502625865131, 45811235.600648105,
     496.14012768723211, 0},
    {"J newton on",
     -419.19963727316184, -628.82063163118437,
     -0.10641289875726073, -183415236.79705548,
     438.47592534740272, 0},
    {"J newton off",
     -419.1996372731623, -628.82063163118471,
     -0.10641289875733068, -183415236.79705542,
     438.47592534740261, 0},
};

const Reference& reference(const std::string& name) {
  for (const auto& r : kReference)
    if (name == r.name) return r;
  FAIL("no reference for " << name);
  return kReference[0];
}

/* @p got equals @p want to 1e-14 of the quantity's scale. */
bool same(const Sum& got, double want) {
  return std::fabs(got.value - want) <= 1e-14 * got.scale;
}

void check_case(const std::string& name, const std::string& pot,
                const std::string& species, int ntypes, bool newton,
                bool adjoint) {
  const Sums s = run_case(pot, species, ntypes, newton, adjoint);
  const Reference& r = reference(name);
  INFO(name << ": {\"" << name << "\", " << num(s.pe.value) << ", "
            << num(s.e.value) << ", " << num(s.f.value) << ", "
            << num(s.v.value) << ", " << num(s.aed.value) << ", "
            << num(s.snap.value) << "}");
  CHECK(same(s.pe, r.pe));
  CHECK(same(s.e, r.e));
  CHECK(same(s.f, r.f));
  CHECK(same(s.v, r.v));
  CHECK(same(s.aed, r.aed));
  if (adjoint) CHECK(same(s.snap, r.snap));
}

}  // namespace
#endif

/* Pins: in one force call, the kernel evaluates the pair term of each pair
 * of two atoms of one species once, and that of each pair of two species
 * twice, once for each atom; with newton off a pair of an atom and a ghost
 * atom is held twice by the neighbour list, once by each of its atoms, and
 * evaluated once each time. The counts, from the positions, for A (one
 * species) and C (two), newton on and off.
 * Before the fix: the kernel evaluated every pair term twice, the pairs of
 * one species too: A, newton on, 1404 evaluations for its 702 pairs; C,
 * newton on, 972 for its 486 pairs of one species. */
TEST_CASE("pair_style tadah: the many-body kernel evaluates a pair term of "
          "one species once",
          "[pair_style][lammps][speed]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  tadah::core::PeriodicTable::initialize();
  const PotFile a("a", kPotA);
  const PotFile c("c", pot_c());
  struct Case {
    std::string pot, species;
    int ntypes;
  };
  for (const Case& k : {Case{a.path, "Ta", 1},
                        Case{c.path, "Ta Nb", 2}})
    for (bool newton : {true, false}) {
      LMPPtr lmp = make_cell(k.pot, k.species, k.ntypes, newton);
      tadah::LammpsTadah* lt = potential_of(lmp);
      REQUIRE(lt->S.d2b->label() == "D2_Blip");
      CountingSwap swap(lt);
      REQUIRE(swap.counting->size() == swap.saved->size());
      REQUIRE(swap.counting->get_rcut() == swap.saved->get_rcut());
      ok(lmp, "run 0 post no");
      const PairCounts p = count_pairs(lmp, lt->Z, swap.saved->get_rcut());
      INFO(k.species << ", newton " << (newton ? "on" : "off")
           << ": pairs of one species " << p.same_local << " in the cell + "
           << p.same_image << " with an image, of two species "
           << p.mixed_local << " + " << p.mixed_image
           << "; evaluations: one species " << swap.counting->same
           << ", two species " << swap.counting->mixed);
      REQUIRE(p.same_local + p.same_image > 0);
      if (k.ntypes == 2) REQUIRE(p.mixed_local + p.mixed_image > 0);
      if (newton)
        CHECK(swap.counting->same == p.same_local + p.same_image);
      else
        CHECK(swap.counting->same == p.same_local + 2 * p.same_image);
      CHECK(swap.counting->mixed == 2 * (p.mixed_local + p.mixed_image));
    }
#endif
}

/* Pins: the energy, the per-atom energies, the forces, the per-atom virials
 * and the descriptors of the atoms (the kernel's aeds), as weighted sums
 * over atoms and components, equal those of the kernel that evaluated each
 * pair term once for each atom (kReference), to 1e-14 of the weighted sum
 * of their absolute values: A, C, CB (BIAS) and J (D2_mJoin), newton on and
 * off, and A under the adjoint capture (box_dofs 6), its snapshot too.
 * Before the fix: passes as well (a pin: the pair term evaluated once gives
 * the results of the two evaluations). */
TEST_CASE("pair_style tadah: the many-body kernel with a pair term evaluated "
          "once gives the same results",
          "[pair_style][lammps][speed]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  tadah::core::PeriodicTable::initialize();
  const PotFile a("a", kPotA);
  const PotFile c("c", pot_c());
  const PotFile cb("cb", pot_cb());
  const PotFile j("j", pot_j());
  for (bool newton : {true, false}) {
    const std::string nw = newton ? " newton on" : " newton off";
    check_case("A" + nw, a.path, "Ta", 1, newton, false);
    check_case("A" + nw + " adjoint", a.path, "Ta", 1, newton, true);
    check_case("C" + nw, c.path, "Ta Nb", 2, newton, false);
    check_case("CB" + nw, cb.path, "Ta Nb", 2, newton, false);
    check_case("J" + nw, j.path, "Ta Nb", 2, newton, false);
  }
#endif
}
