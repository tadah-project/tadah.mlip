// SPDX-License-Identifier: LGPL-2.1-or-later
// test_nfptarget_target_lines.cpp
//
// The parser of the target file given the lines of a target file with
// their origin (mlip::TargetLines: the logical lines of the lexer of the
// configuration, core::logical_lines, numbered as their file numbers them,
// the file and the CONFIG lines that include it) rather than a file: the
// NFPTargets of lines. Each refusal names the line where it is, by its
// number in its file, with the CONFIG lines that include the file, in the
// words of the errors of the configuration parser: a refusal at a line, at
// the end of the lines, at a key's line after the parse and at a METHOD
// line when its chain is drawn. A message that names an earlier line names
// it by its number in that file. The same lines in a file of their own are
// refused with the same reason at their line of that file, as NFPTargets of
// a file reads the file into such lines.
#include "catch2/catch.hpp"

#include <tadah/core/config_lines.h>
#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/mlip/nfptarget_syntax.h>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using tadah::core::Context;
using tadah::core::IncludeLine;
using tadah::core::LogicalLine;
using tadah::solvers::NFPTargets;
using tadah::mlip::TargetLines;
using Lines = std::vector<std::string>;

/* One species, CGRID2B of two values: OPTIM CGRID2B (1) and (2) name two
 * search dimensions. */
Context make_ctx()
{
    tadah::core::PeriodicTable::initialize();
    Context c;
    c.add("ATOM", "Ta");
    c.add("WATOM", 1.0);
    c.add("INIT2B", "true");
    c.add("INITMB", "false");
    c.add("TYPE2B", "D2_BP 2 2 Ta Ta");
    c.add("CGRID2B", "1.0 2.0");
    c.add("SGRID2B", "0.5 1.0");
    c.add("RCTYPE2B", "Cut_Cos");
    c.add("RCUT2B", 5.0);
    c.add("VERBOSE", 0);
    c.add("MODEL", "M_BLR BF_Linear");
    c.add("OALGO", 4);
    c.add("LAMBDA", 1e-3);
    c.add("FORCE", "false");
    c.add("STRESS", "false");
    return c;
}

const std::vector<IncludeLine> kRun = {{"CONFIG", "run.train", 2, 2}};

/* The lines of a target, `target`, at line 12 of inc.train, which
 * `chain` includes (CONFIG on line 2 of run.train): the file, lexed as a
 * configuration is, holds the lines of an architecture before them (lines
 * 1 to 11), which the target does not hold. */
TargetLines included(const Lines& target,
                     const std::vector<IncludeLine>& chain = kRun)
{
    Lines physical = {"# the architecture: the target starts at line 12",
                      "ATOM Ta",
                      "WATOM 1.0",
                      "INIT2B true",
                      "INITMB false",
                      "TYPE2B D2_BP 2 2 Ta Ta",
                      "CGRID2B 1.0 2.0",
                      "SGRID2B 0.5 1.0",
                      "RCTYPE2B Cut_Cos",
                      "RCUT2B 5.0",
                      ""};
    REQUIRE(physical.size() == 11);
    physical.insert(physical.end(), target.begin(), target.end());
    TargetLines out{"inc.train", chain, {}};
    for (LogicalLine& l :
         tadah::core::logical_lines(physical, "inc.train", chain,
                                    tadah::core::Continuation::On))
        if (l.origin.first >= 12) out.lines.push_back(std::move(l));
    return out;
}

/* The message the NFPTargets of `lines` on `ctx` refuses them with ("" when
 * it reads them). */
std::string refusal(const TargetLines& lines, Context ctx)
{
    try {
        NFPTargets trg(ctx, lines);
    } catch (const std::exception& e) {
        return e.what();
    }
    return "";
}

/* The message the NFPTargets of a file of `lines` on `ctx` refuses it with,
 * with <file> for the path of the file. */
