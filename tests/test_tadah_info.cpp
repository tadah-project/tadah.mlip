// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah info: the program, its build and the major bugs known at its
// release, with the address of the issue tracker, all from the blueprint
// but the build (tadah_info_build checks each build field against the
// values of the CMake configure).
#include "catch2/catch.hpp"

#include <tadah.mlip/cli/info.h>
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/deprecations.h>
#include <tadah/core/utils.h>

#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace tadah::mlip::cli;
using tadah::core::BlueprintParser;
using tadah::core::KnownBug;
using tadah::core::KnownBugs;

namespace {

/* What `tadah <words>` writes to standard output, and its status. */
std::string output_of(std::vector<std::string> words, int &status) {
  words.insert(words.begin(), "tadah");
  std::vector<char *> argv;
  for (auto &w : words) argv.push_back(w.data());
  std::ostringstream captured;
  std::streambuf *old = std::cout.rdbuf(captured.rdbuf());
  try {
    TadahCLI cli;
    status = cli.run(static_cast<int>(argv.size()), argv.data());
  } catch (...) {
    std::cout.rdbuf(old);
    throw;
  }
  std::cout.rdbuf(old);
  return captured.str();
}

/* The text on one line, its whitespace runs single blanks. */
std::string one_line(const std::string &text) {
  std::istringstream in(text);
  std::string out, word;
  while (in >> word) out += (out.empty() ? "" : " ") + word;
  return out;
}

/* The lines of @p text between the line @p from and the next line that
 * starts in column 0 (a section) or ends the text. */
std::string section_of(const std::string &text, const std::string &from) {
  const std::size_t at = text.find(from + "\n");
  if (at == std::string::npos) return "";
  std::size_t end = at + from.size() + 1;
  while (end < text.size() && text[end] == ' ') {
    end = text.find('\n', end);
    if (end == std::string::npos) return text.substr(at);
    ++end;
  }
  return text.substr(at, end - at);
}

}  // namespace

/* Pins: the section Known bugs prints every entry, in order, with the
 * address of its issue, and "none known" for none; the line of the tracker
 * ends it either way.
 * Before the change: does not compile (no tadah info). */
TEST_CASE("tadah info: the known bugs, each with its issue, or none known",
          "[tadah_info]") {
  const std::string tracker = "https://example.org/tadah/issues";
  KnownBugs none;
  none.tracker = tracker;
  CHECK(known_bugs_section(none) ==
        "Known bugs\n"
        "  none known\n"
        "  Bug reports: https://example.org/tadah/issues\n");

  KnownBugs two = none;
  two.bugs = {KnownBug{"A wrong energy of X.", tracker + "/7"},
              KnownBug{"A crash of Y.", tracker + "/12"}};
  CHECK(known_bugs_section(two) ==
        "Known bugs\n"
        "  - A wrong energy of X. (https://example.org/tadah/issues/7)\n"
        "  - A crash of Y. (https://example.org/tadah/issues/12)\n"
        "  Bug reports: https://example.org/tadah/issues\n");
}

/* Pins: `tadah info` runs without an option, exits 0 and prints
 * info_text of this build: the section Program with the version and the
 * documentation of [TADAH], Build, and Known bugs with every entry of the
 * embedded blueprint with its issue (or none known) and its tracker.
 * Before the change: does not compile (no tadah info). */
TEST_CASE("tadah info: the program, the build and the known bugs of the "
          "blueprint", "[tadah_info]") {
  int status = -1;
  const std::string out = output_of({"info"}, status);
  CHECK(status == 0);
  CHECK(out == info_text(build_info()));

  const auto &tadah = BlueprintParser::getBlueprintTadahRef();
  CHECK_THAT(out, Catch::Matchers::StartsWith(
                      "Program\n  Version:         " + tadah.version +
                      "\n  Documentation:   " + tadah.website + "\n\nBuild\n"));
  const KnownBugs &known = BlueprintParser::getKnownBugsRef();
  CHECK(known.tracker == "https://github.com/tadah-project/tadah.mlip/issues");
  CHECK_THAT(out, Catch::Matchers::EndsWith("\n\n" + known_bugs_section(known)));
  for (const KnownBug &bug : known.bugs)
    CHECK_THAT(out, Catch::Matchers::Contains("  - " + bug.text + " (" +
                                              bug.issue + ")\n"));
  if (known.bugs.empty())
    CHECK_THAT(out, Catch::Matchers::Contains("\n  none known\n"));
}

/* Pins: the section Build gives each field, the commit only when the build
 * knows it.
 * Before the change: does not compile (no tadah info). */
TEST_CASE("tadah info: the fields of the section Build", "[tadah_info]") {
  BuildInfo b;
  b.build_type = "Release";
  b.compiler = "GNU 13.2.0";
  b.linear_algebra = "OpenBLAS";
  b.openmp = true;
  b.mpi = false;
  b.nested_fitting = true;
  const std::string fields =
      "\nBuild\n"
      "  Build type:      Release\n"
      "  Compiler:        GNU 13.2.0\n"
      "  Linear algebra:  OpenBLAS\n"
      "  OpenMP:          on\n"
      "  MPI:             off\n"
      "  Nested fitting:  on\n";
  CHECK_THAT(info_text(b), Catch::Matchers::Contains(fields + "\nKnown bugs\n"));
  b.commit = "0123456789ab";
  CHECK_THAT(info_text(b),
             Catch::Matchers::Contains(
                 fields + "  Commit:          0123456789ab\n\nKnown bugs\n"));
}

