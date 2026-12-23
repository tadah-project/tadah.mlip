// SPDX-License-Identifier: LGPL-2.1-or-later
// test_nfptarget_objective_block.cpp
//
// The OBJECTIVE block of a target file and its FIT lines, the grammar of a
// stage that holds its loss terms and objective settings in one block and
// names what it fits with FIT, beside today's top-level lines and OPTIM.
// Pins:
//  - tutorial unit 4 (nine loss terms, three of them LAMMPS scripts under
//    one time limit), with its loss terms and PC_SCRIPT_TIMEOUT in an
//    OBJECTIVE block, alone and with FIT lines for its OPTIM lines and a
//    SOLVER block for its OPTIMIZER block, gives what the frozen corpus
//    holds for today's file: the description of the parse, which holds
//    every setting the run reads (describe_parse), equal but for the lines
//    it names; the PC_SCRIPT_TIMEOUT line at the end of the block holds for
//    the PC_LAMMPS lines above it;
//  - LOSS, FAILSCORE and PC_SCRIPT_TIMEOUT of a block hold for each line of
//    the block wherever it stands, and a line that needs another value
//    gives its own (--maxtime, --failscore, the loss function of a --varloss
//    term); the same lines at the top level keep the rule of position;
//  - a second LOSS, FAILSCORE or PC_SCRIPT_TIMEOUT in a block is refused
//    naming both lines, also with a line between that reads the first;
//  - a file with the block and an objective setting outside it is refused,
//    whether the line stands before the block, after it or in another
//    block, MAXTIME named as PC_SCRIPT_TIMEOUT; a top-level key that is no
//    objective setting stays beside the block;
//  - FIT reads as OPTIM, in any letter case, for tadah hpo and for the
//    OPTIM reader of MLIP: the same boxes, FIT WEIGHTS for OPTIM FIXWEIGHT,
//    FIT FIXWEIGHT refused, one search space of both lines.
// The registry holds the cases of each key of the block and of FIT
// (blueprint/nfptarget.toml, nfptarget_lines.toml, the conformance test).
// Before the fix: the parser has no OBJECTIVE block and no FIT key; every
// case fails.

#include "catch2/catch.hpp"

#include "tools/nfptarget_cases.h"

#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/nfp_targets_testing.h>
#include <tadah/solvers/loss_function.h>
#include <tadah/mlip/nfptarget_optim.h>
#include <tadah/mlip/nfptarget_syntax.h>

#include <toml.hpp>

#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef TADAH_NFPTARGET_CORPUS_DIR
#error "TADAH_NFPTARGET_CORPUS_DIR names tests/data/nfptarget_corpus (tests/CMakeLists.txt)"
#endif

namespace {

namespace fs = std::filesystem;
using nfptarget_cases::Case;

std::string file_text(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + p.string());
    std::ostringstream os;
    os << in.rdbuf();
    return os.str();
}

/* An input of the frozen corpus read in place (a page's target file in the
 * tree of the documentation's files), and what the corpus holds for it. */
struct Frozen {
    Case c;
    std::string target_text;  // today's file, as the corpus froze it
    std::string expected;     // the description of its parse
};

Frozen frozen(const std::string& id)
{
    const fs::path dir = TADAH_NFPTARGET_CORPUS_DIR;
    const toml::value doc = toml::parse((dir / "corpus.toml").string());
    for (const auto& t : doc.at("input").as_array()) {
        if (nfptarget_cases::str(t, "id") != id) continue;
        Frozen f;
        f.c.id = id;
        f.c.tree = (dir / nfptarget_cases::str(t, "tree")).string();
        f.c.cwd = nfptarget_cases::str(t, "cwd");
        f.c.target_file = nfptarget_cases::str(t, "target_file");
        f.c.config_file = nfptarget_cases::str(t, "config_file");
        f.target_text =
            file_text(fs::path(f.c.tree) / f.c.cwd / f.c.target_file);
        f.expected = file_text(dir / nfptarget_cases::str(t, "expected"));
        return f;
    }
    throw std::runtime_error("the frozen corpus has no input " + id);
}

