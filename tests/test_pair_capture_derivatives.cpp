// SPDX-License-Identifier: LGPL-2.1-or-later
// test_pair_capture_derivatives.cpp
//
// The weight derivatives that pair_style tadah captures beside its forces
// (LammpsTadah::capture_adjoint_state, AdjointSnapshot): those of the force
// on every local atom (dF_dW), those of the strain derivatives of the
// energy (dvirial_dW, with the sign of the virial) and the sums over the
// atoms of the descriptors (aeds), the derivatives of the energy. Each is
// compared with the central difference, in every weight, of the forces, the
// virial and the energy LAMMPS computes, which is exact for a linear
// potential up to round-off.
//
// Every case runs `run 0` in an in-process LAMMPS (LammpsRunner) on 54
// atoms of bcc Ta at 3.30 A (3x3x3 cells), periodic, every atom moved by up
// to 0.05 A (displace_atoms, a fixed seed), with newton on and off; with two
// LAMMPS types, the atoms of even ID are type 2. A pair of atoms across a
// periodic boundary is a local and a ghost atom: with newton on the force on
// the ghost is that of its owner, with newton off the pair is listed at both
// atoms.
//
// The potentials (each written to a file by the case):
//   two-body   D2_Blip with four functions;
//   many-body  the same with a DM_PS_SQ block of six;
// for one species (Ta), and for two (Ta Nb, WATOM 0.309 and 0.25, BIAS true:
// an intercept column for each species).
//
// It needs pair_style tadah, so a build without TADAH_ENABLE_SOLVERS skips it.

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/runners.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <atom.h>
#include <comm.h>
#include <force.h>
#include <input.h>
#include <pair_tadah.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#include <unistd.h>

