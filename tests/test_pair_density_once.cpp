// SPDX-License-Identifier: LGPL-2.1-or-later
// test_pair_density_once.cpp
//
// The density loop of the analytic many-body kernel of pair_style tadah (a
// linear model with a many-body descriptor: compute_2b_mb_half). For two
// atoms of one species the density the pair adds to atom j is the one it
// adds to atom i (a radial density), or that one with the sign (-1)^L of
// each angular order L (powers of the components of r_ij): the kernel
// evaluates it once, with the descriptor's calc_rho_pair, and adds it to
// both. A pair of two species, and a pair with a ghost atom under newton off
// (the density is added to the local atom only), keep one evaluation per
// atom (calc_rho).
//
// Every case runs `run 0` in an in-process LAMMPS (LammpsRunner) on 54
// atoms of bcc Ta at 3.30 A (3x3x3 cells), every atom moved by up to
// 0.05 A (displace_atoms, a fixed seed); with two LAMMPS types, the atoms
// of even ID are type 2 (Nb).
//
// The potentials, each written to a file by the case, with the two-body
// block D2_Blip (four functions, 5.3 A) and, with two species, BIAS true
// (an intercept column for each species):
//   MBE   DM_mBlipEnv with L up to 2 (5 A);
//   PS    DM_PS_SQ with L up to 2 and two grid points (5 A);
//   EMB   DM_Embed, a component block (5 A), EAMFAST false (with one
//         species the potential would run from collapse tables);
//   JOIN  DM_mJoin of DM_mBlipEnv (5 A) and DM_PS_SQ (4.5 A).
// Their weights are fixed values of no fit: the cases compare two
// evaluations of one potential.
//
// It needs pair_style tadah, so a build without TADAH_ENABLE_SOLVERS skips it.

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/dm/dm_all.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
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

#include <algorithm>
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
using tadah::core::Context;
using tadah::core::rho_type;
using tadah::core::Vec3d;
using tadah::models::DM_Base;
using DM_mBlipEnv =
    tadah::models::DM_mEAD<tadah::models::F_mEnv<tadah::models::Cut_SinInv>>;
using DM_PS_SQ = tadah::models::DM_Poly<tadah::models::F_SQ>;

/* The lines of every potential: the two-body block and the model. */
const char* const kCommon =
    "CGRID2B           1   2.43333333333333357   3.8666666666666667   "
    "5.29999999999999982\n"
    "DIMER             false   0   false\n"
    "INIT2B            true\n"
    "INITMB            true\n"
    "MODEL             M_KRR   Kern_Linear\n"
    "NORM              false\n"
    "RCTYPE2B          Cut_Cos\n"
    "RCUT2B            5.29999999999999982\n"
    "SGRID2B           0.100000000000000033   0.21544346900318842   "
    "0.464158883361277919   0.999999999999999889\n"
    "TYPE2B            D2_Blip   4   4   *   *\n";

/* The many-body lines of each potential. */
const char* const kMbe =
    "CEMBFUNC          0.5   0.75   1   1.25   1.5\n"
    "CGRIDMB           2.88\n"
    "RCTYPEMB          Cut_Cos\n"
    "RCUTENV           0.6\n"
    "RCUTMB            5\n"
    "SEMBFUNC          2   2   2   2   2\n"
    "SGRIDMB           8\n"
    "TYPEMB            DM_mBlipEnv   2   1   1   5   5   *   *\n";

const char* const kPs =
    "CGRIDMB           2.6   3.4\n"
    "RCTYPEMB          Cut_Cos\n"
    "RCUTMB            5\n"
    "SGRIDMB           1.5   2\n"
    "TYPEMB            DM_PS_SQ   2   2   2   *   *\n";

