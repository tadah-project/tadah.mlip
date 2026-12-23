// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah expand (ExpandEngine) on the synthetic bcc table of
// models/tests/synthetic_setfl.h: the tables it refuses, its keys, the
// potential it writes (loaded and evaluated by tadah predict), its report
// and its run time.
#include "catch2/catch.hpp"

#include "../../models/tests/synthetic_setfl.h"

#include <tadah/core/key_notice.h>
#include <tadah/core/logger.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/engines/expand_engine.h>
#include <tadah/mlip/engines/predict_engine.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>
#include <tadah/models/eam/eam_expand.h>
#include <tadah/models/eam/eam_setfl_io.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using Catch::Matchers::Contains;
using tadah::core::Element;
using tadah::core::IgnoredKeyNoticeCapture;
using tadah::core::PeriodicTable;
using tadah::mlip::Atom;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;
using tadah::mlip::Task;
namespace fs = std::filesystem;
namespace ex = tadah::models::eam_expand;

struct ScratchCwd {
  fs::path old_cwd, dir;
  ScratchCwd() {
    static int counter = 0;
    old_cwd = fs::current_path();
    dir = fs::temp_directory_path() /
          ("tadah_expand_" + std::to_string(::getpid()) + "_" +
           std::to_string(counter++));
    fs::create_directories(dir);
    fs::current_path(dir);
  }
  ~ScratchCwd() {
    fs::current_path(old_cwd);
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
};

using KV = std::unordered_map<std::string, std::vector<std::string>>;

/* What TaskFactory gets from the command line. */
struct CommandInput : tadah::mlip::ITaskInput {
  std::string task;
  KV kv;
  CommandInput(std::string t, KV k) : task(std::move(t)), kv(std::move(k)) {}
  std::string getTaskName() const override { return task; }
  KV getKeyValueData() const override { return kv; }
};

/* What a run of tadah expand with the options @p kv printed (the report
 * and the WARNINGs), or the message it threw ("" if none). */
struct Run {
  std::string out, error;
};
Run expand(const KV &kv) {
  Run r;
  auto &log = tadah::core::Logger::instance();
  const auto level = log.getLogLevel();
  log.setLogLevel(tadah::core::LogLevel::WARNING);
  std::ostringstream captured;
  std::streambuf *cout_buf = std::cout.rdbuf(captured.rdbuf());
  std::streambuf *cerr_buf = std::cerr.rdbuf(captured.rdbuf());
  try {
    IgnoredKeyNoticeCapture quiet;
    for (Task &t : tadah::mlip::TaskFactory().createTasksFromInput(
             CommandInput("EXPAND", kv))) {
      tadah::mlip::engines::ExpandEngine e;
      e.validate(t);
      if (e.run(t) != EXIT_SUCCESS) r.error = "exit status not 0";
    }
  } catch (const std::exception &e) {
    r.error = e.what();
  }
  std::cout.rdbuf(cout_buf);
  std::cerr.rdbuf(cerr_buf);
  log.setLogLevel(level);
  r.out = captured.str();
  return r;
}

/* The predicted energies of energy.pred (Index, True Energy, Pred Energy
 * after a title line). */
std::vector<double> predicted_energies(const std::string &file) {
  std::ifstream in(file);
  std::string line;
  std::getline(in, line);
  std::vector<double> out;
  while (std::getline(in, line)) {
    std::istringstream ls(line);
    double index = 0, truth = 0, pred = 0;
    if (ls >> index >> truth >> pred) out.push_back(pred);
  }
  return out;
}

/* The EAM energy of @p st with the synthetic table's functions, by a sum
 * over the periodic images within the cutoff (an orthorhombic cell). */
double table_energy(const Structure &st, double L) {
  const double rc = synthetic_setfl::kRcut;
  const int img = static_cast<int>(std::ceil(rc / L));
  double e = 0.0;
  for (std::size_t i = 0; i < st.atoms.size(); ++i) {
    double rho = 0.0;
    for (std::size_t j = 0; j < st.atoms.size(); ++j)
      for (int a = -img; a <= img; ++a)
        for (int b = -img; b <= img; ++b)
          for (int c = -img; c <= img; ++c) {
            if (i == j && a == 0 && b == 0 && c == 0) continue;
            double d2 = 0.0;
            const int n[3] = {a, b, c};
            for (int k = 0; k < 3; ++k) {
              const double dx =
                  st.atoms[j].position[k] + n[k] * L - st.atoms[i].position[k];
              d2 += dx * dx;
            }
            const double r = std::sqrt(d2);
            if (r >= rc) continue;
            e += 0.5 * synthetic_setfl::phi(r);
            rho += synthetic_setfl::rho(r);
          }
    e += synthetic_setfl::F(rho);
  }
  return e;
}

/* The lines of @p out after the line that starts with @p row, up to the
 * next line that does not start with four spaces. */
std::vector<std::string> lines_under(const std::string &out,
                                     const std::string &row) {
  std::istringstream lines(out);
  std::string line;
  std::vector<std::string> under;
  bool in = false;
  while (std::getline(lines, line)) {
    if (in && line.rfind("    ", 0) != 0) break;
    if (in) under.push_back(line);
    if (line.rfind(row, 0) == 0) in = true;
  }
  return under;
}

}  // namespace

