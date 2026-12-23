// SPDX-License-Identifier: LGPL-2.1-or-later
// `tadah explain`: what it prints for a command or one of its options, and
// its refusal of an option that names neither.
#include "catch2/catch.hpp"

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/context.h>
#include <tadah/core/deprecations.h>
#include <tadah/core/registry.h>
#include <tadah/mlip/design_matrix/functions/dm_function_base.h>
#include <tadah/mlip/engines/engine_factory.h>
#include <tadah/mlip/engines/explain_engine.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_texts.h>
#include <tadah/mlip/memory/imlip_workspace_manager.h>
#include <tadah/mlip/models/m_tadah_base.h>
#include <tadah/mlip/registered_names.h>
#include <tadah/mlip/task.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/d_base.h>
#include <tadah/models/functions/function_base.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <regex>
#include <stdexcept>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using tadah::core::Context;
using tadah::mlip::Task;
using tadah::mlip::engines::ExplainEngine;
using tadah::mlip::engines::explain_command_text;
using tadah::mlip::engines::explain_key_text;
using tadah::mlip::engines::explain_text_lines;

namespace {
// What `tadah explain <option>` writes to standard output.
std::string explain(const std::string &option) {
  Context c;
  c.add("OPTION", option);
  Task task("explain", c);
  std::ostringstream captured;
  std::streambuf *old = std::cout.rdbuf(captured.rdbuf());
  try {
    ExplainEngine().run(task);
  } catch (...) {
    std::cout.rdbuf(old);
    throw;
  }
  std::cout.rdbuf(old);
  return captured.str();
}

std::vector<std::string> lines_of(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) out.push_back(line);
  return out;
}

bool has_line(const std::vector<std::string> &lines, const std::string &l) {
  for (const auto &x : lines)
    if (x == l) return true;
  return false;
}

// The index of line `l` in `lines`, or lines.size().
std::size_t line_at(const std::vector<std::string> &lines,
                    const std::string &l) {
  for (std::size_t i = 0; i < lines.size(); ++i)
    if (lines[i] == l) return i;
  return lines.size();
}
}  // namespace

TEST_CASE("tadah explain: a long description is printed as text, a "
          "paragraph's closing '::' as ':' and its literal block indented",
          "[explain]") {
  /* Pins: `tadah explain SETFL` prints the key's long description (RST)
   * as text: "The lines of a potential with both descriptors and one setfl file:"
   * (the paragraph's closing '::' printed as ':'), followed by a blank line
   * and its literal block with the indentation it has in the text ("
   * INIT2B    true", "    TYPE2B    D2_EAM 0 Ta Ta", ...), and no line ends
   * with "::".
   * Before the fix: the text was printed as written, so the line was "A
   * configuration with both descriptors and one setfl file::" (RST's
   * literal-block marker), and the ':'-ending line is not found. */
  const auto lines = lines_of(explain("SETFL"));
  INFO(explain("SETFL"));
  const std::size_t a = line_at(
      lines, "The lines of a potential with both descriptors and one setfl file:");
  REQUIRE(a + 3 < lines.size());
  CHECK(lines[a + 1].empty());
  CHECK(lines[a + 2] == "    INIT2B    true");
  CHECK(lines[a + 3] == "    TYPE2B    D2_EAM 0 Ta Ta");
  for (const auto &l : lines) {
    INFO(l);
    CHECK_FALSE((l.size() >= 2 && l.compare(l.size() - 2, 2, "::") == 0));
  }
}

TEST_CASE("tadah explain: a command's text is its help fields that are "
          "set, as sections in the order of COMMAND_FIELDS",
          "[explain][command_fields]") {
  /* Pins: explain_command_text, what `tadah explain <command>` prints
   * before a note that the command was not built, gives each help field of
   * the command that is set (COMMAND_FIELDS: description,
   * long_description, input, output, behaviour, examples), in that order,
   * as its title and a colon on a line of its own, then its text, a blank
   * line between two sections. The text fields are rendered as a key's
   * long description is (explain_text_lines: '::' closing a paragraph as
   * ':', a literal block kept, a role by its text); each line of an
   * example is written as a key's is, trimmed and indented by two spaces.
   * A field that is not set, or blank,
   * gives no section: a command with its description alone prints
   * "DESCRIPTION:\nDoes a thing.\n". `tadah explain data.convert` prints
   * explain_command_text of the command.
   * Before the fix: does not compile (no explain_command_text, no input,
   * output or behaviour); `tadah explain <command>` printed the long
   * description alone, without a title. */
  tadah::core::BlueprintTask task;
  task.taskName = "DEMO";
  task.description = "Does a thing.";
  task.longDescription = "\nGeneral text, see :ref:`Quick start <quick>`.\n";
  task.input = "A dataset, energies in eV.";
  task.output = "A file, for example::\n\n  ENERGY 1.0\n  FORCE 2.0\n";
  task.behaviour = "An empty dataset is refused.";
  task.examples = {"tadah demo -a", "tadah demo \\\n  -b"};
  CHECK(explain_command_text(task) ==
        "DESCRIPTION:\nDoes a thing.\n\n"
        "LONG DESCRIPTION:\nGeneral text, see Quick start.\n\n"
        "INPUT:\nA dataset, energies in eV.\n\n"
        "OUTPUT:\nA file, for example:\n\n  ENERGY 1.0\n  FORCE 2.0\n\n"
        "BEHAVIOUR:\nAn empty dataset is refused.\n\n"
        "EXAMPLES:\n  tadah demo -a\n  tadah demo \\\n  -b\n");
  tadah::core::BlueprintTask one;
  one.taskName = "DEMO";
  one.description = "Does a thing.";
  one.longDescription = " \n";
  CHECK(explain_command_text(one) == "DESCRIPTION:\nDoes a thing.\n");
  CHECK(explain("data.convert") ==
        explain_command_text(
            tadah::core::BlueprintParser::getTasksMapRef().at("DATA.convert")));
}

TEST_CASE("tadah explain: a command, a subcommand and an option print as "
          "before",
          "[explain]") {
  /* Pins: `tadah explain data.split` prints the subcommand's description
   * ("Splits a dataset into parts, one output dataset each."), `tadah
   * explain data.split.even` the option's ("Splits the input data into
   * parts of equal size, one per output file (the first parts take one
   * more structure ..."), `tadah explain expand` the command's ("Expands a
   * tabulated EAM potential in basis functions"), `tadah explain expand.eam`
   * the option's ("The single-element setfl table that `tadah expand`
   * expands").
   * Before the fix: passes as well (a pin of the lookups that printed). */
  CHECK(explain("data.split").find("Splits a dataset into parts, one output "
                                   "dataset each.") != std::string::npos);
  CHECK(explain("data.split.even")
            .find("Splits the input data into parts of equal size, one per "
                  "output file (the first parts take one more structure") !=
        std::string::npos);
  CHECK(explain("expand").find("Expands a tabulated EAM potential in basis "
                               "functions") != std::string::npos);
  CHECK(explain("expand.eam").find("The single-element setfl table that "
                                   "`tadah expand` expands") !=
        std::string::npos);
}

TEST_CASE("tadah explain: an option that names no command or no option of "
          "its command is an error",
          "[explain]") {
  /* Pins: ExplainEngine::run throws, naming what it did not find, for an
   * option of an existing command that the command does not have and that
   * is no configuration key ("tadah explain: expand has no option
   * 'nosuchkey', and it is no configuration key", "tadah explain: data
   * split has no option 'nokey', and it is no configuration key", "tadah
   * explain: data has no subcommand or option 'nosuch', and it is no
   * configuration key"), a single name that is no command and no
   * configuration key ("tadah explain: no command or configuration key
   * 'bogus'") and more than three names ("tadah explain: 'a.b.c.d' is not
   * <command>, <command>.<option> or <command>.<subcommand>.<option>"); it
   * prints nothing. (Until `tadah explain` read the configuration keys, the
   * messages ended at the option, "... has no option 'nosuchkey'", and the
   * single name's was "tadah explain: no command 'bogus'".)
   * Before the fix: each returned EXIT_SUCCESS and printed nothing, so no
   * exception is thrown. (An unknown command with an option: the next test
   * case.) */
  for (const auto &[option, message] :
       std::vector<std::pair<std::string, std::string>>{
           {"expand.nosuchkey", "tadah explain: expand has no option "
                                "'nosuchkey', and it is no configuration key"},
           {"data.split.nokey", "tadah explain: data split has no option "
                                "'nokey', and it is no configuration key"},
           {"data.nosuch", "tadah explain: data has no subcommand or option "
                           "'nosuch', and it is no configuration key"},
           {"bogus", "tadah explain: no command or configuration key "
                     "'bogus'"},
           {"a.b.c.d", "tadah explain: 'a.b.c.d' is not <command>, "
                       "<command>.<option> or <command>.<subcommand>.<option>"}}) {
    INFO(option);
    std::string printed;
    CHECK_THROWS_WITH(printed = explain(option), message);
    CHECK(printed.empty());
  }
}

TEST_CASE("tadah explain: an unknown command or subcommand with an option "
          "is an error, not a crash",
          "[explain]") {
  /* Pins: `tadah explain bogus.key` and `bogus.sub.key` throw "tadah
   * explain: no command 'bogus'", and `data.nosub.key` "tadah explain: data
   * has no subcommand 'nosub'".
   * Before the fix: the lookup dereferenced the end of the command map
   * (taskMap.find of an absent command), and the test process died of
   * SIGSEGV. */
  CHECK_THROWS_WITH(explain("bogus.key"), "tadah explain: no command 'bogus'");
  CHECK_THROWS_WITH(explain("bogus.sub.key"),
                    "tadah explain: no command 'bogus'");
  CHECK_THROWS_WITH(explain("data.nosub.key"),
                    "tadah explain: data has no subcommand 'nosub'");
}

TEST_CASE("tadah explain: a single name that is a slip of two letters from "
          "a command or key names the closest one",
          "[explain][closest_name]") {
  /* Pins: the refusal of a single name that is no command and no
   * configuration key ends with the closest command, configuration key or
   * key of FITMODE, as the program spells it, when it is two letters away
   * at most in any letter case: LAMDA and lamda (closest: LAMBDA), trian
   * (closest: train), STRATEGI (closest: STRATEGY, a key of FITMODE
   * alone); a name further from every one keeps the refusal it had
   * (bogus, xyzzy). It prints nothing.
   * Before the fix: each refusal ended at the name. */
  const std::string head = "tadah explain: no command or configuration key ";
  for (const auto &[name, ending] :
       std::vector<std::pair<std::string, std::string>>{
           {"LAMDA", "'LAMDA' (closest: LAMBDA)"},
           {"lamda", "'lamda' (closest: LAMBDA)"},
           {"trian", "'trian' (closest: train)"},
           {"STRATEGI", "'STRATEGI' (closest: STRATEGY)"},
           {"bogus", "'bogus'"},
           {"xyzzy", "'xyzzy'"}}) {
    INFO(name);
    std::string printed;
    CHECK_THROWS_WITH(printed = explain(name), head + ending);
    CHECK(printed.empty());
  }
  CHECK(tadah::core::BlueprintParser::getKeysMapRef().count("STRATEGY") ==
        0);
}

