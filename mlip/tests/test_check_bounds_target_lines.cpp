// SPDX-License-Identifier: LGPL-2.1-or-later
// The reader of the OPTIM lines that tadah analysis check_bounds uses, given
// the lines of a target file with their origin (TargetLines: the logical
// lines of the lexer of the configuration, core::logical_lines, numbered as
// their file numbers them, the file and the CONFIG lines that include it)
// rather than a file: a refusal names the line where it is, by its number in
// its file, with the CONFIG lines that include the file, in the words of the
// errors of the configuration parser, and a message that names an earlier
// line names it by its number in that file. The entry that takes a file
// reads it into such lines.
#include "catch2/catch.hpp"

#include <tadah/core/config_lines.h>
#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/check_bounds.h>
#include <tadah/mlip/nfptarget_optim.h>
#include <tadah/mlip/nfptarget_syntax.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

using tadah::core::Context;
using tadah::core::IncludeLine;
using tadah::core::LogicalLine;
using namespace tadah::mlip;

namespace {

/* D2_Blip 4 4 Ta Ta, CGRID2B 2 3 4 5, SGRID2B 1 1 1 1, RCUT2B 5.5. */
Context seed() {
  tadah::core::PeriodicTable::initialize();
  Context c;
  c.add("ATOM", "Ta");
  c.add("INIT2B", "true");
  c.add("INITMB", "false");
  c.add("TYPE2B", "D2_Blip 4 4 Ta Ta");
  c.add("CGRID2B", "2.0 3.0 4.0 5.0");
  c.add("SGRID2B", "1.0 1.0 1.0 1.0");
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCUT2B", 5.5);
  c.add("VERBOSE", 0);
  return c;
}

const std::vector<IncludeLine> kRun = {{"CONFIG", "run.train", 2, 2}};

/* The lines of a target, @p target, at line 12 of inc.train, which CONFIG
 * on line 2 of run.train includes: the file, lexed as a configuration is,
 * holds the lines of an architecture before them (lines 1 to 11), which
 * the target does not hold. */
TargetLines included(const std::vector<std::string>& target) {
  std::vector<std::string> physical = {
      "# the architecture: the target starts at line 12",
      "ATOM Ta",
      "INIT2B true",
      "INITMB false",
      "TYPE2B D2_Blip 4 4 Ta Ta",
      "CGRID2B 2.0 3.0 4.0 5.0",
      "SGRID2B 1.0 1.0 1.0 1.0",
      "RCTYPE2B Cut_Cos",
      "RCUT2B 5.5",
      "",
      "OPTIM CGRID2B (1) 2.5 3.5  # an architecture holds no OPTIM line"};
  REQUIRE(physical.size() == 11);
  physical.insert(physical.end(), target.begin(), target.end());
  TargetLines out{"inc.train", kRun, {}};
  for (LogicalLine& l : tadah::core::logical_lines(
           physical, "inc.train", kRun, tadah::core::Continuation::On))
    if (l.origin.first >= 12) out.lines.push_back(std::move(l));
  return out;
}

/* The message parse_nfp_target_bounds() refuses @p lines with, "" when it
 * reads them. */
std::string refusal(const TargetLines& lines) {
  Context c = seed();
  try {
    (void)parse_nfp_target_bounds(lines, c);
  } catch (const std::runtime_error& e) {
    return e.what();
  }
  return "";
}

/* The message parse_nfp_target_bounds() refuses the file of @p lines with,
 * and the path of the file. */
std::pair<std::string, std::string> file_refusal(
    const std::vector<std::string>& lines) {
  static int counter = 0;
  const std::string path =
      (std::filesystem::temp_directory_path() /
       ("test_check_bounds_target_lines_" + std::to_string(::getpid()) + "_" +
        std::to_string(counter++) + ".hpo"))
          .string();
  {
    std::ofstream os(path);
    for (const std::string& l : lines) os << l << "\n";
  }
  Context c = seed();
  std::string what;
  try {
    (void)parse_nfp_target_bounds(path, c);
  } catch (const std::runtime_error& e) {
    what = e.what();
  }
  std::remove(path.c_str());
  return {what, path};
}

const std::string kCommand = "tadah analysis check_bounds: ";
const std::string kAt14 =
    "line 14 of inc.train (CONFIG on line 2 of run.train)";
const std::string kTwice =
    "OPTIM CGRID2B (1): the OPTIM CGRID2B line on line N selects this index "
    "as well; one OPTIM line selects each index (OPTIM keys match in any "
    "case)";

/* kTwice with the line @p n. */
std::string twice(std::size_t n) {
  std::string out = kTwice;
  return out.replace(out.find(" N "), 3, " " + std::to_string(n) + " ");
}

}  // namespace

