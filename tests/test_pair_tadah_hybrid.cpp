// SPDX-License-Identifier: LGPL-2.1-or-later
// test_pair_tadah_hybrid.cpp
//
// pair_style tadah as the one sub-style of pair_style hybrid against
// pair_style tadah alone, in an in-process serial LAMMPS (LammpsRunner).
// pair_style hybrid takes the flags of its sub-styles when pair_style is
// set (PairHybrid::flags()), before a pair_coeff loads the Tadah! potential
// that decides them: single_enable (single() serves a linear two-body
// potential only) and no_virial_fdotr_compute (a DIMER potential tallies
// its virial per pair of atoms).
//
// A build without TADAH_ENABLE_SOLVERS has no pair_style tadah and no case
// of this file; a LAMMPS without the MOLECULE package has no atom_style bond,
// and the DIMER case skips.

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/runners.h>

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
const std::string kPots = TADAH_LAMMPS_POTS_DIR;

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
          ("tadah_hybrid_" + std::to_string(::getpid()) + "_" +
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

bool contains(const std::string &s, const std::string &part) {
  return s.find(part) != std::string::npos;
}

/* @p lines with pair_style tadah made the one sub-style of pair_style
 * hybrid: "pair_style tadah" and "pair_coeff * * ..." become
 * "pair_style hybrid tadah" and "pair_coeff * * tadah ...". */
std::vector<std::string> under_hybrid(std::vector<std::string> lines) {
  for (std::string &line : lines) {
    if (line == "pair_style tadah") line = "pair_style hybrid tadah";
    if (line.rfind("pair_coeff * * ", 0) == 0)
      line.insert(std::string("pair_coeff * * ").size(), "tadah ");
  }
  return lines;
}

bool lammps_has_atom_style_bond() {
  std::string error;
  const auto lmp = LammpsRunner().create_instance(
      {"lmp", "-log", "none", "-screen", "none"}, &error);
  if (!lmp)
    throw std::runtime_error("no LAMMPS instance to look up atom_style "
                             "bond in: " + error);
  return lammps_has_style(lmp.get(), "atom", "bond") != 0;
}

/* The energy and the virial pressure tensor of `run 0` of Tadah!N2 on the
 * 256 molecules of box_dense.data. */
struct Thermo {
  double pe = 0.0;
  std::array<double, 6> p{};
};

Thermo run_dimer_box(const std::string &newton, bool hybrid) {
  std::vector<std::string> l = {
      "units metal", "atom_style bond", "atom_modify map array",
      "boundary p p p", "newton " + newton,
      "read_data \"" + kRef + "/box_dense.data\"", "bond_style zero",
      "bond_coeff 1 1.1014", "pair_style tadah",
      "pair_coeff * * \"" + kN2 + "\" N", "neighbor 2.0 bin",
      "compute vir all pressure NULL virial",
      "thermo_style custom step pe c_vir[1] c_vir[2] c_vir[3] c_vir[4] "
      "c_vir[5] c_vir[6]",
      "variable e equal pe"};
  for (int k = 1; k <= 6; ++k)
    l.push_back("variable p" + std::to_string(k) + " equal c_vir[" +
                std::to_string(k) + "]");
  l.push_back("run 0 post no");
  if (hybrid) l = under_hybrid(l);
  LammpsRunner::LMPPtr lmp;
  const std::string err = run_lines(lmp, l);
  INFO("newton " << newton << (hybrid ? ", under hybrid" : "") << ": "
       << err);
  REQUIRE(err.empty());
  Thermo t;
  LammpsRunner runner;
  t.pe = std::stod(runner.get_variable(lmp, "e"));
  for (int k = 0; k < 6; ++k)
    t.p[k] = std::stod(runner.get_variable(lmp, "p" + std::to_string(k + 1)));
  return t;
}

/* 54 Ta atoms (bcc, a = 3.3 A, 3x3x3 cells, every atom moved off its site)
 * with the potential @p pot; then @p tail. */
std::vector<std::string> ta_lines(const std::string &pot,
                                  const std::vector<std::string> &tail) {
  std::vector<std::string> l = {
      "units metal", "boundary p p p", "atom_modify map array",
      "lattice bcc 3.3", "region box block 0 3 0 3 0 3",
      "create_box 1 box", "create_atoms 1 box", "mass 1 180.94788",
      "displace_atoms all random 0.1 0.1 0.1 4271 units box",
      "pair_style tadah", "pair_coeff * * \"" + pot + "\" Ta",
      "neighbor 1.0 bin"};
  l.insert(l.end(), tail.begin(), tail.end());
  return l;
}

/* `compute pair/local` of each pair's energy and force, summed over the
 * pairs (the energy and the sum of |F|): "" and the sums, or the error. */
struct LocalSums {
  std::string err;
  double e = 0.0, f = 0.0;
};

LocalSums pair_local(const std::string &pot, bool hybrid) {
  std::vector<std::string> l = ta_lines(
      pot, {"compute pl all pair/local eng force",
            "compute se all reduce sum c_pl[1] inputs local",
            "compute sf all reduce sumabs c_pl[2] inputs local",
            "thermo_style custom step pe c_se c_sf",
            "variable e equal c_se", "variable f equal c_sf",
            "run 0 post no"});
  if (hybrid) l = under_hybrid(l);
  LammpsRunner::LMPPtr lmp;
  LocalSums s;
  s.err = run_lines(lmp, l);
  if (s.err.empty()) {
    LammpsRunner runner;
    s.e = std::stod(runner.get_variable(lmp, "e"));
    s.f = std::stod(runner.get_variable(lmp, "f"));
  }
  return s;
}

/* `pair_write 1 1` of 40 distances from 2.5 to 6 A: "" and the table's
 * text, or the error. */
std::pair<std::string, std::string> pair_write(const std::string &pot,
                                               bool hybrid) {
  Scratch tmp;
  const std::string table = tmp.file("ta.table");
  std::vector<std::string> l = ta_lines(
      pot, {"pair_write 1 1 40 r 2.5 6.0 \"" + table + "\" TA"});
  if (hybrid) l = under_hybrid(l);
  LammpsRunner::LMPPtr lmp;
  const std::string err = run_lines(lmp, l);
  lmp.reset();
  std::string text;
  if (err.empty()) {
    std::ifstream in(table);
    std::ostringstream o;
    o << in.rdbuf();
    text = o.str();
    // The header names the pair style: compare the rows only.
    const auto rows = text.find("\nTA\n");
    text = rows == std::string::npos ? text : text.substr(rows);
  }
  return {err, text};
}

}  // namespace