TEST_CASE("tadah explain: explain_text_lines renders a long description as "
          "the CLI page does",
          "[explain]") {
  /* Pins: explain_text_lines gives the lines generate_cli.py's
   * literal_text_lines gives the CLI page (Tadah.MLIP docs): the
   * indentation all lines share removed and the rest kept, the blank lines
   * around the text left out, a paragraph's closing 'text::' as 'text:',
   * 'text ::' as 'text', a paragraph of '::' alone and the blank line after
   * it left out, and '::' inside a literal block (the lines indented more
   * than the paragraph that opened it, and blank lines) or inside a line
   * kept: the lines below are literal_text_lines' for the same text.
   * SETFL's long description (an option of no command, which `tadah
   * explain SETFL` prints: the test case "a configuration key that is no
   * option of a command ..."): its first line "Each descriptor takes the
   * placeholder parameter 0 ...", "The lines of a potential with both
   * descriptors and one setfl file:", a blank line, then its literal block indented by 4
   * ("    INIT2B    true" ... "    SETFL     Ta.eam.alloy", the last line);
   * no line ends with "::".
   * Before the fix: explain_text_lines does not exist (the test does not
   * compile); the long description was printed as written, with RST's
   * '::'. */
  const std::string text =
      "\n  Intro paragraph\n  ends here::\n\n      literal :: kept\n"
      "      line two::\n\n  Next ::\n\n      block\n\n  ::\n\n"
      "      lone block\n  Inline std::move stays.\n\n";
  CHECK(explain_text_lines(text) ==
        std::vector<std::string>{"Intro paragraph", "ends here:", "",
                                 "    literal :: kept", "    line two::", "",
                                 "Next", "", "    block", "", "    lone block",
                                 "Inline std::move stays."});
  const auto &keys = tadah::core::BlueprintParser::getKeysMapRef();
  {
    const auto lines = explain_text_lines(keys.at("SETFL").longDescription);
    REQUIRE_FALSE(lines.empty());
    CHECK(lines.front().rfind("Each descriptor takes the placeholder "
                              "parameter 0", 0) == 0);
    const std::size_t a = line_at(
        lines, "The lines of a potential with both descriptors and one setfl file:");
    REQUIRE(a + 2 < lines.size());
    CHECK(lines[a + 1].empty());
    CHECK(lines[a + 2] == "    INIT2B    true");
    CHECK(lines.back() == "    SETFL     Ta.eam.alloy");
    for (const auto &l : lines) {
      INFO(l);
      CHECK_FALSE((l.size() >= 2 && l.compare(l.size() - 2, 2, "::") == 0));
    }
  }
}

TEST_CASE("tadah explain: each line of an example of several lines is "
          "indented",
          "[explain]") {
  /* Pins: explain_key_text, what `tadah explain <command>.<key>` prints,
   * ends with the key's examples, each line of each example on its own
   * line indented by two spaces: TYPE2B's (its description first)
   * "\nEXAMPLES: \n  D2_Blip5 6 6 Ta Ta\n  D2_mJoin\n  D2_MIE 11 6 Ti Ti\n
   *   D2_Blip5 6 6 Ti Nb Nb Nb\n"; a key without a long description prints
   * its description (expand.eam, as `tadah explain` printed it), and
   * `tadah explain expand.lattice` prints explain_key_text of the key.
   * Before the fix: explain_key_text does not exist (the test does not
   * compile); `tadah explain` printed "  " before an example only, so the
   * later lines of TYPE2B's D2_mJoin example had no indentation. */
  const auto &keys = tadah::core::BlueprintParser::getKeysMapRef();
  const std::string type2b = explain_key_text(keys.at("TYPE2B"));
  const std::string tail =
      "\nEXAMPLES: \n  D2_Blip5 6 6 Ta Ta\n  D2_mJoin\n  D2_MIE 11 6 Ti Ti\n"
      "  D2_Blip5 6 6 Ti Nb Nb Nb\n";
  INFO(type2b);
  REQUIRE(type2b.size() > tail.size());
  CHECK(type2b.compare(type2b.size() - tail.size(), tail.size(), tail) == 0);
  CHECK(type2b.rfind(explain_text_lines(keys.at("TYPE2B").description)
                         .front(),
                     0) == 0);
  const auto &expand =
      tadah::core::BlueprintParser::getTasksMapRef().at("EXPAND");
  int found = 0;
  for (const auto &key : expand.blueprintKeys) {
    if (key.keyName.size() < 8 ||
        key.keyName.compare(key.keyName.size() - 8, 8, ".lattice") != 0)
      continue;
    ++found;
    CHECK(explain("expand.lattice") == explain_key_text(key));
  }
  CHECK(found == 1);
  const std::string eam = explain("expand.eam");
  CHECK(eam.rfind("The single-element setfl table that `tadah expand` "
                  "expands", 0) == 0);
}

TEST_CASE("tadah explain: a key's text is its description, its long "
          "description, its default and its examples",
          "[explain]") {
  /* Pins: explain_key_text, what `tadah explain <KEY>` prints, starts with
   * the key's description (what the key does), then a blank line and its
   * long description (when to change it), then a blank line and the line
   * "DEFAULT: <values>", the values separated by spaces as a line of the
   * key writes them, then its examples: LAMBDA's "DEFAULT: 0", FSIGMA's
   * "DEFAULT: 0.1 0". A key without a long description gives its
   * description and its default (FORCE: "DEFAULT: false"); a key without a
   * default has no DEFAULT line (DBFILE).
   * Before the fix: the long description alone was printed, the
   * description only for a key without one, and no default: `tadah explain
   * LAMBDA` printed neither what the key does nor its default. */
  const auto &keys = tadah::core::BlueprintParser::getKeysMapRef();
  for (const auto &[name, deflt] :
       std::vector<std::pair<std::string, std::string>>{
           {"LAMBDA", "DEFAULT: 0"}, {"FSIGMA", "DEFAULT: 0.1 0"}}) {
    INFO(name);
    const auto &key = keys.at(name);
    REQUIRE_FALSE(key.description.empty());
    REQUIRE_FALSE(key.longDescription.empty());
    const auto desc = explain_text_lines(key.description);
    const auto longd = explain_text_lines(key.longDescription);
    const std::string out = explain(name);
    INFO(out);
    const auto lines = lines_of(out);
    REQUIRE(lines.size() > desc.size() + longd.size() + 3);
    for (std::size_t i = 0; i < desc.size(); ++i) CHECK(lines[i] == desc[i]);
    CHECK(lines[desc.size()].empty());
    for (std::size_t i = 0; i < longd.size(); ++i)
      CHECK(lines[desc.size() + 1 + i] == longd[i]);
    const std::size_t d = desc.size() + 1 + longd.size();
    CHECK(lines[d].empty());
    CHECK(lines[d + 1] == deflt);
    CHECK(lines[d + 2].empty());
    CHECK(lines[d + 3] == "EXAMPLES: ");
  }
  const std::string force = explain_key_text(keys.at("FORCE"));
  INFO(force);
  CHECK(keys.at("FORCE").longDescription.empty());
  CHECK(force.rfind(explain_text_lines(keys.at("FORCE").description).front(),
                    0) == 0);
  CHECK(has_line(lines_of(force), "DEFAULT: false"));
  CHECK(keys.at("DBFILE").default_value.empty());
  CHECK(explain("DBFILE").find("DEFAULT:") == std::string::npos);
}

TEST_CASE("tadah explain: a configuration key that is no option of a "
          "command is explained by its name, alone or after a command",
          "[explain]") {
  /* Pins: `tadah explain <KEY>`, a name that is no command, and `tadah
   * explain <command>[.<subcommand>].<KEY>`, a name that is no option of
   * the command, print the text of the configuration key (ALLOWED_KEYS, any
   * letter case), explain_key_text of it: SETFL (as `setfl`, `SETFL`,
   * `expand.setfl` and `data.split.setfl`), whose text rendering starts
   * "Single-element setfl file" (its description) and has "The lines
   * of a potential with both descriptors and one setfl file:", a blank line
   * and "    INIT2B    true";
   * TYPE2B, ending with its examples of several lines, each line indented
   * ("  D2_mJoin", "  D2_MIE 11 6 Ti Ti"); RHOFORM, EMBF0, NUMERIC,
   * RCUT2B, RCUTMB and AMPGRIDMB after expand. A command, a subcommand and
   * an option of the command come first: `expand.eam` prints expand's own
   * EAM text ("The single-element setfl table that `tadah expand` expands
   * ..."), not the configuration key's ("Input tabulated EAM potential
   * ..."), and `data.merge` the
   * subcommand's text (explain_command_text), not the MERGE key.
   * Before the fix: only the commands and their options were read, so
   * SETFL threw "tadah explain: no command 'SETFL'", expand.setfl "tadah
   * explain: expand has no option 'setfl'", data.split.setfl "tadah
   * explain: data split has no option 'setfl'", and so on. */
  const auto &keys = tadah::core::BlueprintParser::getKeysMapRef();
  const std::string setfl = explain_key_text(keys.at("SETFL"));
  for (const char *name :
       {"setfl", "SETFL", "expand.setfl", "data.split.setfl",
        "expand.SETFL"}) {
    INFO(name);
    std::string out;
    CHECK_NOTHROW(out = explain(name));
    CHECK(out == setfl);
  }
  {
    const auto lines = lines_of(setfl);
    REQUIRE_FALSE(lines.empty());
    CHECK(lines.front().rfind("Single-element setfl file", 0) == 0);
    const std::size_t a = line_at(
        lines, "The lines of a potential with both descriptors and one setfl file:");
    REQUIRE(a + 2 < lines.size());
    CHECK(lines[a + 1].empty());
    CHECK(lines[a + 2] == "    INIT2B    true");
  }
  {
    std::string out;
    CHECK_NOTHROW(out = explain("TYPE2B"));
    CHECK(out == explain_key_text(keys.at("TYPE2B")));
    const std::string tail =
        "\nEXAMPLES: \n  D2_Blip5 6 6 Ta Ta\n  D2_mJoin\n"
        "  D2_MIE 11 6 Ti Ti\n  D2_Blip5 6 6 Ti Nb Nb Nb\n";
    CHECK(out.size() > tail.size());
    if (out.size() > tail.size())
      CHECK(out.compare(out.size() - tail.size(), tail.size(), tail) == 0);
  }
  for (const char *key :
       {"RHOFORM", "EMBF0", "NUMERIC", "RCUT2B", "RCUTMB", "AMPGRIDMB"}) {
    INFO(key);
    std::string lower = key;
    for (auto &ch : lower)
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    std::string out;
    CHECK_NOTHROW(out = explain("expand." + lower));
    CHECK(out == explain_key_text(keys.at(key)));
  }
  CHECK(explain("expand.eam")
            .rfind("The single-element setfl table that `tadah expand` "
                   "expands", 0) == 0);
  CHECK(explain_key_text(keys.at("EAM"))
            .rfind("Input tabulated EAM potential", 0) == 0);
  CHECK(explain("data.merge") ==
        explain_command_text(
            tadah::core::BlueprintParser::getTasksMapRef().at("DATA.merge")));
}