/* Pins: lines whose first is line 12 of inc.train, which CONFIG on line 2
 * of run.train includes, with a mistake on their third line (an OPTIM line
 * of an index that the first line selects; a comment line between), are
 * refused as line 14 of that file, with the CONFIG line, in the words of the
 * configuration parser's errors; the reason names the first line by its
 * number in that file, 12. The same lines in a file of their own are
 * refused as line 3 of the file, the reason naming line 1. An OPTIM line of
 * the file before line 12 is not one of the lines.
 * Before the fix: parse_nfp_target_bounds() takes a file alone, and the
 * file does not compile. */
TEST_CASE("check_bounds: lines with their origin are refused at the line of "
          "their file, with the CONFIG chain",
          "[check_bounds][target_lines]") {
  const std::vector<std::string> lines = {
      "OPTIM CGRID2B (1) 1.5 2.5", "# a comment", "OPTIM CGRID2B (1) 1.0 3.0",
      "OPTIM CGRID2B (2) 2.5 3.5"};
  CHECK(refusal(included(lines)) == kCommand + kAt14 + ": " + twice(12) +
                                        "\nLine: OPTIM CGRID2B (1) 1.0 3.0");
  const auto [file_msg, path] = file_refusal(lines);
  CHECK(file_msg == kCommand + "line 3 of " + path + ": " + twice(1) +
                        "\nLine: OPTIM CGRID2B (1) 1.0 3.0");
}

/* Pins: the boxes of lines with their origin carry the number of their
 * OPTIM line in its file, from line 12 (12, 15), a continued line its last
 * physical line (17); the OPTIM lines keep their origin, with the file and
 * the CONFIG line.
 * Before the fix: the entries of lines do not exist. */
TEST_CASE("check_bounds: the boxes of lines with their origin carry the "
          "lines of their file", "[check_bounds][target_lines]") {
  const TargetLines lines =
      included({"OPTIM CGRID2B (1) 1.5 2.5", "", "PC_ERMSE 0 1",
                "OPTIM CGRID2B (2) 2.5 3.5", "OPTIM CGRID2B (3) \\",
                "3.5 4.5"});
  Context c = seed();
  const std::vector<Bound> bounds = parse_nfp_target_bounds(lines, c);
  REQUIRE(bounds.size() == 3);
  CHECK(bounds[0].line == 12);
  CHECK(bounds[1].line == 15);
  CHECK(bounds[2].line == 17);

  Context r = seed();
  const OptimSeed s = prepare_optim_seed(r, "tadah analysis check_bounds");
  const std::vector<OptimTargetLine> optim = read_optim_lines(lines, r, s);
  REQUIRE(optim.size() == 3);
  CHECK(optim[2].source.origin.first == 16);
  CHECK(optim[2].source.origin.last == 17);
  CHECK(optim[2].source.origin.text() ==
        "lines 16 to 17 of inc.train (CONFIG on line 2 of run.train)");
  CHECK(optim[2].source.text == "OPTIM CGRID2B (3) 3.5 4.5");
}

/* Pins: a last line that ends with a backslash is refused at its line of
 * its file, with the CONFIG chain, by read_optim_lines() (a TargetLineError
 * at line 14) and by parse_nfp_target_bounds().
 * Before the fix: the entries of lines do not exist. */