/* The description of the parse of `text`, written over the target file of
 * the input in a copy of its tree, or the refusal. */
std::string describe(const Frozen& f, const std::string& text)
{
    tadah::core::PeriodicTable::initialize();
    const nfptarget_cases::CaseDir dir(f.c);
    nfptarget_cases::write_file(dir.target(), text);
    tadah::core::Context ctx = nfptarget_cases::case_config(f.c);
    const nfptarget_cases::Printed printed;
    try {
        const tadah::solvers::NFPTargets t(ctx, dir.target());
        return tadah::solvers::testing::describe_parse(t);
    } catch (const std::exception& e) {
        return std::string("refused: ") + e.what();
    }
}

/* The lines of a description, but those that name a line of the file:
 * its number, its text, the block it stands in, and where the script limit
 * of a line comes from ("PC_SCRIPT_TIMEOUT on line 23"). */
std::string without_lines(const std::string& description)
{
    static const std::vector<std::string> line_fields = {
        ".line", ".line_text", ".number", ".text", ".block",
        ".block_line", ".block_line_text", ".maxtime_source"};
    std::istringstream in(description);
    std::string out, l;
    while (std::getline(in, l)) {
        const std::string path = l.substr(0, l.find(" = "));
        bool names_a_line = false;
        for (const std::string& end : line_fields)
            if (path.size() >= end.size() &&
                path.compare(path.size() - end.size(), end.size(), end) == 0)
                names_a_line = true;
        if (!names_a_line) out += l + "\n";
    }
    return out;
}

/* Unit 4 in the new forms: its search space, its loss terms with their
 * script limit in an OBJECTIVE block, at its end, and its optimiser. */
const char* const kUnit4Optim =
    "OPTIM      RCUT2B (1) 6.0 8.0\n"
    "OPTIM      ta.density.cutoff.radius (1) 3.35 7.0\n"
    "OPTIM      ta.density.eta (1) AUTO RATIO 2 LOG\n";

const char* const kUnit4Fit =
    "FIT        RCUT2B (1) 6.0 8.0\n"
    "FIT        ta.density.cutoff.radius (1) 3.35 7.0\n"
    "FIT        ta.density.eta (1) AUTO RATIO 2 LOG\n";

const char* const kUnit4Objective =
    "OBJECTIVE\n"
    "    PC_ERMSE   (1) 0 0.25\n"
    "    PC_ERMSE   (2) 0 0.25\n"
    "    PC_ERMSE   (3) 0 0.01\n"
    "    PC_FRMSE   (1-2) 0 100\n"
    "    PC_FRMSE   (3) 0 0\n"
    "    PC_SRMSE_GPA 0 4\n"
    "    PC_LAMMPS  --script ../../lammps/ecoh_a0.in \\\n"
    "               --hotvar a0 3.1 3.5 3.32011 \\\n"
    "               --varloss Ecoh 8.11398 100 --varloss a0 3.32011 1e4\n"
    "    PC_LAMMPS  --script ../../lammps/vacancy.in --invar a0_dft 3.32011 \\\n"
    "               --varloss Evf 2.9873 10\n"
    "    PC_LAMMPS  --script ../../lammps/elastic.in \\\n"
    "               --varloss C11 264.2 1e-2 --varloss C12 161.5 1e-2 \\\n"
    "               --varloss C44 74.8 1e-2\n"
    "    PC_SCRIPT_TIMEOUT 60\n"
    "ENDOBJECTIVE\n";

const char* const kUnit4Optimizer =
    "OPTIMIZER\n"
    "    LIB      NLOPT\n"
    "    ALGO     LN_BOBYQA\n"
    "    MAXEVAL  75\n"
    "    STEP     0.25\n"
    "    THREADS  1\n"
    "ENDOPTIMIZER\n";

