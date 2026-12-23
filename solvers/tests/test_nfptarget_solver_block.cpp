// SPDX-License-Identifier: LGPL-2.1-or-later
// test_nfptarget_solver_block.cpp
//
// The SOLVER block of a target file, the grammar of a solver that holds the
// keys of the STRATEGY block directly, beside today's OPTIMIZER block.
// Pins:
//  - tutorial unit 5 (an exploration, then three local searches) and the
//    multistart example (six starts), with their OPTIMIZER block written as
//    a SOLVER block and WORKERS, give what the frozen corpus holds for
//    today's files: the description of the parse, which holds every setting
//    the run reads (describe_parse), equal but for the lines it names (the
//    number, text and block of a line, which only messages read);
//  - N_STARTS beside an EXPLORE block is refused, naming both lines; N_STARTS
//    without an INIT block is refused with the lines that give the starts
//    their points; today's STRATEGY TYPE MULTISTART is read as before;
//  - a key in any letter case is the key, for the parser of tadah hpo and
//    for the OPTIM reader of MLIP (tadah analysis check_bounds);
//  - WORKERS sets the workers of the run, the THREADS of the STRATEGY-level
//    optimiser, beside which it is refused; PARAM EVALS_AT_ONCE sets how
//    many candidates DLIB:GFS proposes at once, THREADS without it.
// The registry holds the cases of each key of the block
// (blueprint/nfptarget_optimizer.toml, the conformance test).
// Before the fix: the parser has no SOLVER block and reads keys as written;
// every case fails.

#include "catch2/catch.hpp"

#include "tools/nfptarget_cases.h"

#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/backend_rules.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/nfp_targets_testing.h>
#include <tadah/mlip/nfptarget_optim.h>
#include <tadah/mlip/nfptarget_syntax.h>

#include <toml.hpp>

#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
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

