// SPDX-License-Identifier: LGPL-2.1-or-later
// test_nfptarget_stage_input.cpp
//
// The targets of a stage (NFPTargets of a StageInput): the node of the
// stage in a tree of nodes whose lines carry their origin (core::
// ConfigNode), in place of a target file. A stage whose lines come from two
// files refuses the line being read at its line of its own file, with the
// CONFIG lines that include that file; a message that names another line
// names it by its number in its file. The stage of a block of a
// configuration, read into a tree with blocks inside it by the reader of
// the configuration (core::CoreUserConfigParser with core::BlockNames),
// gives the targets that a target file of the same lines gives, and the
// refusals of that file, at the line of the configuration.
#include "catch2/catch.hpp"

#include <tadah/core/config_lines.h>
#include <tadah/core/config_tree.h>
#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/nfp_targets_testing.h>
#include <tadah/mlip/nfptarget_syntax.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using tadah::core::ConfigNode;
using tadah::core::Context;
using tadah::core::IncludeLine;
using tadah::core::LineOrigin;
using tadah::core::LogicalLine;
using tadah::solvers::NFPTargets;
using tadah::solvers::StageInput;
using Lines = std::vector<std::string>;

/* One species, CGRID2B of two values: OPTIM CGRID2B (1) and (2) name two
 * search dimensions (test_nfptarget_target_lines.cpp's context). */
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

/* The logical lines of a file `file` of the physical lines `physical`,
 * which `chain` includes, as the lexer of the configuration reads a target
 * file. */
std::vector<LogicalLine> lines_of(const Lines& physical,
                                  const std::string& file,
                                  const std::vector<IncludeLine>& chain = {})
{
    return tadah::core::logical_lines(physical, file, chain,
                                      tadah::core::Continuation::On);
}

/* A stage of no line of its own in a.hpo whose lines are those of a.hpo,
 * `a`, and then those of b.hpo, `b`, which CONFIG on line 2 of run.train
 * includes. */
StageInput two_files(const Lines& a, const Lines& b)
{
    ConfigNode stage;
    stage.origin = LineOrigin{"a.hpo", 0, 0, {}};
    for (LogicalLine& l : lines_of(a, "a.hpo"))
        stage.lines.push_back(std::move(l));
    for (LogicalLine& l : lines_of(b, "b.hpo", kRun))
        stage.lines.push_back(std::move(l));
    return StageInput(std::move(stage));
}

/* The message the NFPTargets of `stage` on `ctx` refuses it with ("" when
 * it reads it). */
std::string refusal(StageInput stage, Context ctx)
{
    try {
        NFPTargets trg(ctx, std::move(stage));
    } catch (const std::exception& e) {
        return e.what();
    }
    return "";
}

/* `where`: `what`, and the line `text`, as the parser frames a refusal. */
std::string framed(const std::string& where, const std::string& what,
                   const std::string& text)
{
    return where + ": " + what + "\nLine: " + text;
}

/* The reason of `message` (the text between `where: ` and the line `text`),
 * "" when it is not framed at `where` with that line. */
std::string reason(const std::string& message, const std::string& where,
                   const std::string& text)
{
    const std::string head = where + ": ";
    const std::string tail = "\nLine: " + text;
    if (message.size() < head.size() + tail.size() ||
        message.compare(0, head.size(), head) != 0 ||
        message.compare(message.size() - tail.size(), tail.size(), tail) != 0)
        return "";
    return message.substr(head.size(),
                          message.size() - head.size() - tail.size());
}

const Lines kOptimizer = {"OPTIMIZER",     "STRATEGY",   "LIB NLOPT",
                          "ALGO LN_SBPLX", "MAXEVAL 10", "ENDSTRATEGY",
                          "ENDOPTIMIZER"};

/* A scratch directory unique to this process, removed with its files when
 * the object goes out of scope. */