const char* const kEmb =
    "DESCRIPTOR emb DM_Embed\n"
    "  PAIRS * *\n"
    "  DENSITY\n"
    "    BASIS Gaussian\n"
    "    CENTRES 2.6 3.4\n"
    "    ETA 4 4\n"
    "    FORM NONNEG\n"
    "    AMPLITUDES 1 0.5\n"
    "    CUTOFF\n"
    "      TYPE Cut_Poly\n"
    "      RADIUS 5\n"
    "    ENDCUTOFF\n"
    "  ENDDENSITY\n"
    "  EMBEDDING\n"
    "    BASIS Blip5\n"
    "    CENTRES 0.5 0.75 1 1.25 1.5\n"
    "    ETA 2.45 2.45 2.45 2.45 2.45\n"
    "    REFERENCE ZERO\n"
    "    ENVELOPE\n"
    "      TYPE OFF\n"
    "    ENDENVELOPE\n"
    "  ENDEMBEDDING\n"
    "ENDDESCRIPTOR\n"
    "EAMFAST           false\n"
    "TYPEMB            @emb\n";

const char* const kJoin =
    "CEMBFUNC          0.5   0.75   1   1.25   1.5\n"
    "CGRIDMB           2.88   2.6   3.4\n"
    "RCTYPEMB          Cut_Cos   Cut_Cos\n"
    "RCUTENV           0.6\n"
    "RCUTMB            5   4.5\n"
    "SEMBFUNC          2   2   2   2   2\n"
    "SGRIDMB           8   1.5   2\n"
    "TYPEMB            DM_mJoin\n"
    "TYPEMB            DM_mBlipEnv   2   1   1   5   5   *   *\n"
    "TYPEMB            DM_PS_SQ   2   2   2   *   *\n";

/* The potential of many-body lines @p mb for the species @p species (one or
 * two) with fixed weights, as many as its descriptor has columns. */
std::string potential(const char* mb, int species) {
  std::string head = std::string("POTENTIAL_FORMAT 1\n") +
                     (species == 1 ? "ATOM              Ta\n"
                                     "BIAS              false\n"
                                     "WATOM             0.309\n"
                                   : "ATOM              Ta   Nb\n"
                                     "BIAS              true\n"
                                     "WATOM             0.309   0.25\n") +
                     kCommon + mb;
  std::istringstream in("VERBOSE 0\n" + head);
  Context c = tadah::core::CoreUserConfigParser().parse(in);
  const tadah::models::DC_Selector s(c);
  std::ostringstream w;
  w << std::setprecision(17) << "WEIGHTS          ";
  for (std::size_t k = 0; k < s.descriptor_size(); ++k)
    w << "   " << 0.5 * std::sin(1.0 + 1.7 * static_cast<double>(k));
  return head + w.str() + "\n";
}

