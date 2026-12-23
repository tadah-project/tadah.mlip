// SPDX-License-Identifier: LGPL-2.1-or-later
// test_unlisted_element.cpp
//
// A potential describes the elements of its ATOM line only: tadah predict
// and tadah properties pairwise refuse a structure with an atom of another
// element, naming the element and the potential's elements, whatever the
// descriptors and BIAS.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/engines/predict_engine.h>
#include <tadah/mlip/engines/properties_pairwise_engine.h>
#include <tadah/mlip/engines/train_engine.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using Catch::Matchers::Contains;
using tadah::core::Context;
using tadah::core::Element;
using tadah::core::IgnoredKeyNoticeCapture;
using tadah::core::PeriodicTable;
using tadah::mlip::Atom;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;
using tadah::mlip::Task;
using tadah::mlip::TaskFactory;
namespace fs = std::filesystem;

/* The working directory of a case, removed on exit. */
struct ScratchCwd {
  fs::path old_cwd, dir;
  ScratchCwd() {
    static int counter = 0;
    old_cwd = fs::current_path();
    dir = fs::temp_directory_path() /
          ("tadah_unlisted_element_" + std::to_string(::getpid()) + "_" +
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

/* A 2-atom cell of Ta and @p second. */
Structure cell(double a, double shift, std::size_t s,
               const std::string &second = "Ta") {
  Structure st;
  st.label = "cell " + std::to_string(s);
  st.cell.load(a, 0.0, 0.0, 0.03, a, 0.0, -0.02, 0.04, a);
  st.add_atom(Atom(Element("Ta"), 0.01, 0.02, -0.01, 0.1, -0.2, 0.05));
  st.add_atom(Atom(Element(second), 0.5 * a + shift, 0.5 * a - shift,
                   0.5 * a, -0.1, 0.2, -0.05));
  st.energy = -23.4 + 0.1 * std::sin(1.3 * s);
  return st;
}

/* Writes four Ta cells to db.tadah and, to tantalum_niobium.tadah, two Ta
 * cells and one of Ta and Nb (the second structure). */
void write_dbs() {
  StructureDB db;
  for (std::size_t s = 0; s < 4; ++s)
    db.add(cell(3.25 + 0.03 * s, 0.02 * s, s));
  db.dump_to_file("db.tadah", false);
  StructureDB mixed;
  mixed.add(cell(3.27, 0.01, 0));
  mixed.add(cell(3.30, 0.03, 1, "Nb"));
  mixed.add(cell(3.31, 0.02, 2));
  mixed.dump_to_file("tantalum_niobium.tadah", false);
}

/* Trains pot.tadah, a Ta potential on db.tadah, with the descriptor line
 * @p type2b and BIAS @p bias. */
void train_potential(const std::string &type2b, const std::string &grids,
                     const std::string &bias) {
  std::ofstream("pair.train")
      << "ATOM Ta\nWATOM 73\nINIT2B true\nINITMB false\n"
      << "TYPE2B " << type2b << "\n" << grids
      << "RCUT2B 5\nRCTYPE2B Cut_PT\nLAMBDA 0\nOALGO 3\nBIAS " << bias
      << "\nNORM false\nMODEL M_BLR BF_Linear\nDBFILE db.tadah\n";
  Context c = tadah::core::CoreUserConfigParser().parse("pair.train");
  Task t("train", c);
  t.getContext().add("OUTFILE", std::string("pot.tadah"));
  REQUIRE(tadah::mlip::engines::TrainEngine().run(t) == EXIT_SUCCESS);
  REQUIRE(fs::exists("pot.tadah"));
}

using KV = std::unordered_map<std::string, std::vector<std::string>>;

/* What TaskFactory gets from the command line. */
struct CommandInput : tadah::mlip::ITaskInput {
  std::string task;
  KV kv;
  CommandInput(std::string t, KV k) : task(std::move(t)), kv(std::move(k)) {}
  std::string getTaskName() const override { return task; }
  KV getKeyValueData() const override { return kv; }
};

/* The message of what @p f throws, "" when it throws nothing. */
std::string error_of(const std::function<void()> &f) {
  try {
    f();
  } catch (const std::exception &e) {
    return e.what();
  }
  return "";
}

/* The message of tadah predict of tantalum_niobium.tadah with pot.tadah. */
std::string predict_error() {
  std::vector<Task> tasks = TaskFactory().createTasksFromInput(
      CommandInput("PREDICT", {{"potential", {"pot.tadah"}},
                               {"dbfile", {"tantalum_niobium.tadah"}}}));
  REQUIRE(tasks.size() == 1u);
  return error_of([&] {
    (void)tadah::mlip::engines::PredictEngine().run(tasks[0]);
  });
}

/* The message of tadah properties pairwise of Ta-Nb with pot.tadah. */
std::string pairwise_error() {
  std::vector<Task> tasks = TaskFactory().createTasksFromInput(
      CommandInput("PROPERTIES.pairwise", {{"potential", {"pot.tadah"}},
                                           {"range", {"2.5", "4.5", "5"}},
                                           {"atompair", {"Ta", "Nb"}},
                                           {"outfile", {"pair.txt"}}}));
  REQUIRE(tasks.size() == 1u);
  return error_of([&] {
    (void)tadah::mlip::engines::PropertiesPairwiseEngine().run(tasks[0]);
  });
}

}  // namespace

/* Pins: a Ta potential, trained with BIAS false, refuses in tadah predict a
 * dataset with an atom of Nb, naming the structure, Nb and the potential's
 * elements ("structure 'cell 1' has an atom of Nb, which the potential
 * does not describe: its elements (ATOM) are Ta; such structures need a
 * potential trained with Nb."), and writes no prediction; so does tadah
 * properties pairwise for the pair Ta Nb (its structure is "a structure"),
 * whatever the element pairs of the descriptor (Ta Ta, * *) and with
 * D2_ZBL * *. With BIAS true the refusal is that of the intercept columns.
 * Before the fix: both commands ran without a message; the energy of the
 * Ta-Nb cell was that of Ta alone (Ta Ta pairs) or a number of the Ta-Ta
 * coefficients applied to Ta-Nb pairs (* *), and D2_ZBL * * read the
 * screening length of an index never set (a segmentation fault in the
 * reported runs). */
TEST_CASE("tadah predict and tadah properties pairwise refuse an element "
          "the potential does not list",
          "[predict][pairwise][unlisted_element]") {
  PeriodicTable::initialize();
  ScratchCwd cwd;
  IgnoredKeyNoticeCapture quiet;
  write_dbs();
  const std::string blip_grids = "CGRID2B 2.8 3.5 4.2\nSGRID2B 2 2 2\n";
  const std::string tail =
      ", which the potential does not describe: its elements (ATOM) are Ta; "
      "such structures need a potential trained with Nb.";
  SECTION("D2_Blip5, the pair Ta Ta") {
    train_potential("D2_Blip5 3 3 Ta Ta", blip_grids, "false");
    CHECK(predict_error() ==
          "structure 'cell 1' has an atom of Nb" + tail);
    CHECK(pairwise_error() == "a structure has an atom of Nb" + tail);
  }
  SECTION("D2_Blip5, the pairs * *") {
    train_potential("D2_Blip5 3 3 * *", blip_grids, "false");
    CHECK(predict_error() ==
          "structure 'cell 1' has an atom of Nb" + tail);
    CHECK(pairwise_error() == "a structure has an atom of Nb" + tail);
  }
  SECTION("D2_ZBL, the pairs * *") {
    train_potential("D2_ZBL -1 -1 -1 -1 * *", "", "false");
    CHECK(predict_error() ==
          "structure 'cell 1' has an atom of Nb" + tail);
    CHECK(pairwise_error() == "a structure has an atom of Nb" + tail);
  }
  SECTION("BIAS true") {
    train_potential("D2_Blip5 3 3 * *", blip_grids, "true");
    CHECK_THAT(predict_error(),
               Contains("BIAS true: structure 'cell 1' has an atom of "
                        "Nb, which has no intercept column: ATOM Ta"));
    CHECK_THAT(pairwise_error(),
               Contains("BIAS true: a structure has an atom of Nb"));
  }
  CHECK_FALSE(fs::exists("energy.pred"));
  CHECK_FALSE(fs::exists("pair.txt"));
}
