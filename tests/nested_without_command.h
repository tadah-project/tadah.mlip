// SPDX-License-Identifier: LGPL-2.1-or-later
// The nested fit of today's three files, a training configuration, a target
// file and a validation configuration, without the command tadah hpo: the
// training configuration read by the parse of tadah hpo (TaskFactory, with
// the files and the keys of its options), and its context run by the
// strategy NFP on the run input of those files (solvers::nfp_run_input()), as
// the engine of tadah hpo runs it. It writes what the run of tadah hpo
// writes: its tables and best_pot.tadah in the working directory. The tests
// that compare a configuration with its FITMODE block, as the writer writes
// it, with the nested fit of its three files take that fit so: in process
// (fit_three_files(), with Catch), or by the program of the test tree
// tadah_nested_three_files (fitmode_writer/nested_three_files.cpp).
#ifndef TADAH_TESTS_NESTED_WITHOUT_COMMAND_H
#define TADAH_TESTS_NESTED_WITHOUT_COMMAND_H

#include <tadah/core/logger.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/engines/all_engines.h>
#include <tadah/solvers/nfp.h>
#include <tadah/mlip/fit/strategy.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>

#include <exception>
#include <map>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tadah_tests {

/* The keys of the options of tadah hpo, each with its values, as the
 * command line gives them: {"VERBOSE", {"0"}} for -v 0. */
using NestedKeys = std::map<std::string, std::vector<std::string>>;

/* The input of the parse of tadah hpo: its files and the keys of its
 * options. */
class NestedInput : public tadah::mlip::ITaskInput {
public:
  explicit NestedInput(std::unordered_map<std::string, std::vector<std::string>>
                           data)
      : data_(std::move(data)) {}
  std::string getTaskName() const override { return "HPO"; }
  std::unordered_map<std::string, std::vector<std::string>>
  getKeyValueData() const override {
    return data_;
  }

private:
  std::unordered_map<std::string, std::vector<std::string>> data_;
};

/* The task of the parse of tadah hpo of the training configuration
 * @p config, the target file @p target and the validation configuration
 * @p validation (none when empty), with the keys @p keys of the options of
 * tadah hpo; throws the refusal of the parse. */
inline tadah::mlip::Task nested_task(const std::string &config,
                                     const std::string &target,
                                     const std::string &validation,
                                     const NestedKeys &keys = {}) {
  tadah::core::PeriodicTable::initialize();
  tadah::core::Logger::instance().setLogLevel(tadah::core::LogLevel::WARNING);
  tadah::solvers::engines::registerAllSolversEngines();
  std::unordered_map<std::string, std::vector<std::string>> data;
  for (const auto &k : keys)
    data[k.first] = k.second;
  data["CONFIG"] = {config};
  data["HPOTARGET"] = {target};
  if (!validation.empty())
    data["VALIDATION"] = {validation};
  std::vector<tadah::mlip::Task> tasks =
      tadah::mlip::TaskFactory().createTasksFromInput(NestedInput(data));
  if (tasks.size() != 1)
    throw std::logic_error("nested_task: the parse gives " +
                           std::to_string(tasks.size()) + " tasks");
  return std::move(tasks.front());
}

/* The nested fit of @p task (nested_task()); returns its status, or throws
 * the refusal of the run. */
inline int run_nested_task(const tadah::mlip::Task &task) {
  const tadah::mlip::fit::RunInput run =
      tadah::solvers::nfp_run_input(task.getContext(), task.getKeyProvenance());
  return tadah::mlip::fit::StrategyRegistry::create("NFP")->run(run).status;
}

/* The nested fit of nested_task() of the files and keys; returns its
 * status, or the refusal of the parse or of the run as an exception. */
inline int run_three_files(const std::string &config,
                           const std::string &target,
                           const std::string &validation,
                           const NestedKeys &keys = {}) {
  const tadah::mlip::Task task = nested_task(config, target, validation, keys);
  return run_nested_task(task);
}

#ifdef REQUIRE
/* The nested fit of run_three_files(); requires status 0. */
inline void fit_three_files(const std::string &config,
                            const std::string &target,
                            const std::string &validation,
                            const NestedKeys &keys = {}) {
  int status = -1;
  try {
    status = run_three_files(config, target, validation, keys);
  } catch (const std::exception &e) {
    FAIL(e.what());
  }
  REQUIRE(status == 0);
}
#endif

/* @p rows, the rows of a table of the nested fit of three files, each its
 * words one blank apart, with the three lines of the legend of the labels
 * of stage2_bounds.tsv that a FITMODE block writes otherwise, as the block
 * writes them: a fitted linear parameter is FIXWEIGHT[n] in the three
 * files and WEIGHTS[n] under the block, a priority of a dataset WDBFILE[n]
 * and <ID>.WDBFILE[n], the RANK_TOL of stage 1 OALGO[2] and RANK_TOL; the
 * block refuses FIXWEIGHT, OALGO and a WDBFILE outside a DATA block. Every
 * other row is left as it is. */
inline std::vector<std::string> fitmode_legend(std::vector<std::string> rows) {
  const std::pair<std::string, std::string> legend[] = {
      {"# label KEY[n]: the value n (1-based) of the key KEY; FIXWEIGHT[n] is "
       "WEIGHTS (n),",
       "# label KEY[n]: the value n (1-based) of the key KEY; WEIGHTS[n] is "
       "WEIGHTS (n),"},
      {"# OALGO[2] the RANK_TOL of stage 1; a key of one value other than "
       "FIXWEIGHT",
       "# <ID>.WDBFILE[n] is <ID>.WDBFILE (n), RANK_TOL is "
       "STAGE1.SOLVER.RANK_TOL (1);"},
      {"# carries no index",
       "# a key of one value other than WEIGHTS and WDBFILE carries no "
       "index"}};
  for (std::string &row : rows)
    for (const auto &[three, block] : legend)
      if (row == three) {
        row = block;
        break;
      }
  return rows;
}

}  // namespace tadah_tests

#endif  // TADAH_TESTS_NESTED_WITHOUT_COMMAND_H