/* A potential file written for the test case, removed however it ends. */
struct PotFile {
  std::string path;
  PotFile(const std::string& tag, const std::string& text)
      : path("pair_density_once_" + std::to_string(::getpid()) + "_" + tag +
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
LMPPtr make_cell(const std::string& pot, int ntypes, bool newton) {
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
  ok(lmp, "pair_coeff * * " + pot + (ntypes == 2 ? " Ta Nb" : " Ta"));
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

/* The context a many-body descriptor of the potential is built from: the
 * potential's, or that of its one component block. */
Context descriptor_context(const tadah::LammpsTadah* lt) {
  if (lt->c.blocks("DESCRIPTOR").empty()) return lt->c;
  Context resolved = lt->c;
  tadah::models::resolve_embed_blocks(resolved);
  std::vector<Context> children = tadah::models::embed_contexts(resolved);
  REQUIRE(children.size() == 1);
  return children[0];
}

/* Descriptor T that counts its density evaluations: a calc_rho call is one
 * (counted for pairs of one species and of two), a calc_rho_pair call one
 * for a pair of one species. A calc_rho_pair that called calc_rho twice
 * would count three. */
template <class T>
class CountingDensity : public T {
 public:
  using T::T;
  mutable long same = 0;
  mutable long mixed = 0;
  void calc_rho(const int Zi, const int Zj, const double rij,
                const double rij_sq, const Vec3d& v, rho_type& rho,
                const double scale = 1) const override {
    ++(Zi == Zj ? same : mixed);
    T::calc_rho(Zi, Zj, rij, rij_sq, v, rho, scale);
  }
  void calc_rho_pair(const int Z, const double rij, const double rij_sq,
                     const Vec3d& v, rho_type& rhoi, rho_type& rhoj,
                     const double scale = 1) const override {
    ++same;
    T::calc_rho_pair(Z, rij, rij_sq, v, rhoi, rhoj, scale);
  }
};

/* Descriptor T whose calc_rho_pair is DM_Base's: calc_rho for atom i with
 * r_ij and for atom j with -r_ij, the density loop before the density of a
 * pair of one species was evaluated once. */
template <class T>
class TwiceDensity : public T {
 public:
  using T::T;
  void calc_rho_pair(const int Z, const double rij, const double rij_sq,
                     const Vec3d& v, rho_type& rhoi, rho_type& rhoj,
                     const double scale = 1) const override {
    DM_Base::calc_rho_pair(Z, rij, rij_sq, v, rhoi, rhoj, scale);
  }
};

/* Puts descriptor W, built from the context of the potential's many-body
 * descriptor, in place of that descriptor; it is put back however the case
 * ends. */
template <class W>
struct DensitySwap {
  tadah::LammpsTadah* lt;
  DM_Base* saved;
  std::unique_ptr<W> swapped;
  explicit DensitySwap(tadah::LammpsTadah* lt_)
      : lt(lt_), saved(lt_->S.dmb),
        swapped(std::make_unique<W>(descriptor_context(lt_))) {
    REQUIRE(swapped->label() == saved->label());
    REQUIRE(swapped->size() == saved->size());
    REQUIRE(swapped->rhoi_size() == saved->rhoi_size());
    REQUIRE(swapped->rhoip_size() == saved->rhoip_size());
    REQUIRE(swapped->get_rcut() == saved->get_rcut());
    swapped->set_fidx(saved->get_fidx());
    swapped->set_rfidx(0);
    swapped->set_drfidx(swapped->rhoi_size());
    lt->S.dmb = swapped.get();
  }
  ~DensitySwap() { lt->S.dmb = saved; }
  DensitySwap(const DensitySwap&) = delete;
  DensitySwap& operator=(const DensitySwap&) = delete;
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

/* Runs `run 0` and checks the density evaluations of CountingDensity<T>
 * against the pairs within its cutoff. */
template <class T>
void check_counts(const std::string& name, const std::string& pot, int ntypes,
                  bool newton) {
  LMPPtr lmp = make_cell(pot, ntypes, newton);
  tadah::LammpsTadah* lt = potential_of(lmp);
  DensitySwap<CountingDensity<T>> swap(lt);
  ok(lmp, "run 0 post no");
  const PairCounts p = count_pairs(lmp, lt->Z, swap.saved->get_rcut());
  INFO(name << ", newton " << (newton ? "on" : "off")
       << ": pairs of one species " << p.same_local << " in the cell + "
       << p.same_image << " with an image, of two species " << p.mixed_local
       << " + " << p.mixed_image << "; evaluations: one species "
       << swap.swapped->same << ", two species " << swap.swapped->mixed);
  REQUIRE(p.same_local + p.same_image > 0);
  if (ntypes == 2) REQUIRE(p.mixed_local + p.mixed_image > 0);
  if (newton)
    CHECK(swap.swapped->same == p.same_local + p.same_image);
  else
    CHECK(swap.swapped->same == p.same_local + 2 * p.same_image);
  CHECK(swap.swapped->mixed == 2 * (p.mixed_local + p.mixed_image));
}

/* The per-atom results of one `run 0`, by atom ID: the per-atom energies,
 * the forces, the per-atom virials, the densities and descriptors of the
 * atoms (the kernel's rhos and aeds) and, under the adjoint capture, its
 * snapshot; and the energy. */
struct Results {
  double pe = 0.0;
  std::vector<double> e, f, v, rho, aed, snap;
};

/* `run 0` of the cell with the potential, its descriptor replaced by
 * TwiceDensity<T> when @p twice, with its per-atom energies and virials
 * (compute pe/atom, compute stress/atom), the adjoint capture on when
 * @p adjoint (box_dofs 6). */
template <class T>
Results run_case(const std::string& pot, int ntypes, bool newton,
                 bool adjoint, bool twice) {
  LMPPtr lmp = make_cell(pot, ntypes, newton);
  tadah::LammpsTadah* lt = potential_of(lmp);
  if (adjoint) {
    lt->adjoint_snapshot.box_dofs = 6;
    lt->capture_adjoint_state = true;
  }
  std::unique_ptr<DensitySwap<TwiceDensity<T>>> swap;
  if (twice) swap = std::make_unique<DensitySwap<TwiceDensity<T>>>(lt);
  const std::string dump =
      "pair_density_once_" + std::to_string(::getpid()) + ".dump";
  struct Remove {
    std::string p;
    ~Remove() { std::remove(p.c_str()); }
  } remove{dump};
  ok(lmp, "compute pea all pe/atom pair");
  ok(lmp, "compute sa all stress/atom NULL virial");
  ok(lmp, "dump d all custom 1 " + dump + " id c_pea c_sa[*]");
  ok(lmp, "run 0 post no");
  const auto* pea = lmp->modify->get_compute_by_id("pea");
  const auto* sa = lmp->modify->get_compute_by_id("sa");
  REQUIRE(pea != nullptr);
  REQUIRE(sa != nullptr);

  const auto* atom = lmp->atom;
  const int n = atom->nlocal;
  REQUIRE(n == 54);
  const std::size_t D = lt->S.descriptor_size();
  const std::size_t R = lt->S.dmb->rhoi_size();
  Results r;
  r.pe = lmp->force->pair->eng_vdwl;
  r.e.assign(n, 0.0);
  r.f.assign(3 * n, 0.0);
  r.v.assign(6 * n, 0.0);
  r.rho.assign(R * n, 0.0);
  r.aed.assign(D * n, 0.0);
  if (adjoint) r.snap.assign((3 * n + 6) * D, 0.0);
  for (int i = 0; i < n; ++i) {
    const std::size_t t = static_cast<std::size_t>(atom->tag[i] - 1);
    r.e[t] = pea->vector_atom[i];
    for (int k = 0; k < 3; ++k) r.f[3 * t + k] = atom->f[i][k];
    for (int k = 0; k < 6; ++k) r.v[6 * t + k] = sa->array_atom[i][k];
    for (std::size_t c = 0; c < R; ++c) r.rho[R * t + c] = lt->rhos(c, i);
    for (std::size_t c = 0; c < D; ++c) r.aed[D * t + c] = lt->aeds(c, i);
    if (adjoint)
      for (std::size_t k = 0; k < 3; ++k) {
        const double* row =
            lt->adjoint_snapshot.row_ptr(static_cast<std::size_t>(i), k);
        std::copy(row, row + D, r.snap.begin() + (3 * t + k) * D);
      }
  }
  if (adjoint) {
    REQUIRE(lt->adjoint_snapshot.valid);
    for (std::size_t a = 0; a < 6; ++a) {
      const double* row = lt->adjoint_snapshot.box_row_ptr(a);
      std::copy(row, row + D, r.snap.begin() + (3 * n + a) * D);
    }
  }
  return r;
}

/* Every entry of @p got equals that of @p want to 1e-14 of the largest
 * magnitude of the quantity. */
void check_same(const std::string& what, const std::vector<double>& got,
                const std::vector<double>& want) {
  REQUIRE(got.size() == want.size());
  double scale = 0.0, worst = 0.0;
  for (std::size_t k = 0; k < want.size(); ++k) {
    scale = std::max(scale, std::fabs(want[k]));
    worst = std::max(worst, std::fabs(got[k] - want[k]));
  }
  INFO(what << ": largest difference " << worst << ", largest magnitude "
            << scale);
  CHECK(scale > 0.0);
  CHECK(worst <= 1e-14 * scale);
}

/* The results with the density of a pair of one species evaluated once
 * equal those of TwiceDensity<T>, each density evaluated for each atom. */
template <class T>
void check_equal(const std::string& name, const std::string& pot, int ntypes,
                 bool newton, bool adjoint) {
  const std::string what = name + (newton ? ", newton on" : ", newton off") +
                           (adjoint ? ", adjoint capture" : "");
  const Results once = run_case<T>(pot, ntypes, newton, adjoint, false);
  const Results twice = run_case<T>(pot, ntypes, newton, adjoint, true);
  check_same(what + ": energy", {once.pe}, {twice.pe});
  check_same(what + ": per-atom energies", once.e, twice.e);
  check_same(what + ": forces", once.f, twice.f);
  check_same(what + ": per-atom virials", once.v, twice.v);
  check_same(what + ": densities", once.rho, twice.rho);
  check_same(what + ": descriptors", once.aed, twice.aed);
  if (adjoint) check_same(what + ": adjoint snapshot", once.snap, twice.snap);
}

}  // namespace
#endif

/* Pins: in one force call, the kernel evaluates the density of each pair of
 * two atoms of one species once, and that of each pair of two species
 * twice, once for each atom; with newton off a pair of an atom and a ghost
 * atom is held twice by the neighbour list, once by each of its atoms, and
 * evaluated once each time. The counts, from the positions, for an angular
 * density (MBE) and a radial one (EMB), one species and two, newton on and
 * off.
 * Before the fix: the kernel evaluated every density twice, those of pairs
 * of one species too (with one species and newton on, two evaluations for
 * each pair). */
TEST_CASE("pair_style tadah: the many-body kernel evaluates the density of "
          "a pair of one species once",
          "[pair_style][lammps][speed]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  tadah::core::PeriodicTable::initialize();
  for (int species : {1, 2}) {
    const std::string sp = species == 1 ? " Ta" : " Ta Nb";
    const PotFile mbe("mbe" + std::to_string(species),
                      potential(kMbe, species));
    const PotFile emb("emb" + std::to_string(species),
                      potential(kEmb, species));
    for (bool newton : {true, false}) {
      check_counts<DM_mBlipEnv>("MBE" + sp, mbe.path, species, newton);
      check_counts<tadah::models::DM_Embed>("EMB" + sp, emb.path, species,
                                            newton);
    }
  }
#endif
}

/* Pins: the energy, the per-atom energies, the forces, the per-atom
 * virials, the densities and the descriptors of the atoms, and under the
 * adjoint capture (box_dofs 6) its snapshot, equal those of the same
 * potential whose descriptor evaluates the density of each pair for each
 * atom (TwiceDensity), in the same build, entry by entry to 1e-14 of the
 * largest magnitude of the quantity: MBE, PS, EMB and JOIN, one species
 * and two (with BIAS), newton on and off, and with one species under the
 * adjoint capture. The bound: the density evaluated once is the same
 * floating-point operations as the two evaluations (the odd powers of the
 * components of -r_ij are the exact negatives of those of r_ij), so only a
 * multiply-add the compiler contracts in one and not the other can move a
 * density, by a rounding of one term.
 * Before the fix: passes as well (a pin: the density evaluated once gives
 * the results of the two evaluations). */
TEST_CASE("pair_style tadah: the many-body kernel with the density of a "
          "pair evaluated once gives the same results",
          "[pair_style][lammps][speed]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  tadah::core::PeriodicTable::initialize();
  for (int species : {1, 2}) {
    const std::string sp = species == 1 ? " Ta" : " Ta Nb";
    const std::string tag = std::to_string(species);
    const PotFile mbe("mbe" + tag, potential(kMbe, species));
    const PotFile ps("ps" + tag, potential(kPs, species));
    const PotFile emb("emb" + tag, potential(kEmb, species));
    const PotFile join("join" + tag, potential(kJoin, species));
    for (bool newton : {true, false})
      for (bool adjoint : {false, true}) {
        if (adjoint && species == 2) continue;
        check_equal<DM_mBlipEnv>("MBE" + sp, mbe.path, species, newton,
                                 adjoint);
        check_equal<DM_PS_SQ>("PS" + sp, ps.path, species, newton, adjoint);
        check_equal<tadah::models::DM_Embed>("EMB" + sp, emb.path, species,
                                             newton, adjoint);
        check_equal<tadah::models::DM_mJoin>("JOIN" + sp, join.path, species,
                                             newton, adjoint);
      }
  }
#endif
}