const fs::path& corpus_dir()
{
    static const fs::path d = TADAH_NFPTARGET_CORPUS_DIR;
    return d;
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
    const toml::value doc =
        toml::parse((corpus_dir() / "corpus.toml").string());
    for (const auto& t : doc.at("input").as_array()) {
        if (nfptarget_cases::str(t, "id") != id) continue;
        Frozen f;
        f.c.id = id;
        f.c.tree = (corpus_dir() / nfptarget_cases::str(t, "tree")).string();
        f.c.cwd = nfptarget_cases::str(t, "cwd");
        f.c.target_file = nfptarget_cases::str(t, "target_file");
        f.c.config_file = nfptarget_cases::str(t, "config_file");
        f.target_text =
            file_text(fs::path(f.c.tree) / f.c.cwd / f.c.target_file);
        f.expected = file_text(corpus_dir() /
                               nfptarget_cases::str(t, "expected"));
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
 * its number, its text, the block it stands in. */
std::string without_lines(const std::string& description)
{
    static const std::vector<std::string> line_fields = {
        ".line", ".line_text", ".number", ".text", ".block",
        ".block_line", ".block_line_text"};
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

/* `today` with its lines from the OPTIMIZER line on replaced by `block`:
 * the lines before it, the search space and the loss, stand where they
 * stood. */
std::string with_block(const std::string& today, const std::string& block)
{
    const std::size_t at = today.find("\nOPTIMIZER\n");
    if (at == std::string::npos)
        throw std::runtime_error("the file has no OPTIMIZER line");
    return today.substr(0, at + 1) + block;
}

const char* const kUnit5Solver =
    "SOLVER\n"
    "    LIB      NLOPT\n"
    "    ALGO     LN_BOBYQA\n"
    "    MAXEVAL  90\n"
    "    STEP     0.05\n"
    "    TOPK     3\n"
    "    EXPLORE\n"
    "        LIB      NLOPT\n"
    "        ALGO     GN_DIRECT_L\n"
    "        MAXEVAL  90\n"
    "    ENDEXPLORE\n"
    "ENDSOLVER\n"
    "WORKERS  1\n";

const char* const kMultistartSolver =
    "SOLVER\n"
    "    INIT\n"
    "        METHOD   CONFIG\n"
    "        METHOD   LHS 5\n"
    "        SEED     1\n"
    "    ENDINIT\n"
    "    N_STARTS         6\n"
    "    BUDGET_PER_START 50\n"
    "    LIB      NLOPT\n"
    "    ALGO     LN_BOBYQA\n"
    "    STEP     0.25\n"
    "ENDSOLVER\n"
    "WORKERS  1\n";

/* The training configuration of the registry's context default. */
const char* const kConfig =
    "ATOM H\nWATOM 1.0\nDBFILE dummy.db\nINIT2B true\nINITMB false\n"
    "TYPE2B D2_BP 2 2 H H\nCGRID2B 1.0 2.0\nSGRID2B 0.5 1.0\n"
    "RCTYPE2B Cut_Cos\nRCUT2B 5.0\nVERBOSE 0\nMODEL M_BLR BF_Linear\n"
    "OALGO 4\nLAMBDA 1e-3\n";

/* The refusal of the target file `text` with that configuration; empty
 * when the targets read it. */
std::string refusal(const std::string& text)
{
    Case c;
    c.id = "solver";
    c.config = kConfig;
    c.file = text;
    tadah::core::PeriodicTable::initialize();
    const nfptarget_cases::CaseDir dir(c);
    tadah::core::Context ctx = nfptarget_cases::case_config(c);
    const nfptarget_cases::Printed printed;
    try {
        const tadah::solvers::NFPTargets t(ctx, dir.target());
        return "";
    } catch (const std::exception& e) {
        return e.what();
    }
}

const std::string kHead = "OPTIM CGRID2B (1) 0.5 1.5\nPC_ERMSE 0 1\n";

}  // namespace

TEST_CASE("nfptarget SOLVER block: tutorial unit 5 written with a SOLVER "
          "block gives what today's file gives",
          "[nfptarget][solver_block]")
{
    const Frozen f = frozen("docs:nfp/files/tutorial/unit5/c3.hpo");
    const std::string solver = with_block(f.target_text, kUnit5Solver);
    const std::string got = describe(f, solver);
    REQUIRE(got.rfind("refused: ", 0) == std::string::npos);
    CHECK(got.find("spec.strategy_type = PRESTAGE\n") != std::string::npos);
    CHECK(without_lines(got) == without_lines(f.expected));
    /* What the corpus holds is what today's file gives. */
    CHECK(describe(f, f.target_text) == f.expected);
}

TEST_CASE("nfptarget SOLVER block: the multistart example written with a "
          "SOLVER block gives what today's file gives",
          "[nfptarget][solver_block]")
{
    const Frozen f =
        frozen("docs:nfp/files/examples/multistart/c3_multistart.hpo");
    const std::string solver = with_block(f.target_text, kMultistartSolver);
    const std::string got = describe(f, solver);
    REQUIRE(got.rfind("refused: ", 0) == std::string::npos);
    CHECK(got.find("spec.strategy_type = MULTISTART\n") != std::string::npos);
    CHECK(without_lines(got) == without_lines(f.expected));
    CHECK(describe(f, f.target_text) == f.expected);
}

TEST_CASE("nfptarget SOLVER block: N_STARTS beside an EXPLORE block, and "
          "N_STARTS without starting points, are refused",
          "[nfptarget][solver_block]")
{
    const std::string explore = "    EXPLORE\n"
                                "        LIB TADAH\n"
                                "        ALGO RANDOM\n"
                                "        MAXEVAL 5\n"
                                "    ENDEXPLORE\n";
    const std::string init = "    INIT\n"
                             "        METHOD LHS 2\n"
                             "        SEED 1\n"
                             "    ENDINIT\n";
    const std::string solver = "SOLVER\n"
                               "    LIB NLOPT\n"
                               "    ALGO LN_SBPLX\n"
                               "    MAXEVAL 10\n"
                               "    N_STARTS 2\n";
    /* Whichever stands first, the refusal names the N_STARTS line. */
    CHECK(refusal(kHead + solver + init + explore + "ENDSOLVER\n") ==
          "line 7 of target.hpo: N_STARTS is not accepted beside the EXPLORE "
          "block on line 12: a SOLVER block runs several starts or an "
          "exploration first; one of the two is left out\n"
          "Line:     N_STARTS 2");
    CHECK(refusal(kHead + "SOLVER\n" + explore + init +
                  "    N_STARTS 2\n    LIB NLOPT\n    ALGO LN_SBPLX\n"
                  "    MAXEVAL 10\nENDSOLVER\n") ==
          "line 13 of target.hpo: N_STARTS is not accepted beside the "
          "EXPLORE block on line 4: a SOLVER block runs several starts or "
          "an exploration first; one of the two is left out\n"
          "Line:     N_STARTS 2");
    /* Without an INIT block the starts have one point between them. */
    CHECK(refusal(kHead + solver + "ENDSOLVER\n") ==
          "line 7 of target.hpo: N_STARTS 2 needs 2 starting points, and "
          "the SOLVER block has no INIT block. Inside SOLVER: INIT, METHOD "
          "CONFIG, METHOD LHS 1, ENDINIT (the values of the training "
          "configuration, and points of a Latin hypercube for the other "
          "starts)\n"
          "Line:     N_STARTS 2");
    CHECK(refusal(kHead + solver + init + "ENDSOLVER\n") == "");
    /* The lines the refusal gives are read. */
    CHECK(refusal(kHead + solver + "    INIT\n        METHOD CONFIG\n"
                  "        METHOD LHS 1\n    ENDINIT\nENDSOLVER\n") == "");
    /* Today's form reads as before: the starts of STRATEGY TYPE
     * MULTISTART, whose starting points startup counts. */
    CHECK(refusal(kHead + "OPTIMIZER\nSTRATEGY\nTYPE MULTISTART\n"
                  "N_STARTS 2\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 10\n"
                  "ENDSTRATEGY\nENDOPTIMIZER\n") == "");
}

TEST_CASE("nfptarget SOLVER block: a key is read in any letter case, by "
          "tadah hpo and by the OPTIM reader of MLIP",
          "[nfptarget][solver_block]")
{
    const std::string lower = "optim CGRID2B (1) 0.5 1.5\n"
                              "pc_ermse 0 1\n"
                              "Solver\n"
                              "    lib NLOPT\n"
                              "    algo LN_SBPLX\n"
                              "    MaxEval 10\n"
                              "EndSolver\n";
    CHECK(refusal(lower) == "");
    /* A word that is no key stays unknown, named as written. */
    CHECK(refusal(kHead + "SOLVER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 10\n"
                  "maxevals 5\nENDSOLVER\n") ==
          "line 7 of target.hpo: unknown key 'maxevals' inside the SOLVER "
          "block opened on line 3 (ENDSOLVER closes it)\n"
          "Line: maxevals 5");
    tadah::core::PeriodicTable::initialize();
    tadah::core::Context ctx = nfptarget_cases::parse_config(kConfig);
    std::istringstream in(lower);
    const auto lines = tadah::mlip::read_target_lines(in, "target.hpo");
    const tadah::mlip::OptimSeed seed =
        tadah::mlip::prepare_optim_seed(ctx, "tadah hpo");
    const auto optim = tadah::mlip::read_optim_lines(lines, ctx, seed);
    REQUIRE(optim.size() == 1);
    CHECK(optim[0].source.origin.last == 1);
}

TEST_CASE("nfptarget SOLVER block: WORKERS sets the workers of the run, and "
          "PARAM EVALS_AT_ONCE the candidates DLIB:GFS evaluates at once",
          "[nfptarget][solver_block]")
{
    Case c;
    c.id = "workers";
    c.config = kConfig;
    c.file = kHead + "WORKERS 3\nSOLVER\nLIB DLIB\nALGO GFS\nMAXEVAL 10\n"
                     "PARAM EVALS_AT_ONCE 5\nENDSOLVER\n";
    tadah::core::PeriodicTable::initialize();
    const nfptarget_cases::CaseDir dir(c);
    tadah::core::Context ctx = nfptarget_cases::case_config(c);
    const nfptarget_cases::Printed printed;
    const tadah::solvers::NFPTargets t(ctx, dir.target());
    /* The pool of the run is the THREADS of the STRATEGY-level spec. */
    CHECK(t.spec.num_threads == std::optional<unsigned>(3));
    CHECK(tadah::solvers::dlib_gfs_evals_at_once(t.spec) == 5);
    /* Without the PARAM key, the workers. */
    tadah::solvers::OptimizerSpec sp = t.spec;
    sp.param.clear();
    sp.param_text.clear();
    CHECK(tadah::solvers::dlib_gfs_evals_at_once(sp) == 3);
    sp.num_threads.reset();
    CHECK(tadah::solvers::dlib_gfs_evals_at_once(sp) == 1);
    /* THREADS and WORKERS both set the workers: a file holds one. */
    CHECK(refusal(kHead + "WORKERS 3\nOPTIMIZER\nTHREADS 2\nLIB NLOPT\n"
                  "ALGO LN_SBPLX\nMAXEVAL 10\nENDOPTIMIZER\n") ==
          "line 5 of target.hpo: THREADS sets what WORKERS on line 3 sets; "
          "one of the two lines is left out\nLine: THREADS 2");
}

TEST_CASE("nfptarget SOLVER block: ENDSOLVER checks its keys, then its "
          "RESTART blocks, then its solver",
          "[nfptarget][solver_block]")
{
    const std::string restart = "RESTART\nMETHOD RANDOM 2\nENDRESTART\n";
    /* TOPK without an EXPLORE block before a RESTART that never restarts. */
    CHECK(refusal(kHead + "SOLVER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 10\n"
                  "TOPK 2\n" + restart + "ENDSOLVER\n") ==
          "line 7 of target.hpo: TOPK is not accepted without an EXPLORE "
          "block: it sets how many of the best candidates of the "
          "exploration the solver refines, and the SOLVER block has no "
          "exploration, so it would have no effect\nLine: TOPK 2");
    /* That RESTART block before a solver without LIB and ALGO. */
    CHECK(refusal(kHead + "SOLVER\nMAXEVAL 10\n" + restart + "ENDSOLVER\n") ==
          "line 7 of target.hpo: the RESTART block never restarts the "
          "solver: a restart needs AFTER_STAGNATION and MAX, and the block "
          "has no AFTER_STAGNATION line and no MAX line; a solver without "
          "restarts has no RESTART block\nLine: ENDRESTART");
    CHECK(refusal(kHead + "SOLVER\nMAXEVAL 10\nENDSOLVER\n") ==
          "line 5 of target.hpo: the SOLVER block names no solver: LIB and "
          "ALGO are not set; LIB and ALGO directly inside the SOLVER block "
          "name it\nLine: ENDSOLVER");
}
