// SPDX-License-Identifier: LGPL-2.1-or-later
// test_dimer_pair_style.cpp
//
// pair_style tadah with a DIMER potential, the published Tadah!N2
// (docs/source/mlips/tadah.n2), against the results of the implementation of
// the pair style before the interface of molecule pairs
// (tadah/tadah.lammps/molecular_pair.h), in an in-process serial LAMMPS
// (LammpsRunner, the instance on solvers_lammps_comm()).
//
// The fixtures (tests/dimer_reference/), made by that implementation with
// newton off (the only setting it accepted):
//   box_dense.data/.ref  256 N2 molecules (fcc, a = 5.1 A, random
//                        orientations, molecules across the box edge, 179
//                        pairs within 0.02 A of the centre cutoff
//                        12 - 1.1014 A): energy, virial pressure tensor, and
//                        per atom the energy, force and virial;
//   pair2.data/.dump/.ref  161 pairs of molecules (7 orientations, centres
//                        2.5 to 12.5 A apart, among them 10.898 and 10.899 A
//                        around the centre cutoff; one molecule across the
//                        box edge): energy, virial pressure tensor, per-atom
//                        energies and forces of each.
// The two implementations evaluate the same model and differ in the order of
// the sums only: the differences measured are below 1e-12 relative (energy,
// virial) and 6e-12 eV/A (forces); the tolerances are about 100 times that.
//
// A build without TADAH_ENABLE_SOLVERS has no pair_style tadah, and a LAMMPS
// without the MOLECULE package no atom_style bond: both skip.

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/runners.h>
#include <tadah/tadah.lammps/lammps_tadah.h>
#include <tadah/tadah.lammps/molecular_pair.h>

#include <force.h>
#include <input.h>
#include <library.h>
#include <pair.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <unistd.h>

