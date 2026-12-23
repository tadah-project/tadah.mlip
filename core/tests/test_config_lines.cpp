// SPDX-License-Identifier: LGPL-2.1-or-later
// The lexer of a configuration (config_lines.h): the logical lines of a
// file, each with its origin. Before the fix: none of these compiles (no
// lexer in core; the configuration parser cut comments in its own loop).
#include "catch2/catch.hpp"
#include <tadah/core/config_lines.h>

#include <string>
#include <vector>

using namespace tadah::core;

namespace {
using Words = std::vector<std::string>;
const std::vector<IncludeLine> kNoChain;
}  // namespace

TEST_CASE("Config lines: a comment is cut at its #, with the blanks before "
          "it, and a line of a comment alone is skipped",
          "[config_lines]") {
  const std::vector<LogicalLine> lines = logical_lines(
      {"RCUT2B 5.0   # the cutoff", "# a comment line", "", "   \t",
       "  ATOM Ti#Nb", "INIT2B true"},
      "run.train", kNoChain, Continuation::Off);
  REQUIRE(lines.size() == 3);
  CHECK(lines[0].text == "RCUT2B 5.0");
  CHECK(lines[0].words == Words{"RCUT2B", "5.0"});
  CHECK(lines[0].origin.first == 1);
  CHECK(lines[0].origin.last == 1);
  // A comment starts at a # anywhere, inside a word as well; the blanks at
  // the start of a line are kept.
  CHECK(lines[1].text == "  ATOM Ti");
  CHECK(lines[1].words == Words{"ATOM", "Ti"});
  CHECK(lines[1].origin.first == 5);
  CHECK(lines[1].origin.last == 5);
  CHECK(lines[2].text == "INIT2B true");
  CHECK(lines[2].origin.first == 6);
  for (const LogicalLine &l : lines) {
    CHECK(l.origin.file == "run.train");
    CHECK(l.origin.included_by.empty());
    CHECK_FALSE(l.unfinished);
  }
}

TEST_CASE("Config lines: with continuation off a backslash is a character of "
          "the line; with it on, the line continues on the next",
          "[config_lines]") {
  const std::vector<std::string> physical{"ATOM Ti \\", "  Nb",
                                          "RCUT2B 5.\\", "0 # the cutoff",
                                          "INIT2B true"};
  SECTION("off") {
    const std::vector<LogicalLine> lines =
        logical_lines(physical, "run.train", kNoChain, Continuation::Off);
    REQUIRE(lines.size() == 5);
    CHECK(lines[0].text == "ATOM Ti \\");
    CHECK(lines[0].words == Words{"ATOM", "Ti", "\\"});
    CHECK(lines[1].words == Words{"Nb"});
    CHECK(lines[2].words == Words{"RCUT2B", "5.\\"});
    for (std::size_t i = 0; i < lines.size(); ++i) {
      CHECK(lines[i].origin.first == i + 1);
      CHECK(lines[i].origin.last == i + 1);
      CHECK_FALSE(lines[i].unfinished);
    }
  }
  SECTION("on") {
    const std::vector<LogicalLine> lines =
        logical_lines(physical, "run.train", kNoChain, Continuation::On);
    REQUIRE(lines.size() == 3);
    // Joined without a separator: the backslash goes, the next line's
    // blanks stay.
    CHECK(lines[0].text == "ATOM Ti   Nb");
    CHECK(lines[0].words == Words{"ATOM", "Ti", "Nb"});
    CHECK(lines[0].origin.first == 1);
    CHECK(lines[0].origin.last == 2);
    CHECK(lines[1].text == "RCUT2B 5.0");
    CHECK(lines[1].words == Words{"RCUT2B", "5.0"});
    CHECK(lines[1].origin.first == 3);
    CHECK(lines[1].origin.last == 4);
    CHECK(lines[2].text == "INIT2B true");
    CHECK(lines[2].origin.first == 5);
    CHECK(lines[2].origin.last == 5);
    for (const LogicalLine &l : lines) CHECK_FALSE(l.unfinished);
  }
  SECTION("on: a backslash before a comment continues the line, and a blank "
          "or comment line after it is joined and ends it") {
    const std::vector<LogicalLine> lines = logical_lines(
        {"ATOM Ti \\ # two elements", "  Nb \\", "# a comment line",
         "RCUT2B 5.0 \\", "", "INIT2B true"},
        "run.train", kNoChain, Continuation::On);
    REQUIRE(lines.size() == 3);
    CHECK(lines[0].text == "ATOM Ti   Nb");
    CHECK(lines[0].origin.first == 1);
    CHECK(lines[0].origin.last == 3);
    CHECK(lines[1].text == "RCUT2B 5.0");
    CHECK(lines[1].origin.first == 4);
    CHECK(lines[1].origin.last == 5);
    CHECK(lines[2].origin.first == 6);
    for (const LogicalLine &l : lines) CHECK_FALSE(l.unfinished);
  }
  SECTION("on: a backslash alone before a blank line gives no line") {
    const std::vector<LogicalLine> lines = logical_lines(
        {"\\", "", "INIT2B true"}, "run.train", kNoChain, Continuation::On);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].text == "INIT2B true");
    CHECK(lines[0].origin.first == 3);
  }
}