TEST_CASE("tadah explain: a subcommand is found in any letter case, before "
          "a configuration key",
          "[explain]") {
  /* Pins: a command, a subcommand and an option are found in any letter
   * case, the subcommand before a configuration key of the same name:
   * `tadah explain data.MERGE`, `data.Merge` and `DATA.MERGE` print what
   * `data.merge` prints, the merge subcommand ("Merges datasets into one
   * dataset."), not the MERGE configuration key ("Merges
   * deduplication results into one file."); `data.SPLIT`,
   * `DATA.SPLIT.EVEN` and `ANALYSIS.DATASET_STATS` print what `data.split`,
   * `data.split.even` and `analysis.dataset_stats` print.
   * Before the fix: a subcommand was matched in lower case only, so
   * data.MERGE, data.Merge and DATA.MERGE printed the MERGE key, data.SPLIT
   * threw "tadah explain: data has no subcommand or option 'SPLIT', and it
   * is no configuration key", DATA.SPLIT.EVEN "tadah explain: DATA has no
   * subcommand 'SPLIT'" and ANALYSIS.DATASET_STATS "tadah explain: ANALYSIS
   * has no subcommand or option 'DATASET_STATS', and it is no configuration
   * key". */
  const std::string merge = explain("data.merge");
  REQUIRE(merge.find("Merges datasets into one dataset.") !=
          std::string::npos);
  for (const char *name : {"data.MERGE", "data.Merge", "DATA.MERGE"}) {
    INFO(name);
    std::string out;
    CHECK_NOTHROW(out = explain(name));
    CHECK(out == merge);
  }
  for (const auto &[name, lower] :
       std::vector<std::pair<std::string, std::string>>{
           {"data.SPLIT", "data.split"},
           {"DATA.SPLIT.EVEN", "data.split.even"},
           {"ANALYSIS.DATASET_STATS", "analysis.dataset_stats"}}) {
    INFO(name);
    const std::string expected = explain(lower);
    REQUIRE_FALSE(expected.empty());
    std::string out;
    CHECK_NOTHROW(out = explain(name));
    CHECK(out == expected);
  }
}

TEST_CASE("tadah explain: a name that is no command and no configuration key "
          "is asked of the application's explain hook",
          "[explain][explain_hook]") {
  /* Pins: an application sets one source of texts beyond MLIP's commands
   * and configuration keys (set_explain_hook, with what its names are;
   * tadah sets HPO's optimiser help, which MLIP does not depend on).
   * `tadah explain <NAME>` asks it for a single name, as the user wrote
   * it: for one that is no command and no configuration key what it writes
   * is the text and the command succeeds ("WIDGET" and "widget", which this
   * hook reads in any letter case); a name it does not know (false) is the
   * error it was ("tadah explain: no command or configuration key
   * 'bogus'"); an error it throws is the command's error; a command (train)
   * or a configuration key (SETFL) that is not one of its own prints its
   * text alone -- the hook is asked and adds nothing --; a dotted name is
   * not asked; set_explain_hook({}, "") removes it.
   * Before the fix: none compiles (set_explain_hook takes one argument, the
   * hook), and the hook was not asked for train and SETFL (a command or a
   * key answered first and alone, which hid an optimiser of the same name);
   * before the hook, no text from outside MLIP could be reached. */
  using tadah::mlip::engines::set_explain_hook;
  const std::string train_alone = explain("train");
  const std::string setfl_alone = explain("SETFL");
  std::vector<std::string> asked;
  set_explain_hook(
      [&](const std::string &name, std::ostream &out) {
        asked.push_back(name);
        std::string upper = name;
        for (auto &ch : upper)
          ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        if (upper == "BROKEN") throw std::runtime_error("tadah explain: broken");
        if (upper != "WIDGET") return false;
        out << "widget text\n";
        return true;
      },
      "a widget of the test");
  CHECK(explain("WIDGET") == "widget text\n");
  CHECK(explain("widget") == "widget text\n");
  CHECK_THROWS_WITH(explain("bogus"),
                    "tadah explain: no command or configuration key 'bogus'");
  CHECK_THROWS_WITH(explain("BROKEN"), "tadah explain: broken");
  CHECK(asked == std::vector<std::string>{"WIDGET", "widget", "bogus",
                                          "BROKEN"});
  asked.clear();
  CHECK(explain("train") == train_alone);
  CHECK(explain("SETFL") == setfl_alone);
  CHECK(asked == std::vector<std::string>{"train", "SETFL"});
  asked.clear();
  CHECK_THROWS(explain("expand.widget"));
  CHECK(asked.empty());
  set_explain_hook({}, "");
  CHECK_THROWS_WITH(explain("WIDGET"),
                    "tadah explain: no command or configuration key 'WIDGET'");
}

TEST_CASE("tadah explain: a name that is a command or a configuration key "
          "and one of the explain hook's prints both texts",
          "[explain][explain_hook]") {
  /* Pins: a single name with two meanings -- a configuration key (SETFL)
   * or a command (train) that the application's hook also explains, as
   * RANDOM is the data key and the ALGO of TADAH:RANDOM -- prints the
   * command's or key's text, then a blank line, "<NAME> also names <what
   * the hook's names are>:" and the hook's text: "SETFL also names a widget
   * of the test:" and "widget SETFL"; "train also names a widget of the
   * test:" and "widget train", the name as the user wrote it.
   * Before the fix: does not compile (set_explain_hook takes one argument);
   * the key's or command's text alone was printed and the hook was not
   * asked, so `tadah explain RANDOM` printed the data key alone, although
   * the optimiser table says `tadah explain <ALGO>` describes TADAH:RANDOM. */
  using tadah::mlip::engines::set_explain_hook;
  const std::string setfl_alone = explain("SETFL");
  const std::string train_alone = explain("train");
  set_explain_hook(
      [](const std::string &name, std::ostream &out) {
        std::string upper = name;
        for (auto &ch : upper)
          ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        if (upper != "SETFL" && upper != "TRAIN") return false;
        out << "widget " << name << "\n";
        return true;
      },
      "a widget of the test");
  CHECK(explain("SETFL") ==
        setfl_alone + "\nSETFL also names a widget of the test:\nwidget SETFL\n");
  CHECK(explain("train") ==
        train_alone + "\ntrain also names a widget of the test:\nwidget train\n");
  set_explain_hook({}, "");
  CHECK(explain("SETFL") == setfl_alone);
}

TEST_CASE("tadah explain: the text of a command this program was built "
          "without ends with why",
          "[explain]") {
  /* Pins: after EngineFactory::registerNotBuilt("EXPAND", "tadah expand
   * needs a part this program was built without") (test_mlip registers no
   * such message of its own), `tadah explain expand` prints the command's
   * text (its help fields as sections: the line after "LONG DESCRIPTION:"
   * is the first of its long description, "Expands the pair function, the
   * density and the embedding function of a"), then a blank line and the
   * message with a full stop as its last two lines; the text of `tadah
   * explain data.split`, whose engine is never registered as not built,
   * and of `tadah explain expand.verbose`, an option of the command, do
   * not have the message. The case named tadah hpo before that command was
   * retired.
   * Before the fix: does not compile (EngineFactory has no
   * registerNotBuilt). */
  const std::string msg =
      "tadah expand needs a part this program was built without";
  tadah::mlip::engines::EngineFactory::registerNotBuilt("EXPAND", msg);
  const std::string out = explain("expand");
  INFO(out);
  const auto lines = lines_of(out);
  REQUIRE(lines.size() >= 3);
  const std::size_t long_at = line_at(lines, "LONG DESCRIPTION:");
  REQUIRE(long_at + 1 < lines.size());
  CHECK(lines[long_at + 1] ==
        "Expands the pair function, the density and the embedding function of a");
  CHECK(lines[lines.size() - 2].empty());
  CHECK(lines.back() == msg + ".");
  CHECK(explain("data.split").find(msg) == std::string::npos);
  CHECK(explain("expand.verbose").find(msg) == std::string::npos);
}

TEST_CASE("tadah explain: a retired key's text ends with why it is retired, "
          "what replaces it and its conversion",
          "[explain][retired]") {
  /* Pins: `tadah explain EWEIGHT` and `tadah explain WDBFILE_AUTO` print the
   * key's description, then a blank line and the lines "RETIRED: <reason>",
   * "REPLACED BY: <replacement>" and "CONVERSION: <conversion>" of the
   * blueprint's retired table, in this order (EWEIGHT's replacement names
   * ESIGMA and ENERGY false, its conversion 1000/(N sqrt(EWEIGHT)); that of
   * WDBFILE_AUTO names WDBFILE and n_d^-a); a retired key has no
   * EXAMPLES; the text of ESIGMA, a key that is not retired, has no
   * RETIRED line.
   * Before the fix: the text of a retired key was its description alone. */
  const std::string out = explain("EWEIGHT");
  INFO(out);
  const auto lines = lines_of(out);
  const std::size_t r = std::find_if(lines.begin(), lines.end(),
                                     [](const std::string &l) {
                                       return l.rfind("RETIRED: ", 0) == 0;
                                     }) -
                        lines.begin();
  REQUIRE(r < lines.size());
  REQUIRE(r >= 2);
  CHECK(lines[r - 1].empty());
  CHECK_THAT(lines[r], Catch::Matchers::Contains("total energy"));
  REQUIRE(r + 2 < lines.size());
  CHECK_THAT(lines[r + 1], Catch::Matchers::StartsWith("REPLACED BY: ESIGMA") &&
                               Catch::Matchers::Contains("ENERGY false"));
  CHECK_THAT(lines[r + 2], Catch::Matchers::StartsWith("CONVERSION: ") &&
                               Catch::Matchers::Contains("1000/(N sqrt(EWEIGHT))"));
  CHECK(out.find("EXAMPLES:") == std::string::npos);

  const std::string wa = explain("WDBFILE_AUTO");
  INFO(wa);
  CHECK_THAT(wa, Catch::Matchers::Contains("\nREPLACED BY: WDBFILE") &&
                     Catch::Matchers::Contains("n_d^-a"));
  CHECK(explain("ESIGMA").find("RETIRED:") == std::string::npos);
}

TEST_CASE("tadah explain: a deprecated key's text ends with why it is "
          "deprecated and that a fit refuses it",
          "[explain][deprecated]") {
  /* Pins: `tadah explain MBLOCK` (NBLOCK, MPIWPCKG, SIGMA: the deprecated
   * keys of the blueprint) prints the key's text, then a blank line and the
   * line "DEPRECATED: <the blueprint's deprecated text>", which says "A fit
   * refuses it." (MBLOCK's also "its value is ignored"); a deprecated key has
   * no EXAMPLES; the text of ESIGMA, a key that is not deprecated, has no
   * DEPRECATED line.
   * Before the fix: the text of a deprecated key was its description alone
   * ("ScaLAPACK row block size MB of the removed MPI training build."), and
   * said nothing of its having no effect or of a fit refusing it. */
  for (const char *key : {"MBLOCK", "NBLOCK", "MPIWPCKG", "SIGMA"}) {
    const std::string out = explain(key);
    INFO(key << ":\n" << out);
    const auto lines = lines_of(out);
    const std::size_t d = std::find_if(lines.begin(), lines.end(),
                                       [](const std::string &l) {
                                         return l.rfind("DEPRECATED: ", 0) ==
                                                0;
                                       }) -
                          lines.begin();
    REQUIRE(d < lines.size());
    REQUIRE(d >= 2);
    CHECK(lines[d - 1].empty());
    CHECK_THAT(lines[d], Catch::Matchers::Contains("A fit refuses it."));
    CHECK(out.find("EXAMPLES:") == std::string::npos);
  }
  CHECK_THAT(explain("MBLOCK"),
             Catch::Matchers::Contains("its value is ignored"));
  CHECK(explain("MBLOCK").find("REPLACED BY:") == std::string::npos);
  CHECK_THAT(explain("SIGMA"),
             Catch::Matchers::Contains("\nREPLACED BY: POSTERIOR true\n"));
  CHECK(explain("ESIGMA").find("DEPRECATED:") == std::string::npos);
}

/* Pins: tadah explain gives the status of a deprecated item (here marked
 * for the test alone): after the text of a key, "DEPRECATED: <reason>" and
 * "REPLACED BY: <replacement>" when set, and never the release that drops
 * it (the message's and tadah info deprecated's alone); after the text of
 * a key with a deprecated value, "DEPRECATED VALUE <value>: <reason>" and
 * its replacement; after the text of a registered name (Cut_Cos), its
 * status.
 * Before the change: only the text of a deprecated key's field. */