/* Pins: tadah expand refuses a funcfl table and a table of two elements,
 * naming them, and writes no potential.
 * Before the change: there is no command tadah expand; the reader named a
 * multi-element fit of another command as planned. */
TEST_CASE("tadah expand refuses a funcfl table and a multi-element table",
          "[expand][refusals]") {
  PeriodicTable::initialize();
  ScratchCwd cwd;
  synthetic_setfl::Options funcfl;
  funcfl.funcfl = true;
  synthetic_setfl::write("Ta.eam", funcfl);
  Run r = expand({{"eam", {"Ta.eam"}}});
  CHECK_THAT(r.error, Contains("funcfl") && Contains("Ta.eam") &&
                          Contains("only setfl files"));
  synthetic_setfl::Options two;
  two.ntypes = 2;
  synthetic_setfl::write("TaNb.eam.alloy", two);
  r = expand({{"eam", {"TaNb.eam.alloy"}}});
  CHECK_THAT(r.error, Contains("TaNb.eam.alloy") &&
                          Contains("declares 2 element types") &&
                          Contains("only single-element setfl files"));
  CHECK_FALSE(r.error.find("refit") != std::string::npos);
  CHECK_FALSE(fs::exists("pot.tadah"));
}

/* Pins: a table whose header gives no crystal of fcc, bcc or hcp with a
 * positive lattice constant is refused, naming LATTICE, and never expanded
 * on a lattice of the program's choice; with LATTICE it is expanded as the
 * table with the same crystal in its header; LATTICE beside a header that
 * gives a crystal is refused, naming both. A header that writes the
 * crystal in capitals ("BCC") gives it as "bcc" does: the potential is
 * that of the table with "bcc", and LATTICE beside it is refused quoting
 * the header as written ("'BCC' 3.3").
 * Before the change: there is no command tadah expand. Before the reader
 * put the label in lower case: the table with "BCC" was refused as a
 * header that gives no crystal. */