#ifdef TADAH_ENABLE_SOLVERS
namespace {

namespace fs = std::filesystem;

const std::string kN2 = std::string(TADAH_PUBLISHED_MLIPS_DIR) + "/tadah.n2";
const std::string kRef = TADAH_DIMER_REFERENCE_DIR;

std::string num(double v) {
  std::ostringstream o;
  o << std::setprecision(17) << v;
  return o.str();
}

/* A scratch directory, removed with its files. */
struct Scratch {
  fs::path dir;
  Scratch() {
    static int n = 0;
    dir = fs::temp_directory_path() /
          ("tadah_dimer_" + std::to_string(::getpid()) + "_" +
           std::to_string(n++));
    fs::create_directories(dir);
  }
  ~Scratch() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  std::string file(const std::string &name) const {
    return (dir / name).string();
  }
};

bool lammps_has_atom_style_bond() {
  std::string error;
  const auto lmp = LammpsRunner().create_instance(
      {"lmp", "-log", "none", "-screen", "none"}, &error);
  if (!lmp)
    throw std::runtime_error("no LAMMPS instance to look up atom_style "
                             "bond in: " + error);
  return lammps_has_style(lmp.get(), "atom", "bond") != 0;
}

/* Runs @p lines in a new instance: "" when every line ran, else the
 * failing line and its message. */
std::string run_lines(LammpsRunner::LMPPtr &lmp,
                      const std::vector<std::string> &lines) {
  lmp = LammpsRunner().create_instance(
      {"lmp", "-log", "none", "-screen", "none"});
  REQUIRE(lmp != nullptr);
  for (const std::string &line : lines) {
    try {
      lmp->input->one(line);
    } catch (const std::exception &e) {
      return "'" + line + "': " + e.what();
    }
  }
  return "";
}

/* The atoms of a dump: id -> values after the id, one map per snapshot. */
std::vector<std::map<int, std::vector<double>>> read_dump(const std::string &path) {
  std::ifstream in(path);
  REQUIRE(in.is_open());
  std::vector<std::map<int, std::vector<double>>> snaps;
  bool atoms = false;
  for (std::string line; std::getline(in, line);) {
    if (line.rfind("ITEM:", 0) == 0) {
      atoms = line.rfind("ITEM: ATOMS", 0) == 0;
      if (atoms) snaps.emplace_back();
      continue;
    }
    if (!atoms) continue;
    std::istringstream l(line);
    int id;
    if (!(l >> id)) continue;
    std::vector<double> v;
    for (double x; l >> x;) v.push_back(x);
    snaps.back()[id] = v;
  }
  return snaps;
}

/* One evaluation: energy, virial pressure tensor, per atom (by id) the
 * energy, force and virial (per_atom[id] = pe fx fy fz sxx ... syz). */
struct Result {
  double pe = 0.0;
  std::array<double, 6> p{};
  std::map<int, std::vector<double>> atom;
};

struct Setup {
  std::string newton = "off";
  int replicate = 1;
  double skin = 2.0;
  bool bonds = true;   // false: the bonds deleted, molecules by molecule ID
  std::string pot = kN2;
  std::string log;     // a log file, or none
};

std::vector<std::string> box_lines(const std::string &data, const Setup &s) {
  std::vector<std::string> l;
  if (!s.log.empty()) l.push_back("log \"" + s.log + "\"");
  for (const std::string &c :
       {std::string("units metal"), std::string("atom_style bond"),
        std::string("atom_modify map array"), std::string("boundary p p p"),
        "newton " + s.newton, "read_data \"" + data + "\""})
    l.push_back(c);
  if (s.replicate > 1) {
    const std::string r = std::to_string(s.replicate);
    l.push_back("replicate " + r + " " + r + " " + r);
  }
  if (!s.bonds) l.push_back("delete_bonds all bond 1 remove special");
  for (const char *c :
       {"bond_style zero", "bond_coeff 1 1.1014", "pair_style tadah"})
    l.push_back(c);
  l.push_back("pair_coeff * * \"" + s.pot + "\" N");
  l.push_back("neighbor " + num(s.skin) + " bin");
  l.push_back("compute pea all pe/atom");
  l.push_back("compute sa all stress/atom NULL virial");
  l.push_back("compute vir all pressure NULL virial");
  l.push_back("thermo_style custom step pe c_vir[1] c_vir[2] c_vir[3] "
              "c_vir[4] c_vir[5] c_vir[6]");
  l.push_back("variable e equal pe");
  for (int k = 1; k <= 6; ++k)
    l.push_back("variable p" + std::to_string(k) + " equal c_vir[" +
                std::to_string(k) + "]");
  return l;
}

/* `run 0` of Tadah!N2 on box_dense.data under @p s. */
Result run_box(const Setup &s) {
  Scratch tmp;
  std::vector<std::string> l = box_lines(kRef + "/box_dense.data", s);
  l.push_back("dump d all custom 1 \"" + tmp.file("atoms.dump") +
              "\" id c_pea fx fy fz c_sa[1] c_sa[2] c_sa[3] c_sa[4] "
              "c_sa[5] c_sa[6]");
  l.push_back("dump_modify d sort id format float %.17g");
  l.push_back("run 0 post no");
  LammpsRunner::LMPPtr lmp;
  const std::string err = run_lines(lmp, l);
  INFO("LAMMPS: " << err);
  REQUIRE(err.empty());
  Result r;
  LammpsRunner runner;
  r.pe = std::stod(runner.get_variable(lmp, "e"));
  for (int k = 0; k < 6; ++k)
    r.p[k] = std::stod(runner.get_variable(lmp, "p" + std::to_string(k + 1)));
  lmp.reset();
  const auto snaps = read_dump(tmp.file("atoms.dump"));
  REQUIRE(snaps.size() == 1);
  r.atom = snaps[0];
  return r;
}

/* The 161 pairs of molecules of pair2.dump (`rerun`) under @p s: per
 * snapshot the step, the energy and the virial pressure tensor (global),
 * and per atom (by id) the energy, force and virial. */
struct PairsResult {
  std::vector<std::vector<double>> global;
  std::vector<std::map<int, std::vector<double>>> atoms;
};
PairsResult run_pairs(const Setup &s) {
  Scratch tmp;
  std::vector<std::string> l = box_lines(kRef + "/pair2.data", s);
  l.push_back("thermo 1000");
  l.push_back("fix g all ave/time 1 1 1 c_thermo_pe c_vir[1] c_vir[2] "
              "c_vir[3] c_vir[4] c_vir[5] c_vir[6] file \"" +
              tmp.file("global.txt") + "\" format \" %.17g\"");
  l.push_back("dump d all custom 1 \"" + tmp.file("atoms.dump") +
              "\" id c_pea fx fy fz c_sa[1] c_sa[2] c_sa[3] c_sa[4] "
              "c_sa[5] c_sa[6]");
  l.push_back("dump_modify d sort id format float %.17g");
  l.push_back("rerun \"" + kRef + "/pair2.dump\" dump x y z box yes");
  LammpsRunner::LMPPtr lmp;
  const std::string err = run_lines(lmp, l);
  INFO("LAMMPS: " << err);
  REQUIRE(err.empty());
  lmp.reset();
  PairsResult r;
  std::ifstream in(tmp.file("global.txt"));
  for (std::string line; std::getline(in, line);) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream ls(line);
    std::vector<double> v;
    for (double x; ls >> x;) v.push_back(x);
    r.global.push_back(v);
  }
  r.atoms = read_dump(tmp.file("atoms.dump"));
  return r;
}

/* The fixture box_dense.ref. */
Result box_reference() {
  std::ifstream in(kRef + "/box_dense.ref");
  REQUIRE(in.is_open());
  Result r;
  for (std::string line; std::getline(in, line);) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream l(line);
    std::string w;
    l >> w;
    if (w == "energy") {
      l >> r.pe;
    } else if (w == "pressure") {
      for (double &p : r.p) l >> p;
    } else {
      std::vector<double> v;
      for (double x; l >> x;) v.push_back(x);
      REQUIRE(v.size() == 10);
      r.atom[std::stoi(w)] = v;
    }
  }
  REQUIRE(r.atom.size() == 512);
  return r;
}

double max_abs(const std::map<int, std::vector<double>> &a, int c0, int c1) {
  double m = 0.0;
  for (const auto &kv : a)
    for (int c = c0; c < c1; ++c) m = std::max(m, std::fabs(kv.second[c]));
  return m;
}

/* The largest differences of @p r from @p ref, atom by atom with the ids of
 * @p r taken modulo ref's atom count (a replicated box), and the energy and
 * pressure of @p r per copy of the box (@p copies). */
struct Diff {
  double pe = 0, p = 0, pe_atom = 0, f = 0, s = 0;
};
Diff compare(const Result &ref, const Result &r, int copies) {
  Diff d;
  const int n = static_cast<int>(ref.atom.size());
  REQUIRE(static_cast<int>(r.atom.size()) == copies * n);
  d.pe = std::fabs(r.pe / copies - ref.pe);
  for (int k = 0; k < 6; ++k) d.p = std::max(d.p, std::fabs(r.p[k] - ref.p[k]));
  for (const auto &kv : r.atom) {
    const std::vector<double> &a = kv.second;
    const std::vector<double> &b = ref.atom.at((kv.first - 1) % n + 1);
    d.pe_atom = std::max(d.pe_atom, std::fabs(a[0] - b[0]));
    for (int c = 1; c < 4; ++c) d.f = std::max(d.f, std::fabs(a[c] - b[c]));
    if (a.size() > 4)
      for (int c = 4; c < 10; ++c) d.s = std::max(d.s, std::fabs(a[c] - b[c]));
  }
  return d;
}