TEST_CASE("tadah explain: the status of a deprecated key, value and name",
          "[explain][deprecations]") {
  using namespace tadah::core;
  Deprecations marked;
  marked.add(DeprecatedItem{DeprecatedKind::Key, "BIAS", "",
                            Deprecation{"A test key.", "INTERCEPT", "9.9.0"}});
  marked.add(DeprecatedItem{DeprecatedKind::Value, "ATOM", "ENORM",
                            Deprecation{"A test value.", "SQRT", ""}});
  marked.add(DeprecatedItem{DeprecatedKind::Name, "Cut_Cos", "",
                            Deprecation{"A test name.", "", "9.9.0"}});
  const DeprecationsOverride mark(marked);
  const std::string bias = explain("BIAS");
  CHECK_THAT(bias, Catch::Matchers::Contains("\n\nDEPRECATED: A test key.\n"
                                             "REPLACED BY: INTERCEPT\n"));
  CHECK(bias.find("9.9.0") == std::string::npos);
  const std::string enorm = explain("ENORM");
  INFO(enorm);
  CHECK_THAT(enorm, Catch::Matchers::Contains(
                        "\n\nDEPRECATED VALUE ATOM: A test value.\n"
                        "REPLACED BY: SQRT\n"));
  CHECK(enorm.find("\nDEPRECATED:") == std::string::npos);
  CHECK_THAT(explain("Cut_Cos"),
             Catch::Matchers::EndsWith("\n\nDEPRECATED: A test name.\n"));
}

TEST_CASE("tadah explain: WATOM gives its two formats",
          "[explain]") {
  /* Pins: `tadah explain WATOM` prints the long description of WATOM, which
   * gives the two formats of its values, per species parallel to ATOM (the
   * weight of a pair the geometric mean) and explicit pair triples, then
   * which descriptors it weights.
   * Before the fix: the long description, which explain prints in place of
   * the description, gave which descriptors WATOM weights but not the
   * formats, which only the description had. */
  const std::string out = explain("WATOM");
  INFO(out);
  CHECK_THAT(out, Catch::Matchers::Contains("Per species, parallel to ATOM") &&
                      Catch::Matchers::Contains("sqrt(wi*wj)") &&
                      Catch::Matchers::Contains("pair triples") &&
                      Catch::Matchers::Contains("w(sym1,sym2) = w(sym2,sym1)"));
  CHECK_THAT(out, Catch::Matchers::Contains("D2_Dummy and DM_Dummy"));
}

TEST_CASE("tadah explain: a retired option of a command gives why it is "
          "retired, not the text of a key of its name",
          "[explain][retired]") {
  /* Pins: `tadah explain data.balance.rescale` (an option of Tadah! 1.5.0
   * that data balance retired) prints its description, then the lines
   * RETIRED, REPLACED BY and CONVERSION ("tadah data balance shifts
   * energies only"), and not the text of RESCALE of analysis bfunc; so do
   * data.balance.threshold, .force and .stress.
   * Before the fix: data balance had no such option, and tadah explain
   * printed the text of the configuration key RESCALE ("Rescales the
   * output of a command (tadah analysis bfunc ...") and exited 0. */
  for (const char *option : {"rescale", "threshold", "force", "stress"}) {
    const std::string out = explain(std::string("data.balance.") + option);
    INFO(option << ":\n" << out);
    CHECK_THAT(out, Catch::Matchers::Contains("\nRETIRED: ") &&
                        Catch::Matchers::Contains(
                            "CONVERSION: No option converts it: tadah data "
                            "balance shifts energies only"));
    CHECK(out.find("analysis bfunc") == std::string::npos);
  }
}

TEST_CASE("tadah explain: an inline role of a help text is shown as the text "
          "the documentation shows",
          "[explain]") {
  /* Pins: the help texts are reStructuredText (the configuration-keys page
   * renders them, and the CLI page shows an option's text in a
   * parsed-literal block, which renders its roles), so explain_text_lines
   * shows an inline role as its text: ':ref:`Title <label>`' as 'Title',
   * ':ref:`LAMBDA`' as 'LAMBDA', ':code:`M`' as 'M', ':math:`x^2`' as 'x^2',
   * two roles of one line each so, and a text with a back-quote but no
   * role as it is; a line of a literal block is kept as written (RST does
   * not read roles there). `tadah explain OALGO` (whose text cites LAMBDA
   * with :ref:) prints no ':ref:`' and the line "coefficients. Option 1 or
   * 3, or a LAMBDA above 0, suits data that may" ("a :ref:`LAMBDA` above
   * 0" in its text).
   * Before the fix: the roles were printed as written (":ref:`LAMBDA`"). */
  CHECK(explain_text_lines(
            "The page :ref:`What a Fit Minimises <fit_objective>` and "
            ":ref:`LAMBDA`.\n") ==
        std::vector<std::string>{"The page What a Fit Minimises and LAMBDA."});
  CHECK(explain_text_lines(":code:`M` = :math:`x^2`, `not a role`\n") ==
        std::vector<std::string>{"M = x^2, `not a role`"});
  CHECK(explain_text_lines("Literal::\n\n    :ref:`kept` here\n\nAfter "
                           ":ref:`LAMBDA`\n") ==
        std::vector<std::string>{"Literal:", "", "    :ref:`kept` here", "",
                                 "After LAMBDA"});
  const std::string oalgo = explain("OALGO");
  INFO(oalgo);
  CHECK(oalgo.find(":ref:`") == std::string::npos);
  CHECK(tadah::core::BlueprintParser::getKeysMapRef()
            .at("OALGO")
            .longDescription.find("a :ref:`LAMBDA` above 0") !=
        std::string::npos);
  CHECK(has_line(lines_of(oalgo), "coefficients. Option 1 or 3, or a LAMBDA "
                                  "above 0, suits data that may"));
}

namespace {
// The lines of `text` that begin with `head`: the heads of the sections of
// a name of FITMODE.
std::vector<std::string> heads(const std::string &text,
                               const std::string &head) {
  std::vector<std::string> out;
  for (const auto &l : lines_of(text))
    if (l.rfind(head, 0) == 0) out.push_back(l);
  return out;
}

// The heads of the sections of options in @p text ("--script: an option of
// a PC_LAMMPS or PC_FAILPROBE line.").
std::vector<std::string> option_heads(const std::string &text) {
  static const std::regex head(R"(^\S+: (an|a refused) option of .* line\.$)");
  std::vector<std::string> out;
  for (const auto &l : lines_of(text))
    if (std::regex_match(l, head)) out.push_back(l);
  return out;
}
}  // namespace

TEST_CASE("tadah explain: a name of FITMODE lists each of its places, and "
          "BLOCK.KEY gives one",
          "[explain][fitmode]") {
  /* Pins: `tadah explain SEED` explains the two keys SEED of FITMODE,
   * which only the module of the iterative solvers reads and every build
   * knows (fit::module_texts()): that of a SOLVER or EXPLORE block (an
   * INNER block refuses it), the seed of the solver, then that of an INIT
   * or RESTART block, the
   * seed of its starting points, each a section with a head of what it is
   * and where it stands, the synopsis of its line and its text, after a
   * blank line; `tadah explain SOLVER.SEED` (and solver.seed) gives the
   * first alone, INIT.SEED the second alone, STAGE2.FIT the line FIT of a
   * stage; SOLVER.NOSUCH is refused naming the block. A block, a strategy
   * and a key of every build have their sections too: STAGE2, NFP, FIT.
   * Before the fix: SEED threw "tadah explain: no command or configuration
   * key 'SEED'", SOLVER.SEED "tadah explain: no command 'SOLVER'". */
  const std::string solver_head =
      "SEED: a solver setting in a SOLVER or EXPLORE block.";
  const std::string init_head =
      "SEED: a solver setting in an INIT or RESTART block.";
  std::string seed;
  REQUIRE_NOTHROW(seed = explain("SEED"));
  INFO(seed);
  CHECK(heads(seed, "SEED: ") ==
        std::vector<std::string>{solver_head, init_head});
  CHECK(seed.rfind(solver_head + "\n  SEED <n>\nThe seed of the random "
                                 "numbers of the solver",
                   0) == 0);
  CHECK(seed.find("\n\n" + init_head + "\n  SEED <n>\nThe seed of the first "
                                       "METHOD line of the block") !=
        std::string::npos);
  for (const char *name : {"SOLVER.SEED", "solver.seed"}) {
    INFO(name);
    std::string one;
    REQUIRE_NOTHROW(one = explain(name));
    CHECK(heads(one, "SEED: ") == std::vector<std::string>{solver_head});
    CHECK(seed.rfind(one, 0) == 0);
  }
  const std::string init = explain("INIT.SEED");
  CHECK(heads(init, "SEED: ") == std::vector<std::string>{init_head});
  CHECK(seed.find(init) != std::string::npos);
  CHECK(explain("STAGE2.FIT").rfind("FIT: a line in a STAGE<n> block.\n", 0) ==
        0);
  CHECK_THROWS_WITH(explain("SOLVER.NOSUCH"),
                    "tadah explain: the SOLVER block of FITMODE has no key "
                    "'NOSUCH'");
  CHECK(explain("STAGE2").rfind(
            "STAGE<n> ... ENDSTAGE<n>: a block directly in FITMODE.\n", 0) ==
        0);
  CHECK(explain("nfp").rfind(
            "STRATEGY NFP: a strategy of two stages, STAGE1 and STAGE2.\n",
            0) == 0);
}

TEST_CASE("tadah explain: data gives the command group and the block DATA",
          "[explain][fitmode]") {
  /* Pins: `tadah explain data` prints the help of the command group data,
   * then a blank line and the section of the block DATA of FITMODE: its
   * head "DATA ... ENDDATA: a block directly in FITMODE." and its text;
   * `tadah explain data.merge` gives the subcommand alone, `data.ID` the
   * key ID of the block, `data.DBFILE` the key DBFILE of the block with
   * the text of the configuration key DBFILE.
   * Before the fix: `tadah explain data` printed the command alone, and
   * data.ID threw "tadah explain: data has no subcommand or option 'ID',
   * and it is no configuration key". */
  const auto &tasks = tadah::core::BlueprintParser::getTasksMapRef();
  const std::string group = explain_command_text(tasks.at("DATA"));
  const std::string out = explain("data");
  INFO(out);
  REQUIRE(out.rfind(group, 0) == 0);
  CHECK(out.substr(group.size()).rfind(
            "\nDATA ... ENDDATA: a block directly in FITMODE.\nA set of "
            "data: its datasets (DBFILE)",
            0) == 0);
  CHECK(explain("data.merge") == explain_command_text(tasks.at("DATA.merge")));
  CHECK(explain("data.ID").rfind("ID: a data setting in a DATA block.\n", 0) ==
        0);
  const auto &keys = tadah::core::BlueprintParser::getKeysMapRef();
  const std::string dbfile = explain("DATA.DBFILE");
  INFO(dbfile);
  CHECK(dbfile == "DBFILE: a data setting in a DATA block.\n  DBFILE <file> "
                  "...\n" +
                      explain_key_text(keys.at("DBFILE")));
}