TEST_CASE("tadah expand takes the crystal from the header or from LATTICE",
          "[expand][lattice]") {
  PeriodicTable::initialize();
  ScratchCwd cwd;
  synthetic_setfl::Options none;
  none.record = "73 180.95 0 none";
  synthetic_setfl::write("none.eam.alloy", none);
  synthetic_setfl::write("bcc.eam.alloy");
  synthetic_setfl::Options upper;
  upper.record = "73 180.95 3.3 BCC";
  synthetic_setfl::write("upper.eam.alloy", upper);

  Run r = expand({{"eam", {"none.eam.alloy"}}});
  CHECK_THAT(r.error, Contains("none.eam.alloy") && Contains("LATTICE") &&
                          Contains("'none' 0"));
  CHECK_FALSE(fs::exists("pot.tadah"));

  r = expand({{"eam", {"none.eam.alloy"}},
              {"lattice", {"bcc", "3.3"}},
              {"outfile", {"lattice.tadah"}}});
  REQUIRE(r.error.empty());
  r = expand({{"eam", {"bcc.eam.alloy"}}, {"outfile", {"header.tadah"}}});
  REQUIRE(r.error.empty());
  const auto text = [](const std::string &f) {
    std::ifstream in(f);
    std::string all((std::istreambuf_iterator<char>(in)), {});
    return all.substr(all.find("ATOM"));  // the key lines
  };
  CHECK(text("lattice.tadah") == text("header.tadah"));
  r = expand({{"eam", {"upper.eam.alloy"}}, {"outfile", {"upper.tadah"}}});
  REQUIRE(r.error.empty());
  CHECK(text("upper.tadah") == text("header.tadah"));

  r = expand({{"eam", {"bcc.eam.alloy"}}, {"lattice", {"fcc", "4.1"}}});
  CHECK_THAT(r.error, Contains("'bcc' 3.3") && Contains("LATTICE"));
  r = expand({{"eam", {"upper.eam.alloy"}}, {"lattice", {"fcc", "4.1"}}});
  CHECK_THAT(r.error, Contains("'BCC' 3.3") && Contains("LATTICE"));
}

/* Pins: each key's value outside its range, and a key that is no key of
 * tadah expand, are refused naming the key, before the table is read.
 * Before the change: there is no command tadah expand. */
TEST_CASE("tadah expand refuses values out of range and keys of other "
          "commands",
          "[expand][keys]") {
  PeriodicTable::initialize();
  ScratchCwd cwd;
  synthetic_setfl::write("bcc.eam.alloy");
  const std::vector<std::pair<KV, std::string>> cases = {
      {{{"scan", {"0.05", "1.1"}}}, "SCAN 0.05 1.1: SCAN takes"},
      {{{"scan", {"1.1", "0.9"}}}, "SCAN 1.1 0.9: SCAN takes"},
      {{{"maxbasis", {"4"}}}, "MAXBASIS 4: MAXBASIS takes"},
      {{{"maxbasis", {"5000"}}}, "MAXBASIS 5000: MAXBASIS takes"},
      {{{"tolerance", {"0", "1e-3"}}}, "TOLERANCE 0 1e-3: TOLERANCE takes"},
      {{{"lattice", {"dia", "5.4"}}}, "LATTICE dia 5.4: LATTICE takes"},
      {{{"rcut2b", {"4.0"}}}, "tadah expand takes no key RCUT2B"},
      {{{"eam", {}}}, "no table: EAM <file> (--eam) names"}};
  for (const auto &c : cases) {
    KV kv = c.first;
    if (!kv.count("eam")) kv["eam"] = {"bcc.eam.alloy"};
    const Run r = expand(kv);
    INFO(c.second);
    CHECK_THAT(r.error, Contains(c.second));
  }
  CHECK_FALSE(fs::exists("pot.tadah"));
}

/* Pins: the potential tadah expand writes loads in tadah predict, and the
 * energies it predicts are those of the table: of the bcc crystal over the
 * scan and of a crystal with displaced atoms, within the energy tolerance
 * per atom (1e-4 eV/atom); the report gives each function's size and
 * errors, the scan's errors and the checks, and the run takes less than
 * 10 s.
 * Before the change: there is no command tadah expand. */
