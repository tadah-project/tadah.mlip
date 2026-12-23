// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah_nested_three_files: the nested fit of today's three files, a
// training configuration, a target file and a validation configuration, as
// tadah hpo runs it (tests/nested_without_command.h). A program of the test
// tree, not installed: the tests that compare a configuration of a nested
// fit with the three files it was written from run it in place of tadah
// hpo (fitmode_writer/check_write_nested.py).
//
//   tadah_nested_three_files -c CONFIG --hpotarget TARGET
//                            [--validation VALIDATION] [OPTION...]
//   tadah_nested_three_files train [OPTION...]
//
// Each OPTION is an option of tadah hpo, as its command line gives it
// (--check, -v 0). The run writes what tadah hpo writes in the working
// directory. The second form is the command tadah train, each OPTION one
// of its options (-c CONFIG, --dry-run, -o, -v), run as tadah runs it: the
// parse of TaskFactory and the engine of the scheduler, whose strategy NFP
// is the one the first form runs. A build that compiles the code of the
// nested fit into tadah and into this program in two ways that round
// otherwise (link-time optimisation with -ffast-math) runs the search of
// tadah train in this program too, so that both sides of the comparison
// run the same machine code. Exit status: that of the run; 1 with its
// refusal on standard error, after "ERROR: "; 2 for an argument that the
// command does not take. It serves the script workers of the run
// (PC_ISOLATION PROCESS), which start it again, and in an MPI build starts
// MPI as tadah does.
#include "../nested_without_command.h"

#include <tadah/core/blueprint_parser.h>
#include <tadah/solvers/solvers_mpi.h>
#include <tadah/mlip/engines/all_engines.h>
#include <tadah/mlip/fit/ranks.h>
#include <tadah/mlip/retired_command.h>
#include <tadah/mlip/scheduler.h>

#ifdef TADAH_SOLVERS_MPI
#include <mpi.h>
#endif

#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tadah {
namespace solvers {
int pc_worker_main(int argc, char **argv);
}
}  // namespace tadah

namespace {

/* The command line of tadah train: its keys, as the parse of tadah reads
 * them. */
class TrainInput : public tadah::mlip::ITaskInput {
public:
  explicit TrainInput(std::unordered_map<std::string, std::vector<std::string>>
                          data)
      : data_(std::move(data)) {}
  std::string getTaskName() const override { return "TRAIN"; }
  std::unordered_map<std::string, std::vector<std::string>>
  getKeyValueData() const override {
    return data_;
  }

private:
  std::unordered_map<std::string, std::vector<std::string>> data_;
};

/* tadah train with the arguments @p args, as tadah runs it: the engines and
 * the ranks of the program, the parse of TaskFactory and the scheduler. */
int train(const std::vector<std::string> &args) {
  tadah_tests::NestedKeys keys;
  std::string bad;
  try {
    keys = tadah::mlip::command_line_keys(
        *tadah::core::blueprint_command("TRAIN"), args);
  } catch (const std::invalid_argument &e) {
    bad = e.what();
  }
  if (!bad.empty()) {
    std::cerr << "usage: tadah_nested_three_files train [OPTION...] (no "
                 "option " << bad << " of tadah train)\n";
    return 2;
  }
  tadah::core::Logger::instance().setLogLevel(tadah::core::LogLevel::WARNING);
  tadah::mlip::engines::registerAllMLIPEngines();
  tadah::solvers::engines::registerAllSolversEngines();
  tadah::mlip::fit::set_rank_hook([] {
    return tadah::mlip::fit::Ranks{tadah::solvers::solvers_size(),
                                   tadah::solvers::solvers_rank()};
  });
  tadah::core::PeriodicTable::initialize();
  std::unordered_map<std::string, std::vector<std::string>> data(
      keys.begin(), keys.end());
  tadah::mlip::Scheduler scheduler;
  scheduler.addTasks(
      tadah::mlip::TaskFactory().createTasksFromInput(TrainInput(data)));
  return scheduler.execute();
}

int run(int argc, char **argv) {
  if (argc >= 2 && std::strcmp(argv[1], "train") == 0) {
    try {
      return train(std::vector<std::string>(argv + 2, argv + argc));
    } catch (const std::exception &e) {
      std::cerr << "ERROR: " << e.what() << std::endl;
      return 1;
    }
  }
  // The options of tadah hpo, a retired command of the blueprint.
  tadah_tests::NestedKeys keys;
  std::string bad;
  try {
    keys = tadah::mlip::command_line_keys(
        *tadah::core::blueprint_command("HPO"),
        std::vector<std::string>(argv + 1, argv + argc));
  } catch (const std::invalid_argument &e) {
    bad = e.what();
  }
  if (!bad.empty() || !keys.count("CONFIG") || !keys.count("HPOTARGET")) {
    std::cerr << "usage: tadah_nested_three_files -c CONFIG --hpotarget "
                 "TARGET [--validation VALIDATION] [OPTION...]"
              << (bad.empty() ? "" : " (no option " + bad + ")") << "\n";
    return 2;
  }
  const std::string config = keys["CONFIG"].front();
  const std::string target = keys["HPOTARGET"].front();
  std::string validation;
  if (keys.count("VALIDATION") && !keys["VALIDATION"].empty())
    validation = keys["VALIDATION"].front();
  for (const char *k : {"CONFIG", "HPOTARGET", "VALIDATION"})
    keys.erase(k);
  try {
    return tadah_tests::run_three_files(config, target, validation, keys);
  } catch (const std::exception &e) {
    std::cerr << "ERROR: " << e.what() << std::endl;
    return 1;
  }
}

}  // namespace

int main(int argc, char **argv) {
  // A script worker of the run (PC_ISOLATION PROCESS) starts the program
  // again; it touches no MPI.
  if (argc >= 2 && std::strcmp(argv[1], "--tadah-pc-worker") == 0)
    return tadah::solvers::pc_worker_main(argc, argv);
#ifdef TADAH_SOLVERS_MPI
  // One rank with MPI_THREAD_MULTIPLE and the topology framework touched
  // once, as tadah starts: the LAMMPS instances of the run live on
  // MPI_COMM_SELF.
  int provided = 0;
  MPI_Init_thread(&argc, &argv, MPI_THREAD_MULTIPLE, &provided);
  if (provided < MPI_THREAD_MULTIPLE) {
    std::cerr << "tadah_nested_three_files: the MPI library provides thread "
                 "level "
              << provided << " < MPI_THREAD_MULTIPLE\n";
    MPI_Finalize();
    return 1;
  }
  {
    int dims[1] = {1}, periods[1] = {0};
    MPI_Comm cart = MPI_COMM_NULL;
    MPI_Cart_create(MPI_COMM_SELF, 1, dims, periods, 0, &cart);
    if (cart != MPI_COMM_NULL)
      MPI_Comm_free(&cart);
  }
  const int status = run(argc, argv);
  MPI_Finalize();
  return status;
#else
  return run(argc, argv);
#endif
}