TEST_CASE("tadah explain: ALGO lists the closed-form algorithms",
          "[explain][fitmode]") {
  /* Pins: `tadah explain ALGO` gives the key ALGO of a SOLVER block, whose
   * text ends with the closed-form algorithms of every build, a row each
   * with the forms that it minimises ("  TADAH:CHOLESKY      SUM, KERNEL"),
   * then the key ALGO of the module's EXPLORE and INNER blocks.
   * Before the fix: without the application's hook (test_mlip sets none)
   * it threw "tadah explain: no command or configuration key 'ALGO'". */
  std::string out;
  REQUIRE_NOTHROW(out = explain("ALGO"));
  INFO(out);
  CHECK(out.rfind("ALGO: a solver setting in a SOLVER block.\n", 0) == 0);
  const auto lines = lines_of(out);
  const std::size_t at = line_at(lines, "that each minimises:");
  REQUIRE(at < lines.size());
  const auto &algorithms =
      tadah::mlip::fit::every_build_registry().algorithms;
  REQUIRE(algorithms.size() == 4);
  for (std::size_t i = 0; i < algorithms.size(); ++i) {
    INFO(algorithms[i].name);
    REQUIRE(at + 1 + i < lines.size());
    CHECK(lines[at + 1 + i].rfind(
              "  " + algorithms[i].lib + ":" + algorithms[i].name + " ", 0) ==
          0);
  }
  CHECK(has_line(lines, "  TADAH:CHOLESKY      SUM, KERNEL"));
  CHECK(heads(out, "ALGO: ") ==
        std::vector<std::string>{
            "ALGO: a solver setting in a SOLVER block.",
            "ALGO: a solver setting in an EXPLORE or INNER block."});
}

TEST_CASE("tadah explain: a key whose text is that of the configuration "
          "key gives its place after it",
          "[explain][fitmode]") {
  /* Pins: `tadah explain ESIGMA` prints the text of the configuration key
   * ESIGMA, as before, then a blank line and the head and synopsis of the
   * key of FITMODE, whose default, 1, is that of the configuration key;
   * OUTFILE ends with "DEFAULT: pot_<strategy>.tadah", the default in
   * FITMODE, which the configuration key does not have.
   * Before the fix: the text of the configuration key alone. */
  const auto &keys = tadah::core::BlueprintParser::getKeysMapRef();
  CHECK(explain("ESIGMA") ==
        explain_key_text(keys.at("ESIGMA")) +
            "\nESIGMA: an objective setting in an OBJECTIVE block.\n"
            "  ESIGMA <number>\n");
  CHECK(explain("OUTFILE") == explain_key_text(keys.at("OUTFILE")) +
                                  "\nOUTFILE: a run setting directly in "
                                  "FITMODE.\n  OUTFILE <file>\n\nDEFAULT: "
                                  "pot_<strategy>.tadah\n");
}

TEST_CASE("tadah explain: a build without the module explains its keys and "
          "names the build",
          "[explain][fitmode]") {
  /* Pins: after set_explain_not_built(words), as a tadah built without the
   * module of the iterative solvers calls it, `tadah explain MAXEVAL`
   * explains the key of a SOLVER, EXPLORE or INNER block, with its text
   * from the module's registry, and ends with a blank line and "MAXEVAL"
   * with the words and a full stop; so do WORKERS, a run setting that only
   * the module reads, and INIT.SEED and the block INIT; ESIGMA, which every
   * build reads, does not. With the words empty, the default, no such line.
   * Before the fix: MAXEVAL threw "tadah explain: no command or
   * configuration key 'MAXEVAL'", and set_explain_not_built did not
   * exist. */
  using tadah::mlip::engines::set_explain_not_built;
  const std::string words = " needs the build of the test";
  set_explain_not_built(words);
  std::string out;
  REQUIRE_NOTHROW(out = explain("MAXEVAL"));
  INFO(out);
  CHECK(out.rfind("MAXEVAL: a solver setting in a SOLVER, EXPLORE or INNER "
                  "block.\n  MAXEVAL <n>\nThe evaluation budget",
                  0) == 0);
  const std::string tail = "\n\nMAXEVAL needs the build of the test.\n";
  CHECK(out.size() > tail.size());
  CHECK(out.compare(out.size() - tail.size(), tail.size(), tail) == 0);
  for (const auto &[name, line] :
       std::vector<std::pair<std::string, std::string>>{
           {"WORKERS", "WORKERS needs the build of the test."},
           {"INIT.SEED", "SEED needs the build of the test."},
           {"INIT", "INIT needs the build of the test."}}) {
    INFO(name);
    const auto lines = lines_of(explain(name));
    REQUIRE(lines.size() > 2);
    CHECK(lines.back() == line);
    CHECK(lines[lines.size() - 2].empty());
  }
  CHECK(explain("ESIGMA").find(words) == std::string::npos);
  set_explain_not_built("");
  CHECK(explain("MAXEVAL").find(words) == std::string::npos);
}

TEST_CASE("tadah explain: a line of the module or FIT lists its forms and "
          "options, and LINE.OPTION gives one",
          "[explain][fitmode]") {
  /* Pins: `tadah explain PC_LAMMPS` prints the section of the line, then,
   * each after a blank line, a section for each option that the line takes
   * (fit::module_options()), in the order of the module's registry: a head
   * of what it is and the lines that take it ("--script: an option of a
   * PC_LAMMPS or PC_FAILPROBE line.", "--ncpu: a refused option of ..."),
   * its synopsis and its text; PC_FAILPROBE lists --script and its own
   * --gate, not --varloss; RHOGATE its R_LO; PC_OBSERVABLE its form
   * cohesive_energy, then the options of that form ("--species: an option
   * of a PC_OBSERVABLE cohesive_energy line."); FIT, a key of every build
   * whose line with bounds the module reads, its form AUTO ("AUTO: a form
   * of a FIT line."), the options of that form, then LIN, LOG and ASINH.
   * `tadah explain PC_LAMMPS.--hotvar` (any letter case) prints the section
   * of that option alone, and so do RHOGATE.R_LO, PC_FAILPROBE.--gate,
   * PC_OBSERVABLE.--species and FIT.RATIO. A line without the option is
   * refused naming it as a key of FITMODE and the form that lists its
   * options (FIT.WEIGHTS); KEY.NAME of another key of FITMODE that is no
   * block, TRAINING.ID, is refused naming TRAINING as a key of FITMODE. In
   * a build without the module the line that names the build ends the text
   * of a line of the module, after the options, and names the line and the
   * option for one option; FIT.RATIO names no build.
   * Before the fix: PC_LAMMPS and FIT printed no option,
   * PC_LAMMPS.--hotvar threw "tadah explain: no command 'PC_LAMMPS'", and
   * FIT.WEIGHTS and FIT.RATIO "tadah explain: no command 'FIT'". */
  using tadah::mlip::engines::set_explain_not_built;
  const std::string hotvar =
      "--hotvar: an option of a PC_LAMMPS line.\n"
      "  --hotvar <name> <min> <max> [<initial>]\nA LAMMPS variable that the "
      "script computes";
  std::string one;
  for (const char *name : {"PC_LAMMPS.--hotvar", "pc_lammps.--HOTVAR"}) {
    INFO(name);
    REQUIRE_NOTHROW(one = explain(name));
    CHECK(one.rfind(hotvar, 0) == 0);
    CHECK(option_heads(one).size() == 1);
  }
  std::string line;
  REQUIRE_NOTHROW(line = explain("PC_LAMMPS"));
  INFO(line);
  CHECK(line.rfind("PC_LAMMPS: an objective setting in an OBJECTIVE block.\n",
                   0) == 0);
  CHECK(line.find("\n\n" + one) != std::string::npos);
  std::vector<std::string> options;
  for (const auto &o : tadah::mlip::fit::module_options())
    for (const std::string &l : o.lines)
      if (l == "PC_LAMMPS") {
        INFO(o.name);
        CHECK(line.find("\n  " + o.synopsis + "\n") != std::string::npos);
        options.push_back(o.name);
      }
  CHECK(options ==
        std::vector<std::string>{"--script", "--varloss", "--invar",
                                 "--outvar", "--failscore", "--maxtime",
                                 "--hotvar", "--failvar", "--ncpu"});
  const auto lines = lines_of(line);
  CHECK(has_line(lines, "--script: an option of a PC_LAMMPS or PC_FAILPROBE "
                        "line."));
  CHECK(has_line(lines, "--ncpu: a refused option of a PC_LAMMPS or "
                        "PC_FAILPROBE line."));
  CHECK(option_heads(line).size() == options.size());
  const std::string probe = explain("PC_FAILPROBE");
  CHECK(option_heads(probe).size() == 8);
  CHECK(has_line(lines_of(probe), "--gate: an option of a PC_FAILPROBE line."));
  CHECK_FALSE(has_line(lines_of(probe),
                       "--varloss: an option of a PC_LAMMPS line."));
  CHECK(has_line(lines_of(explain("RHOGATE")),
                 "R_LO: an option of a RHOGATE line."));
  const auto observable = lines_of(explain("PC_OBSERVABLE"));
  CHECK(line_at(observable, "cohesive_energy: a form of a PC_OBSERVABLE "
                            "line.") <
        line_at(observable, "--species: an option of a PC_OBSERVABLE "
                            "cohesive_energy line."));
  CHECK(line_at(observable, "--species: an option of a PC_OBSERVABLE "
                            "cohesive_energy line.") < observable.size());
  const auto fit = lines_of(explain("FIT"));
  REQUIRE(fit.size() > 2);
  CHECK(fit.front() == "FIT: a line in a STAGE<n> block.");
  std::size_t at = 0;
  for (const char *head :
       {"AUTO: a form of a FIT line.", "RATIO: an option of a FIT AUTO line.",
        "FRAC: an option of a FIT AUTO line.",
        "FLOOR: an option of a FIT AUTO line.",
        "GROUP_FLOOR: an option of a FIT AUTO line.",
        "LIN: an option of a FIT line.", "LOG: an option of a FIT line.",
        "ASINH: an option of a FIT line."}) {
    INFO(head);
    const std::size_t next = line_at(fit, head);
    CHECK(next < fit.size());
    CHECK(next > at);
    at = next;
  }
  CHECK(has_line(fit, "  FIT <KEY> (<indices>) AUTO [RATIO <f> | FRAC <p>] "
                      "[FLOOR <a>] [GROUP_FLOOR <r>] [LIN | LOG | ASINH <c>]"));
  for (const auto &[name, head] :
       std::vector<std::pair<std::string, std::string>>{
           {"RHOGATE.R_LO", "R_LO: an option of a RHOGATE line.\n"},
           {"PC_FAILPROBE.--gate", "--gate: an option of a PC_FAILPROBE "
                                   "line.\n"},
           {"PC_OBSERVABLE.--species", "--species: an option of a "
                                       "PC_OBSERVABLE cohesive_energy "
                                       "line.\n"},
           {"fit.ratio", "RATIO: an option of a FIT AUTO line.\n  RATIO "
                         "<f>\n"}}) {
    INFO(name);
    std::string out;
    REQUIRE_NOTHROW(out = explain(name));
    CHECK(out.rfind(head, 0) == 0);
  }
  for (const auto &[name, message] :
       std::vector<std::pair<std::string, std::string>>{
           {"PC_LAMMPS.--nosuch", "tadah explain: PC_LAMMPS, a key of "
                                  "FITMODE, has no option '--nosuch'; tadah "
                                  "explain PC_LAMMPS lists its options"},
           {"PC_FAILPROBE.--varloss", "tadah explain: PC_FAILPROBE, a key of "
                                      "FITMODE, has no option '--varloss'; "
                                      "tadah explain PC_FAILPROBE lists its "
                                      "options"},
           {"FIT.WEIGHTS", "tadah explain: FIT, a key of FITMODE, has no "
                           "option 'WEIGHTS'; tadah explain FIT lists its "
                           "options"},
           {"fit.weights", "tadah explain: FIT, a key of FITMODE, has no "
                           "option 'weights'; tadah explain FIT lists its "
                           "options"},
           {"TRAINING.ID", "tadah explain: TRAINING is a key of FITMODE, not "
                           "a block; tadah explain TRAINING explains it"}}) {
    INFO(name);
    std::string printed;
    CHECK_THROWS_WITH(printed = explain(name), message);
    CHECK(printed.empty());
  }
  const std::string words = " needs the build of the test";
  set_explain_not_built(words);
  const auto built = lines_of(explain("PC_LAMMPS"));
  const auto alone = lines_of(explain("PC_LAMMPS.--hotvar"));
  const std::string ratio = explain("FIT.RATIO");
  set_explain_not_built("");
  CHECK(ratio.find(words) == std::string::npos);
  REQUIRE(built.size() > 2);
  CHECK(built.back() == "PC_LAMMPS needs the build of the test.");
  CHECK(heads(line, "PC_LAMMPS needs").empty());
  REQUIRE(alone.size() > 2);
  CHECK(alone.back() == "PC_LAMMPS --hotvar needs the build of the test.");
}