class Scratch {
public:
    Scratch()
        : dir_(fs::temp_directory_path() /
               ("tadah_nfptarget_stage_input_" + std::to_string(::getpid())))
    {
        std::error_code ec;
        fs::remove_all(dir_, ec);
        fs::create_directories(dir_);
    }
    ~Scratch()
    {
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;

    /* Writes the lines `lines` to <dir>/<name>; returns its path. */
    std::string write(const std::string& name, const Lines& lines) const
    {
        const fs::path p = dir_ / name;
        std::ofstream os(p);
        for (const std::string& l : lines) os << l << "\n";
        os.close();
        REQUIRE_FALSE(os.fail());
        return p.string();
    }

private:
    fs::path dir_;
};

/* `text` with each `path` in it replaced by <file>. */
std::string without_path(std::string text, const std::string& path)
{
    for (std::size_t at = text.find(path); at != std::string::npos;
         at = text.find(path, at))
        text.replace(at, path.size(), "<file>");
    return text;
}

/* The block names of the stage of a configuration: STAGE at the top level
 * of the file, OPTIMIZER inside it, STRATEGY inside OPTIMIZER. */
tadah::core::BlockNames stage_names()
{
    const auto no_value = [](const std::vector<std::string>&) {
        return std::string("a block name takes no value");
    };
    tadah::core::BlockNames names;
    names.add("STAGE", {""}, no_value);
    names.add("OPTIMIZER", {"STAGE"}, no_value);
    names.add("STRATEGY", {"OPTIMIZER"}, no_value);
    return names;
}

/* The lines of a configuration: the architecture (lines 1 to 9), then the
 * block STAGE (line 10) that holds `stage` (from line 11) and its END line;
 * and the lines of a target file numbered as they are: a comment line for
 * each line of the configuration that is not a line of `stage`. */
struct StageFiles {
    Lines configuration;
    Lines target;
};
StageFiles stage_files(const Lines& stage)
{
    StageFiles f;
    f.configuration = {"ATOM Ta",          "WATOM 1.0",
                       "INIT2B true",      "INITMB false",
                       "TYPE2B D2_BP 2 2 Ta Ta",
                       "CGRID2B 1.0 2.0",  "SGRID2B 0.5 1.0",
                       "RCTYPE2B Cut_Cos", "RCUT2B 5.0",
                       "STAGE"};
    f.target = Lines(f.configuration.size(), "#");
    for (const std::string& l : stage) {
        f.configuration.push_back(l);
        f.target.push_back(l);
    }
    f.configuration.push_back("ENDSTAGE");
    f.target.push_back("#");
    return f;
}

/* The stage of the block STAGE of the configuration `file`, read with
 * stage_names(): its one tree. */
StageInput stage_of_configuration(const std::string& file)
{
    std::vector<ConfigNode> trees;
    (void)tadah::core::CoreUserConfigParser().parse(file, stage_names(),
                                                     trees);
    REQUIRE(trees.size() == 1);
    return StageInput(trees.front());
}

}  // namespace

/* Pins: a stage whose lines come from a.hpo and then from b.hpo, which
 * CONFIG on line 2 of run.train includes, refuses the line being read at
 * its line of its own file: an unknown key on line 3 of b.hpo with the
 * CONFIG line, an unknown key in the STRATEGY block on line 4 of a.hpo
 * without one, with the reason that a file of the same lines gives; a key
 * of a.hpo given again in b.hpo is refused at its line of b.hpo, and the
 * message names the first line by its number in its file (line 1).
 * Before the fix: NFPTargets takes a target file or the lines of one file,
 * and the file does not compile. */