const char* const kUnit4Solver =
    "SOLVER\n"
    "    LIB      NLOPT\n"
    "    ALGO     LN_BOBYQA\n"
    "    MAXEVAL  75\n"
    "    STEP     0.25\n"
    "ENDSOLVER\n"
    "WORKERS  1\n";

/* The training configuration of the registry's context default, and the
 * scripts of the cases below. */
const char* const kConfig =
    "ATOM H\nWATOM 1.0\nDBFILE dummy.db\nINIT2B true\nINITMB false\n"
    "TYPE2B D2_BP 2 2 H H\nCGRID2B 1.0 2.0\nSGRID2B 0.5 1.0\n"
    "RCTYPE2B Cut_Cos\nRCUT2B 5.0\nVERBOSE 0\nMODEL M_BLR BF_Linear\n"
    "OALGO 4\nLAMBDA 1e-3\n";

Case objective_case(const std::string& text,
                    const std::string& config = kConfig)
{
    Case c;
    c.id = "objective";
    c.config = config;
    c.file = text;
    c.fixtures = {{"a.in", "variable E equal 1.0\n"},
                  {"b.in", "variable F equal 1.0\n"}};
    return c;
}

/* The targets of the target file `text` with that configuration and those
 * scripts, given to `check`; the refusal, empty when the targets read it. */
std::string with_targets(
    const std::string& text,
    const std::function<void(const tadah::solvers::NFPTargets&)>& check = {},
    const std::string& config = kConfig)
{
    const Case c = objective_case(text, config);
    tadah::core::PeriodicTable::initialize();
    const nfptarget_cases::CaseDir dir(c);
    tadah::core::Context ctx = nfptarget_cases::case_config(c);
    const nfptarget_cases::Printed printed;
    try {
        const tadah::solvers::NFPTargets t(ctx, dir.target());
        if (check) check(t);
        return "";
    } catch (const std::exception& e) {
        return e.what();
    }
}

std::string refusal(const std::string& text) { return with_targets(text); }

/* The description of the parse of `text`, or the refusal. */
std::string description(const std::string& text,
                        const std::string& config = kConfig)
{
    std::string out;
    const std::string refused = with_targets(
        text,
        [&out](const tadah::solvers::NFPTargets& t) {
            out = tadah::solvers::testing::describe_parse(t);
        },
        config);
    return refused.empty() ? out : "refused: " + refused;
}

const std::string kFit = "FIT CGRID2B (1) 0.5 1.5\n";
const std::string kSolver =
    "SOLVER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 10\nENDSOLVER\n";
const std::string kBlock = "OBJECTIVE\nPC_ERMSE 0 1\nENDOBJECTIVE\n";

std::string loss_name(const tadah::LossFunction& l)
{
    return tadah::LossFunction::to_string(l.type());
}

}  // namespace

TEST_CASE("nfptarget OBJECTIVE block: tutorial unit 4 written with an "
          "OBJECTIVE block gives what today's file gives",
          "[nfptarget][objective_block]")
{
    const Frozen f = frozen("docs:nfp/files/tutorial/unit4/c3.hpo");
    /* The PC_SCRIPT_TIMEOUT line, line 19 of both files, stands after the
     * PC_LAMMPS lines, and holds for each of them. */
    const std::string limit = "maxtime_source = \"PC_SCRIPT_TIMEOUT on line "
                              "19\"\n";
    for (const std::string& file :
         {std::string(kUnit4Optim) + kUnit4Objective + kUnit4Optimizer,
          std::string(kUnit4Fit) + kUnit4Objective + kUnit4Solver}) {
        INFO(file);
        const std::string got = describe(f, file);
        REQUIRE(got.rfind("refused: ", 0) == std::string::npos);
        for (const char* ls : {"LS[0].", "LS[1].", "LS[2]."})
            CHECK(got.find(ls + limit) != std::string::npos);
        CHECK(got.find("LS[0].maxtime = \"60\"\n") != std::string::npos);
        CHECK(without_lines(got) == without_lines(f.expected));
    }
    /* What the corpus holds is what today's file gives, whose PC_LAMMPS
     * lines take the PC_SCRIPT_TIMEOUT line above them. */
    CHECK(describe(f, f.target_text) == f.expected);
    CHECK(f.expected.find("LS[0].maxtime_source = \"PC_SCRIPT_TIMEOUT on "
                          "line 23\"\n") != std::string::npos);
}