TEST_CASE("tadah expand writes a potential that tadah predict evaluates as "
          "the table, in less than 10 s",
          "[expand][predict][time]") {
  PeriodicTable::initialize();
  ScratchCwd cwd;
  synthetic_setfl::Options big;
  big.points = 5000;
  synthetic_setfl::write("bcc.eam.alloy", big);

  const auto t0 = std::chrono::steady_clock::now();
  const Run r = expand({{"eam", {"bcc.eam.alloy"}}});
  const double seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - t0)
          .count();
  REQUIRE(r.error.empty());
  CHECK(seconds < 10.0);
  REQUIRE(fs::exists("pot.tadah"));
  INFO(r.out);
  CHECK_THAT(r.out, Contains("bcc.eam.alloy: Ta, bcc a0 = 3.3 A"));
  CHECK_THAT(r.out, Contains("  phi ") && Contains("  rho ") &&
                        Contains("  F "));
  CHECK_THAT(r.out, Contains("Scan: largest energy error"));
  CHECK_THAT(r.out, Contains("held    phi falls and is convex below r_min"));
  CHECK_THAT(r.out, Contains("Wrote pot.tadah"));
  CHECK(r.out.find("WARNING") == std::string::npos);

  // The bcc crystal (2-atom cell) over the scan, and a 3x3x3 supercell with
  // displaced atoms.
  StructureDB db;
  std::vector<double> want;
  for (double s : {0.75, 0.85, 0.95, 1.0, 1.05, 1.1}) {
    const double a = s * 3.3;
    Structure st;
    st.cell.load(a, 0.0, 0.0, 0.0, a, 0.0, 0.0, 0.0, a);
    st.add_atom(Atom(Element("Ta"), 0.0, 0.0, 0.0, 0.0, 0.0, 0.0));
    st.add_atom(Atom(Element("Ta"), a / 2, a / 2, a / 2, 0.0, 0.0, 0.0));
    want.push_back(table_energy(st, a));
    db.add(st);
  }
  {
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> u(-0.15, 0.15);
    const double a = 3.3, L = 3 * a;
    Structure st;
    st.cell.load(L, 0.0, 0.0, 0.0, L, 0.0, 0.0, 0.0, L);
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        for (int k = 0; k < 3; ++k)
          for (double h : {0.0, 0.5}) {
            st.add_atom(Atom(Element("Ta"), (i + h) * a + u(rng),
                             (j + h) * a + u(rng), (k + h) * a + u(rng), 0.0,
                             0.0, 0.0));
          }
    want.push_back(table_energy(st, L));
    db.add(st);
  }
  db.dump_to_file("db.tadah", false);
  {
    IgnoredKeyNoticeCapture quiet;
    for (Task &t : tadah::mlip::TaskFactory().createTasksFromInput(
             CommandInput("PREDICT", {{"potential", {"pot.tadah"}},
                                      {"dbfile", {"db.tadah"}}})))
      tadah::mlip::engines::PredictEngine().run(t);
  }
  const std::vector<double> got = predicted_energies("energy.pred");
  REQUIRE(got.size() == want.size());
  const std::vector<std::size_t> atoms = {2, 2, 2, 2, 2, 2, 54};
  for (std::size_t i = 0; i < got.size(); ++i) {
    INFO("structure " << i << ": predicted " << got[i] << ", table "
                      << want[i] / atoms[i]);
    // energy.pred holds energies per atom
    CHECK(std::fabs(got[i] - want[i] / atoms[i]) < 1e-4);
  }
}

/* Pins: the WARNING of a potential that misses TOLERANCE says so in the
 * potential's own terms, the energy error per atom on the scan, naming the
 * a/a0 where it exceeds the energy tolerance, and the force error, naming
 * TOLERANCE and MAXBASIS; a potential within TOLERANCE has no WARNING,
 * also when a function misses its own targets (at MAXBASIS 96 the pair
 * function does).
 * Before the fix: a WARNING per function that missed its own targets, on
 * potentials within TOLERANCE too. */