void check_box(const Result &ref, const Result &r, int copies) {
  const Diff d = compare(ref, r, copies);
  const double pscale = std::max(
      {std::fabs(ref.p[0]), std::fabs(ref.p[1]), std::fabs(ref.p[2])});
  const double sscale = max_abs(ref.atom, 4, 10);
  INFO("energy per box " << num(r.pe / copies) << " eV (reference "
       << num(ref.pe) << "): |dE| " << d.pe << " eV, |dP| " << d.p
       << " bar of " << pscale << ", |d pe/atom| " << d.pe_atom
       << " eV, |dF| " << d.f << " eV/A, |d stress/atom| " << d.s << " of "
       << sscale);
  CHECK(d.pe <= 1e-10 * std::fabs(ref.pe));
  CHECK(d.p <= 1e-11 * pscale);
  CHECK(d.pe_atom <= 1e-10);
  CHECK(d.f <= 1e-9);
  CHECK(d.s <= 1e-11 * sscale);
  double sum = 0.0;
  for (const auto &kv : r.atom) sum += kv.second[0];
  CHECK(std::fabs(sum - r.pe) <= 1e-10 * std::fabs(r.pe));
}

/* The LAMMPS error of `run 0` of Tadah!N2 on the molecules of @p data (a
 * data file written by the case), or "" when it ran. */
std::string run0_error(const std::string &data) {
  std::vector<std::string> l = box_lines(data, Setup{});
  l.push_back("run 0 post no");
  LammpsRunner::LMPPtr lmp;
  return run_lines(lmp, l);
}

/* A data file of atom_style bond: the atoms (molecule ID, position) and the
 * bonds (pairs of atom IDs, from 1), in a 30 A box. */
void write_data(const std::string &path,
                const std::vector<std::pair<int, std::array<double, 3>>> &atoms,
                const std::vector<std::pair<int, int>> &bonds) {
  std::ofstream o(path);
  o << "molecules of test_dimer_pair_style.cpp\n\n"
    << atoms.size() << " atoms\n1 atom types\n" << bonds.size()
    << " bonds\n1 bond types\n\n0 30 xlo xhi\n0 30 ylo yhi\n0 30 zlo zhi\n\n"
    << "Masses\n\n1 14.0067\n\nAtoms # bond\n\n";
  for (std::size_t i = 0; i < atoms.size(); ++i)
    o << i + 1 << " " << atoms[i].first << " 1 " << num(atoms[i].second[0])
      << " " << num(atoms[i].second[1]) << " " << num(atoms[i].second[2])
      << "\n";
  if (!bonds.empty()) {
    o << "\nBonds\n\n";
    for (std::size_t b = 0; b < bonds.size(); ++b)
      o << b + 1 << " 1 " << bonds[b].first << " " << bonds[b].second << "\n";
  }
}

bool contains(const std::string &s, const std::string &part) {
  return s.find(part) != std::string::npos;
}

}  // namespace
#endif

/* Pins: pair_style tadah with Tadah!N2 on box_dense.data gives the results
 * of the earlier implementation (box_dense.ref): the energy to 1e-10
 * relative, the virial pressure tensor to 1e-11 of its largest diagonal
 * component, every per-atom energy to 1e-10 eV, every force component to
 * 1e-9 eV/A and every per-atom virial component to 1e-11 of the largest,
 * and the per-atom energies sum to the energy; with newton off and on
 * (which the earlier implementation refused), with a neighbour skin of 2.0
 * and 0.3 A, and with the bonds deleted (the molecules found by their
 * molecule IDs). Measured: |dE| 2.2e-11 eV of 9.99 eV, |dF| 5.4e-12 eV/A.
 * Before the fix: newton on stopped the run ("requires newton pair off");
 * a skin of 0.3 A stopped it ("No bonded atom found v2": the partner of a
 * ghost atom was looked for in the neighbour list, by distance); without
 * bonds it read the bond partner of atoms that had none. */
TEST_CASE("pair_style tadah: a DIMER potential gives the results of the "
          "earlier implementation, newton on and off",
          "[dimer][lammps]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  if (!lammps_has_atom_style_bond())
    TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE package)");
  tadah::core::PeriodicTable::initialize();
  const Result ref = box_reference();
  for (const std::string newton : {"off", "on"}) {
    for (const double skin : {2.0, 0.3}) {
      DYNAMIC_SECTION("newton " << newton << ", skin " << skin) {
        Setup s;
        s.newton = newton;
        s.skin = skin;
        check_box(ref, run_box(s), 1);
      }
    }
    DYNAMIC_SECTION("newton " << newton << ", molecules by molecule ID") {
      Setup s;
      s.newton = newton;
      s.bonds = false;
      check_box(ref, run_box(s), 1);
    }
  }
#endif
}

/* Pins: the 2x2x2 replicate of box_dense.data (2048 molecules; molecules
 * across the edges of the small box are now inside the large one, and a
 * molecule no longer meets its own periodic images) has 8 times the energy
 * of the small box, the same virial pressure, and every atom the per-atom
 * energy, force and virial of its original in box_dense.ref, to the
 * tolerances of the case above; newton off and on. A pair of molecules lost
 * or counted twice across the box edge, or a molecule's pair with its own
 * image counted twice, changes the energy per box by 1e-5 to 1e-2 eV. */