TEST_CASE("nfptarget OBJECTIVE block: LOSS, FAILSCORE and PC_SCRIPT_TIMEOUT "
          "hold for every line of the block, and a line that needs another "
          "value gives its own",
          "[nfptarget][objective_block]")
{
    const std::string lines =
        "PC_LAMMPS --script a.in --varloss E -5.0 1.0\n"
        "PC_LAMMPS --script b.in --varloss F 2.0 0.5 L1 --maxtime 30 "
        "--failscore 7\n"
        "LOSS HUBER 20\n"
        "FAILSCORE 1e9\n"
        "PC_SCRIPT_TIMEOUT 600\n";
    /* In the block, the three lines after the scripts hold for both, but
     * for what the second gives itself. */
    CHECK(with_targets(
              kFit + "OBJECTIVE\n" + lines + "ENDOBJECTIVE\n" + kSolver,
              [](const tadah::solvers::NFPTargets& t) {
                  REQUIRE(t.LS.size() == 2);
                  const auto& a = t.LS[0];
                  CHECK(a.maxtime == "600");
                  CHECK(a.maxtime_source == "PC_SCRIPT_TIMEOUT on line 7");
                  CHECK(a.failscore == 1e9);
                  REQUIRE(a.lossFn.size() == 1);
                  CHECK(loss_name(a.lossFn[0]) == "HUBER");
                  const auto& b = t.LS[1];
                  CHECK(b.maxtime == "30");
                  CHECK(b.maxtime_source == "its --maxtime");
                  CHECK(b.failscore == 7);
                  REQUIRE(b.lossFn.size() == 1);
                  CHECK(loss_name(b.lossFn[0]) == "L1");
                  CHECK(t.FAIL_SCORE == 1e9);
                  CHECK(loss_name(t.globalLoss) == "HUBER");
              }) == "");
    /* At the top level a line takes the settings above it: none for the
     * first script, which keeps the defaults, those of the three lines for
     * a third script after them. */
    CHECK(with_targets(
              kFit + lines + "PC_LAMMPS --script b.in --varloss F 2.0 0.5\n" +
                  "PC_ERMSE 0 1\n" + kSolver,
              [](const tadah::solvers::NFPTargets& t) {
                  REQUIRE(t.LS.size() == 3);
                  const auto& a = t.LS[0];
                  CHECK(a.maxtime == "off");
                  CHECK(a.maxtime_source == "the default");
                  CHECK(a.failscore != 1e9);
                  REQUIRE(a.lossFn.size() == 1);
                  CHECK(loss_name(a.lossFn[0]) == "L2");
                  const auto& c = t.LS[2];
                  CHECK(c.maxtime == "600");
                  CHECK(c.maxtime_source == "PC_SCRIPT_TIMEOUT on line 6");
                  CHECK(c.failscore == 1e9);
                  REQUIRE(c.lossFn.size() == 1);
                  CHECK(loss_name(c.lossFn[0]) == "HUBER");
              }) == "");
}