std::string file_refusal(const Lines& lines, Context ctx)
{
    static unsigned n = 0;
    const fs::path file =
        fs::temp_directory_path() /
        ("tadah_nfptarget_target_lines_" + std::to_string(::getpid()) + "_" +
         std::to_string(n++) + "_" +
         std::to_string(
             std::chrono::steady_clock::now().time_since_epoch().count()) +
         ".hpo");
    {
        std::ofstream os(file);
        for (const std::string& l : lines) os << l << "\n";
    }
    std::string what;
    try {
        NFPTargets trg(ctx, file.string());
    } catch (const std::exception& e) {
        what = e.what();
    }
    std::error_code ec;
    fs::remove(file, ec);
    const std::string path = file.string();
    for (std::size_t at = what.find(path); at != std::string::npos;
         at = what.find(path, at))
        what.replace(at, path.size(), "<file>");
    return what;
}

/* `where`: `what`, and the line `text`, as the parser frames a refusal. */
std::string framed(const std::string& where, const std::string& what,
                   const std::string& text)
{
    return where + ": " + what + "\nLine: " + text;
}

/* The reason of `message` (the text between `where: ` and the line), ""
 * when it is not framed at `where`. */
std::string reason(const std::string& message, const std::string& where)
{
    const std::string head = where + ": ";
    const auto end = message.find("\nLine: ");
    if (message.compare(0, head.size(), head) != 0 || end == std::string::npos)
        return "";
    return message.substr(head.size(), end - head.size());
}

/* A refusal of `lines` at their line `n` (from 1), whose text is `text`:
 * the lines at line 12 of inc.train are refused at line n + 11 of it with
 * the CONFIG line, and the file of the lines at line n of the file, with
 * one reason. */
void check_both(const Lines& lines, std::size_t n, const std::string& text,
                Context ctx)
{
    const std::string file = file_refusal(lines, ctx);
    const std::string why =
        reason(file, "line " + std::to_string(n) + " of <file>");
    INFO(file);
    REQUIRE_FALSE(why.empty());
    CHECK(file ==
          framed("line " + std::to_string(n) + " of <file>", why, text));
    CHECK(refusal(included(lines), ctx) ==
          framed("line " + std::to_string(n + 11) +
                     " of inc.train (CONFIG on line 2 of run.train)",
                 why, text));
}

const Lines kOptimizer = {"OPTIMIZER",     "STRATEGY",   "LIB NLOPT",
                          "ALGO LN_SBPLX", "MAXEVAL 10", "ENDSTRATEGY",
                          "ENDOPTIMIZER"};

Lines with_optimizer(Lines lines)
{
    lines.insert(lines.end(), kOptimizer.begin(), kOptimizer.end());
    return lines;
}

}  // namespace

/* Pins: lines whose first is line 12 of inc.train, which CONFIG on line 2
 * of run.train includes, with a mistake on their third line, are refused
 * as line 14 of that file with the CONFIG line, in the words of the
 * configuration parser's errors: an unknown key, and a key given twice,
 * whose message names the first line by its number in that file (line
 * 12); a file of the same lines refuses them as line 3 of the file, the
 * key given twice naming line 1.
 * Before the fix: NFPTargets takes a target file alone, and the file does
 * not compile. */
TEST_CASE("nfptarget target lines: a line is refused at its line of its "
          "file, with the CONFIG chain", "[nfptarget][target_lines]")
{
    const std::string at14 =
        "line 14 of inc.train (CONFIG on line 2 of run.train)";
    const Lines unknown = with_optimizer(
        {"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 1", "NOSUCHKEY 1"});
    CHECK(refusal(included(unknown), make_ctx()) ==
          framed(at14, "unknown key 'NOSUCHKEY'", "NOSUCHKEY 1"));
    check_both(unknown, 3, "NOSUCHKEY 1", make_ctx());

    const Lines twice = with_optimizer(
        {"OPTIM_SCALE AUTO", "OPTIM CGRID2B (1) 0.5 1.5", "OPTIM_SCALE AUTO",
         "PC_ERMSE 0 1"});
    CHECK(refusal(included(twice), make_ctx()) ==
          framed(at14,
                 "OPTIM_SCALE is set twice (first on line 12); each key is "
                 "given once",
                 "OPTIM_SCALE AUTO"));
    CHECK(file_refusal(twice, make_ctx()) ==
          framed("line 3 of <file>",
                 "OPTIM_SCALE is set twice (first on line 1); each key is "
                 "given once",
                 "OPTIM_SCALE AUTO"));
}