TEST_CASE("pair_style tadah: a DIMER potential gives a replicated box 8 times "
          "the energy", "[dimer][lammps]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  if (!lammps_has_atom_style_bond())
    TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE package)");
  tadah::core::PeriodicTable::initialize();
  const Result ref = box_reference();
  for (const std::string newton : {"off", "on"}) {
    DYNAMIC_SECTION("newton " << newton) {
      Setup s;
      s.newton = newton;
      s.replicate = 2;
      check_box(ref, run_box(s), 8);
    }
  }
#endif
}

/* Pins: the 161 pairs of molecules of pair2.dump (`rerun`), newton off and
 * on, have the energies, virial pressure tensors, per-atom energies and
 * forces of the earlier implementation (pair2.ref) to 1e-11 eV + 1e-10 |E|,
 * 1e-8 bar + 1e-11 of the largest diagonal pressure, 1e-10 eV and
 * 1e-9 eV/A; the pairs whose
 * centres are 10.898 A apart have an energy, those 10.899 A apart none
 * (the centre cutoff 10.8986 A).
 * Before the fix: newton on stopped the run. */
TEST_CASE("pair_style tadah: a DIMER potential gives the results of the "
          "earlier implementation for pairs of molecules", "[dimer][lammps]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  if (!lammps_has_atom_style_bond())
    TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE package)");
  tadah::core::PeriodicTable::initialize();
  // The reference: per snapshot, energy, pressure and the four atoms.
  struct Snap {
    double pe;
    std::array<double, 6> p;
    std::map<int, std::vector<double>> atom;
  };
  std::vector<Snap> ref;
  {
    std::ifstream in(kRef + "/pair2.ref");
    REQUIRE(in.is_open());
    for (std::string line; std::getline(in, line);) {
      if (line.empty() || line[0] == '#') continue;
      std::istringstream l(line);
      std::string w;
      l >> w;
      if (w == "snapshot") {
        Snap s;
        double step;
        l >> step >> s.pe;
        for (double &p : s.p) l >> p;
        ref.push_back(s);
      } else {
        std::vector<double> v;
        for (double x; l >> x;) v.push_back(x);
        ref.back().atom[std::stoi(w)] = v;
      }
    }
  }
  REQUIRE(ref.size() == 161);
  for (const std::string newton : {"off", "on"}) {
    DYNAMIC_SECTION("newton " << newton) {
      Setup s;
      s.newton = newton;
      const PairsResult pr = run_pairs(s);
      const auto &g = pr.global;
      const auto &atoms = pr.atoms;
      REQUIRE(g.size() == ref.size());
      REQUIRE(atoms.size() == ref.size());
      double de = 0, dp = 0, dea = 0, df = 0;
      for (std::size_t k = 0; k < ref.size(); ++k) {
        // The differences beyond 1e-11 eV + 1e-10 |E| and 1e-8 bar +
        // 1e-11 max|P_aa|, relative to those (at most 1 when they hold).
        const double pscale = std::max({std::fabs(ref[k].p[0]),
                                        std::fabs(ref[k].p[1]),
                                        std::fabs(ref[k].p[2])});
        de = std::max(de, std::fabs(g[k][1] - ref[k].pe) /
                              (1e-11 + 1e-10 * std::fabs(ref[k].pe)));
        for (int c = 0; c < 6; ++c)
          dp = std::max(dp, std::fabs(g[k][2 + c] - ref[k].p[c]) /
                                (1e-8 + 1e-11 * pscale));
        for (const auto &kv : ref[k].atom) {
          const std::vector<double> &a = atoms[k].at(kv.first);
          dea = std::max(dea, std::fabs(a[0] - kv.second[0]));
          for (int c = 1; c < 4; ++c)
            df = std::max(df, std::fabs(a[c] - kv.second[c]));
        }
      }
      INFO("largest |dE| / (1e-11 eV + 1e-10 |E|) " << de
           << ", |dP| / (1e-8 bar + 1e-11 max|P_aa|) " << dp
           << ", |d pe/atom| " << dea << " eV, |dF| " << df << " eV/A");
      CHECK(de <= 1.0);
      CHECK(dp <= 1.0);
      CHECK(dea <= 1e-10);
      CHECK(df <= 1e-9);
      // Snapshots 19 and 20 (centres 10.898 and 10.899 A apart, parallel).
      CHECK(std::fabs(g[18][1]) > 1e-6);
      CHECK(g[19][1] == 0.0);
    }
  }
#endif
}

/* Pins: pair_style tadah stops a DIMER run with an error that names the
 * atom IDs when a molecule is not two atoms at the bond length (1.1014 A,
 * within 0.1 A): a bond 1.3014 A long ("the diatomic molecule of atom IDs 3
 * 4: the bond is 1.3014 A long"); an atom bonded to two others ("atom ID 2
 * is bonded to 2 atom(s)"); atoms without bonds and molecule ID 0 ("atom
 * ID 1 has no bond and no molecule ID"); and the molecules of the bonds
 * found again with the bonds of one molecule deleted but molecule IDs set.
 * Before the fix: the bond length stopped the run with a C++ exception
 * ("i1-i2 bond is: 1.30..."), without atom IDs; an atom with two bonds took
 * the first; without bonds the bond partner of an atom that had none was
 * read (atom->bond_atom). */