TEST_CASE("nfptarget OBJECTIVE block: a second LOSS, FAILSCORE or "
          "PC_SCRIPT_TIMEOUT in the block is refused, naming both lines",
          "[nfptarget][objective_block]")
{
    const std::string head = kFit + "OBJECTIVE\nPC_ERMSE 0 1\n";
    const std::string script = "PC_LAMMPS --script a.in --varloss E -5.0 1.0\n";
    /* A PC_LAMMPS line between the two lines reads the first: today's
     * top-level form takes a second line after it, the block does not. */
    CHECK(refusal(head + "FAILSCORE 1e9\n" + script + "FAILSCORE 1e10\n" +
                  "ENDOBJECTIVE\n" + kSolver) ==
          "line 6 of target.hpo: FAILSCORE is given twice in the OBJECTIVE "
          "block (first on line 4); it holds for every line of the block, "
          "and a PC_LAMMPS or PC_FAILPROBE line that needs another failure "
          "value gives its own with --failscore\n"
          "Line: FAILSCORE 1e10");
    CHECK(refusal(kFit + "PC_ERMSE 0 1\nFAILSCORE 1e9\n" + script +
                  "FAILSCORE 1e10\n" +
                  "PC_LAMMPS --script b.in --varloss F 2.0 0.5\n" +
                  kSolver) == "");
    CHECK(refusal(head + "PC_SCRIPT_TIMEOUT 600\n" + script +
                  "PC_SCRIPT_TIMEOUT 300\nENDOBJECTIVE\n" + kSolver) ==
          "line 6 of target.hpo: PC_SCRIPT_TIMEOUT is given twice in the "
          "OBJECTIVE block (first on line 4); it holds for every line of the "
          "block, and a PC_LAMMPS or PC_FAILPROBE line that needs another "
          "limit gives its own with --maxtime\n"
          "Line: PC_SCRIPT_TIMEOUT 300");
    CHECK(refusal(head + "LOSS L1\n" + script + "LOSS L2\nENDOBJECTIVE\n" +
                  kSolver) ==
          "line 6 of target.hpo: LOSS is given twice in the OBJECTIVE block "
          "(first on line 4); it holds for every line of the block, and a "
          "--varloss term or a PC_OBSERVABLE line that needs another loss "
          "function names its own\n"
          "Line: LOSS L2");
    /* A limit that no line of the block takes, whether a line gives its
     * own or the block has none. */
    const std::string unread =
        "PC_SCRIPT_TIMEOUT sets the script timeout of the PC_LAMMPS and "
        "PC_FAILPROBE lines of its OBJECTIVE block that give no --maxtime, "
        "and the block has no such line; it would have no effect";
    CHECK(refusal(head + "PC_SCRIPT_TIMEOUT 600\nENDOBJECTIVE\n" + kSolver) ==
          "line 4 of target.hpo: " + unread + "\nLine: PC_SCRIPT_TIMEOUT 600");
    CHECK(refusal(head + "PC_LAMMPS --script a.in --varloss E -5.0 1.0 "
                         "--maxtime 60\nPC_SCRIPT_TIMEOUT 600\n"
                         "ENDOBJECTIVE\n" + kSolver) ==
          "line 5 of target.hpo: " + unread + "\nLine: PC_SCRIPT_TIMEOUT 600");
    CHECK(refusal(kFit + "OBJECTIVE\nLOSS L1\nPC_LAMMPS --script a.in "
                  "--varloss E 1 1 L2\nENDOBJECTIVE\n" + kSolver) ==
          "line 3 of target.hpo: LOSS sets the loss function of the metric "
          "lines (PC_EMAE, PC_ERMSE, PC_ErRMSE, PC_ERSQ, PC_FRMSE, "
          "PC_SRMSE_GPA) and of the --varloss and PC_OBSERVABLE terms of its "
          "OBJECTIVE block that name none, and the block has none of these "
          "lines; it would have no effect\n"
          "Line: LOSS L1");
}

