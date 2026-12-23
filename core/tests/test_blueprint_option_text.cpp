// SPDX-License-Identifier: LGPL-2.1-or-later
// The text of an option of a command of the blueprint ([TASKS.*]), which
// its help (tadah <command> -h, tadah explain) and the CLI page show, is
// its own: not the description of a value type ([TYPES.*]), and for -d
// (--dbfile) not the long description of the key DBFILE, which concerns a
// fit: no command reads the datasets of -d for a fit.

#include "catch2/catch.hpp"

#include <tadah/core/blueprint_parser.h>

#include <blueprint_tadah.hpp>

#include <set>
#include <sstream>
#include <string>
#include <toml.hpp>
#include <vector>

using namespace tadah::core;

namespace {

/* Every option of @p task: its own and those of its groups. */
std::vector<const BlueprintKey *> options_of(const BlueprintTask &task) {
  std::vector<const BlueprintKey *> out;
  for (const BlueprintKey &k : task.blueprintKeys) out.push_back(&k);
  for (const BlueprintKeyGroup &g : task.groups)
    for (const BlueprintKey &k : g.blueprintKeys) out.push_back(&k);
  return out;
}

/* The descriptions of the [TYPES.*] tables of the embedded blueprint
 * ("String value.", ...). */
std::set<std::string> type_descriptions() {
  std::istringstream in(std::string(blueprint_tadah, blueprint_tadah_size));
  const toml::value blueprint = toml::parse(in);
  std::set<std::string> out;
  for (const auto &kv : toml::find<toml::table>(blueprint, "TYPES"))
    if (kv.second.contains("description"))
      out.insert(toml::find<std::string>(kv.second, "description"));
  return out;
}

}  // namespace

/* Pins: no option of a command has the description of a value type, such
 * as "String value.": an option whose table inherits a [TYPES.*] table
 * before the key it overrides (INHERIT = ["TYPES.STRING"] beside the
 * key's own) takes the type's description in place of the key's, unless it
 * gives its own.
 * Before the fix: fails on 5 options, all "String value.": -d (--dbfile)
 * of tadah data print and data write, and -o (--outfile) of tadah data
 * merge, data sample and analysis bfunc. */
TEST_CASE("Blueprint: no option of a command has the description of a "
          "value type",
          "[BlueprintParser][commands]") {
  const std::set<std::string> types = type_descriptions();
  REQUIRE(types.count("String value.") == 1);
  std::size_t options = 0;
  for (const auto &kv : BlueprintParser::getTasksMapRef()) {
    for (const BlueprintKey *k : options_of(kv.second)) {
      INFO("command " << kv.first << ", option " << k->cli_long_flag
                      << ": \"" << k->description << "\"");
      CHECK(types.count(k->description) == 0);
      ++options;
    }
  }
  CHECK(options > 100);
}

/* Pins: the option -d (--dbfile) of a command does not show the long
 * description of the key DBFILE (the priority of a dataset in a fit, a
 * retrain from a potential): each command that takes -d says what it reads
 * of it. The key's text stays its own (not empty).
 * Before the fix: fails on the 10 commands that take -d, which inherited
 * the key's long description: tadah predict, data print, data write, data
 * merge, data split, data dedup, data sample, data balance, analysis
 * descriptor and analysis dataset_stats. */
TEST_CASE("Blueprint: -d of a command does not show the text of the key "
          "DBFILE on a fit",
          "[BlueprintParser][commands]") {
  const std::string key_text =
      BlueprintParser::getKeysMapRef().at("DBFILE").longDescription;
  REQUIRE_FALSE(key_text.empty());
  std::size_t commands = 0;
  for (const auto &kv : BlueprintParser::getTasksMapRef()) {
    for (const BlueprintKey *k : options_of(kv.second)) {
      if (k->cli_long_flag != "--dbfile") continue;
      INFO("command " << kv.first);
      CHECK(k->longDescription != key_text);
      ++commands;
    }
  }
  CHECK(commands >= 10);
}