TEST_CASE("tadah explain: the indexed metric lines count the DBFILE entries "
          "of the validation data",
          "[explain][fitmode]") {
  /* Pins: the text of PC_ERMSE, PC_FRMSE and PC_SRMSE_GPA says that their
   * indices count the DBFILE entries of the DATA blocks that the
   * VALIDATION line names, as the check of an index counts them: one
   * DBFILE line of two files gives two datasets.
   * Before the fix: the texts said that the indices count the DBFILE
   * lines. */
  const std::string sentence =
      "The indices count the datasets of the validation data from 1: the "
      "DBFILE entries of the DATA blocks that the VALIDATION line of the "
      "stage names, in its order.";
  for (const char *key : {"PC_ERMSE", "PC_FRMSE", "PC_SRMSE_GPA"}) {
    INFO(key);
    std::istringstream in(explain(key));
    std::string text, word;
    while (in >> word)
      text += (text.empty() ? "" : " ") + word;
    INFO(text);
    CHECK(text.find(sentence) != std::string::npos);
  }
}

TEST_CASE("tadah explain: the keys and commands of training name tadah train, "
          "not the retired tadah hpo",
          "[explain]") {
  /* Pins: the texts of the configuration keys that a nested fit reads
   * (AMPGRIDMB, MPARAMS, AUDIT, HEALTH_LOG, ATOM, WATOM, WEIGHTS,
   * FIXWEIGHT, FIXINDEX), of the target-file key HPOTARGET and of the
   * commands tadah analysis check_bounds and suggest_bounds say what
   * tadah train and a nested fit do: none names `tadah hpo`, a retired
   * command, or `tadah hpo --check`.
   * Before the fix: each of them named tadah hpo ("tadah hpo can search
   * them (OPTIM AMPGRIDMB)", "Warnings of the health monitor of tadah
   * hpo", "Target file of a tadah hpo run", ...). */
  for (const char *name :
       {"AMPGRIDMB", "MPARAMS", "AUDIT", "HEALTH_LOG", "ATOM", "WATOM",
        "WEIGHTS", "FIXWEIGHT", "FIXINDEX", "HPOTARGET",
        "analysis.check_bounds", "analysis.suggest_bounds"}) {
    INFO(name);
    std::string text;
    REQUIRE_NOTHROW(text = explain(name));
    INFO(text);
    std::string joined, word;
    std::istringstream in(text);
    while (in >> word)
      joined += (joined.empty() ? "" : " ") + word;
    CHECK(joined.find("tadah hpo") == std::string::npos);
  }
}

TEST_CASE("tadah explain: CHECK and VALIDATION say what the retired tadah "
          "hpo converts them into, and the commands of fitting name a "
          "solver",
          "[explain]") {
  /* Pins: CHECK and VALIDATION, settings of the retired tadah hpo, say
   * what it converts them into (the --dry-run of the tadah train command
   * that it prints, a DATA block that STAGE2 reads) and that tadah train
   * refuses a CHECK line beside a FITMODE block; the texts of tadah train,
   * tadah expand and tadah analysis suggest_bounds name no optimiser, no
   * search and no validation configuration.
   * Before the fix: "Checks the setup of tadah hpo without running it",
   * "The validation configuration file of `tadah hpo`", "An optimiser
   * searches the values that the FIT lines of STAGE2 name", "Suggests
   * search bounds" and "a linear least-squares fit without a search". */
  const auto joined = [](const std::string &name) {
    std::string text, out, word;
    REQUIRE_NOTHROW(text = explain(name));
    std::istringstream in(text);
    while (in >> word)
      out += (out.empty() ? "" : " ") + word;
    return out;
  };
  const std::string check = joined("CHECK");
  INFO(check);
  CHECK(check.find("adds --dry-run to the tadah train command") !=
        std::string::npos);
  CHECK(check.find("tadah train refuses a CHECK line beside a FITMODE block") !=
        std::string::npos);
  const std::string validation = joined("VALIDATION");
  INFO(validation);
  CHECK(validation.find("a DATA block that the VALIDATION line of STAGE2 "
                        "names") != std::string::npos);
  for (const char *name :
       {"CHECK", "VALIDATION", "train", "expand", "analysis.suggest_bounds"}) {
    const std::string text = joined(name);
    INFO(name << ": " << text);
    for (const char *retired :
         {"optimiser", "search", "validation configuration", "Checks the "
          "setup"})
      CHECK(text.find(retired) == std::string::npos);
  }
}

TEST_CASE("tadah explain: LAMBDA, OALGO, FIXINDEX and FIXWEIGHT name the "
          "lines of a training configuration that replace the forms it "
          "refuses, and no help gives such a form for a fit",
          "[explain]") {
  /* Pins: a training configuration refuses LAMBDA -1, OALGO, FIXINDEX and
   * FIXWEIGHT, naming the line that replaces each, and `tadah explain`
   * names it too: FIT LAMBDA for LAMBDA -1, the lines LIB TADAH, ALGO and
   * RANK_TOL of a SOLVER block for OALGO, a FIX WEIGHTS line for FIXINDEX
   * and FIXWEIGHT. LAMBDA gives no -1 in its description or its examples;
   * LAMBDA, ALPHA, BETA, BIAS and VERBOSE name neither LAMBDA -1, OALGO,
   * FIXINDEX nor FIXWEIGHT as a way to set up a fit (ALPHA, BETA and
   * VERBOSE name the evidence approximation by FIT LAMBDA, LAMBDA and BIAS
   * hold an intercept with a FIX WEIGHTS line), and OALGO names no LAMBDA
   * -1.
   * Before the fix: LAMBDA's description gave "-1 the evidence
   * approximation" and its examples -1, its text "needs OALGO 3" and
   * "fixed with FIXINDEX and FIXWEIGHT"; ALPHA, BETA, VERBOSE and OALGO
   * named "(LAMBDA -1)", BIAS "FIXINDEX and FIXWEIGHT"; no text named the
   * line that replaces each form. */
  const auto joined = [](const std::string &name) {
    std::string text, out, word;
    REQUIRE_NOTHROW(text = explain(name));
    std::istringstream in(text);
    while (in >> word)
      out += (out.empty() ? "" : " ") + word;
    return out;
  };
  const auto &keys = tadah::core::BlueprintParser::getKeysMapRef();
  const auto &lambda_key = keys.at("LAMBDA");
  CHECK(lambda_key.description.find("-1") == std::string::npos);
  CHECK(std::find(lambda_key.examples.begin(), lambda_key.examples.end(),
                  "-1") == lambda_key.examples.end());
  CHECK_FALSE(lambda_key.examples.empty());
  const std::string lambda = joined("LAMBDA");
  INFO(lambda);
  CHECK(lambda.find("A training configuration refuses LAMBDA -1, which FIT "
                    "LAMBDA replaces.") != std::string::npos);
  CHECK(lambda.find("every intercept coefficient held by a FIX WEIGHTS line "
                    "of the stage") != std::string::npos);
  for (const char *name : {"LAMBDA", "ALPHA", "BETA", "BIAS", "VERBOSE"}) {
    const std::string text = joined(name);
    INFO(name << ": " << text);
    for (const char *retired : {"OALGO", "FIXINDEX", "FIXWEIGHT"})
      CHECK(text.find(retired) == std::string::npos);
    if (std::string(name) != "LAMBDA")
      CHECK(text.find("LAMBDA -1") == std::string::npos);
  }
  for (const char *name : {"ALPHA", "BETA", "VERBOSE"}) {
    const std::string text = joined(name);
    INFO(name << ": " << text);
    CHECK(text.find("the evidence approximation (FIT LAMBDA)") !=
          std::string::npos);
  }
  const std::string bias = joined("BIAS");
  INFO(bias);
  CHECK(bias.find("intercepts held by a FIX WEIGHTS line") !=
        std::string::npos);
  const std::string oalgo = joined("OALGO");
  INFO(oalgo);
  CHECK(oalgo.find("LAMBDA -1") == std::string::npos);
  CHECK(oalgo.find("A training configuration refuses an OALGO line. The "
                   "lines LIB TADAH and ALGO in the SOLVER block of a stage "
                   "name the algorithm in its place: ALGO SVD, ALGO QR, "
                   "ALGO SVD_EVIDENCE or ALGO CHOLESKY for the options 1 to "
                   "4. The line RANK_TOL there gives the rank threshold "
                   "M.") != std::string::npos);
  const std::string fixindex = joined("FIXINDEX");
  INFO(fixindex);
  CHECK(fixindex.find("A training configuration refuses a FIXINDEX line: the "
                      "line FIX WEIGHTS (<indices>) <value> ... of a stage "
                      "holds the coefficients of its indices at its values, "
                      "one for each index.") != std::string::npos);
  const std::string fixweight = joined("FIXWEIGHT");
  INFO(fixweight);
  CHECK(fixweight.find("A training configuration refuses a FIXWEIGHT line: "
                       "the values of the line FIX WEIGHTS (<indices>) "
                       "<value> ... of a stage hold the coefficients of its "
                       "indices, one value for each index.") !=
        std::string::npos);
}

TEST_CASE("tadah explain: the commands that read a FITMODE block, "
          "HPOTARGET and VALIDATION say that an HPOTARGET or VALIDATION "
          "line beside the block is refused",
          "[explain]") {
  /* Pins: the behaviour of tadah train, which names the CHECK line too,
   * and of tadah analysis suggest_bounds and dataset_stats, and the texts
   * of HPOTARGET and VALIDATION, say that such a line beside a FITMODE
   * block is refused; the two keys say what replaces it.
   * Before the change: none of them named the refusal (the commands read
   * past both lines). */
  const auto joined = [](const std::string &name) {
    std::string text, out, word;
    REQUIRE_NOTHROW(text = explain(name));
    std::istringstream in(text);
    while (in >> word)
      out += (out.empty() ? "" : " ") + word;
    return out;
  };
  const std::string train = joined("train");
  INFO(train);
  CHECK(train.find("An HPOTARGET, VALIDATION or CHECK line outside the "
                   "block is refused, naming what replaces it.") !=
        std::string::npos);
  const std::string suggest = joined("analysis.suggest_bounds");
  INFO(suggest);
  CHECK(suggest.find("one with an HPOTARGET or VALIDATION line beside the "
                     "block,") != std::string::npos);
  const std::string stats = joined("analysis.dataset_stats");
  INFO(stats);
  CHECK(stats.find("ERROR: a STRUCTURE, HPOTARGET or VALIDATION line beside "
                   "a FITMODE block is refused.") != std::string::npos);
  const std::string target = joined("HPOTARGET");
  INFO(target);
  CHECK(target.find("tadah train refuses an HPOTARGET line beside a "
                    "FITMODE block: the lines of that file stand in the "
                    "STAGE2 block of FITMODE.") != std::string::npos);
  const std::string validation = joined("VALIDATION");
  INFO(validation);
  CHECK(validation.find("tadah train refuses a VALIDATION line beside a "
                        "FITMODE block: a DATA block holds the datasets of "
                        "that file, with an ID that the VALIDATION line of "
                        "the stage that scores them names.") !=
        std::string::npos);
}