TEST_CASE("nfptarget OBJECTIVE block: a file with the block and an "
          "objective setting outside it is refused",
          "[nfptarget][objective_block]")
{
    const std::string tail = "its line goes into that block";
    /* After the block, before it, and in another block after it. */
    CHECK(refusal(kFit + kBlock + "PC_FRMSE 0 1\n" + kSolver) ==
          "line 5 of target.hpo: PC_FRMSE is an objective setting, and the "
          "OBJECTIVE block on line 2 holds the objective settings of this "
          "file: " + tail + "\nLine: PC_FRMSE 0 1");
    CHECK(refusal("LOSS L1\n" + kFit + kBlock + kSolver) ==
          "line 1 of target.hpo: LOSS is an objective setting, and the "
          "OBJECTIVE block on line 3 holds the objective settings of this "
          "file: " + tail + "\nLine: LOSS L1");
    CHECK(refusal(kFit + kBlock +
                  "SOLVER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 10\n"
                  "FAILSCORE_GRADING ON\nENDSOLVER\n") ==
          "line 9 of target.hpo: FAILSCORE_GRADING is an objective setting, "
          "and the OBJECTIVE block on line 2 holds the objective settings of "
          "this file: " + tail + "\nLine: FAILSCORE_GRADING ON");
    /* MAXTIME, the other name of PC_SCRIPT_TIMEOUT, goes in under that
     * name; inside the block MAXTIME is refused. */
    CHECK(refusal(kFit + kBlock + "MAXTIME 10:00\n" + kSolver) ==
          "line 5 of target.hpo: MAXTIME is the objective setting "
          "PC_SCRIPT_TIMEOUT, and the OBJECTIVE block on line 2 holds the "
          "objective settings of this file: its line goes into that block, "
          "as PC_SCRIPT_TIMEOUT\nLine: MAXTIME 10:00");
    CHECK(refusal(kFit + "OBJECTIVE\nPC_ERMSE 0 1\nMAXTIME 10:00\n"
                  "ENDOBJECTIVE\n" + kSolver) ==
          "line 4 of target.hpo: MAXTIME is not accepted inside an OBJECTIVE "
          "block: PC_SCRIPT_TIMEOUT sets the script timeout of its PC_LAMMPS "
          "and PC_FAILPROBE lines\nLine: MAXTIME 10:00");
    /* MAXTIME inside a SOLVER block is a stop of the solver. */
    CHECK(refusal(kFit + kBlock + "SOLVER\nLIB NLOPT\nALGO LN_SBPLX\n"
                  "MAXTIME 100\nENDSOLVER\n") == "");
    /* The block opens at the top level, and holds the keys it takes. */
    CHECK(refusal(kFit + "SOLVER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 10\n" +
                  kBlock + "ENDSOLVER\n") ==
          "line 6 of target.hpo: OBJECTIVE block must appear at the top level "
          "of the file (it is inside the SOLVER block opened on line 2)\n"
          "Line: OBJECTIVE");
    CHECK(refusal(kFit + "OBJECTIVE\nPC_ERMSE 0 1\nMAXEVAL 10\n"
                  "ENDOBJECTIVE\n" + kSolver) ==
          "line 4 of target.hpo: unknown key 'MAXEVAL' inside the OBJECTIVE "
          "block opened on line 2 (ENDOBJECTIVE closes it)\n"
          "Line: MAXEVAL 10");
    /* One block holds them all. */
    CHECK(refusal(kFit + kBlock + kBlock + kSolver) ==
          "line 5 of target.hpo: OBJECTIVE block given more than once (the "
          "first opens on line 2); one OBJECTIVE block holds every objective "
          "setting\nLine: OBJECTIVE");
    /* The top-level keys that are no objective settings stay beside it,
     * and the block reads its keys in any letter case. */
    CHECK(refusal("OUTPUT 2\nQFLUSH 5\n" + kFit + kBlock +
                  kSolver + "DIGITS 4\n") == "");
    /* A run setting of the scripts too: beside the block, not in it. */
    CHECK(refusal(kFit + kBlock + "PC_WORKER_TIMEOUT 600\n" + kSolver) ==
          "");
    CHECK(refusal(kFit + "OBJECTIVE\nPC_ERMSE 0 1\nPC_WORKER_TIMEOUT 600\n"
                  "ENDOBJECTIVE\n" + kSolver) ==
          "line 4 of target.hpo: PC_WORKER_TIMEOUT is a top-level key, and "
          "the OBJECTIVE block opened on line 2 is still open (ENDOBJECTIVE "
          "closes it)\nLine: PC_WORKER_TIMEOUT 600");
    CHECK(refusal(kFit + "Objective\npc_ermse 0 1\nfailscore 1e9\n"
                  "EndObjective\n" + kSolver) == "");
}