TEST_CASE("pair_style tadah: a DIMER potential refuses molecules that are "
          "not two atoms at the bond length, naming the atom IDs",
          "[dimer][lammps]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  if (!lammps_has_atom_style_bond())
    TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE package)");
  tadah::core::PeriodicTable::initialize();
  Scratch tmp;
  const std::string data = tmp.file("molecules.data");
  using A = std::pair<int, std::array<double, 3>>;
  SECTION("a bond 0.2 A too long") {
    write_data(data,
               {A{1, {10, 10, 10}}, A{1, {11.1014, 10, 10}},
                A{2, {14, 10, 10}}, A{2, {15.3014, 10, 10}}},
               {{1, 2}, {3, 4}});
    const std::string err = run0_error(data);
    INFO(err);
    CHECK(contains(err, "the diatomic molecule of atom IDs 3 4: the bond "
                        "is 1.3014 A long"));
  }
  SECTION("an atom bonded to two") {
    write_data(data,
               {A{1, {10, 10, 10}}, A{1, {11.1014, 10, 10}},
                A{1, {12.2028, 10, 10}}},
               {{1, 2}, {2, 3}});
    const std::string err = run0_error(data);
    INFO(err);
    CHECK(contains(err, "is bonded to 2 atom(s) within three bonds; a "
                        "diatomic molecule of this potential has 2 atoms"));
  }
  SECTION("no bond and no molecule ID") {
    write_data(data,
               {A{0, {10, 10, 10}}, A{0, {11.1014, 10, 10}},
                A{0, {14, 10, 10}}, A{0, {15.1014, 10, 10}}},
               {});
    const std::string err = run0_error(data);
    INFO(err);
    CHECK(contains(err, "atom ID 1 has no bond and no molecule ID"));
  }
  SECTION("molecule IDs where the bonds are missing") {
    write_data(data,
               {A{1, {10, 10, 10}}, A{1, {11.1014, 10, 10}},
                A{2, {14, 10.3, 10}}, A{2, {15.1014, 10.3, 10}}},
               {{1, 2}, {3, 4}});
    LammpsRunner::LMPPtr lmp;
    std::vector<std::string> l = box_lines(data, Setup{});
    l.push_back("run 0 post no");
    REQUIRE(run_lines(lmp, l).empty());
    const double e = std::stod(LammpsRunner().get_variable(lmp, "e"));
    write_data(data,
               {A{1, {10, 10, 10}}, A{1, {11.1014, 10, 10}},
                A{2, {14, 10.3, 10}}, A{2, {15.1014, 10.3, 10}}},
               {{1, 2}});
    l = box_lines(data, Setup{});
    l.push_back("run 0 post no");
    const std::string err = run_lines(lmp, l);
    INFO(err);
    REQUIRE(err.empty());
    const double e2 = std::stod(LammpsRunner().get_variable(lmp, "e"));
    INFO("energy with both bonds " << num(e) << " eV, with one " << num(e2));
    CHECK(std::fabs(e) > 1e-4);
    CHECK(e2 == e);
  }
#endif
}

/* Pins: a two-species DIMER potential with BIAS (ATOM Nb Ta, an intercept
 * per species, BF_Polynomial2) on 27 Nb-Ta molecules in a periodic box
 * whose edges cut molecules gives the same energy, forces, per-atom
 * energies and virial with newton on and off (to 1e-12 relative), and its
 * per-atom energies sum to its energy.
 * Before the fix: newton on stopped the run. */