namespace {
// What ExplainEngine::run returns for `tadah explain <option>`, with what it
// writes to standard output in @p out.
int explain_status(const std::string &option, std::string &out) {
  Context c;
  c.add("OPTION", option);
  Task task("explain", c);
  std::ostringstream captured;
  std::streambuf *old = std::cout.rdbuf(captured.rdbuf());
  int status = -1;
  try {
    status = ExplainEngine().run(task);
  } catch (...) {
    std::cout.rdbuf(old);
    throw;
  }
  std::cout.rdbuf(old);
  out = captured.str();
  return status;
}
}  // namespace

TEST_CASE("tadah explain: D2_ZBL gives its parameters, a0, s0, p0 and p1, "
          "with their defaults",
          "[explain][descriptor]") {
  /* Pins: `tadah explain D2_ZBL` exits 0 and prints what the descriptor
   * is, its TYPE2B line with a0, s0, p0 and p1, a row for each with the
   * default that -1 selects, that the element pairs of one line share its
   * functions, an example and its page.
   * Before the fix: refused, "tadah explain: no command or configuration
   * key 'D2_ZBL'". */
  std::string out;
  REQUIRE_NOTHROW(explain_status("D2_ZBL", out));
  CHECK(explain_status("D2_ZBL", out) == EXIT_SUCCESS);
  CHECK(out ==
        "D2_ZBL: Ziegler-Biersack-Littmark screened nuclear repulsion "
        "(TYPE2B).\n"
        "  TYPE2B D2_ZBL a0 s0 p0 p1 <EL1> <EL2> ...\n"
        "  a0  screening length scale in Å (-1: 0.52917721067)\n"
        "  s0  screening multiplier (-1: 0.88534)\n"
        "  p0  exponent of the atomic number Zi of a pair (-1: 0.23)\n"
        "  p1  exponent of the atomic number Zj of a pair (-1: 0.23)\n"
        "  The element pairs of one line share its functions.\n"
        "  Example: TYPE2B D2_ZBL -1 -1 -1 -1 Ta Ta\n"
        "  Page: Descriptors.\n");
}

TEST_CASE("tadah explain: each registered descriptor gives its TYPE line, "
          "its parameters, an example and its page",
          "[explain][descriptor]") {
  /* Pins: `tadah explain <name>` of each name of the descriptor registry
   * exits 0, in any letter case with the same text, and prints: a head
   * "<name>: ... (TYPE2B)." for a D2_ name or "(TYPEMB)." for a DM_ name,
   * on one line or more; the TYPE line of the name (D2_mJoin and
   * DM_mJoin: the line of the name, then the line of a descriptor; DM_Embed:
   * its DESCRIPTOR block and its TYPEMB @<ID> line); a row for each word of
   * that line between the name and the element pairs (D2_Blip: N_C, the
   * number of CGRID2B values, and N_S); that the element pairs of one line
   * (DM_Embed: of the PAIRS line of a block) share its functions; a line
   * "  Example:" and a line "  Page: <page>."; no line longer than 79
   * characters.
   * Before the fix: each is refused, "tadah explain: no command or
   * configuration key '<name>'". */
  const std::vector<std::string> names =
      tadah::core::Registry<tadah::models::D_Base>::names();
  REQUIRE(names.size() > 30);
  for (const std::string &name : names) {
    INFO(name);
    std::string out, lower;
    REQUIRE_NOTHROW(explain_status(name, out));
    CHECK(explain_status(name, out) == EXIT_SUCCESS);
    std::string low = name;
    std::transform(low.begin(), low.end(), low.begin(),
                   [](unsigned char ch) { return std::tolower(ch); });
    CHECK(explain_status(low, lower) == EXIT_SUCCESS);
    CHECK(lower == out);
    INFO(out);
    const std::vector<std::string> lines = lines_of(out);
    REQUIRE(lines.size() >= 4);
    const bool two_body = name.rfind("D2_", 0) == 0;
    const std::string key = two_body ? "TYPE2B" : "TYPEMB";
    CHECK(lines[0].rfind(name + ": ", 0) == 0);
    CHECK(out.find(" (" + key + ").\n") != std::string::npos);
    for (const auto &l : lines) CHECK(l.size() <= 79);
    // The first line of the synopsis, after the head (which a long
    // description breaks into lines).
    std::size_t s = 1;
    const std::string first =
        name == "DM_Embed" ? "  DESCRIPTOR " : "  " + key + " " + name;
    while (s < lines.size() && lines[s].rfind(first, 0) != 0) ++s;
    REQUIRE(s + 1 < lines.size());
    if (name == "DM_Embed") {
      CHECK(lines[s] == "  DESCRIPTOR <ID> DM_Embed ... ENDDESCRIPTOR");
      CHECK(lines[s + 1] == "  TYPEMB @<ID>");
      CHECK(has_line(lines, "  The element pairs of the PAIRS line of a "
                            "block share its functions."));
      CHECK(has_line(lines, "  Page: DM_Embed Descriptor."));
    } else if (name.find("mJoin") != std::string::npos) {
      CHECK(lines[s] == "  " + key + " " + name);
      CHECK(lines[s + 1].rfind("  " + key + " " + name.substr(0, 3) +
                                   "<Name>",
                               0) == 0);
      CHECK(has_line(lines,
                     "  The element pairs of one line share its functions."));
      CHECK(has_line(lines, "  Page: Composite Descriptors."));
    } else {
      CHECK(lines[s].find(" <EL1> <EL2> ...") !=
            std::string::npos);
      CHECK(has_line(lines,
                     "  The element pairs of one line share its functions."));
      CHECK(has_line(lines, "  Page: " + std::string(name == "DM_REAM"
                                                         ? "DM_REAM Descriptor"
                                                         : "Descriptors") +
                                "."));
      // A row for each word of the synopsis between the name and the pairs.
      std::istringstream words(lines[s]);
      std::string w;
      words >> w >> w;
      while (words >> w && w != "<EL1>") {
        INFO(w);
        bool row = false;
        for (std::size_t i = s + 1; i < lines.size(); ++i)
          row = row || lines[i].rfind("  " + w + " ", 0) == 0 ||
                lines[i].rfind("  " + w + ",", 0) == 0 ||
                lines[i].find(", " + w + " ") != std::string::npos;
        CHECK(row);
      }
    }
    bool example = false;
    for (const auto &l : lines)
      example = example || l.rfind("  Example:", 0) == 0;
    CHECK(example);
  }
  std::string blip;
  REQUIRE(explain_status("D2_Blip", blip) == EXIT_SUCCESS);
  INFO(blip);
  CHECK(blip.find("\n  TYPE2B D2_Blip N_C N_S <EL1> <EL2> ...\n  N_C  the "
                  "number of CGRID2B values\n  N_S  the number of SGRID2B "
                  "values\n") != std::string::npos);
}

TEST_CASE("tadah explain: DESCRIPTOR names the block of DM_Embed and its "
          "page",
          "[explain][descriptor]") {
  /* Pins: `tadah explain DESCRIPTOR`, in any letter case, exits 0 and
   * names the block, "DESCRIPTOR <ID> DM_Embed ... ENDDESCRIPTOR: ...", and
   * DM_Embed's page, then gives DM_Embed's text after a blank line.
   * Before the fix: refused, "tadah explain: no command or configuration
   * key 'DESCRIPTOR'". */
  std::string out, embed, lower;
  REQUIRE(explain_status("DESCRIPTOR", out) == EXIT_SUCCESS);
  REQUIRE(explain_status("DM_Embed", embed) == EXIT_SUCCESS);
  CHECK(explain_status("descriptor", lower) == EXIT_SUCCESS);
  CHECK(lower == out);
  INFO(out);
  CHECK(out.rfind("DESCRIPTOR <ID> DM_Embed ... ENDDESCRIPTOR: ", 0) == 0);
  const std::size_t blank = out.find("\n\n");
  REQUIRE(blank != std::string::npos);
  CHECK(out.substr(0, blank).find("Page: DM_Embed Descriptor.") !=
        std::string::npos);
  CHECK(out.substr(blank + 2) == embed);
}

TEST_CASE("tadah explain: a slip of a descriptor's name or of DESCRIPTOR "
          "names the closest one",
          "[explain][closest_name][descriptor]") {
  /* Pins: the refusal of D2_ZB ends "(closest: D2_ZBL)", of dm_ead2
   * "(closest: DM_EAD)" and of DESCRIPTR "(closest: DESCRIPTOR)".
   * Before the fix: no descriptor and no DESCRIPTOR was among the names
   * the refusal offers; D2_ZB and DESCRIPTR ended at the name. */
  const std::string head = "tadah explain: no command or configuration key ";
  for (const auto &[name, ending] :
       std::vector<std::pair<std::string, std::string>>{
           {"D2_ZB", "'D2_ZB' (closest: D2_ZBL)"},
           {"dm_ead2", "'dm_ead2' (closest: DM_EAD)"},
           {"DESCRIPTR", "'DESCRIPTR' (closest: DESCRIPTOR)"}}) {
    INFO(name);
    std::string printed;
    CHECK_THROWS_WITH(printed = explain(name), head + ending);
    CHECK(printed.empty());
  }
}

namespace {
using ModelRegistry =
    tadah::core::Registry<tadah::mlip::M_Tadah_Base,
                          tadah::mlip::DM_Function_Base &, Context &,
                          tadah::mlip::memory::IMLIPWorkspaceManager &>;
using CutoffRegistry =
    tadah::core::Registry<tadah::models::Cut_Base, double &>;

// @p text with each run of blanks and line breaks as one blank.
std::string one_line(const std::string &text) {
  std::istringstream in(text);
  std::string out, word;
  while (in >> word) out += (out.empty() ? "" : " ") + word;
  return out;
}

// The checks of every name of a MODEL, RCTYPE2B or RCTYPEMB line: exit 0,
// the same text in lower case, a head "<name>: ", no line longer than 79
// characters, an example and its page. Returns the text.
std::string explained_name(const std::string &name) {
  INFO(name);
  std::string out, lower;
  REQUIRE_NOTHROW(explain_status(name, out));
  CHECK(explain_status(name, out) == EXIT_SUCCESS);
  std::string low = name;
  std::transform(low.begin(), low.end(), low.begin(),
                 [](unsigned char ch) { return std::tolower(ch); });
  CHECK(explain_status(low, lower) == EXIT_SUCCESS);
  CHECK(lower == out);
  INFO(out);
  const std::vector<std::string> lines = lines_of(out);
  REQUIRE(lines.size() >= 3);
  CHECK(lines[0].rfind(name + ": ", 0) == 0);
  for (const auto &l : lines) CHECK(l.size() <= 79);
  bool example = false;
  for (const auto &l : lines) example = example || l.rfind("  Example:", 0) == 0;
  CHECK(example);
  CHECK(lines.back().rfind("  Page: ", 0) == 0);
  CHECK(lines.back().back() == '.');
  return out;
}
}  // namespace