/* Pins: `tadah info deprecated` exits 0 and prints deprecated_text(), two
 * sections, Deprecated and Retired, that list every deprecated and retired
 * item of the blueprint, each under its kind with what replaces it: the
 * deprecated keys of ALLOWED_KEYS ("no replacement" for none), the retired
 * keys ("no replacement" for one that nothing replaces, WCOV), the
 * retired options of a command whose key is not retired itself ("tadah
 * train --force") and the retired commands ("tadah hpo"), each
 * replacement on one line. `tadah info` alone, the command of the group,
 * still prints its text.
 * Before the change: no tadah info deprecated; then "WCOV: replaced by
 * nothing". */
TEST_CASE("tadah info deprecated: every deprecated and retired item of the "
          "blueprint, with its replacement",
          "[tadah_info][deprecations]") {
  int status = -1;
  const std::string out = output_of({"info", "deprecated"}, status);
  INFO(out);
  CHECK(status == 0);
  CHECK(out == deprecated_text());
  const std::string deprecated = section_of(out, "Deprecated");
  const std::string retired = section_of(out, "Retired");
  REQUIRE_FALSE(deprecated.empty());
  REQUIRE_FALSE(retired.empty());

  const auto replaced = [](const std::string &r) {
    return r.empty() ? std::string("no replacement")
                     : "replaced by " + one_line(r);
  };
  const auto &keys = BlueprintParser::getKeysMapRef();
  std::size_t n_deprecated = 0, n_retired = 0;
  for (const auto &kv : keys) {
    const std::string key = tadah::core::to_upper(kv.first);
    if (kv.second.isDeprecated()) {
      ++n_deprecated;
      CHECK_THAT(deprecated, Catch::Matchers::Contains(
                                 "\n    " + key + ": " +
                                 replaced(kv.second.deprecated.replacement) +
                                 "\n"));
    }
    if (kv.second.isRetired()) {
      ++n_retired;
      CHECK_THAT(retired, Catch::Matchers::Contains(
                              "\n    " + key + ": " +
                              (kv.second.retired.by_deletion
                                   ? std::string("no replacement")
                                   : replaced(kv.second.retired.replacement)) +
                              "\n"));
    }
  }
  CHECK(n_deprecated >= 4u);
  CHECK(n_retired >= 4u);
  for (const auto &task : BlueprintParser::getTasksMapRef())
    for (const auto &k : task.second.blueprintKeys) {
      if (!k.isRetired()) continue;
      const std::string key =
          tadah::core::to_upper(k.keyName.substr(k.keyName.rfind('.') + 1));
      if (keys.count(key) && keys.at(key).isRetired()) continue;
      CHECK_THAT(retired, Catch::Matchers::Contains(
                              "\n    " +
                              tadah::core::task_command_words(task.first) +
                              " " + k.cli_long_flag + ": " +
                              (k.retired.by_deletion
                                   ? std::string("no replacement")
                                   : replaced(k.retired.replacement)) +
                              "\n"));
    }
  CHECK_THAT(retired, Catch::Matchers::Contains("\n    tadah train --force: "));
  // A key that nothing replaces (its replacement field says "nothing").
  CHECK_THAT(retired, Catch::Matchers::Contains("\n    WCOV: no replacement\n"));
  CHECK(out.find("replaced by nothing") == std::string::npos);
  for (const auto &kv : BlueprintParser::getRetiredTasksMapRef())
    CHECK_THAT(retired, Catch::Matchers::Contains(
                            "\n    " +
                            tadah::core::task_command_words(kv.first) + ": " +
                            replaced(kv.second.retired.replacement) + "\n"));
  for (const auto &kv : BlueprintParser::getDeprecatedNamesRef())
    CHECK_THAT(deprecated, Catch::Matchers::Contains(
                               "\n    " + kv.first + ": " +
                               replaced(kv.second.replacement)));

  const std::string info = output_of({"info"}, status);
  CHECK(status == 0);
  CHECK(info == info_text(build_info()));
}

/* Pins: the items marked deprecated (here for the test alone: a key, a
 * value of a key, a registered name and an option) are listed under their
 * kinds, each with its replacement and, when set, the release that drops
 * it; a section without items says "none".
 * Before the change: no tadah info deprecated, and only keys could be
 * marked. */
TEST_CASE("tadah info deprecated: each kind of deprecated item, with the "
          "release that drops it",
          "[tadah_info][deprecations]") {
  using namespace tadah::core;
  Deprecations marked;
  marked.add(DeprecatedItem{DeprecatedKind::Key, "BIAS", "",
                            Deprecation{"Test.", "INTERCEPT", "9.9.0"}});
  marked.add(DeprecatedItem{DeprecatedKind::Value, "ATOM", "ENORM",
                            Deprecation{"Test.", "SQRT", ""}});
  marked.add(DeprecatedItem{DeprecatedKind::Name, "Cut_Cos", "",
                            Deprecation{"Test.", "", "9.9.0"}});
  marked.add(DeprecatedItem{DeprecatedKind::Option, "--outfile", "TRAIN",
                            Deprecation{"Test.", "-o", ""}, "OUTFILE"});
  {
    const DeprecationsOverride mark(marked);
    const std::string out = deprecated_text();
    INFO(out);
    CHECK_THAT(out, Catch::Matchers::StartsWith(
                        "Deprecated\n"
                        "  Keys\n"
                        "    BIAS: replaced by INTERCEPT; removed in 9.9.0\n"
                        "  Values\n"
                        "    ENORM ATOM: replaced by SQRT\n"
                        "  Names\n"
                        "    Cut_Cos: no replacement; removed in 9.9.0\n"
                        "  Options\n"
                        "    tadah train --outfile: replaced by -o\n"
                        "\nRetired\n  Keys\n"));
  }
  const DeprecationsOverride none{Deprecations()};
  CHECK_THAT(deprecated_text(),
             Catch::Matchers::StartsWith("Deprecated\n  none\n\nRetired\n"));
}
