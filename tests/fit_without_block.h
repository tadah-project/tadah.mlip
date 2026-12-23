// SPDX-License-Identifier: LGPL-2.1-or-later
// The plain fit of a configuration file without a FITMODE block, which
// tadah train refuses: the configuration read by the parse of tadah train
// (TaskFactory, with the keys of its options), and its context run by the
// strategy SINGLE with the key provenance of that parse, as a program that
// builds its context runs the plain fit (run_plain_fit(), of the tests of
// mlip). The tests that compare a
// configuration with its block, as the writer writes it or the refusal of
// tadah train prints it, with the fit of its form without the block, take
// the potential of that form, and its refusal, so.
#ifndef TADAH_TESTS_FIT_WITHOUT_BLOCK_H
#define TADAH_TESTS_FIT_WITHOUT_BLOCK_H

#include "../mlip/tests/plain_fit_task.h"
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/cli_task.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>

#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah_tests {

/* Whether the configuration file @p config has a line FITMODE. */
inline bool has_fitmode_line(const std::string &config) {
  std::ifstream in(config);
  std::string line, word;
  while (std::getline(in, line)) {
    std::istringstream words(line);
    if (words >> word && word == "FITMODE")
      return true;
  }
  return false;
}

/* The keys of the options of tadah train, each with its values, as the
 * command line gives them: {"FORCE", {"true"}} for -F. */
using OptionKeys = std::map<std::string, std::vector<std::string>>;

/* The plain fit of the configuration @p config without a FITMODE block,
 * with the options @p keys, which writes the potential @p out; returns its
 * status, or the refusal of the parse or the fit as an exception. */
inline int run_without_block(const std::string &config,
                             const std::string &out,
                             const OptionKeys &keys = {}) {
  tadah::core::PeriodicTable::initialize();
  tadah::mlip::cli::CLITask input;
  input.blueprintTaskName = "TRAIN";
  input.storage["CONFIG"] = {config};
  input.storage["OUTFILE"] = {out};
  input.storage["VERBOSE"] = {"0"};
  for (const auto &k : keys)
    input.storage[k.first] = k.second;
  std::vector<tadah::mlip::Task> tasks =
      tadah::mlip::TaskFactory().createTasksFromInput(input);
  REQUIRE(tasks.size() == 1);
  REQUIRE(tasks.front().getTrees().empty());
  return run_plain_fit(tasks.front());
}

/* Fits @p config without a FITMODE block, with the options @p keys, and
 * writes the potential @p out; requires status 0. */
inline void fit_without_block(const std::string &config,
                              const std::string &out,
                              const OptionKeys &keys = {}) {
  int status = -1;
  try {
    status = run_without_block(config, out, keys);
  } catch (const std::exception &e) {
    FAIL(e.what());
  }
  REQUIRE(status == 0);
}

/* The refusal of the fit of @p config without a FITMODE block, with the
 * options @p keys; "" when it fits. */
inline std::string refusal_without_block(const std::string &config,
                                         const std::string &out,
                                         const OptionKeys &keys = {}) {
  try {
    run_without_block(config, out, keys);
  } catch (const std::exception &e) {
    return e.what();
  }
  return std::string();
}

}  // namespace tadah_tests

#endif  // TADAH_TESTS_FIT_WITHOUT_BLOCK_H
