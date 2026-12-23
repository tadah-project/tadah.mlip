// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah export (ExportEngine) on the potentials of
// models/tests/eam_form_potentials.h: the potentials it refuses, each with
// its cause and, where one exists, the alternative, writing nothing; its
// keys; the file and the report of a potential it writes.
#include "catch2/catch.hpp"

#include "../../models/tests/eam_form_potentials.h"

#include <tadah/core/key_notice.h>
#include <tadah/core/logger.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/engines/export_engine.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using Catch::Matchers::Contains;
using tadah::mlip::Task;
namespace fs = std::filesystem;
namespace pots = eam_form_potentials;

struct ScratchCwd {
  fs::path old_cwd, dir;
  ScratchCwd() {
    static int counter = 0;
    old_cwd = fs::current_path();
    dir = fs::temp_directory_path() /
          ("tadah_export_" + std::to_string(::getpid()) + "_" +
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

struct CommandInput : tadah::mlip::ITaskInput {
  std::string task;
  KV kv;
  CommandInput(std::string t, KV k) : task(std::move(t)), kv(std::move(k)) {}
  std::string getTaskName() const override { return task; }
  KV getKeyValueData() const override { return kv; }
};

struct Run {
  std::string out, error;
};

/* A run of tadah export with the options @p kv: what it printed, or the
 * message it threw ("" if none). */
Run run_export(const KV &kv) {
  Run r;
  auto &log = tadah::core::Logger::instance();
  const auto level = log.getLogLevel();
  log.setLogLevel(tadah::core::LogLevel::WARNING);
  std::ostringstream captured;
  std::streambuf *cout_buf = std::cout.rdbuf(captured.rdbuf());
  std::streambuf *cerr_buf = std::cerr.rdbuf(captured.rdbuf());
  try {
    tadah::core::IgnoredKeyNoticeCapture quiet;
    for (Task &t : tadah::mlip::TaskFactory().createTasksFromInput(
             CommandInput("EXPORT", kv))) {
      tadah::mlip::engines::ExportEngine e;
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

/* tadah export of the potential @p k, as eam/alloy (or @p style). */
Run refused(const pots::Knobs &k, const std::string &style = "alloy",
            KV more = {}) {
  pots::write("pot.tadah", k);
  KV kv = {{"potential", {"pot.tadah"}},
           {"outfile", {"out.eam"}},
           {"style", {style}}};
  for (auto &m : more) kv[m.first] = m.second;
  Run r = run_export(kv);
  INFO(r.error);
  CHECK_THAT(r.error, Contains("tadah export: pot.tadah cannot be written "
                               "as an EAM file") &&
                          Contains("nothing is written"));
  CHECK_FALSE(fs::exists("out.eam"));
  return r;
}

}  // namespace

/* Pins: tadah export refuses each potential that has no EAM form, or that
 * a setfl file cannot hold, naming the cause and the alternative where one
 * exists, and writes nothing. Before the change: there is no command. */
TEST_CASE("tadah export refuses a potential without the EAM form",
          "[export][refusals]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  {
    pots::Knobs k;
    k.model = "M_BLR   BF_Polynomial2";
    CHECK_THAT(refused(k).error,
               Contains("the model M_BLR BF_Polynomial2 is not linear") &&
                   Contains("BF_Linear or Kern_Linear"));
  }
  {
    pots::Knobs k;
    k.dimer = "true   2.5   false";
    CHECK_THAT(refused(k).error, Contains("DIMER true"));
  }
  {
    pots::Knobs k;
    k.second_block = true;
    CHECK_THAT(refused(k).error,
               Contains("TYPEMB joins several many-body blocks"));
  }
  {
    // The descriptors of the Quick Start potential: DM_mBlipEnv.
    const std::string text =
        "POTENTIAL_FORMAT 1\n"
        "ATOM Ta\nBIAS false\nCEMBFUNC 0.5 0.75 1 1.25 1.5\n"
        "CGRID2B 1 2.4 3.8 5.2\nCGRIDMB 2.88\nDIMER false 0 false\n"
        "INIT2B true\nINITMB true\nLSCALE 1\nMODEL M_BLR BF_Linear\n"
        "NORM false\nRCTYPE2B Cut_Cos\nRCTYPEMB Cut_Cos\nRCUT2B 5.3\n"
        "RCUTENV 0.6\nRCUTMB 5\nSEMBFUNC 2 2 2 2 2\n"
        "SGRID2B 0.1 0.2 0.4 1\nSGRIDMB 8\nTYPE2B D2_Blip 4 4 Ta Ta\n"
        "TYPEMB DM_mBlipEnv 0 1 1 5 5 Ta Ta\nWATOM 0.309\n"
        "WEIGHTS 1 1 1 1 1 1 1 1 1\n";
    std::ofstream("pot.tadah") << text;
    const Run r = run_export({{"potential", {"pot.tadah"}},
                              {"outfile", {"out.eam"}}});
    CHECK_THAT(r.error, Contains("the many-body term DM_mBlipEnv is not of "
                                 "the EAM form") &&
                            Contains("DM_Embed and DM_REAM are") &&
                            Contains("nothing is written"));
    CHECK_FALSE(fs::exists("out.eam"));
  }
  {
    pots::Knobs k;
    k.atom_line = false;
    k.bias = "false";
    CHECK_THAT(refused(k).error, Contains("names no element (ATOM)"));
  }
}

TEST_CASE("tadah export refuses a potential that a setfl file cannot hold",
          "[export][refusals]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  {
    pots::Knobs k;
    k.form = "SIGNED";
    k.amplitudes = "-1";
    CHECK_THAT(refused(k, "fs").error,
               Contains("the density at an atom of Ta from a neighbour of "
                        "Ta is negative at r = ") &&
                   Contains("FORM SIGNED or a negative WATOM") &&
                   Contains("tabulate F from density 0 up"));
  }
  {
    // WATOM by element pair: W_TaTa W_WW != W_TaW^2.
    pots::Knobs k;
    k.watom = "Ta Ta 3 W W 2 Ta W 1";
    CHECK_THAT(refused(k, "alloy").error,
               Contains("pair_style eam/alloy holds one density per "
                        "neighbour element") &&
                   Contains("STYLE fs (--style fs) writes the density of "
                            "each pair of elements"));
    pots::write("pot.tadah", k);
    const Run r = run_export({{"potential", {"pot.tadah"}},
                              {"outfile", {"out.eam"}},
                              {"style", {"fs"}}});
    CHECK(r.error.empty());
    CHECK(fs::exists("out.eam"));
    fs::remove("out.eam");
  }
  {
    pots::Knobs k;
    k.embedding_basis = "Gaussian";
    CHECK_THAT(refused(k, "fs").error,
               Contains("the embedding function of DM_Embed is not constant "
                        "above any density (its basis is Gaussian or "
                        "Knot5)") &&
                   Contains("RHOMAX <density> (--rhomax) gives the last "
                            "density of the grid"));
    pots::write("pot.tadah", k);
    const Run r = run_export({{"potential", {"pot.tadah"}},
                              {"outfile", {"out.eam"}},
                              {"style", {"fs"}},
                              {"rhomax", {"20"}}});
    CHECK(r.error.empty());
    CHECK_THAT(r.out, Contains("density from 0 to 20, 10000 nodes"));
    fs::remove("out.eam");
  }
  {
    pots::Knobs k;
    k.ream_basis = "1";   // Gaussian
    CHECK_THAT(refused(k, "fs").error,
               Contains("the embedding function of DM_REAM is not constant "
                        "above any density (its basis is Gaussian or "
                        "Knot5)"));
  }
}

/* Pins: the keys of tadah export, each refused out of its range with the
 * range, and -o naming the file of -p. */
TEST_CASE("tadah export checks its keys", "[export]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  pots::write("pot.tadah");
  auto run = [](KV more) {
    KV kv = {{"potential", {"pot.tadah"}}, {"outfile", {"out.eam"}}};
    for (auto &m : more) kv[m.first] = m.second;
    return run_export(kv).error;
  };
  CHECK_THAT(run({{"style", {"setfl"}}}),
             Contains("--style setfl: --style takes alloy|fs"));
  CHECK_THAT(run({{"nr", {"4"}}}),
             Contains("NR 4: NR takes a whole number from 5 to 2147483647"));
  CHECK_THAT(run({{"nrho", {"10.5"}}}),
             Contains("--nrho 10.5: --nrho takes <unsigned integer>"));
  CHECK_THAT(run({{"rhomax", {"-1"}}}),
             Contains("RHOMAX -1: RHOMAX takes a density > 0"));
  CHECK_THAT(run({{"lattice", {"diamond", "3"}}}),
             Contains("LATTICE diamond 3: LATTICE takes <lattice> <a0>"));
  CHECK_THAT(run({{"outfile", {"pot.tadah"}}}),
             Contains("-o pot.tadah names the potential that -p reads"));
  CHECK_FALSE(fs::exists("out.eam"));
}

/* Pins: the file of a potential of two elements with BIAS (the header, the
 * element lines with LATTICE) and the report, one line per function. */
TEST_CASE("tadah export writes the file and its report", "[export]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  pots::write("pot.tadah");
  const Run r = run_export({{"potential", {"pot.tadah"}},
                            {"outfile", {"TaW.eam.alloy"}},
                            {"lattice", {"bcc", "3.3"}},
                            {"nr", {"2000"}}});
  REQUIRE(r.error.empty());
  CHECK_THAT(r.out, Contains("tadah export: wrote TaW.eam.alloy for "
                             "pair_style eam/alloy, elements Ta W") &&
                        Contains("Grids: r from 0 to 5.5 A, 2000 nodes; "
                                 "density from 0 to ") &&
                        Contains("  phi Ta-Ta ") && Contains("  phi W-Ta ") &&
                        Contains("  phi W-W ") && Contains("  rho from Ta ") &&
                        Contains("  rho from W ") && Contains("  F Ta ") &&
                        Contains("  F W ") && Contains("; below "));
  std::ifstream in("TaW.eam.alloy");
  std::string l1, l2, l3, l4, l5, l6;
  std::getline(in, l1);
  std::getline(in, l2);
  std::getline(in, l3);
  std::getline(in, l4);
  std::getline(in, l5);
  std::getline(in, l6);
  CHECK(l1 == "Tadah! potential pot.tadah, written by tadah export for "
              "pair_style eam/alloy");
  CHECK_THAT(l2, Contains("Nr 2000 dr ") && Contains(" rc 5.5; Nrho 10000"));
  CHECK(l4 == "2 Ta W");
  CHECK_THAT(l5, Contains("10000 ") && Contains(" 2000 "));
  CHECK_THAT(l6, Contains("73 180.9") && Contains(" 3.3 bcc"));
}