TEST_CASE("pair_style tadah: a two-species DIMER potential, newton on and off",
          "[dimer][lammps][multispecies_bias]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  if (!lammps_has_atom_style_bond())
    TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE package)");
  tadah::core::PeriodicTable::initialize();
  Scratch tmp;
  {
    std::ofstream o(tmp.file("nbta.dimer"));
    o << "POTENTIAL_FORMAT 1\n"
         "ATOM Nb Ta\nBIAS true\nNORM false\nDIMER true 1.1 true\n"
         "EAMFAST false\nINIT2B true\nTYPE2B D2_BP 3 3 * *\n"
         "CGRID2B 2.4 3.1 3.9\nSGRID2B 1.0 1.2 0.9\nRCTYPE2B Cut_Cos\n"
         "RCUT2B 5.0\nINITMB false\nMODEL M_BLR BF_Polynomial2\nWEIGHTS";
    std::size_t b = 0;
    for (std::size_t i = 0; i < 5; ++i)
      for (std::size_t ii = i; ii < 5; ++ii, ++b)
        o << " " << num(i == ii && i < 2 ? -3.0 - 0.8 * double(i)
                                          : 0.05 * std::sin(0.3 + 1.1 * double(b)));
    o << "\n";
  }
  {
    // 27 molecules on a 3x3x3 grid of 3.3 A in a 9.9 A box, the grid
    // shifted so that the edges cut molecules; Nb-Ta, alternately ordered.
    std::ofstream o(tmp.file("nbta.data"));
    o << "Nb-Ta molecules\n\n54 atoms\n2 atom types\n27 bonds\n1 bond types\n\n"
         "0 9.9 xlo xhi\n0 9.9 ylo yhi\n0 9.9 zlo zhi\n\nMasses\n\n"
         "1 180.94788\n2 92.90637\n\nAtoms # bond\n\n";
    int id = 0, m = 0;
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        for (int k = 0; k < 3; ++k, ++m) {
          const double th = 0.7 + 1.3 * m, ph = 0.4 + 2.1 * m;
          const double u[3] = {std::sin(th) * std::cos(ph),
                               std::sin(th) * std::sin(ph), std::cos(th)};
          const double c[3] = {3.3 * i + 0.2, 3.3 * j + 0.1, 3.3 * k + 0.25};
          for (int s = 0; s < 2; ++s) {
            const double h = (s == 0 ? -0.55 : 0.55);
            double x[3];
            for (int d = 0; d < 3; ++d) {
              x[d] = c[d] + h * u[d];
              x[d] -= 9.9 * std::floor(x[d] / 9.9);
            }
            o << ++id << " " << m + 1 << " " << ((m + s) % 2 + 1) << " "
              << num(x[0]) << " " << num(x[1]) << " " << num(x[2]) << "\n";
          }
        }
    o << "\nBonds\n\n";
    for (int b = 1; b <= 27; ++b)
      o << b << " 1 " << 2 * b - 1 << " " << 2 * b << "\n";
  }
  std::map<std::string, Result> res;
  for (const std::string newton : {"off", "on"}) {
    std::vector<std::string> l = {
        "units metal", "atom_style bond", "atom_modify map array",
        "boundary p p p", "newton " + newton,
        "read_data \"" + tmp.file("nbta.data") + "\"", "bond_style zero",
        "bond_coeff 1 1.1", "pair_style tadah",
        "pair_coeff * * \"" + tmp.file("nbta.dimer") + "\" Ta Nb",
        "neighbor 1.0 bin", "compute pea all pe/atom",
        "compute sa all stress/atom NULL virial",
        "compute vir all pressure NULL virial",
        "thermo_style custom step pe c_vir[1] c_vir[2] c_vir[3] c_vir[4] "
        "c_vir[5] c_vir[6]",
        "variable e equal pe",
        "dump d all custom 1 \"" + tmp.file("nbta_" + newton + ".dump") +
            "\" id c_pea fx fy fz c_sa[1] c_sa[2] c_sa[3] c_sa[4] c_sa[5] "
            "c_sa[6]",
        "dump_modify d sort id format float %.17g", "run 0 post no"};
    for (int k = 1; k <= 6; ++k)
      l.insert(l.end() - 3, "variable p" + std::to_string(k) +
                                " equal c_vir[" + std::to_string(k) + "]");
    LammpsRunner::LMPPtr lmp;
    const std::string err = run_lines(lmp, l);
    INFO("newton " << newton << ": " << err);
    REQUIRE(err.empty());
    Result r;
    r.pe = std::stod(LammpsRunner().get_variable(lmp, "e"));
    for (int k = 0; k < 6; ++k)
      r.p[k] = std::stod(
          LammpsRunner().get_variable(lmp, "p" + std::to_string(k + 1)));
    lmp.reset();
    r.atom = read_dump(tmp.file("nbta_" + newton + ".dump")).at(0);
    res[newton] = r;
  }
  const Result &off = res["off"], &on = res["on"];
  INFO("energy newton off " << num(off.pe) << " eV, on " << num(on.pe));
  REQUIRE(std::fabs(off.pe) > 1.0);
  CHECK(std::fabs(on.pe - off.pe) <= 1e-12 * std::fabs(off.pe));
  const Diff d = compare(off, on, 1);
  const double fscale = max_abs(off.atom, 1, 4);
  const double sscale = max_abs(off.atom, 4, 10);
  INFO("|dF| " << d.f << " of " << fscale << ", |d stress/atom| " << d.s
       << " of " << sscale << ", |d pe/atom| " << d.pe_atom);
  REQUIRE(fscale > 1e-3);
  CHECK(d.f <= 1e-12 * fscale);
  CHECK(d.s <= 1e-12 * sscale);
  CHECK(d.pe_atom <= 1e-12 * std::fabs(off.pe));
  double sum = 0.0;
  for (const auto &kv : on.atom) sum += kv.second[0];
  CHECK(std::fabs(sum - on.pe) <= 1e-12 * std::fabs(on.pe));
#endif
}

/* Pins: with a DIMER potential pair_style tadah asks LAMMPS for buffers of
 * its own reverse communication with newton off (comm_reverse_off 10: the
 * force, energy and virial of a ghost atom), and with a potential of atoms
 * (Tadah.Kr1, given by a second pair_coeff) for none (0).
 * Before the fix: comm_reverse_off stayed 0, so with newton off Comm::init
 * reserved no reverse-communication buffer for the 10 values per ghost
 * atom that compute_molecular_pairs sends: a processor that sends more
 * ghost atoms back than it receives (molecules beside an empty sub-domain)
 * wrote past its buffer. */
TEST_CASE("pair_style tadah: a DIMER potential reserves the buffers of its "
          "reverse communication with newton off", "[dimer][lammps]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  if (!lammps_has_atom_style_bond())
    TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE package)");
  tadah::core::PeriodicTable::initialize();
  LammpsRunner::LMPPtr lmp;
  const std::string err =
      run_lines(lmp, box_lines(kRef + "/box_dense.data", Setup{}));
  INFO("LAMMPS: " << err);
  REQUIRE(err.empty());
  REQUIRE(lmp->force->pair != nullptr);
  CHECK(lmp->force->pair->comm_reverse_off == 10);
  const std::string kr =
      std::string(TADAH_PUBLISHED_MLIPS_DIR) + "/Tadah.Kr1";
  std::string err2;
  try {
    lmp->input->one("pair_coeff * * \"" + kr + "\" Kr");
  } catch (const std::exception &e) {
    err2 = e.what();
  }
  INFO("pair_coeff with Tadah.Kr1: " << err2);
  REQUIRE(err2.empty());
  CHECK(lmp->force->pair->comm_reverse_off == 0);