#ifdef TADAH_ENABLE_SOLVERS
namespace {

using LMPPtr = LammpsRunner::LMPPtr;

/* A linear potential of the cases: its lines without WEIGHTS, and its
 * weights, one for each component of the descriptor. */
struct Pot {
  std::string lines;
  std::vector<double> w;
  int ntypes;
  std::string species;
};

Pot potential(bool many_body, int ntypes) {
  const bool two = ntypes == 2;
  const std::string pair = two ? "   *   *\n" : "   Ta   Ta\n";
  Pot p;
  p.ntypes = ntypes;
  p.species = two ? "Ta Nb" : "Ta";
  p.lines = "POTENTIAL_FORMAT 1\nATOM   " + p.species + "\n" +
            (two ? "WATOM   0.309   0.25\nBIAS   true\n"
                 : "WATOM   0.309\nBIAS   false\n") +
            "MODEL   M_KRR   Kern_Linear\nNORM   false\nEAMFAST   false\n"
            "INIT2B   true\nTYPE2B   D2_Blip   4   4" + pair +
            "RCTYPE2B   Cut_Cos\nRCUT2B   5.3\n"
            "CGRID2B   1   2.4   3.9   5.3\nSGRID2B   0.1   0.2   0.5   1\n" +
            (many_body ? "INITMB   true\nTYPEMB   DM_PS_SQ   2   2   2" + pair +
                             "RCTYPEMB   Cut_Cos\nRCUTMB   5\n"
                             "CGRIDMB   2.5   3.5\nSGRIDMB   2   3\n"
                       : "INITMB   false\n");
  if (two) p.w = {-1.5, -2.25};
  for (double w : {133.0, -124.0, -10.5, -18.0}) p.w.push_back(w);
  if (many_body)
    for (double w : {-0.6, 0.4, -0.8, 0.4, -0.6, 0.3}) p.w.push_back(w);
  return p;
}

/* A potential file with weights @p w, removed however the case ends. */
struct PotFile {
  std::string path;
  PotFile(const Pot& p, const std::vector<double>& w)
      : path("pair_capture_" + std::to_string(::getpid()) + ".tadah") {
    std::ofstream out(path);
    out << p.lines << "WEIGHTS" << std::setprecision(17);
    for (double v : w) out << "   " << v;
    out << "\n";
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

/* An instance with the cell of 54 atoms and @p ntypes LAMMPS types. */
LMPPtr make_cell(int ntypes, bool newton) {
  LMPPtr lmp = LammpsRunner().create_instance(
      {"lmp", "-log", "none", "-screen", "none"});
  REQUIRE(lmp != nullptr);
  for (const std::string& line :
       {std::string(newton ? "newton on" : "newton off"),
        std::string("units metal"), std::string("atom_style atomic"),
        std::string("atom_modify sort 0 0.0"), std::string("boundary p p p"),
        std::string("lattice bcc 3.30"),
        std::string("region box block 0 3 0 3 0 3"),
        "create_box " + std::to_string(ntypes) + " box",
        std::string("create_atoms 1 box"),
        std::string("displace_atoms all random 0.05 0.05 0.05 4711 units box"),
        std::string("mass * 180.94788")})
    ok(lmp, line);
  if (ntypes == 2) {
    ok(lmp, "group even id 2:54:2");
    ok(lmp, "set group even type 2");
  }
  ok(lmp, "neighbor 1.0 bin");
  ok(lmp, "pair_style tadah");
  return lmp;
}

/* The pair style with the potential @p p, its weights replaced by @p w. */
tadah::LammpsTadah* load(const LMPPtr& lmp, const Pot& p,
                         const std::vector<double>& w) {
  const PotFile file(p, w);
  ok(lmp, "pair_coeff * * " + file.path + " " + p.species);
  auto* pt = dynamic_cast<LAMMPS_NS::PairTadah*>(lmp->force->pair);
  REQUIRE(pt != nullptr);
  tadah::LammpsTadah* lt = pt->lammps_tadah();
  REQUIRE(lt != nullptr);
  REQUIRE(lt->linear);
  REQUIRE_FALSE(lt->eam_fast);
  REQUIRE(lt->S.descriptor_size() == p.w.size());
  return lt;
}

/* What one `run 0` gives: the forces by atom ID, the strain derivatives of
 * the energy with the sign of the virial (xx, yy, zz, yz, xz, xy) and the
 * energy; or one column of their derivatives. */
struct Values {
  std::vector<double> f, v;
  double e = 0.0;
};

Values run0(const LMPPtr& lmp) {
  ok(lmp, "run 0 post no");
  const auto* atom = lmp->atom;
  REQUIRE(atom->nlocal == 54);
  REQUIRE(atom->nghost > 0);
  Values r;
  r.f.assign(3 * atom->nlocal, 0.0);
  for (int i = 0; i < atom->nlocal; ++i)
    for (int k = 0; k < 3; ++k)
      r.f[3 * (atom->tag[i] - 1) + k] = atom->f[i][k];
  const double* v = lmp->force->pair->virial;   // xx yy zz xy xz yz
  r.v = {v[0], v[1], v[2], v[5], v[4], v[3]};
  r.e = lmp->force->pair->eng_vdwl;
  return r;
}

/* The captured derivatives in each weight, those of a six-component strain
 * (box_dofs 6), or of the isotropic one (box_dofs 1). */
std::vector<Values> captured(const LMPPtr& lmp, tadah::LammpsTadah* lt,
                             int box_dofs) {
  lt->adjoint_snapshot.box_dofs = box_dofs;
  lt->capture_adjoint_state = true;
  ok(lmp, "run 0 post no");
  lt->capture_adjoint_state = false;
  const auto* atom = lmp->atom;
  const std::size_t n = static_cast<std::size_t>(atom->nlocal);
  const std::size_t D = lt->S.descriptor_size();
  const tadah::AdjointSnapshot& s = lt->adjoint_snapshot;
  // One row of each local atom and direction, whatever ghosts there are.
  REQUIRE(s.valid);
  REQUIRE(s.n_atoms == n);
  REQUIRE(s.n_desc == D);
  REQUIRE(s.dF_dW.size() == 3 * n * D);
  REQUIRE(s.dvirial_dW.size() == static_cast<std::size_t>(box_dofs) * D);
  std::vector<Values> r(D);
  for (std::size_t c = 0; c < D; ++c) {
    r[c].f.assign(3 * n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t k = 0; k < 3; ++k)
        r[c].f[3 * (atom->tag[i] - 1) + k] = s.row_ptr(i, k)[c];
      r[c].e += lt->aeds(c, i);
    }
    for (int a = 0; a < box_dofs; ++a)
      r[c].v.push_back(s.box_row_ptr(static_cast<std::size_t>(a))[c]);
  }
  return r;
}

/* The central differences of the forces, the virial and the energy in each
 * weight. */
std::vector<Values> differences(const LMPPtr& lmp, const Pot& p) {
  const double h = 1.0;
  std::vector<Values> r;
  for (std::size_t c = 0; c < p.w.size(); ++c) {
    std::vector<double> w = p.w;
    w[c] = p.w[c] + h;
    load(lmp, p, w);
    Values d = run0(lmp);
    w[c] = p.w[c] - h;
    load(lmp, p, w);
    const Values m = run0(lmp);
    for (std::size_t i = 0; i < d.f.size(); ++i)
      d.f[i] = (d.f[i] - m.f[i]) / (2 * h);
    for (std::size_t i = 0; i < d.v.size(); ++i)
      d.v[i] = (d.v[i] - m.v[i]) / (2 * h);
    d.e = (d.e - m.e) / (2 * h);
    r.push_back(d);
  }
  return r;
}

/* The largest error and the largest value of one quantity over the weights,
 * and the entries whose error exceeds 1e-10 of that value. */
struct Error {
  double err = 0.0, largest = 0.0;
  long wrong = 0, n = 0;
};

Error compare(const std::vector<double>& got, const std::vector<double>& want) {
  REQUIRE(got.size() == want.size());
  Error e;
  e.n = static_cast<long>(got.size());
  for (double w : want) e.largest = std::max(e.largest, std::fabs(w));
  for (std::size_t i = 0; i < got.size(); ++i) {
    const double d = std::fabs(got[i] - want[i]);
    e.err = std::max(e.err, d);
    if (!(d <= 1e-10 * e.largest)) ++e.wrong;
  }
  return e;
}

void check(const std::string& what, const std::vector<double>& got,
           const std::vector<double>& want) {
  const Error e = compare(got, want);
  INFO(what << ": largest error " << e.err << ", largest value " << e.largest
            << ", wrong " << e.wrong << " of " << e.n);
  CHECK(e.largest > 0.0);
  CHECK(e.wrong == 0);
}

void check_case(const Pot& p, bool newton) {
  const LMPPtr lmp = make_cell(p.ntypes, newton);
  const std::vector<Values> want = differences(lmp, p);
  tadah::LammpsTadah* lt = load(lmp, p, p.w);
  const std::vector<Values> got = captured(lmp, lt, 6);
  const std::vector<Values> iso = captured(lmp, lt, 1);
  std::vector<double> f, f0, v, v0, i, i0, e, e0;
  for (std::size_t c = 0; c < p.w.size(); ++c) {
    f.insert(f.end(), got[c].f.begin(), got[c].f.end());
    f0.insert(f0.end(), want[c].f.begin(), want[c].f.end());
    v.insert(v.end(), got[c].v.begin(), got[c].v.end());
    v0.insert(v0.end(), want[c].v.begin(), want[c].v.end());
    i.push_back(iso[c].v[0]);
    i0.push_back(want[c].v[0] + want[c].v[1] + want[c].v[2]);
    e.push_back(got[c].e);
    e0.push_back(want[c].e);
  }
  check("dF/dW", f, f0);
  check("strain rows", v, v0);
  check("isotropic strain row", i, i0);
  check("dE/dW", e, e0);
}

/* The error of one force call with the capture on or off ("": none). */
std::string compute_error(const LMPPtr& lmp, tadah::LammpsTadah* lt,
                          bool capture) {
  std::string what;
  lt->capture_adjoint_state = capture;
  try {
    lmp->force->pair->compute(0, 0);
  } catch (const std::exception& e) {
    what = e.what();
  }
  lt->capture_adjoint_state = false;
  return what;
}

}  // namespace
#endif

/* Pins: the captured derivatives equal the central differences in every
 * weight, for a two-body and a many-body potential, one species and two,
 * newton on and off. Before the fix: with newton on the rows of the atoms
 * with a neighbour across the boundary missed that neighbour's part (dF/dW
 * of the two-body potential 0.40 off, its largest value 0.020); with newton
 * off the strain rows, and dE/dW of the two-body potential, had the pairs
 * across the boundary twice. */
TEST_CASE("pair_style tadah: the captured weight derivatives are those of the "
          "forces, the virial and the energy",
          "[lammps][capture_derivatives]") {
#ifdef TADAH_ENABLE_SOLVERS
  tadah::core::PeriodicTable::initialize();
  const bool newton = GENERATE(true, false);
  const bool many_body = GENERATE(false, true);
  const int ntypes = GENERATE(1, 2);
  INFO((many_body ? "many-body" : "two-body")
       << ", species: " << ntypes << ", newton " << (newton ? "on" : "off"));
  check_case(potential(many_body, ntypes), newton);
#else
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#endif
}

/* Pins: on more than one MPI process, where the owner of a ghost atom can be
 * on another one and the strain rows would be those of a part of the system,
 * the capture is refused; the forces alone are not. The instance has one
 * process: the case gives the pair style the count of two. */
TEST_CASE("pair_style tadah: the weight derivatives are refused on more than "
          "one MPI process",
          "[lammps][capture_derivatives]") {
#ifdef TADAH_ENABLE_SOLVERS
  tadah::core::PeriodicTable::initialize();
  const bool many_body = GENERATE(false, true);
  const Pot p = potential(many_body, 1);
  const LMPPtr lmp = make_cell(p.ntypes, true);
  tadah::LammpsTadah* lt = load(lmp, p, p.w);
  run0(lmp);
  lmp->comm->nprocs = 2;
  const std::string off = compute_error(lmp, lt, false);
  const std::string on = compute_error(lmp, lt, true);
  lmp->comm->nprocs = 1;
  CHECK(off == "");
  CHECK_THAT(on, Catch::Matchers::Contains("on one MPI process only"));
#else
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#endif
}

/* Pins: for a non-linear model (M_BLR BF_Polynomial2: the full-list kernel),
 * whose energy is no sum of weights times descriptors, the capture is
 * refused, before the run when it was asked for before it and in the force
 * call otherwise; the message names the model, and the forces alone are not
 * refused. Before the fix: the capture filled the rows with sums that are
 * the derivatives of nothing. */
TEST_CASE("pair_style tadah: the weight derivatives of a non-linear model are "
          "refused",
          "[lammps][capture_derivatives]") {
#ifdef TADAH_ENABLE_SOLVERS
  tadah::core::PeriodicTable::initialize();
  const LMPPtr lmp = make_cell(1, true);
  ok(lmp, std::string("pair_coeff * * ") + TADAH_LAMMPS_POTS_DIR +
              "/ta_poly2_embed.tadah Ta");
  auto* pt = dynamic_cast<LAMMPS_NS::PairTadah*>(lmp->force->pair);
  REQUIRE(pt != nullptr);
  tadah::LammpsTadah* lt = pt->lammps_tadah();
  REQUIRE(lt != nullptr);
  REQUIRE_FALSE(lt->linear);
  const auto check_refused = [](const std::string& what) {
    CHECK_THAT(what,
               Catch::Matchers::Contains("for linear models only") &&
                   Catch::Matchers::Contains("MODEL M_BLR BF_Polynomial2"));
  };

  std::string before;
  lt->capture_adjoint_state = true;
  try {
    lmp->input->one("run 0 post no");
  } catch (const std::exception& e) {
    before = e.what();
  }
  lt->capture_adjoint_state = false;
  check_refused(before);
  CHECK_FALSE(lt->adjoint_snapshot.valid);

  run0(lmp);
  CHECK(compute_error(lmp, lt, false) == "");
  check_refused(compute_error(lmp, lt, true));
  CHECK_FALSE(lt->adjoint_snapshot.valid);
#else
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#endif
}
