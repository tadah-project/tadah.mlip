// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah.mlip/cli/info.h>

#include <tadah/mlip/fit/ranks.h>
#include <tadah/core/deprecations.h>
#include <tadah/core/utils.h>

#include <tadah_build_commit.h>
#include <tadah_build_info.h>

#include <algorithm>
#include <iostream>
#include <map>
#include <vector>

#ifndef TADAH_BUILD_TYPE
#error "TADAH_BUILD_TYPE: the build configuration, set by CMakeLists.txt"
#endif

namespace tadah {
namespace mlip {
namespace cli {

namespace {

/* A line "  <name>: <value>" of a section, the values in one column. */
std::string field(const std::string &name, const std::string &value) {
  std::string line = "  " + name + ":";
  line.resize(std::max<std::size_t>(line.size() + 1, 19), ' ');
  return line + value + "\n";
}

std::string on_off(bool on) { return on ? "on" : "off"; }

/* The text with its whitespace runs made single blanks, without blanks
 * around it: a replacement of several lines of the blueprint on one. */
std::string one_line(const std::string &text) {
  std::string out;
  bool blank = false;
  for (char ch : text) {
    if (ch == ' ' || ch == '\n' || ch == '\t' || ch == '\r') {
      blank = !out.empty();
      continue;
    }
    if (blank) out += ' ';
    blank = false;
    out += ch;
  }
  return out;
}

/* The last part of a dotted key name ("TRAIN.force": "force"). */
std::string last_part(const std::string &name) {
  const std::size_t dot = name.find_last_of('.');
  return dot == std::string::npos ? name : name.substr(dot + 1);
}

/* "replaced by X", or "no replacement" for none. */
std::string replaced(const std::string &replacement) {
  return replacement.empty() ? std::string("no replacement")
                             : "replaced by " + one_line(replacement);
}

/* What replaces a retired item: "no replacement" for one that nothing
 * replaces (by_deletion: deleting its line converts it), whose replacement
 * field says so in words. */
std::string replaced(const core::RetiredKey &retired) {
  return retired.by_deletion ? std::string("no replacement")
                             : replaced(retired.replacement);
}

/* A section of tadah info deprecated: its title, then each kind of
 * @p kinds that has items, under its title, one line per item; "none"
 * for none. */
std::string section(
    const std::string &title,
    const std::vector<std::pair<std::string, std::vector<std::string>>> &kinds) {
  std::string out = title + "\n";
  bool any = false;
  for (const auto &kind : kinds) {
    if (kind.second.empty()) continue;
    any = true;
    out += "  " + kind.first + "\n";
    for (const std::string &line : kind.second) out += "    " + line + "\n";
  }
  if (!any) out += "  none\n";
  return out;
}

}  // namespace

BuildInfo build_info() {
  BuildInfo b;
  b.build_type = TADAH_BUILD_TYPE;
  b.compiler = TADAH_BUILD_COMPILER;
  b.linear_algebra = TADAH_BUILD_LINEAR_ALGEBRA;
  // The definitions this source is compiled with, as every source of the
  // program is (CMakeLists.txt and solvers/CMakeLists.txt).
#ifdef TADAH_ENABLE_OPENMP
  b.openmp = true;
#endif
#ifdef TADAH_SOLVERS_MPI
  b.mpi = true;
#endif
#ifdef TADAH_ENABLE_SOLVERS
  b.nested_fitting = true;
#endif
  b.commit = TADAH_BUILD_COMMIT;
  return b;
}

std::string known_bugs_section(const core::KnownBugs &known) {
  std::string out = "Known bugs\n";
  if (known.bugs.empty()) out += "  none known\n";
  for (const core::KnownBug &bug : known.bugs)
    out += "  - " + bug.text + " (" + bug.issue + ")\n";
  out += "  Bug reports: " + known.tracker + "\n";
  return out;
}

std::string info_text(const BuildInfo &build) {
  const core::BlueprintTadah &tadah =
      core::BlueprintParser::getBlueprintTadahRef();
  std::string out = "Program\n";
  out += field("Version", tadah.version);
  out += field("Documentation", tadah.website);
  out += "\nBuild\n";
  out += field("Build type", build.build_type.empty() ? "none"
                                                      : build.build_type);
  out += field("Compiler", build.compiler);
  out += field("Linear algebra", build.linear_algebra);
  out += field("OpenMP", on_off(build.openmp));
  out += field("MPI", on_off(build.mpi));
  out += field("Nested fitting", on_off(build.nested_fitting));
  if (!build.commit.empty()) out += field("Commit", build.commit);
  out += "\n" + known_bugs_section(core::BlueprintParser::getKnownBugsRef());
  return out;
}

std::string deprecated_text() {
  // Deprecated: the items of core::deprecations(), by kind.
  std::vector<std::string> keys, values, names, options;
  for (const core::DeprecatedItem &item : core::deprecations().items()) {
    std::string line;
    switch (item.kind) {
    case core::DeprecatedKind::Key:
      line = item.name;
      break;
    case core::DeprecatedKind::Value:
      line = item.owner + " " + item.name;
      break;
    case core::DeprecatedKind::Name:
      line = item.name;
      break;
    case core::DeprecatedKind::Option:
      line = core::task_command_words(item.owner) + " " + item.name;
      break;
    }
    line += ": " + replaced(item.status.replacement);
    if (!item.status.removed_in.empty())
      line += "; removed in " + item.status.removed_in;
    switch (item.kind) {
    case core::DeprecatedKind::Key: keys.push_back(line); break;
    case core::DeprecatedKind::Value: values.push_back(line); break;
    case core::DeprecatedKind::Name: names.push_back(line); break;
    case core::DeprecatedKind::Option: options.push_back(line); break;
    }
  }
  std::string out = section("Deprecated", {{"Keys", keys},
                                           {"Values", values},
                                           {"Names", names},
                                           {"Options", options}});

  // Retired: the keys, the options of a command whose key is not retired
  // itself (the key stands for it), and the commands of the blueprint.
  const auto &keyMap = core::BlueprintParser::getKeysMapRef();
  std::map<std::string, std::string> rkeys, roptions, rcommands;
  for (const auto &kv : keyMap)
    if (kv.second.isRetired())
      rkeys[core::to_upper(kv.first)] = replaced(kv.second.retired);
  for (const auto &task : core::BlueprintParser::getTasksMapRef()) {
    auto option = [&](const core::BlueprintKey &k) {
      if (!k.isRetired()) return;
      const std::string key = core::to_upper(last_part(k.keyName));
      const auto own = keyMap.find(key);
      if (own != keyMap.end() && own->second.isRetired()) return;
      roptions[core::task_command_words(task.first) + " " +
               (k.cli_long_flag.empty() ? key : k.cli_long_flag)] =
          replaced(k.retired);
    };
    for (const core::BlueprintKey &k : task.second.blueprintKeys) option(k);
    for (const core::BlueprintKeyGroup &g : task.second.groups)
      for (const core::BlueprintKey &k : g.blueprintKeys) option(k);
  }
  for (const auto &kv : core::BlueprintParser::getRetiredTasksMapRef())
    rcommands[core::task_command_words(kv.first)] =
        replaced(kv.second.retired.replacement);
  const auto lines = [](const std::map<std::string, std::string> &items) {
    std::vector<std::string> out;
    for (const auto &kv : items) out.push_back(kv.first + ": " + kv.second);
    return out;
  };
  out += "\n" + section("Retired", {{"Keys", lines(rkeys)},
                                     {"Options", lines(roptions)},
                                     {"Commands", lines(rcommands)}});
  return out;
}

void InfoDeprecatedEngine::validate(const mlip::Task &) {}

int InfoDeprecatedEngine::run(mlip::Task &) {
  if (fit::program_ranks().rank == 0) std::cout << deprecated_text();
  return 0;
}

void InfoEngine::validate(const mlip::Task &) {}

int InfoEngine::run(mlip::Task &) {
  if (fit::program_ranks().rank == 0) std::cout << info_text(build_info());
  return 0;
}

}  // namespace cli
}  // namespace mlip
}  // namespace tadah