TEST_CASE("nfptarget FIT: a FIT line reads as an OPTIM line, for tadah hpo "
          "and for the OPTIM reader of MLIP",
          "[nfptarget][objective_block]")
{
    const std::string config =
        std::string(kConfig) + "FIXINDEX 2\nFIXWEIGHT 0.5\n";
    const std::string rest = "PC_ERMSE 0 1\n" + kSolver;
    /* The same search space, WEIGHTS for FIXWEIGHT, in any letter case. */
    const std::string optim = description(
        "OPTIM CGRID2B (1) 0.5 1.5\nOPTIM FIXWEIGHT (2) 0 1\n" + rest, config);
    const std::string fit = description(
        "fit cgrid2b (1) 0.5 1.5\nFIT WEIGHTS (2) 0 1\n" + rest, config);
    REQUIRE(optim.rfind("refused: ", 0) == std::string::npos);
    CHECK(fit.find("optimap[FIXWEIGHT][0].high = 1\n") != std::string::npos);
    CHECK(without_lines(fit) == without_lines(optim));
    /* FIXWEIGHT is retired in a FIT line. */
    CHECK(with_targets("FIT FIXWEIGHT (2) 0 1\n" + rest, {}, config) ==
          "line 1 of target.hpo: FIT FIXWEIGHT: FIXWEIGHT is retired in a "
          "FIT line; FIT WEIGHTS (<coefficient>) <low> <high> fits the "
          "coefficients that FIXINDEX holds fixed\n"
          "Line: FIT FIXWEIGHT (2) 0 1");
    /* FIT and OPTIM lines make one search space; the refusal names each
     * line by its own word (it named the FIT line OPTIM). */
    CHECK(refusal("OPTIM CGRID2B (1) 0.5 1.5\nFIT CGRID2B (1) 0.5 1.5\n" +
                  rest) ==
          "line 2 of target.hpo: FIT CGRID2B (1): the OPTIM CGRID2B line on "
          "line 1 selects this index as well; one FIT line selects each "
          "index (FIT keys match in any case)\n"
          "Line: FIT CGRID2B (1) 0.5 1.5");
    /* FIT is a top-level key. */
    CHECK(refusal("OBJECTIVE\nPC_ERMSE 0 1\nFIT CGRID2B (1) 0.5 1.5\n"
                  "ENDOBJECTIVE\n" + kSolver) ==
          "line 3 of target.hpo: FIT is a top-level key, and the OBJECTIVE "
          "block opened on line 1 is still open (ENDOBJECTIVE closes it)\n"
          "Line: FIT CGRID2B (1) 0.5 1.5");

    /* MLIP's reader, which tadah analysis check_bounds reads a target file
     * with, reads the FIT lines with their boxes. */
    tadah::core::PeriodicTable::initialize();
    tadah::core::Context ctx = nfptarget_cases::parse_config(config);
    std::istringstream in("Fit CGRID2B (1) 0.5 1.5\nOBJECTIVE\nPC_ERMSE 0 1\n"
                          "ENDOBJECTIVE\nFIT WEIGHTS (2) 0 1\n");
    const auto lines = tadah::mlip::read_target_lines(in, "target.hpo");
    const tadah::mlip::OptimSeed seed =
        tadah::mlip::prepare_optim_seed(ctx, "tadah hpo");
    const auto read = tadah::mlip::read_optim_lines(lines, ctx, seed);
    REQUIRE(read.size() == 2);
    CHECK(read[0].optim.key == "CGRID2B");
    REQUIRE(read[0].optim.boxes.size() == 1);
    CHECK(read[0].optim.boxes[0].lo == 0.5);
    CHECK(read[0].optim.boxes[0].hi == 1.5);
    CHECK(read[1].optim.key == "FIXWEIGHT");
    CHECK(read[1].optim.line == 5);
    REQUIRE(read[1].optim.boxes.size() == 1);
    CHECK(read[1].optim.boxes[0].index == 2);
}