#endif
}

/* Pins: under pair_style hybrid (tadah its one sub-style, newton off) the
 * hybrid style, by whose sizes Comm::init reserves the buffers, takes the
 * communication sizes of a DIMER potential: comm_reverse_off 10 and
 * comm_reverse 10 (the force, energy and virial of a ghost atom) and
 * comm_forward 1 (the other atom ID of an N2 molecule).
 * Before the fix: the hybrid style kept the sizes pair_style tadah had
 * before its pair_coeff (0). */
TEST_CASE("pair_style tadah: under pair_style hybrid a DIMER potential "
          "reserves the buffers of its communication", "[dimer][lammps]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  if (!lammps_has_atom_style_bond())
    TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE package)");
  tadah::core::PeriodicTable::initialize();
  std::vector<std::string> l = box_lines(kRef + "/box_dense.data", Setup{});
  for (std::string &line : l) {
    if (line == "pair_style tadah") line = "pair_style hybrid tadah";
    if (line.rfind("pair_coeff * * ", 0) == 0)
      line.insert(std::string("pair_coeff * * ").size(), "tadah ");
  }
  l.push_back("run 0 post no");
  LammpsRunner::LMPPtr lmp;
  const std::string err = run_lines(lmp, l);
  INFO("LAMMPS: " << err);
  REQUIRE(err.empty());
  const LAMMPS_NS::Pair *hybrid = lmp->force->pair;
  REQUIRE(lmp->force->pair_match("hybrid", 1) == hybrid);
  CHECK(hybrid->comm_reverse_off >= 10);
  CHECK(hybrid->comm_reverse >= 10);
  CHECK(hybrid->comm_forward >= 1);
#endif
}

/* Pins: pair_style tadah evaluates Tadah!N2 with the fused exact kernel
 * and says so in the log ("Tadah! DIMER potential: fused exact kernel
 * (D2_Blip, DM_Blip L 1, Cut_Cos, M_BLR BF_Polynomial2)"); Tadah!N2 with
 * NORM true, every mean 0 and every deviation 1 (the same model, of a form
 * the fused kernel does not take) with the general kernel, and the log says
 * why ("... general kernel (...: NORM is true)"). The two give the same
 * results to round-off, newton off and on: on box_dense.data the energy to
 * 1e-11 relative, the virial pressure tensor to 1e-12 of its largest
 * diagonal component, the per-atom energies to 1e-11 eV, the forces to
 * 2e-11 eV/A and the per-atom virials to 1e-12 of the largest; on the 161
 * pairs of molecules of pair2.dump the energies to 1e-12 eV + 1e-12 |E|,
 * the per-atom energies to 2e-12 eV, the forces to 2e-12 eV/A and the
 * per-atom virials to 1e-13 of the largest. Measured: the box energy
 * 7.3e-12 eV of 9.99 eV, 9.2e-13 eV per atom, 1.5e-12 eV/A, 1.5e-14 of the
 * largest per-atom virial; the pairs 2.4e-13 eV per atom, 2.2e-13 eV/A.
 * Before the fix: one kernel for every DIMER potential, no log line. */
TEST_CASE("pair_style tadah: the fused DIMER kernel gives the results of the "
          "general kernel", "[dimer][lammps][fused]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  if (!lammps_has_atom_style_bond())
    TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE package)");
  tadah::core::PeriodicTable::initialize();
  Scratch tmp;
  const std::string general = tmp.file("tadah.n2.norm");
  {
    std::ifstream in(kN2);
    REQUIRE(in.is_open());
    std::ofstream o(general);
    for (std::string line; std::getline(in, line);)
      if (line.rfind("NORM", 0) != 0) o << line << "\n";
    o << "NORM true\nNMEAN";
    for (int i = 0; i < 12; ++i) o << " 0";
    o << "\nNSTDEV";
    for (int i = 0; i < 12; ++i) o << " 1";
    o << "\n";
  }
  auto read = [](const std::string &path) {
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
  };
  for (const std::string newton : {"off", "on"}) {
    DYNAMIC_SECTION("newton " << newton) {
      Setup sf, sg;
      sf.newton = sg.newton = newton;
      sf.log = tmp.file("fused_" + newton + ".log");
      sg.log = tmp.file("general_" + newton + ".log");
      sg.pot = general;
      {
        const Result f = run_box(sf), g = run_box(sg);
        const std::string lf = read(sf.log), lg = read(sg.log);
        INFO("log of Tadah!N2:\n" << lf);
        CHECK(contains(lf, "Tadah! DIMER potential: fused exact kernel "
                           "(D2_Blip, DM_Blip L 1, Cut_Cos, M_BLR "
                           "BF_Polynomial2)"));
        INFO("log of Tadah!N2 with NORM true:\n" << lg);
        CHECK(contains(lg, "Tadah! DIMER potential: general kernel (the "
                           "descriptors and the gradient of the model; the "
                           "fused exact kernel does not take this potential: "
                           "NORM is true)"));
        const Diff d = compare(g, f, 1);
        const double pscale = std::max(
            {std::fabs(g.p[0]), std::fabs(g.p[1]), std::fabs(g.p[2])});
        const double sscale = max_abs(g.atom, 4, 10);
        INFO("box_dense: energy " << num(f.pe) << " eV (general "
             << num(g.pe) << "), |dP| " << d.p << " bar of " << pscale
             << ", |d pe/atom| " << d.pe_atom << " eV, |dF| " << d.f
             << " eV/A, |d stress/atom| " << d.s << " of " << sscale);
        REQUIRE(std::fabs(g.pe) > 1.0);
        CHECK(d.pe <= 1e-11 * std::fabs(g.pe));
        CHECK(d.p <= 1e-12 * pscale);
        CHECK(d.pe_atom <= 1e-11);
        CHECK(d.f <= 2e-11);
        CHECK(d.s <= 1e-12 * sscale);
      }
      {
        const PairsResult f = run_pairs(sf), g = run_pairs(sg);
        REQUIRE(f.global.size() == 161);
        REQUIRE(g.global.size() == 161);
        REQUIRE(f.atoms.size() == 161);
        REQUIRE(g.atoms.size() == 161);
        double de = 0, dea = 0, df = 0, ds = 0, sscale = 0;
        for (std::size_t k = 0; k < 161; ++k) {
          de = std::max(de, std::fabs(f.global[k][1] - g.global[k][1]) /
                                (1e-12 + 1e-12 * std::fabs(g.global[k][1])));
          for (const auto &kv : g.atoms[k]) {
            const std::vector<double> &a = f.atoms[k].at(kv.first);
            const std::vector<double> &b = kv.second;
            dea = std::max(dea, std::fabs(a[0] - b[0]));
            for (int c = 1; c < 4; ++c) df = std::max(df, std::fabs(a[c] - b[c]));
            for (int c = 4; c < 10; ++c) {
              ds = std::max(ds, std::fabs(a[c] - b[c]));
              sscale = std::max(sscale, std::fabs(b[c]));
            }
          }
        }
        INFO("pair2: largest |dE| / (1e-12 eV + 1e-12 |E|) " << de
             << ", |d pe/atom| " << dea << " eV, |dF| " << df
             << " eV/A, |d stress/atom| " << ds << " of " << sscale);
        CHECK(de <= 1.0);
        CHECK(dea <= 2e-12);
        CHECK(df <= 2e-12);
        CHECK(ds <= 1e-13 * sscale);
      }
    }
  }
