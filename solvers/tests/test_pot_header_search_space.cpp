// SPDX-License-Identifier: LGPL-2.1-or-later
// The OPTIMISER section of the best_pot.tadah header
// (PotHeaderWriter::write_best_header) and of the journal
// (NFPLog::write_optimizer_section):
//  - the header's search space gives each OPTIM dimension's real bounds,
//    the box of its OPTIM line, as the journal's "real bounds" column does,
//    and not the optimiser-internal box (the unit box [0, 1] under
//    OPTIM_SCALE AUTO, the default);
//  - a numeric PARAM value is written as the shortest text that reads back
//    as the value ("GRID_POINTS=11", "STEP_FRAC=0.15"), not in the
//    four-decimal scientific form of the losses ("1.1000e+01").
// Before the fix: "WATOM[1]      [0.000e+00, 1.000e+00]" and
// "Params: GRID_POINTS=1.1000e+01" in the header, "GRID_POINTS :
// 1.1000e+01" in the journal.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/solvers/nfp_host.h>
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/pot_header_writer.h>
#include <tadah/solvers/runners.h>
#include <tadah/mlip/load_transforms.h>
#include <tadah/mlip/structure_db.h>

#include <dlib/matrix.h>

#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>

namespace {

namespace fs = std::filesystem;
using Catch::Matchers::Contains;
using tadah::core::Context;
using tadah::solvers::NFPLog;
using tadah::solvers::NFPTargets;
using ParamVec = dlib::matrix<double, 0, 1>;

std::string unique_name(const std::string& stem) {
    return stem + std::to_string(::getpid()) + "_" +
           std::to_string(
               std::chrono::steady_clock::now().time_since_epoch().count());
}

std::string read_text(const fs::path& path) {
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

struct ScopedTextFile {
    fs::path path;
    explicit ScopedTextFile(const std::string& body)
        : path(fs::temp_directory_path() /
               (unique_name("tadah_pot_header_space_") + ".hpo")) {
        std::ofstream os(path);
        REQUIRE(os.good());
        os << body;
    }
    ~ScopedTextFile() {
        std::error_code ec;
        fs::remove(path, ec);
    }
};

Context watom_ctx() {
    Context ctx;
    ctx.add("ATOM", "C");
    ctx.add("ATOM", "H");
    ctx.add("WATOM", "C");
    ctx.add("WATOM", "H");
    ctx.add("WATOM", 1.0);
    ctx.add("WATOM", 2.0);
    return ctx;
}

/* The best_pot.tadah header of a run of `target` (one evaluation result). */
std::string best_header(const std::string& target) {
    ScopedTextFile f(target);
    Context ctx = watom_ctx();
    NFPTargets trg(ctx, f.path.string());
    tadah::solvers::EvalResult<ParamVec> r;
    r.iter = 2;
    r.best_iter = 1;
    r.loss = 1.25;
    r.ermse = 2.0;
    r.ermseLoss = 4.0;
    r.params.set_size(static_cast<long>(trg.spec.low.size()));
    for (long i = 0; i < r.params.size(); ++i) r.params(i) = 0.5;
    const Context val_ctx{};
    const tadah::mlip::StructureDB train_db{}, val_db{};
    const tadah::mlip::LoadTransformReport report{};
    std::ostringstream os;
    tadah::solvers::PotHeaderWriter::write_best_header(
        os, r, trg, ctx, val_ctx, train_db, val_db, /*train_elements=*/{},
        trg.spec.parameter_labels, report, /*cw=*/16, /*prec=*/6);
    return os.str();
}

/* The journal's OPTIMISER and SEARCH SPACE sections of `target`. */
std::string journal_optimizer(const std::string& target) {
    ScopedTextFile f(target);
    Context ctx = watom_ctx();
    NFPTargets trg(ctx, f.path.string());
    const fs::path log = fs::temp_directory_path() /
                         (unique_name("tadah_pot_header_space_log_") + ".log");
    if (NFPLog::instance().is_open()) NFPLog::instance().finish("closed");
    NFPLog::instance().reset_for_test();
    NFPLog::instance().open(log.string(), "test", "test_cwd", 0);
    NFPLog::instance().write_optimizer_section(trg.spec,
                                               trg.spec.parameter_labels);
    NFPLog::instance().finish("TEST");
    NFPLog::instance().reset_for_test();
    const std::string text = read_text(log);
    std::error_code ec;
    fs::remove(log, ec);
    return text;
}

const std::string kGrid =
    "OPTIM WATOM (1) 0.1 5.0\n"
    "OPTIM WATOM (2) 0.2 4.0 LOG\n"
    "OPTIMIZER\nLIB TADAH\nALGO GRID\nPARAM GRID_POINTS 11\nENDOPTIMIZER\n"
    "PC_ERMSE 0 1\n";

}  // namespace

TEST_CASE("best_pot.tadah header: the search space in real bounds",
          "[solvers][pot_header]")
{
    const std::string header = best_header(kGrid);
    INFO(header);
    CHECK_THAT(header, Contains("WATOM[1]      [1.000e-01, 5.000e+00]"));
    CHECK_THAT(header, Contains("WATOM[2]      [2.000e-01, 4.000e+00]"));
    CHECK(header.find("[0.000e+00, 1.000e+00]") == std::string::npos);
}

TEST_CASE("best_pot.tadah header and journal: a numeric PARAM value as "
          "written", "[solvers][pot_header]")
{
    const std::string header = best_header(kGrid);
    INFO(header);
    CHECK_THAT(header, Contains("Params: GRID_POINTS=11\n"));
    CHECK(header.find("1.1000e+01") == std::string::npos);

    const std::string anneal = best_header(
        "OPTIM WATOM (1) 0.1 5.0\n"
        "OPTIMIZER\nLIB TADAH\nALGO ANNEAL\nMAXEVAL 10\n"
        "PARAM STEP_FRAC 0.15\nPARAM T0_PROBES 12\nENDOPTIMIZER\n"
        "PC_ERMSE 0 1\n");
    INFO(anneal);
    CHECK_THAT(anneal, Contains("STEP_FRAC=0.15"));
    CHECK_THAT(anneal, Contains("T0_PROBES=12"));

    const std::string journal = journal_optimizer(kGrid);
    INFO(journal);
    CHECK_THAT(journal, Contains("GRID_POINTS         : 11\n"));
    CHECK(journal.find("1.1000e+01") == std::string::npos);
}

/* Pins: the banner of best_pot.tadah names the evaluation and the
 * improvement it is ("#  Evaluation 7, improvement 4  |  Loss:
 * 1.2500e+00"), and the header of a BDUMP archive does too ("# Tadah HPO --
 * improvement 4 (eval 7)  |  loss="): the improvement is the best's
 * number among the run's bests, the evaluation its number among the run's
 * evaluations (the ITERATION of stage2_loss.tadah and stage2_params.tadah).
 * Before the fix: "#  Best iter 4  (eval 7)" and "# Tadah HPO -- best iter
 * 4  (eval 7)", which mixed the two numberings without saying what each
 * counts. */
TEST_CASE("best_pot.tadah header: the banner and the archive header name "
          "the evaluation and the improvement", "[solvers][pot_header]")
{
    ScopedTextFile f(kGrid);
    Context ctx = watom_ctx();
    NFPTargets trg(ctx, f.path.string());
    tadah::solvers::EvalResult<ParamVec> r;
    r.iter = 7;
    r.best_iter = 4;
    r.loss = 1.25;
    r.params.set_size(static_cast<long>(trg.spec.low.size()));
    for (long i = 0; i < r.params.size(); ++i) r.params(i) = 0.5;
    const Context val_ctx{};
    const tadah::mlip::StructureDB train_db{}, val_db{};
    const tadah::mlip::LoadTransformReport report{};
    std::ostringstream os;
    tadah::solvers::PotHeaderWriter::write_best_header(
        os, r, trg, ctx, val_ctx, train_db, val_db, /*train_elements=*/{},
        trg.spec.parameter_labels, report, /*cw=*/16, /*prec=*/6);
    const std::string header = os.str();
    INFO(header);
    /* It said "#  Tadah HPO -- Best potential", the command retired. */
    CHECK_THAT(header, Contains("\n#  Nested fit -- the potential of the best "
                                "evaluation\n"));
    CHECK_THAT(header,
               Contains("\n#  Evaluation 7, improvement 4  |  Loss: "
                        "1.2500e+00\n"));
    CHECK_THAT(header, !Contains("Best iter"));
    std::ostringstream archive;
    tadah::solvers::PotHeaderWriter::write_best_archive_header(archive, r, trg,
                                                           /*cw=*/16,
                                                           /*prec=*/6);
    INFO(archive.str());
    CHECK_THAT(archive.str(),
               Contains("# Nested fit -- improvement 4 (evaluation 7)  |  "
                        "loss="));
    CHECK_THAT(archive.str(), !Contains("best iter"));
}

namespace {

/* The journal's FILES, SOLVER and BOUNDS sections of `target`. */
std::string journal_sections(const std::string& target) {
    ScopedTextFile f(target);
    Context ctx = watom_ctx();
    NFPTargets trg(ctx, f.path.string());
    const fs::path log = fs::temp_directory_path() /
                         (unique_name("tadah_pot_header_solver_log_") + ".log");
    if (NFPLog::instance().is_open()) NFPLog::instance().finish("closed");
    NFPLog::instance().reset_for_test();
    NFPLog::instance().open(log.string(), "test", "test_cwd", 0);
    NFPLog::instance().write_files_section("nested.train", "", trg);
    NFPLog::instance().write_optimizer_section(trg.spec,
                                               trg.spec.parameter_labels);
    NFPLog::instance().finish("TEST");
    NFPLog::instance().reset_for_test();
    const std::string text = read_text(log);
    std::error_code ec;
    fs::remove(log, ec);
    return text;
}

const std::string kTwoWatoms =
    "OPTIM WATOM (1) 0.1 5.0\nOPTIM WATOM (2) 0.2 4.0\nPC_ERMSE 0 1\n";

}  // namespace

/* Pins: the journal and the header of the potential of a SOLVER block, the
 * form of a stage of tadah train, name the lines of the block and the
 * terms of tadah train: the journal's FILES section names the
 * configuration, and its section of the solver is "SOLVER", with the
 * number of fitted values, GRADIENT, N_STARTS, BUDGET_PER_START, EXPLORE,
 * the refinement, the SEED and the INIT points of the solver, SCALE,
 * LOG_ABOVE and the inner algorithm, followed by the section BOUNDS; the
 * header's section is "SOLVER" too, with its fitted values, inner
 * algorithm and "Bounds:". No line names GRAD_STRATEGY, MULTISTART,
 * PRESTAGE, OPTIM_SCALE, LOG_HP or a search space.
 * Before the wording of tadah train: "Target file", "OPTIMISER",
 * "Strategy : MULTISTART", "Dimensions : 2 parameters being optimised",
 * "GRAD_STRATEGY", "MULTISTART : N_STARTS=2", "PRESTAGE EXPLORE",
 * "PRESTAGE REFINE", "(the STRATEGY-level SEED)", "OPTIM_SCALE NONE --
 * optimisers iterate in raw OPTIM units", "LOG_HP 100" and "Inner
 * optimiser". */
TEST_CASE("journal and header: the sections of a SOLVER block name its "
          "lines", "[solvers][pot_header][journal]")
{
    const auto none_of = [](const std::string& text) {
        for (const char* old : {"OPTIM", "GRAD_STRATEGY", "MULTISTART",
                                "PRESTAGE", "LOG_HP", "optimiser",
                                "Target file", "SEARCH SPACE",
                                "search space"})
            CHECK(text.find(old) == std::string::npos);
    };
    {
        const std::string j = journal_sections(
            kTwoWatoms + "SOLVER\nLIB NLOPT\nALGO LD_MMA\nGRADIENT NUMERICAL\n"
                         "N_STARTS 2\nBUDGET_PER_START 5\nINIT\nMETHOD LHS 2\n"
                         "SEED 3\nENDINIT\nSCALE NONE\nLOG_ABOVE 100\n"
                         "ENDSOLVER\n");
        INFO(j);
        CHECK_THAT(j, Contains("\n  Configuration         : nested.train\n"));
        CHECK_THAT(j, Contains("-- SOLVER "));
        CHECK_THAT(j, Contains("-- BOUNDS "));
        CHECK_THAT(j, Contains("\n  Fitted values         : 2\n"));
        CHECK_THAT(j, Contains("\n  GRADIENT              : NUMERICAL\n"));
        CHECK_THAT(j, Contains("(none set here -- each start of N_STARTS "
                               "runs with BUDGET_PER_START 5)"));
        CHECK_THAT(j, Contains("\n  Starts, exploration, restart and noise:\n"
                               "    N_STARTS          : 2\n"));
        CHECK_THAT(j, Contains("Scaling               : SCALE NONE -- the "
                               "solver iterates in the units of the bounds "
                               "(ln for LOG dims, asinh(x/c) for ASINH "
                               "dims)\n"));
        CHECK_THAT(j, Contains("Scale policy          : LOG_ABOVE 100 (0 "
                               "dim(s) auto-LOG)"));
        CHECK(j.find("\n  Strategy ") == std::string::npos);
        none_of(j);
    }
    {
        const std::string j = journal_sections(
            kTwoWatoms + "SOLVER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 20\n"
                         "STEP 0.1\nTOPK 2\nEXPLORE\nLIB NLOPT\nALGO LD_MMA\n"
                         "MAXEVAL 5\nENDEXPLORE\nENDSOLVER\n");
        INFO(j);
        CHECK_THAT(j, Contains("STEP 0.1 (fraction of the transformed width "
                               "between the bounds of each value)"));
        CHECK_THAT(j, Contains("\n    EXPLORE           : NLOPT:LD_MMA  "
                               "MAXEVAL=5  TOPK=2\n"
                               "    REFINEMENT        : NLOPT:LN_SBPLX  "
                               "MAXEVAL=20\n"
                               "    EXPLORE GRADIENT: NUMERICAL (default: "
                               "finite differences)\n"));
        CHECK_THAT(j, Contains("\n    EXPLORE init strategy:\n"
                               "      (the INIT points of the solver, "
                               "shared)\n"));
        CHECK_THAT(j, Contains("Scaling               : SCALE AUTO -- every "
                               "fitted value is mapped to [0,1] between its "
                               "bounds (the solver iterates on u_i = "));
        CHECK_THAT(j, Contains("\n  Solver units          : STEP, XTOL_ABS "
                               "and PARAM fd_step are fractions of the width "
                               "between the bounds\n"));
        none_of(j);
    }
    {
        /* The FILES line of a target file, the retired path, names the
         * file of its stage. */
        const std::string j = journal_sections(kGrid);
        INFO(j);
        CHECK_THAT(j, Contains("\n  Stage file            : nested.train\n"));
    }
    {
        const std::string solver =
            kTwoWatoms + "SOLVER\nLIB NLOPT\nALGO G_MLSL_LDS\nMAXEVAL 20\n"
                         "INNER\nLIB NLOPT\nALGO LN_BOBYQA\nENDINNER\n"
                         "ENDSOLVER\n";
        const std::string j = journal_sections(solver);
        INFO(j);
        CHECK_THAT(j, Contains("\n  Inner algorithm       : NLOPT / "
                               "LN_BOBYQA\n"));
        /* The step of an MLSL goes to its local search (it said "passed to
         * the optimiser of the INNER block -- passed to the local optimiser
         * ... 0.25 of the width of each search parameter"). */
        CHECK_THAT(j, Contains("Step consumption      : passed to the "
                               "algorithm of the INNER block -- passed to the "
                               "local algorithm of the INNER block;"));
        CHECK_THAT(j, Contains("takes 0.25 of the width between the bounds of "
                               "each fitted value\n"));
        CHECK_THAT(j, Contains("\n  Starts, exploration, restart and noise:\n"
                               "    (one run of the solver)\n"));
        none_of(j);
        const std::string bobyqa = journal_sections(
            kTwoWatoms + "SOLVER\nLIB NLOPT\nALGO LN_BOBYQA\nMAXEVAL 20\n"
                         "ENDSOLVER\n");
        INFO(bobyqa);
        CHECK_THAT(bobyqa, Contains("so that the first trust-region radius is "
                                    "STEP in each fitted value, and that scale "
                                    "holds for the whole run of the solver; "
                                    "without STEP "
                                    "each fitted value takes 0.25 of the width "
                                    "between its bounds"));
        none_of(bobyqa);
        const std::string header = best_header(solver);
        INFO(header);
        CHECK_THAT(header, Contains("SOLVER"));
        CHECK_THAT(header, Contains("Fitted values"));
        CHECK_THAT(header, Contains("Inner algorithm"));
        CHECK_THAT(header, Contains("Bounds:"));
        CHECK(header.find("Search space") == std::string::npos);
        CHECK(header.find("OPTIMISER") == std::string::npos);
        CHECK(header.find("optimiser") == std::string::npos);
        CHECK(header.find("Tadah HPO") == std::string::npos);
    }
}