TEST_CASE("tadah explain: Cut_Poly, BF_Polynomial2 and Kern_RBF say what "
          "they are, the line that takes them, an example and their page",
          "[explain][model_names]") {
  /* Pins: the whole text of a cutoff function, a basis function and a
   * kernel with its MPARAMS line; Cut_Poly7, not Cut_Poly, is the
   * recommended cutoff function; each states its order at rcut (Cut_Poly
   * C^2, Cut_Poly7 C^3).
   * Before the fix: each is refused, "tadah explain: no command or
   * configuration key 'Cut_Poly'"; Cut_Poly was the recommended one and
   * Cut_Poly7 was refused. */
  std::string out;
  REQUIRE_NOTHROW(explain_status("Cut_Poly", out));
  CHECK(out ==
        "Cut_Poly: a cutoff function of RCTYPE2B and RCTYPEMB.\n"
        "  f(0) = 1, f(rcut) = 0, C^2 at rcut. 5th-order polynomial; first "
        "and second\n"
        "  derivatives zero at rcut.\n"
        "  Example: RCTYPE2B Cut_Poly\n"
        "  Page: Cutoff Functions.\n");
  REQUIRE_NOTHROW(explain_status("Cut_Poly7", out));
  CHECK(out ==
        "Cut_Poly7: a cutoff function of RCTYPE2B and RCTYPEMB.\n"
        "  f(0) = 1, f(rcut) = 0, C^3 at rcut. 7th-order polynomial; first, "
        "second and\n"
        "  third derivatives zero there. The recommended cutoff function.\n"
        "  Example: RCTYPE2B Cut_Poly7\n"
        "  Page: Cutoff Functions.\n");
  REQUIRE_NOTHROW(explain_status("BF_Polynomial2", out));
  CHECK(out ==
        "BF_Polynomial2: a basis function of M_BLR on the MODEL line.\n"
        "  The products of pairs of descriptor components, each component "
        "with itself\n"
        "  included: D(D+1)/2 linear parameters for D components.\n"
        "  Example: MODEL M_BLR BF_Polynomial2\n"
        "  Page: Regressors.\n");
  REQUIRE_NOTHROW(explain_status("Kern_RBF", out));
  CHECK(out ==
        "Kern_RBF: a kernel of M_KRR on the MODEL line.\n"
        "  K(b, x) = exp(-d^2 / (2 sigma^2)), d the distance between b and "
        "x, of the\n"
        "  descriptor x of an atom and each of SBASIS basis vectors b.\n"
        "  MODEL M_KRR Kern_RBF\n"
        "  MPARAMS sigma\n"
        "  sigma  the width, not 0; a negative sigma gives the kernel of "
        "|sigma|\n"
        "  Example:\n"
        "    MODEL M_KRR Kern_RBF\n"
        "    MPARAMS 1.0\n"
        "    SBASIS 100\n"
        "  Page: Regressors.\n");
}

TEST_CASE("tadah explain: each model, basis function, kernel and cutoff "
          "function of the registries says what it is and the line that "
          "takes it",
          "[explain][model_names]") {
  /* Pins: `tadah explain <name>` of each model of MODEL, each function of
   * each model and each cutoff function exits 0, in any letter case with
   * the same text, and prints a head, an example and its page. A model
   * names its MODEL line, "  MODEL <model> <...>", and each function it
   * takes. A function's head is "<name>: a <kind> of <model> on the MODEL
   * line."; one that reads MPARAMS gives its MODEL and MPARAMS lines and a
   * row for each value, the values as the function reads them; the formula
   * of a kernel with MPARAMS is the one the key MPARAMS gives, and the key
   * MPARAMS names a basis function with MPARAMS (BF_Expand) in its list. A cutoff
   * function that RCTYPE2B and RCTYPEMB take says so, gives an example of
   * RCTYPE2B, f(0) and f(rcut) as the function computes them, and its
   * order at rcut as the order of its zero there gives it (C^k for a zero
   * of order k + 1, C^∞ for one of every order, "discontinuous" for a
   * step), and calls no function "smooth"; one they refuse says so.
   * Before the fix: each is refused, "tadah explain: no command or
   * configuration key '<name>'". */
  const std::vector<std::string> models = ModelRegistry::names();
  REQUIRE(models.size() >= 2);
  const std::string mparams = one_line(
      tadah::core::BlueprintParser::getKeysMapRef().at("MPARAMS")
          .longDescription);
  for (const std::string &model : models) {
    const std::string out = explained_name(model);
    INFO(out);
    CHECK(out.rfind(model + ": a model of the MODEL line, ", 0) == 0);
    CHECK(out.find("\n  MODEL " + model + " <") != std::string::npos);
    const tadah::mlip::ModelFunctions f = tadah::mlip::model_functions(model);
    REQUIRE_FALSE(f.names.empty());
    for (const std::string &name : f.names) {
      CHECK(one_line(out).find(name) != std::string::npos);
      const std::string fn = explained_name(name);
      INFO(fn);
      CHECK(fn.rfind(name + ": a " + f.kind + " of " + model +
                         " on the MODEL line.\n",
                     0) == 0);
      const auto slots = tadah::models::function_mparams(name);
      REQUIRE(slots);
      if (slots->empty()) {
        CHECK(fn.find("MPARAMS") == std::string::npos);
        continue;
      }
      std::string line = "\n  MPARAMS";
      for (const auto &s : *slots) {
        line += " " + s.name;
        CHECK(fn.find("\n  " + s.name + "  ") != std::string::npos);
      }
      CHECK(fn.find("\n  MODEL " + model + " " + name + line + "\n") !=
            std::string::npos);
      if (f.kind != "kernel") {
        // A basis function with MPARAMS: the key MPARAMS names it.
        CHECK(mparams.find("- " + name + ": ") != std::string::npos);
        continue;
      }
      const std::size_t at = fn.find("K(b, x) = ");
      REQUIRE(at != std::string::npos);
      const std::string formula =
          one_line(fn.substr(at, fn.find(", ", at + 10) - at));
      INFO(formula);
      CHECK(mparams.find(formula) != std::string::npos);
    }
  }
  const std::vector<std::string> cutoffs = CutoffRegistry::names();
  REQUIRE(cutoffs.size() >= 8);
  const std::vector<std::string> spatial =
      tadah::models::spatial_cutoff_names();
  for (const std::string &name : cutoffs) {
    const std::string out = explained_name(name);
    INFO(out);
    double r = 10.0;
    std::unique_ptr<tadah::models::Cut_Base> cut(
        tadah::core::factory<tadah::models::Cut_Base, double &>(name, r));
    const auto value = [](const std::string &v) {
      return v == "tanh(1)^3" ? std::pow(std::tanh(1.0), 3) : std::stod(v);
    };
    const std::string text = one_line(out);
    const std::size_t f0 = text.find("f(0) = ");
    const std::size_t frc = text.find("f(rcut) = ");
    REQUIRE(f0 != std::string::npos);
    REQUIRE(frc != std::string::npos);
    const std::string v0 = text.substr(f0 + 7, text.find(',', f0) - f0 - 7);
    const std::string vrc =
        text.substr(frc + 10, text.find_first_of(",:", frc) - frc - 10);
    CHECK(cut->calc(0.0) == Approx(value(v0)).margin(1e-12));
    CHECK(cut->calc(r) == Approx(value(vrc)).margin(1e-12));
    if (std::find(spatial.begin(), spatial.end(), name) != spatial.end()) {
      CHECK(out.rfind(name + ": a cutoff function of RCTYPE2B and "
                             "RCTYPEMB.\n",
                      0) == 0);
      CHECK(has_line(lines_of(out), "  Example: RCTYPE2B " + name));
      CHECK(has_line(lines_of(out), "  Page: Cutoff Functions."));
      const int m = cut->zero_order();
      const std::string order =
          m >= tadah::models::smoothness::infinite ? "C^∞"
          : m == 0                                 ? "discontinuous"
                                                   : "C^" + std::to_string(m - 1);
      CHECK(text.find("f(rcut) = " + vrc + ", " + order + " at rcut.") !=
            std::string::npos);
      CHECK(text.find("smooth") == std::string::npos);
    } else {
      CHECK(text.find(", which RCTYPE2B and RCTYPEMB refuse.") !=
            std::string::npos);
    }
  }
}

TEST_CASE("tadah explain: Cut_SinInv says that RCTYPE2B and RCTYPEMB refuse "
          "it and names the descriptor that uses it",
          "[explain][model_names]") {
  /* Pins: the head of Cut_SinInv names DM_mBlipEnv and the refusal of
   * RCTYPE2B and RCTYPEMB; its example and its page are DM_mBlipEnv's.
   * Before the fix: refused, "tadah explain: no command or configuration
   * key 'Cut_SinInv'". */
  std::string out;
  REQUIRE_NOTHROW(explain_status("Cut_SinInv", out));
  INFO(out);
  CHECK(out.rfind("Cut_SinInv: the envelope of the descriptor DM_mBlipEnv, "
                  "which RCTYPE2B and\n  RCTYPEMB refuse.\n",
                  0) == 0);
  const std::vector<std::string> lines = lines_of(out);
  CHECK(has_line(lines, "  Example: TYPEMB DM_mBlipEnv 0 1 1 5 5 Ta Ta"));
  CHECK(has_line(lines, "  Page: Descriptors."));
}

TEST_CASE("tadah explain: a slip of a model, function or cutoff function "
          "names the closest one",
          "[explain][closest_name][model_names]") {
  /* Pins: the refusal of Cut_Pol ends "(closest: Cut_Poly)", of kern_rb
   * "(closest: Kern_RBF)", of M_BL "(closest: M_BLR)" and of BF_Polynomial
   * "(closest: BF_Polynomial2)".
   * Before the fix: none of these names was among the names the refusal
   * offers; each ended at the name. */
  const std::string head = "tadah explain: no command or configuration key ";
  for (const auto &[name, ending] :
       std::vector<std::pair<std::string, std::string>>{
           {"Cut_Pol", "'Cut_Pol' (closest: Cut_Poly)"},
           {"kern_rb", "'kern_rb' (closest: Kern_RBF)"},
           {"M_BL", "'M_BL' (closest: M_BLR)"},
           {"BF_Polynomial", "'BF_Polynomial' (closest: BF_Polynomial2)"}}) {
    INFO(name);
    std::string printed;
    CHECK_THROWS_WITH(printed = explain(name), head + ending);
    CHECK(printed.empty());
  }
}

TEST_CASE("tadah explain: its help names the models, functions and cutoff "
          "functions among what it explains",
          "[explain][model_names]") {
  /* Pins: the help of tadah explain names a model, basis function or
   * kernel of a MODEL line and a cutoff function of RCTYPE2B and RCTYPEMB,
   * and its examples explain a kernel and a cutoff function.
   * Before the fix: the help named descriptors and no other name of a
   * model's lines. */
  std::string help;
  REQUIRE_NOTHROW(help = one_line(explain("explain")));
  INFO(help);
  CHECK(help.find("a model, basis function or kernel of a MODEL line") !=
        std::string::npos);
  CHECK(help.find("a cutoff function of RCTYPE2B and RCTYPEMB") !=
        std::string::npos);
  CHECK(help.find("tadah explain Kern_RBF") != std::string::npos);
  CHECK(help.find("tadah explain Cut_Poly") != std::string::npos);
}