/* Pins: the refusals at the end of the lines name the line of the file:
 * a block left open at the line that opens it (line 14), through two
 * CONFIG lines, innermost first, as the configuration parser names them;
 * a last line that ends with a backslash at that line (line 14), with the
 * joined text; a continued line at its last physical line.
 * Before the fix: NFPTargets takes a target file alone. */
TEST_CASE("nfptarget target lines: the end of the lines refuses at the "
          "line of the file", "[nfptarget][target_lines]")
{
    const Lines open = {"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 1",
                        "OPTIMIZER",     "STRATEGY",   "LIB NLOPT",
                        "ALGO LN_SBPLX", "MAXEVAL 10", "ENDSTRATEGY"};
    std::vector<IncludeLine> deep = kRun;
    deep.push_back({"CONFIG", "mid.train", 3, 3});
    CHECK(refusal(included(open, deep), make_ctx()) ==
          framed("line 14 of inc.train (CONFIG on line 3 of mid.train, "
                 "which CONFIG on line 2 of run.train includes)",
                 "OPTIMIZER block not closed with ENDOPTIMIZER",
                 "OPTIMIZER"));
    check_both(open, 3, "OPTIMIZER", make_ctx());

    const Lines unfinished = {"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 1",
                              "OPTIM CGRID2B (2) \\"};
    check_both(unfinished, 3, "OPTIM CGRID2B (2) \\", make_ctx());

    const Lines continued = with_optimizer(
        {"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 \\", "  1 NOSUCHOPTION"});
    check_both(continued, 3, "PC_ERMSE 0   1 NOSUCHOPTION", make_ctx());
}

/* Pins: a refusal after the parse names the line of the file the parser
 * recorded, with the CONFIG chain: a STEP above 0.5 at the STEP line (line
 * 16 of inc.train, the fifth line), and a WARM seed file that does not open
 * at its METHOD line (line 14) when the chain of the INIT block is drawn.
 * Before the fix: NFPTargets takes a target file alone. */
TEST_CASE("nfptarget target lines: a refusal after the parse names the line "
          "of the file", "[nfptarget][target_lines]")
{
    check_both({"OPTIMIZER", "STRATEGY", "LIB NLOPT", "ALGO LN_SBPLX",
                "STEP 0.7", "MAXEVAL 10", "ENDSTRATEGY", "ENDOPTIMIZER",
                "OPTIM CGRID2B (1) 0.5 1.5", "OPTIM CGRID2B (2) 1.6 2.5"},
               5, "STEP 0.7", make_ctx());
    check_both({"OPTIMIZER", "INIT",
                "METHOD WARM /nonexistent_path/seed.tadah",
                "WARM_ON_MISMATCH skip", "ENDINIT", "STRATEGY", "TYPE PLAIN",
                "LIB DLIB", "ALGO BFGS", "ENDSTRATEGY", "ENDOPTIMIZER"},
               3, "METHOD WARM /nonexistent_path/seed.tadah", Context());
}

/* Pins: the targets of lines record their file and the CONFIG lines that
 * include it, as the refusals after the parse name them; the targets of a
 * file record the file, which no CONFIG line includes.
 * Before the fix: NFPTargets takes a target file alone. */
TEST_CASE("nfptarget target lines: the targets record the file of the lines "
          "and the CONFIG chain", "[nfptarget][target_lines]")
{
    Context ctx = make_ctx();
    const NFPTargets trg(
        ctx, included(with_optimizer(
                 {"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 1"})));
    CHECK(trg.target_file == "inc.train");
    CHECK(trg.target_included_by == "CONFIG on line 2 of run.train");
}
