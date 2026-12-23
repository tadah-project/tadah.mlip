// SPDX-License-Identifier: LGPL-2.1-or-later
// A potential written through the C++ interface of the library, as
// examples/API/ex_1 writes it: a Trainer trains on a configuration of the
// Context form (its DBFILE, FORCE, STRESS, LAMBDA and ESIGMA at the top
// level, parsed by CoreUserConfigParser), and the Context of its model
// (Trainer::get_param_file()) is written with Context::write_potential().
// Every reader of a potential (tadah predict among them) reads that file.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/engines/predict_engine.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>
#include <tadah/mlip/trainer.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using tadah::core::Context;
using tadah::core::Element;
using tadah::core::PeriodicTable;
using tadah::mlip::Atom;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;
using tadah::mlip::Task;
namespace fs = std::filesystem;

/* The working directory of the case, removed at its end. */
struct ScratchCwd {
  fs::path old_cwd, dir;
  ScratchCwd() {
    old_cwd = fs::current_path();
    dir = fs::temp_directory_path() /
          ("tadah_api_written_potential_" + std::to_string(::getpid()));
    fs::create_directories(dir);
    fs::current_path(dir);
  }
  ~ScratchCwd() {
    fs::current_path(old_cwd);
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
};

/* A 2-atom Ta cell with an energy, forces and a stress. */
Structure cell(double a, double shift, std::size_t s) {
  Structure st;
  st.label = "cell " + std::to_string(s);
  st.cell.load(a, 0.0, 0.0, 0.03, a, 0.0, -0.02, 0.04, a);
  st.add_atom(Atom(Element("Ta"), 0.01, 0.02, -0.01, 0.1, -0.2, 0.05));
  st.add_atom(Atom(Element("Ta"), 0.5 * a + shift, 0.5 * a - shift, 0.5 * a,
                   -0.1, 0.2, -0.05));
  st.energy = -23.4 + 0.1 * std::sin(1.3 * static_cast<double>(s));
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      st.stress(i, j) = (i == j ? 0.01 : 0.002) * static_cast<double>(s + 1);
  return st;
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

/* The predicted energies of energy.pred (index, reference, prediction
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

}  // namespace

/* Pins: the potential that the library's interface writes, as
 * examples/API/ex_1 writes it (Trainer::get_param_file() of a fit of a
 * configuration with DBFILE, FORCE, STRESS, LAMBDA and ESIGMA, written
 * with Context::write_potential()), begins with the format line
 * POTENTIAL_FORMAT 1, holds no line of a setting of the fit (DBFILE,
 * FORCE, STRESS, LAMBDA, ESIGMA, OALGO) and no NUMERIC, and is read by
 * every reader of a potential: core::parse_potential_file() reads it, and
 * tadah predict predicts with it the energies that the trained model
 * predicts, to 1e-9 eV per atom.
 * Before the change: write_potential() wrote every key of the Context and
 * no format line, and every reader refused the file, as a potential of an
 * earlier release. */
TEST_CASE("A potential written through the library's API, as the API "
          "example writes it, is read by tadah predict",
          "[api][potential_format]") {
  PeriodicTable::initialize();
  ScratchCwd cwd;
  StructureDB db;
  for (std::size_t s = 0; s < 4; ++s)
    db.add(cell(3.25 + 0.03 * static_cast<double>(s), 0.02 * static_cast<double>(s), s));
  db.dump_to_file("tdata.db", false);
  {
    std::ofstream config("config");
    config << "DBFILE tdata.db\n"
              "ATOM Ta\nWATOM 73\n"
              "INIT2B true\nTYPE2B D2_Blip 3 3 Ta Ta\nRCUT2B 5\n"
              "RCTYPE2B Cut_Cos\nINITMB false\n"
              "SGRID2B 2 2 2\nCGRID2B 2.8 3.5 4.2\n"
              "FORCE false\nSTRESS true\nLAMBDA 1e-8\nBIAS true\nNORM false\n"
              "VERBOSE 0\nESIGMA 1\nSSIGMA 0.5\n"
              "MODEL M_BLR BF_Linear\n";
  }
  tadah::core::IgnoredKeyNoticeCapture quiet;
  Context context = tadah::core::CoreUserConfigParser().parse("config");
  tadah::mlip::memory::MLIPWorkspaceManager ws;
  tadah::mlip::Trainer trainer(context, ws);
  StructureDB training(context);
  trainer.train(training);
  const Context param_file = trainer.get_param_file();
  {
    std::ofstream out("pot.tadah");
    param_file.write_potential(out, 18);
  }

  std::ifstream in("pot.tadah");
  std::string line;
  std::getline(in, line);
  CHECK(line == "POTENTIAL_FORMAT 1");
  std::vector<std::string> keys;
  while (std::getline(in, line)) {
    std::istringstream words(line);
    std::string key;
    if (words >> key) keys.push_back(key);
  }
  for (const char *setting :
       {"DBFILE", "FORCE", "STRESS", "LAMBDA", "ESIGMA", "SSIGMA", "OALGO",
        "NUMERIC", "VERBOSE"}) {
    INFO(setting);
    CHECK(std::find(keys.begin(), keys.end(), setting) == keys.end());
  }
  CHECK(std::find(keys.begin(), keys.end(), "WEIGHTS") != keys.end());

  const Context read = tadah::core::parse_potential_file("pot.tadah");
  CHECK(read.size("WEIGHTS") == param_file.size("WEIGHTS"));

  for (Task &t : tadah::mlip::TaskFactory().createTasksFromInput(
           CommandInput("PREDICT", {{"potential", {"pot.tadah"}},
                                    {"dbfile", {"tdata.db"}}})))
    tadah::mlip::engines::PredictEngine().run(t);
  const std::vector<double> predicted = predicted_energies("energy.pred");
  Context with_data = param_file;
  with_data.add("DBFILE", std::string("tdata.db"));
  StructureDB reference_db(with_data);
  tadah::mlip::NNFinder().calc(reference_db, with_data);
  const StructureDB reference =
      trainer.model->predict(with_data, reference_db, trainer.dc);
  REQUIRE(predicted.size() == reference.size());
  for (std::size_t i = 0; i < reference.size(); ++i) {
    INFO("structure " << i);
    const double per_atom =
        reference(i).energy / static_cast<double>(reference_db(i).natoms());
    CHECK(predicted[i] == Approx(per_atom).margin(1e-9));
  }
}