/* Pins: a DIMER potential (the published Tadah!N2 on the 256 molecules of
 * box_dense.data) under pair_style hybrid gives the energy and the virial
 * pressure tensor of the potential alone, to 1e-12 relative (energy) and
 * 1e-12 of the largest diagonal component (pressure), with newton off and
 * on. With newton on the hybrid style keeps no_virial_fdotr_compute 0 and
 * takes the virial as F dot r over the local and ghost atoms, which is the
 * virial tallied per pair: compute_molecular_pairs puts each pair's forces
 * on the images of the atoms whose positions it used. Measured: |dP| 0
 * with newton off, 4.2e-8 bar of 2.0e6 bar with newton on.
 * Before the change: passes as well (a pin). */
TEST_CASE("pair_style tadah: under pair_style hybrid a DIMER potential "
          "gives the pressure of the potential alone, newton on and off",
          "[dimer][lammps][hybrid]") {
  if (!lammps_has_atom_style_bond())
    TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE package)");
  tadah::core::PeriodicTable::initialize();
  for (const std::string newton : {"off", "on"}) {
    const Thermo alone = run_dimer_box(newton, false);
    const Thermo hybrid = run_dimer_box(newton, true);
    const double pscale = std::max({std::fabs(alone.p[0]),
                                    std::fabs(alone.p[1]),
                                    std::fabs(alone.p[2])});
    double dp = 0.0;
    for (int k = 0; k < 6; ++k)
      dp = std::max(dp, std::fabs(hybrid.p[k] - alone.p[k]));
    INFO("newton " << newton << ": energy alone " << num(alone.pe)
         << " eV, under hybrid " << num(hybrid.pe) << " eV; pressure xx yy "
         "zz alone " << num(alone.p[0]) << " " << num(alone.p[1]) << " "
         << num(alone.p[2]) << " bar, under hybrid " << num(hybrid.p[0])
         << " " << num(hybrid.p[1]) << " " << num(hybrid.p[2])
         << " bar; |dP| " << dp << " bar");
    REQUIRE(std::fabs(alone.pe) > 1.0);
    REQUIRE(pscale > 1.0);
    CHECK(std::fabs(hybrid.pe - alone.pe) <= 1e-12 * std::fabs(alone.pe));
    CHECK(dp <= 1e-12 * pscale);
  }
}