TEST_CASE("tadah expand warns when the potential misses TOLERANCE",
          "[expand][maxbasis][warning]") {
  PeriodicTable::initialize();
  ScratchCwd cwd;
  synthetic_setfl::write("bcc.eam.alloy");
  Run r = expand({{"eam", {"bcc.eam.alloy"}}, {"maxbasis", {"8"}}});
  REQUIRE(r.error.empty());
  INFO(r.out);
  CHECK_THAT(r.out, Contains("WARNING: tadah expand: the potential misses "
                             "TOLERANCE: its energy error per atom exceeds "
                             "0.1 meV/atom at a/a0 from 0.75 to ") &&
                        Contains(" of the scan, whose bounds SCAN gives") &&
                        Contains("(MAXBASIS = 8;"));
  CHECK(fs::exists("pot.tadah"));

  r = expand({{"eam", {"bcc.eam.alloy"}}, {"maxbasis", {"96"}}});
  REQUIRE(r.error.empty());
  INFO(r.out);
  CHECK_THAT(r.out, Contains("  phi     96 "));
  CHECK(r.out.find("WARNING") == std::string::npos);

  // Only a part of the scan exceeds the energy tolerance at MAXBASIS 32:
  // the WARNING names the a/a0 where it does, from the smallest.
  r = expand({{"eam", {"bcc.eam.alloy"}}, {"maxbasis", {"32"}}});
  REQUIRE(r.error.empty());
  INFO(r.out);
  CHECK_THAT(r.out, Contains("its energy error per atom exceeds 0.1 meV/atom "
                             "at a/a0 ") &&
                        !Contains(" to 1.1 of the scan"));
}

/* Pins: MAXBASIS is 512 by default: on the command line (the default the
 * command's keys give) and in the settings of an expansion. With targets
 * that no size meets, the WARNING names MAXBASIS = 512, and the pair
 * function takes a size above 128.
 * Before the change: the default was 128. */
TEST_CASE("tadah expand takes MAXBASIS 512 by default",
          "[expand][maxbasis][default]") {
  PeriodicTable::initialize();
  ScratchCwd cwd;
  synthetic_setfl::write("bcc.eam.alloy");
  CHECK(ex::Settings().maxbasis == 512);
  const Run r =
      expand({{"eam", {"bcc.eam.alloy"}}, {"tolerance", {"1e-9", "1e-9"}}});
  REQUIRE(r.error.empty());
  INFO(r.out);
  CHECK_THAT(r.out, Contains("(MAXBASIS = 512;"));
  std::istringstream lines(r.out);
  std::string line;
  int phi_n = 0;
  while (std::getline(lines, line))
    if (line.rfind("  phi ", 0) == 0) phi_n = std::stoi(line.substr(6));
  CHECK(phi_n > 128);
  CHECK(phi_n <= 512);
}

/* Pins: the WARNING names a single a/a0 when only one point of the scan
 * exceeds the energy tolerance ("at a/a0 = X of the scan"). With MAXBASIS
 * 8 each function has one size, whose fit depends on the ratio of the two
 * tolerances alone: with the default ratio, an energy tolerance between
 * the largest and the second largest error of the scan points leaves one
 * point above it.
 * Before the fix: the form was not tested. */
TEST_CASE("tadah expand names the one a/a0 above the energy tolerance",
          "[expand][warning][single]") {
  PeriodicTable::initialize();
  ScratchCwd cwd;
  synthetic_setfl::write("bcc.eam.alloy");
  tadah::models::EAMSetflIO table;
  table.read_setfl("bcc.eam.alloy", "EAM");
  table.build_splines();
  ex::Settings s;
  s.lattice = "bcc";
  s.a0 = 3.3;
  s.maxbasis = 8;
  const ex::Expansion e(table, s);
  const ex::Result res = e.run();
  // The errors of the 36 points of the scan, largest first.
  std::vector<std::pair<double, double>> errors;
  for (int i = 0; i < 36; ++i) {
    const double a = 0.75 + (1.10 - 0.75) * i / 35;
    double e0, p0, e1, p1;
    e.scan_point(a, e0, p0);
    e.scan_point(res, a, e1, p1);
    errors.push_back({std::fabs(e1 - e0), a});
  }
  std::sort(errors.rbegin(), errors.rend());
  REQUIRE(errors[0].first > 1.01 * errors[1].first);
  const double tol = 0.5 * (errors[0].first + errors[1].first);
  char energy[32], force[32];
  std::snprintf(energy, sizeof energy, "%.17g", tol);
  std::snprintf(force, sizeof force, "%.17g", 10.0 * tol);
  const Run r = expand({{"eam", {"bcc.eam.alloy"}},
                        {"maxbasis", {"8"}},
                        {"tolerance", {energy, force}}});
  REQUIRE(r.error.empty());
  INFO(r.out);
  char where[64];
  std::snprintf(where, sizeof where, "at a/a0 = %.3g of the scan",
                errors[0].second);
  CHECK_THAT(r.out, Contains(where));
}