#endif
}

#ifdef TADAH_ENABLE_SOLVERS
namespace {

/* A model of pairs of N2 molecules for the potentials without the DIMER
 * key: 0.001 eV per atom of each pair whose centres are within 12 - 1.1014
 * A, no forces. */
class ConstantPairModel final : public tadah::MolecularPairModel {
public:
  const tadah::MoleculeKind &kind() const override { return kind_; }
  double rcut_centre() const override { return 12.0 - 1.1014; }
  const std::vector<std::pair<int, int>> &site_pairs() const override {
    return pairs_;
  }
  std::string description() const override { return "constant test model"; }
  bool compute(const double *, const int *, double *e, double *f) override {
    for (int s = 0; s < 4; ++s) e[s] = 0.001;
    for (int c = 0; c < 18; ++c) f[c] = 0.0;
    return true;
  }
  static bool evaluates(const tadah::LammpsTadah &lt) { return !lt.dimer; }
  static std::unique_ptr<tadah::MolecularPairModel> make(tadah::LammpsTadah &) {
    return std::make_unique<ConstantPairModel>();
  }

private:
  tadah::DiatomicKind kind_{1.1014, 0.1};
  std::vector<std::pair<int, int>> pairs_{{0, 1}, {2, 3}, {0, 2},
                                          {1, 3}, {0, 3}, {1, 2}};
};

}  // namespace
#endif

/* Pins: pair_style tadah evaluates a potential with the model of pairs of
 * molecules that pair_coeff chose, not by its DIMER key: with a test model
 * (ConstantPairModel, 0.001 eV per atom of each pair of molecules) chosen
 * for Tadah!N2 with DIMER false, the energy of box_dense.data is 0.004 eV
 * times its 21947 pairs of molecules within the centre cutoff (periodic
 * images included), the per-atom energies sum to it, newton off and on.
 * Before the fix: compute() and init_style() took the kernel by the DIMER
 * key, so the potential ran as a potential of atoms (with newton off
 * refused: "requires newton pair on"). */
TEST_CASE("pair_style tadah: a potential runs with the model of pairs of "
          "molecules pair_coeff chose", "[dimer][lammps][molecular_pair]") {
#ifndef TADAH_ENABLE_SOLVERS
  TADAH_SKIP("pair_style tadah is not built (TADAH_ENABLE_SOLVERS OFF)");
#else
  if (!lammps_has_atom_style_bond())
    TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE package)");
  tadah::core::PeriodicTable::initialize();
  Scratch tmp;
  const std::string pot = tmp.file("tadah.n2.atoms");
  {
    std::ifstream in(kN2);
    REQUIRE(in.is_open());
    std::ofstream o(pot);
    for (std::string line; std::getline(in, line);)
      if (line.rfind("DIMER", 0) != 0) o << line << "\n";
    o << "DIMER false 0 false\n";
  }
  const tadah::ScopedMolecularPairModel scoped(
      {"constant test model", &ConstantPairModel::evaluates,
       &ConstantPairModel::make});
  for (const std::string newton : {"off", "on"}) {
    DYNAMIC_SECTION("newton " << newton) {
      Setup s;
      s.newton = newton;
      s.pot = pot;
      const Result r = run_box(s);
      INFO("energy " << num(r.pe) << " eV");
      CHECK(std::fabs(r.pe - 0.004 * 21947) <= 1e-9);
      double sum = 0.0;
      for (const auto &kv : r.atom) sum += kv.second[0];
      CHECK(std::fabs(sum - r.pe) <= 1e-9);
    }
  }
#endif
}