/* Pins: under pair_style hybrid the callers of single() see what they see
 * with pair_style tadah alone: with a linear two-body potential
 * (ta_lj_cutcos.tadah) `compute pair/local eng force` gives the same sums
 * of the pair energies and of |F| (to 1e-12 relative), and `pair_write`
 * the same rows; with a many-body potential (the Quick Start potential,
 * ta_quickstart_blip_env.tadah), of which single() would serve the pair
 * term alone, both are refused ("does not support"), compute pair/local at
 * `run 0`. Under hybrid the refusal comes from PairHybrid::single(), which
 * reads the sub-style's single_enable at each call.
 * Before the change: passes as well (a pin). */
TEST_CASE("pair_style tadah: under pair_style hybrid compute pair/local and "
          "pair_write see what they see with the potential alone",
          "[pair_tadah][lammps][hybrid]") {
  tadah::core::PeriodicTable::initialize();
  SECTION("a linear two-body potential: the same values") {
    const std::string pot = kPots + "/ta_lj_cutcos.tadah";
    const LocalSums alone = pair_local(pot, false);
    const LocalSums hybrid = pair_local(pot, true);
    INFO("compute pair/local alone: " << alone.err << " sums " << num(alone.e)
         << " eV, " << num(alone.f) << "; under hybrid: " << hybrid.err
         << " sums " << num(hybrid.e) << " eV, " << num(hybrid.f));
    REQUIRE(alone.err.empty());
    REQUIRE(hybrid.err.empty());
    REQUIRE(std::fabs(alone.e) > 1.0);
    REQUIRE(std::fabs(alone.f) > 1.0);
    CHECK(std::fabs(hybrid.e - alone.e) <= 1e-12 * std::fabs(alone.e));
    CHECK(std::fabs(hybrid.f - alone.f) <= 1e-12 * std::fabs(alone.f));
    const auto wa = pair_write(pot, false);
    const auto wh = pair_write(pot, true);
    INFO("pair_write alone: " << wa.first << "; under hybrid: " << wh.first);
    REQUIRE(wa.first.empty());
    REQUIRE(wh.first.empty());
    REQUIRE(wa.second.size() > 100);
    CHECK(wh.second == wa.second);
  }
  SECTION("a many-body potential: refused") {
    const std::string pot = kPots + "/ta_quickstart_blip_env.tadah";
    for (const bool hybrid : {false, true}) {
      const LocalSums pl = pair_local(pot, hybrid);
      INFO((hybrid ? "under hybrid" : "alone") << ": compute pair/local: "
           << pl.err);
      CHECK(contains(pl.err, "does not support"));
      CHECK(contains(pl.err, "'run 0 post no'"));
      const auto w = pair_write(pot, hybrid);
      INFO((hybrid ? "under hybrid" : "alone") << ": pair_write: "
           << w.first);
      CHECK(contains(w.first, "does not support"));
    }
  }
}
#endif  // TADAH_ENABLE_SOLVERS