/* Pins: below the row of a function whose value or derivative error
 * exceeds its target, the report gives the smallest and the largest point
 * where it does: of the density for F, on the table whose F has a kink at
 * rho = 6 (its derivative misses, its value meets its target), and of r in
 * A for phi, on the smooth table at MAXBASIS 96 (its derivative misses). An
 * error within its target gets no line.
 * Before the change: the report gave the ratios alone. */
TEST_CASE("tadah expand reports where an error exceeds its target",
          "[expand][report][over]") {
  PeriodicTable::initialize();
  ScratchCwd cwd;
  const auto result = [](const std::string &path, int maxbasis, double e,
                         double f) {
    tadah::models::EAMSetflIO table;
    table.read_setfl(path, "EAM");
    table.build_splines();
    ex::Settings s;
    s.lattice = "bcc";
    s.a0 = 3.3;
    s.maxbasis = maxbasis;
    s.energy_tolerance = e;
    s.force_tolerance = f;
    return ex::Expansion(table, s).run();
  };
  const auto g3 = [](double x) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.3g", x);
    return std::string(buf);
  };

  synthetic_setfl::Options kink;
  kink.kink = 0.02;
  synthetic_setfl::write("kink.eam.alloy", kink);
  ex::Result res = result("kink.eam.alloy", 128, 1e-3, 1e-3);
  REQUIRE(res.F.derivative_error > res.F.derivative_target);
  REQUIRE(res.F.value_error <= res.F.value_target);
  REQUIRE(res.phi.met());
  REQUIRE(res.rho.met());
  REQUIRE(g3(res.F.derivative_over_low) != g3(res.F.derivative_over_high));
  Run r = expand({{"eam", {"kink.eam.alloy"}},
                  {"maxbasis", {"128"}},
                  {"tolerance", {"1e-3", "1e-3"}}});
  REQUIRE(r.error.empty());
  INFO(r.out);
  CHECK(lines_under(r.out, "  F ") ==
        std::vector<std::string>{
            "    derivative error over its target at densities from " +
            g3(res.F.derivative_over_low) + " to " +
            g3(res.F.derivative_over_high)});
  CHECK(lines_under(r.out, "  phi ").empty());
  CHECK(lines_under(r.out, "  rho ").empty());

  synthetic_setfl::write("bcc.eam.alloy");
  res = result("bcc.eam.alloy", 96, 1e-4, 1e-3);
  REQUIRE(res.phi.value_error <= res.phi.value_target);
  REQUIRE(res.phi.derivative_error > res.phi.derivative_target);
  REQUIRE(g3(res.phi.derivative_over_low) !=
          g3(res.phi.derivative_over_high));
  r = expand({{"eam", {"bcc.eam.alloy"}}, {"maxbasis", {"96"}}});
  REQUIRE(r.error.empty());
  INFO(r.out);
  CHECK(lines_under(r.out, "  phi ") ==
        std::vector<std::string>{
            "    derivative error over its target at r from " +
            g3(res.phi.derivative_over_low) + " to " +
            g3(res.phi.derivative_over_high) + " A"});
}