TEST_CASE("nfptarget stage input: the lines of two files are refused each "
          "at its line of its own file",
          "[nfptarget][stage_input]")
{
    const std::string b3 =
        "line 3 of b.hpo (CONFIG on line 2 of run.train)";
    CHECK(refusal(two_files(kOptimizer, {"OPTIM CGRID2B (1) 0.5 1.5",
                                         "PC_ERMSE 0 1", "NOSUCHKEY 1"}),
                  make_ctx()) ==
          framed(b3, "unknown key 'NOSUCHKEY'", "NOSUCHKEY 1"));

    const Lines in_block = {"OPTIMIZER",   "STRATEGY",      "LIB NLOPT",
                            "NOSUCHKEY 1", "ALGO LN_SBPLX", "MAXEVAL 10",
                            "ENDSTRATEGY", "ENDOPTIMIZER"};
    const std::string a_refusal =
        refusal(two_files(in_block, {"OPTIM CGRID2B (1) 0.5 1.5",
                                     "PC_ERMSE 0 1"}),
                make_ctx());
    INFO(a_refusal);
    const std::string why = reason(a_refusal, "line 4 of a.hpo", "NOSUCHKEY 1");
    REQUIRE_FALSE(why.empty());
    CHECK(refusal(StageInput(tadah::mlip::TargetLines{
                      "one.hpo", {}, lines_of(in_block, "one.hpo")}),
                  make_ctx()) ==
          framed("line 4 of one.hpo", why, "NOSUCHKEY 1"));

    Lines twice = {"OPTIM_SCALE AUTO"};
    twice.insert(twice.end(), kOptimizer.begin(), kOptimizer.end());
    CHECK(refusal(two_files(twice, {"OPTIM CGRID2B (1) 0.5 1.5",
                                    "OPTIM_SCALE AUTO", "PC_ERMSE 0 1"}),
                  make_ctx()) ==
          framed("line 2 of b.hpo (CONFIG on line 2 of run.train)",
                 "OPTIM_SCALE is set twice (first on line 1); each key is "
                 "given once",
                 "OPTIM_SCALE AUTO"));
}

/* Pins: the stage of the block STAGE of a configuration, read into a tree
 * whose STAGE node holds an OPTIMIZER node with a STRATEGY node inside it,
 * gives the targets that a target file of the same lines at the same line
 * numbers gives (describe_parse, with the path of each file as <file>), a
 * line after the blocks included; with an unknown key in the STRATEGY
 * block and another after the blocks, both refuse the one in the block
 * first, at its line (line 17), with one reason: the lines and the blocks
 * of a node are read in the order of their lines.
 * Before the fix: NFPTargets takes no tree, and the file does not
 * compile. */
TEST_CASE("nfptarget stage input: the stage of a block of a configuration "
          "reads as a target file of its lines",
          "[nfptarget][stage_input]")
{
    Scratch dir;
    const Lines stage = {"OPTIM CGRID2B (1) 0.5 1.5", "PC_ERMSE 0 1",
                         "OPTIMIZER",                 "STRATEGY",
                         "LIB NLOPT",                 "ALGO LN_SBPLX",
                         "MAXEVAL 10",                "ENDSTRATEGY",
                         "ENDOPTIMIZER",              "OPTIM_SCALE AUTO"};
    {
        const StageFiles f = stage_files(stage);
        const std::string config = dir.write("run.train", f.configuration);
        const std::string target = dir.write("run.hpo", f.target);
        Context tree_ctx = make_ctx();
        const NFPTargets of_tree(tree_ctx, stage_of_configuration(config));
        Context file_ctx = make_ctx();
        const NFPTargets of_file(file_ctx, target);
        CHECK(of_tree.target_file == config);
        CHECK(without_path(tadah::solvers::testing::describe_parse(of_tree),
                           config) ==
              without_path(tadah::solvers::testing::describe_parse(of_file),
                           target));
    }

    Lines wrong = stage;
    wrong.insert(wrong.begin() + 6, "NOSUCHKEY 1");
    wrong.push_back("NOSUCHROOTKEY 1");
    const StageFiles f = stage_files(wrong);
    const std::string config = dir.write("wrong.train", f.configuration);
    const std::string target = dir.write("wrong.hpo", f.target);
    const std::string of_tree =
        refusal(stage_of_configuration(config), make_ctx());
    INFO(of_tree);
    const std::string why =
        reason(of_tree, "line 17 of " + config, "NOSUCHKEY 1");
    REQUIRE_FALSE(why.empty());
    CHECK(refusal(StageInput::target_file(target), make_ctx()) ==
          framed("line 17 of " + target, why, "NOSUCHKEY 1"));
}