TEST_CASE("check_bounds: an unfinished last line of lines with their origin "
          "is refused at its line", "[check_bounds][target_lines]") {
  const TargetLines lines = included(
      {"OPTIM CGRID2B (1) 1.5 2.5", "PC_ERMSE 0 1", "OPTIM CGRID2B (2) \\"});
  Context c = seed();
  const OptimSeed s = prepare_optim_seed(c, "tadah analysis check_bounds");
  std::size_t at = 0;
  try {
    (void)read_optim_lines(lines, c, s);
  } catch (const TargetLineError& e) {
    at = e.line;
    CHECK(std::string(e.what()) == kTargetUnfinishedLineMsg);
  }
  CHECK(at == 14);
  CHECK(refusal(lines) == kCommand + kAt14 + ": " +
                              std::string(kTargetUnfinishedLineMsg) +
                              "\nLine: OPTIM CGRID2B (2) \\");
  CHECK(lines.where(14) == kAt14);
}

/* Pins: check_bounds reads a FIT line as it reads the OPTIM line FIT stands
 * for, in any letter case: the same bounds, each at its line, and FIT
 * WEIGHTS for OPTIM FIXWEIGHT, a coefficient that FIXINDEX lists; FIT
 * FIXWEIGHT is refused at its line, with tadah hpo's text.
 * Before the fix: check_bounds reads no FIT line. */
TEST_CASE("check_bounds: a FIT line gives the bounds of the OPTIM line it "
          "reads as", "[check_bounds][target_lines]") {
  const auto bounds_of = [](const std::vector<std::string>& target) {
    Context c = seed();
    c.add("FIXINDEX", "3");
    c.add("FIXWEIGHT", "0.5");
    return parse_nfp_target_bounds(included(target), c);
  };
  const std::vector<Bound> optim = bounds_of(
      {"OPTIM CGRID2B (1,3) 1.5 4.5", "OPTIM FIXWEIGHT (3) 0 1"});
  const std::vector<Bound> fit =
      bounds_of({"fit CGRID2B (1,3) 1.5 4.5", "FIT WEIGHTS (3) 0 1"});
  REQUIRE(optim.size() == 3);
  REQUIRE(fit.size() == 3);
  for (std::size_t i = 0; i < fit.size(); ++i) {
    INFO(i);
    CHECK(fit[i].key == optim[i].key);
    CHECK(fit[i].arg_pos == optim[i].arg_pos);
    CHECK(fit[i].lo == optim[i].lo);
    CHECK(fit[i].hi == optim[i].hi);
    CHECK(fit[i].index == optim[i].index);
    CHECK(fit[i].line == optim[i].line);
  }
  CHECK(fit[2].key == "FIXWEIGHT");
  CHECK(fit[2].index == 3);
  CHECK(fit[2].line == 13);

  Context c = seed();
  c.add("FIXINDEX", "3");
  c.add("FIXWEIGHT", "0.5");
  std::string what;
  try {
    (void)parse_nfp_target_bounds(included({"FIT FIXWEIGHT (3) 0 1"}), c);
  } catch (const std::runtime_error& e) {
    what = e.what();
  }
  CHECK(what == kCommand +
                    "line 12 of inc.train (CONFIG on line 2 of run.train): "
                    "FIT FIXWEIGHT: FIXWEIGHT is retired in a FIT line; FIT "
                    "WEIGHTS (<coefficient>) <low> <high> fits the "
                    "coefficients that FIXINDEX holds fixed\n"
                    "Line: FIT FIXWEIGHT (3) 0 1");
}

/* Pins: a FIT line of a target file (not a FITMODE block) is refused with
 * the facts of its file under the word FIT: the coefficients FIXINDEX
 * lists, or that the training configuration has no FIXINDEX and
 * FIXWEIGHT, the LAMBDA -1 of the training configuration, the values of
 * OALGO (its index 3 past its two values), and its first value, the
 * training algorithm, which no line fits; no refusal names STAGE1, a FIX
 * line or the line FIT LAMBDA, which the file has none of.
 * Before the change: "OPTIM FIXWEIGHT (5): ...", "OPTIM FIXWEIGHT requires
 * ...", "OPTIM LAMBDA: ..." and "OPTIM OALGO (3): ..."; FIT OALGO (1) was
 * refused as a value that is not an integer, without naming index 2. */