TEST_CASE("Config lines: a last line that ends with a backslash is "
          "unfinished with continuation, a plain line without it",
          "[config_lines]") {
  const std::vector<std::string> physical{"ATOM Ti", "RCUT2B 5.0 \\  "};
  SECTION("on") {
    const std::vector<LogicalLine> lines =
        logical_lines(physical, "run.train", kNoChain, Continuation::On);
    REQUIRE(lines.size() == 2);
    CHECK_FALSE(lines[0].unfinished);
    CHECK(lines[1].unfinished);
    CHECK(lines[1].text == "RCUT2B 5.0 \\");
    CHECK(lines[1].words == Words{"RCUT2B", "5.0", "\\"});
    CHECK(lines[1].origin.first == 2);
    CHECK(lines[1].origin.last == 2);
  }
  SECTION("on, the backslash on a continued line") {
    const std::vector<LogicalLine> lines = logical_lines(
        {"ATOM Ti \\", "Nb \\"}, "run.train", kNoChain, Continuation::On);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].unfinished);
    CHECK(lines[0].text == "ATOM Ti Nb \\");
    CHECK(lines[0].origin.first == 1);
    CHECK(lines[0].origin.last == 2);
  }
  SECTION("off") {
    const std::vector<LogicalLine> lines =
        logical_lines(physical, "run.train", kNoChain, Continuation::Off);
    REQUIRE(lines.size() == 2);
    CHECK_FALSE(lines[1].unfinished);
    CHECK(lines[1].text == "RCUT2B 5.0 \\");
  }
}

TEST_CASE("Config lines: a line of a file included through two CONFIG lines "
          "carries both, and its origin names them as the parser's errors do",
          "[config_lines]") {
  // run.train includes mid.train on its line 2, mid.train includes
  // deep.train on its line 3.
  const std::vector<IncludeLine> chain{{"CONFIG", "run.train", 2, 2},
                                       {"CONFIG", "mid.train", 3, 3}};
  const std::vector<LogicalLine> lines = logical_lines(
      {"# deep", "ATOM Ti"}, "deep.train", chain, Continuation::Off);
  REQUIRE(lines.size() == 1);
  const LineOrigin &o = lines[0].origin;
  CHECK(o.file == "deep.train");
  CHECK(o.first == 2);
  CHECK(o.last == 2);
  REQUIRE(o.included_by.size() == 2);
  CHECK(o.included_by[0].key == "CONFIG");
  CHECK(o.included_by[0].file == "run.train");
  CHECK(o.included_by[0].first == 2);
  CHECK(o.included_by[1].file == "mid.train");
  CHECK(o.included_by[1].first == 3);
  CHECK(o.lines_text() == "line 2 of deep.train");
  CHECK(o.text() == "line 2 of deep.train (CONFIG on line 3 of mid.train, "
                    "which CONFIG on line 2 of run.train includes)");
  CHECK(included_by_text(chain) ==
        "CONFIG on line 3 of mid.train, which CONFIG on line 2 of run.train "
        "includes");

  // Through one CONFIG line, through none, and lines of no file.
  CHECK(logical_lines({"", "ATOM Ti"}, "inc.train", {chain[0]},
                      Continuation::Off)[0]
            .origin.text() == "line 2 of inc.train (CONFIG on line 2 of "
                              "run.train)");
  CHECK(logical_lines({"ATOM Ti"}, "run.train", kNoChain, Continuation::Off)[0]
            .origin.text() == "line 1 of run.train");
  CHECK(logical_lines({"", "", "ATOM Ti"}, "", kNoChain, Continuation::Off)[0]
            .origin.text() == "line 3");
  CHECK(included_by_text(kNoChain).empty());
}

TEST_CASE("Config lines: the origin of a continued line names its lines",
          "[config_lines]") {
  const std::vector<IncludeLine> chain{{"CONFIG", "run.train", 2, 3}};
  const std::vector<LogicalLine> lines = logical_lines(
      {"ATOM Ti \\", "Nb"}, "inc.train", chain, Continuation::On);
  REQUIRE(lines.size() == 1);
  CHECK(lines[0].origin.lines_text() == "lines 1 to 2 of inc.train");
  CHECK(lines[0].origin.text() ==
        "lines 1 to 2 of inc.train (CONFIG on lines 2 to 3 of run.train)");
  CHECK(chain[0].text() == "CONFIG on lines 2 to 3 of run.train");
}