TEST_CASE("check_bounds: a FIT line of a target file is refused with the "
          "facts of its file", "[check_bounds][target_lines]") {
  const auto refused = [](const std::string& line,
                          const std::vector<std::pair<std::string,
                                                      std::string>>& keys) {
    Context c = seed();
    for (const auto& [k, v] : keys) {
      if (c.has_stored(k)) c.remove(k);
      c.add(k, v);
    }
    try {
      (void)parse_nfp_target_bounds(included({line}), c);
    } catch (const std::runtime_error& e) {
      return std::string(e.what());
    }
    return std::string();
  };
  const std::string at =
      kCommand + "line 12 of inc.train (CONFIG on line 2 of run.train): ";
  CHECK(refused("FIT WEIGHTS (5) 0 1",
                {{"FIXINDEX", "3"}, {"FIXWEIGHT", "0.5"}}) ==
        at + "FIT WEIGHTS (5): coefficient 5 is not in FIXINDEX (3); the "
             "indices of FIT WEIGHTS name coefficients, those FIXINDEX "
             "lists, not positions among the FIXWEIGHT values\n"
             "Line: FIT WEIGHTS (5) 0 1");
  CHECK(refused("FIT WEIGHTS (1) 0 1", {}) ==
        at + "FIT WEIGHTS requires FIXINDEX and FIXWEIGHT in the training "
             "configuration (FIXINDEX names the coefficients the FIXWEIGHT "
             "values hold, and FIT WEIGHTS fits those values).\n"
             "Line: FIT WEIGHTS (1) 0 1");
  CHECK(refused("FIT LAMBDA (1) 0 1", {{"LAMBDA", "-1"}}) ==
        at + "FIT LAMBDA: the training configuration has LAMBDA -1, which "
             "requests the evidence approximation: each fit then finds the "
             "penalty itself, and FIT LAMBDA would replace it with the "
             "values between its bounds. LAMBDA >= 0 in the training "
             "configuration is the starting point of a fit of LAMBDA; without FIT "
             "LAMBDA the evidence approximation finds it in every "
             "evaluation.\nLine: FIT LAMBDA (1) 0 1");
  CHECK(refused("FIT OALGO (3) 0.1 0.5", {{"OALGO", "1 1e-8"}}) ==
        at + "FIT OALGO (3): OALGO has 2 values in the training "
             "configuration, so the indices of FIT OALGO run from 1 to 2\n"
             "Line: FIT OALGO (3) 0.1 0.5");
  CHECK(refused("FIT OALGO (1) 1 4", {{"OALGO", "1 1e-8"}}) ==
        at + "FIT OALGO (1) cannot be fitted: the first OALGO value selects "
             "the training algorithm (1 GELSD, 2 GELS, 3 SVD, 4 Cholesky), a "
             "discrete choice rather than a continuous parameter; the "
             "training configuration sets it. The second value, the rcond M "
             "of options 1 and 3, is continuous: FIT OALGO (2) <low> <high>."
             "\nLine: FIT OALGO (1) 1 4");
}

/* Pins: a file of lines that cannot be opened is refused with the command
 * and the path as given, as a line of a file is refused: "tadah analysis
 * check_bounds: cannot open '<path>'" (tadah analysis check_bounds reads
 * such a file for --hpotarget or an HPOTARGET line of a configuration
 * without a FITMODE block, before it refuses the retired option).
 * Before the change: "check_bounds: cannot open '<path>'", which began with
 * the name of a C++ function. */
TEST_CASE("check_bounds: a file of lines that cannot be opened is refused "
          "with the command and its path",
          "[check_bounds][messages]") {
  const std::string path =
      (std::filesystem::temp_directory_path() /
       ("test_check_bounds_target_lines_" + std::to_string(::getpid()) +
        "_missing.hpo"))
          .string();
  std::remove(path.c_str());
  Context c = seed();
  std::string what;
  try {
    (void)parse_nfp_target_bounds(path, c);
  } catch (const std::runtime_error& e) {
    what = e.what();
  }
  CHECK(what == kCommand + "cannot open '" + path + "'");
}
