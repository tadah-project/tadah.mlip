// SPDX-License-Identifier: LGPL-2.1-or-later
/* scale_validation -- registry-driven STEP policy, start-point checks and
 * the search-space width audit, on hand-built OptimizerSpecs (no host). */
#include "catch2/catch.hpp"
#include "scratch_tmpdir.h"
#include <tadah/solvers/scale_validation.h>
#include <tadah/solvers/optimizer_spec.h>
#include <tadah/solvers/nfp_log.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

using namespace tadah::solvers;

namespace {

OptimizerSpec make_spec(const std::string& lib, const std::string& algo,
                        std::vector<double> low = {0.0, 0.0},
                        std::vector<double> high = {1.0, 1.0})
{
    OptimizerSpec sp;
    sp.lib = lib;
    sp.algo = algo;
    sp.low = std::move(low);
    sp.high = std::move(high);
    sp.is_int.assign(sp.low.size(), false);
    sp.log_scaled.assign(sp.low.size(), false);
    std::vector<double> mid(sp.low.size());
    for (std::size_t i = 0; i < mid.size(); ++i)
        mid[i] = 0.5 * (sp.low[i] + sp.high[i]);
    sp.optim_init = {mid};
    return sp;
}

std::filesystem::path scratch_log_path()
{
    return solvers_test::unique_temp_path("tadah_scale_validation_", ".log");
}

std::string slurp(const std::filesystem::path& p)
{
    std::ifstream f(p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

std::size_t count_of(const std::string& text, const std::string& what)
{
    std::size_t n = 0;
    for (auto p = text.find(what); p != std::string::npos;
         p = text.find(what, p + what.size()))
        ++n;
    return n;
}

/* NFPLog is a process-wide singleton whose open() cannot re-open an
 * already-open journal (the ofstream keeps the old file), so the fixture
 * closes any journal a previous test left behind, opens its own, and
 * closes it again on exit (finish() writes the trailer and closes). */
struct JournalCapture {
    std::filesystem::path path = scratch_log_path();
    JournalCapture()
    {
        auto& log = NFPLog::instance();
        if (log.is_open()) log.finish("reopen-for-test");
        log.reset_for_test();
        log.open(path.string(), "test", "test_cwd", 0);
        REQUIRE(log.is_open());
    }
    std::string text() const { return slurp(path); }
    ~JournalCapture()
    {
        NFPLog::instance().finish("test-end");
        NFPLog::instance().reset_for_test();
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

}  // namespace

TEST_CASE("scale_validation: STEP is rejected on every non-consuming backend",
          "[solvers][scale][step]")
{
    struct Row { const char* lib; const char* algo; const char* hint; };
    const std::vector<Row> rows = {
        {"DLIB",  "GFS",        "trust region"},
        {"TADAH", "RANDOM",     "has no initial step"},
        {"TADAH", "GRID",       "GRID_POINTS"},
        {"NLOPT", "GN_CRS2_LM", "never reads an initial step"},
        {"NLOPT", "LD_SLSQP",   "never reads an initial step"},
        {"TADAH", "ANNEAL",     "STEP_FRAC"},
        {"TADAH", "ANNEAL_PT",  "STEP_FRAC"},
        {"ASA",   "ASA",        "parameter temperature"},
        {"DLIB",  "BFGS",       "fd_step"},
    };
    for (const auto& r : rows) {
        INFO(r.lib << ":" << r.algo);
        auto sp = make_spec(r.lib, r.algo);
        sp.step = 0.1;
        REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER", false),
                            Catch::Contains("does not use STEP") &&
                            Catch::Contains(r.hint));
    }
}

TEST_CASE("scale_validation: STEP override alone is rejected on non-consumers",
          "[solvers][scale][step]")
{
    auto sp = make_spec("DLIB", "GFS");
    sp.step_overrides.push_back({"RCUT2B", {}, 0.1});
    REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER", false),
                        Catch::Contains("does not use STEP"));
}

TEST_CASE("scale_validation: STEP accepted on NLopt consumers",
          "[solvers][scale][step]")
{
    /* One algorithm of each consumption mode; LN_PRAXIS stands for the
     * MinCollapsed ones in place of LN_NEWUOA_BOUND, which is refused.
     * Before the fix: passes as well (a pin; LN_NEWUOA_BOUND passed too). */
    for (const char* algo : {"LN_SBPLX", "LN_NELDERMEAD", "LN_BOBYQA",
                             "LN_COBYLA", "LN_PRAXIS", "LD_MMA"}) {
        INFO(algo);
        auto sp = make_spec("NLOPT", algo);
        sp.step = 0.1;
        sp.step_overrides.push_back({"RCUT2B", {1}, 0.05});
        REQUIRE_NOTHROW(validate_optimizer_scaling(sp, "OUTER"));
    }
}

TEST_CASE("scale_validation: STEP value must be > 0 and finite",
          "[solvers][scale][step]")
{
    auto sp = make_spec("NLOPT", "LN_SBPLX");
    for (double v : {0.0, -0.1, std::numeric_limits<double>::infinity(),
                     std::numeric_limits<double>::quiet_NaN()}) {
        sp.step = v;
        REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER", false),
                            Catch::Contains("STEP must be > 0 and finite"));
    }
    sp.step = 0.1;
    sp.step_overrides.push_back({"RCUT2B", {}, 0.0});
    REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER", false),
                        Catch::Contains("STEP RCUT2B must be > 0 and finite"));
}

/* Pins: the STEP of an MLSL block with an INNER STEP is journalled once per
 * run, though the check runs at parse time, at startup and when each phase
 * starts, as "... STEP 0.1 replaces the STEP 0.05 of its INNER block (NLopt
 * passes the initial step of NLOPT:G_MLSL_LDS to the local search
 * NLOPT:LN_BOBYQA), so the INNER STEP has no effect"; with STEP <KEY> lines
 * only in the INNER block, "... replaces the STEP <KEY> lines of its INNER
 * block (...), so they have no effect".
 * Before the fix: "... STEP 0.1 overrides the INNER NLOPT:LN_BOBYQA STEP
 * 0.05 (NLopt forwards the outer initial step to the local optimiser);
 * keep one of them" (an instruction), "... STEP overrides (...)" for the
 * override lines, and one copy per check (twice here). */
TEST_CASE("scale_validation: OUTER STEP overriding an INNER STEP is journaled",
          "[solvers][scale][step][journal]")
{
    JournalCapture j;
    auto sp = make_spec("NLOPT", "G_MLSL_LDS");
    sp.step = 0.1;
    sp.inner = std::make_unique<OptimizerSpec>(make_spec("NLOPT", "LN_BOBYQA"));
    sp.inner->step = 0.05;
    REQUIRE_NOTHROW(validate_optimizer_scaling(sp, "OUTER"));
    REQUIRE_NOTHROW(validate_optimizer_scaling(sp, "run"));
    const std::string t = j.text();
    CHECK(t.find("WARNING") != std::string::npos);
    CHECK(count_of(t, "the STRATEGY-level optimiser: NLOPT:G_MLSL_LDS: STEP "
                      "0.1 replaces the STEP 0.05 of its INNER block (NLopt "
                      "passes the initial step of NLOPT:G_MLSL_LDS to the "
                      "local search NLOPT:LN_BOBYQA), so the INNER STEP has "
                      "no effect") == 1u);
    CHECK(count_of(t, "replaces the STEP") == 1u);

    JournalCapture j2;
    auto ov = make_spec("NLOPT", "GN_MLSL");
    ov.step = 0.2;
    ov.inner = std::make_unique<OptimizerSpec>(make_spec("NLOPT", "LN_SBPLX"));
    ov.inner->step_overrides.push_back({"RCUT2B", {}, 0.1});
    REQUIRE_NOTHROW(validate_optimizer_scaling(ov, "OUTER"));
    CHECK(count_of(j2.text(), "STEP 0.2 replaces the STEP <KEY> lines of its "
                              "INNER block (NLopt passes the initial step of "
                              "NLOPT:GN_MLSL to the local search "
                              "NLOPT:LN_SBPLX), so they have no effect") == 1u);
}

TEST_CASE("scale_validation: no registered backend warns that it ignores the "
          "bounds", "[solvers][scale][bounds][journal]")
{
    /* NLOPT:LN_NEWUOA, which ignores the bounds, is refused, so the check
     * throws its refusal and warns nothing; no registered backend ignores
     * the bounds, and none warns. */
    JournalCapture j;
    auto sp = make_spec("NLOPT", "LN_NEWUOA");
    REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER"),
                        Catch::StartsWith("NLOPT:LN_NEWUOA is refused: "));
    for (const auto& [lib, algo] :
         std::vector<std::pair<std::string, std::string>>{
             {"DLIB", "BFGS"}, {"NLOPT", "LD_MMA"}})
        for (const char* where : {"OUTER", "run"})
            REQUIRE_NOTHROW(validate_optimizer_scaling(make_spec(lib, algo),
                                                       where));
    CHECK(count_of(j.text(), "ignores the bounds") == 0u);
}

TEST_CASE("scale_validation: start points must lie inside the OPTIM box",
          "[solvers][scale][seed]")
{
    auto sp = make_spec("NLOPT", "LN_BOBYQA", {0.0, 1.0}, {1.0, 2.0});
    sp.parameter_labels = {"RCUT2B", "SGRIDMB[1]"};

    SECTION("inside") {
        sp.optim_init = {{0.5, 1.5}, {0.0, 2.0}};   /* bounds inclusive */
        REQUIRE_NOTHROW(validate_optimizer_scaling(sp, "OUTER"));
    }
    SECTION("outside names the dimension and the real bounds") {
        sp.optim_init = {{0.5, 2.5}};
        REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER"),
                            Catch::Contains("SGRIDMB[1]") &&
                            Catch::Contains("outside its bounds") &&
                            Catch::Contains("[1, 2]"));
    }
    SECTION("size mismatch") {
        sp.optim_init = {{0.5}};
        REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER"),
                            Catch::Contains("expected 2"));
    }
    SECTION("non-finite") {
        sp.optim_init = {{0.5, std::numeric_limits<double>::quiet_NaN()}};
        REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER"),
                            Catch::Contains("is not a finite number"));
    }
    SECTION("run path skips seed checks") {
        sp.optim_init = {{0.5, 2.5}};
        REQUIRE_NOTHROW(validate_optimizer_scaling(sp, "run", false));
    }
}

/* Pins: a starting point outside its bounds is named by where it comes
 * from: with an INIT block (its line set), "the starting point 1 of the
 * INIT block of the STRATEGY-level optimiser: SGRIDMB[1] = 2.5 lies outside
 * its bounds [1, 2]"; without one, the value of the configuration, "the
 * starting point 1 of the STRATEGY-level optimiser,
 * the value of the configuration (no INIT block sets the start):
 * SGRIDMB[1] = 2.5 lies outside its bounds [1, 2]". The same for a
 * value that is not finite.
 * Before the fix: both said "the starting point 1 of the INIT block of
 * ...", of a block a file without one does not have: the checks without
 * an INIT block fail. */
TEST_CASE("scale_validation: a start point outside its box names the INIT "
          "block only when there is one",
          "[solvers][scale][seed]")
{
    auto sp = make_spec("NLOPT", "LN_BOBYQA", {0.0, 1.0}, {1.0, 2.0});
    sp.parameter_labels = {"RCUT2B", "SGRIDMB[1]"};
    sp.optim_init = {{0.5, 2.5}};
    const std::string out =
        ": SGRIDMB[1] = 2.5 lies outside its bounds [1, 2]";
    sp.init_strategy_spec.line = 0;
    REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER"),
                        "the starting point 1 of the STRATEGY-level "
                        "optimiser, the value of the configuration (no INIT "
                        "block sets the start)" + out);
    sp.optim_init = {{0.5, std::numeric_limits<double>::infinity()}};
    REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER"),
                        Catch::StartsWith(
                            "the starting point 1 of the STRATEGY-level "
                            "optimiser, the value of the configuration (no "
                            "INIT block sets the start): SGRIDMB[1] = "));
    sp.optim_init = {{0.5, 2.5}};
    sp.init_strategy_spec.line = 7;
    REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER"),
                        "the starting point 1 of the INIT block of the "
                        "STRATEGY-level optimiser" + out);
}

TEST_CASE("scale_validation: log-scaled dims need positive seeds in real space",
          "[solvers][scale][seed][log]")
{
    /* One log-scaled dim with real box [0.1, 10]: internal bounds are ln. */
    auto sp = make_spec("NLOPT", "LN_BOBYQA", {std::log(0.1)}, {std::log(10.0)});
    sp.log_scaled = {true};
    sp.parameter_labels = {"SGRID2B"};

    sp.optim_init = {{1.0}};        /* ln(1) = 0 inside [ln 0.1, ln 10] */
    REQUIRE_NOTHROW(validate_optimizer_scaling(sp, "OUTER"));

    sp.optim_init = {{0.0}};
    REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER"),
                        Catch::Contains("is not > 0, and the dimension is "
                                        "log-scaled"));

    sp.optim_init = {{20.0}};       /* positive but outside the real box */
    REQUIRE_THROWS_WITH(validate_optimizer_scaling(sp, "OUTER"),
                        Catch::Contains("SGRID2B") &&
                        Catch::Contains("outside its bounds"));
}

TEST_CASE("scale_validation: the tree walk checks the PRESTAGE EXPLORE stage and its INNER",
          "[solvers][scale][step][prestage]")
{
    OptimizerSpec root = make_spec("NLOPT", "LN_BOBYQA");
    root.strategy_type = StrategyType::PRESTAGE;
    root.prestage = std::make_unique<OptimizerSpec>(make_spec("NLOPT", "GN_CRS2_LM"));
    REQUIRE_NOTHROW(run_scale_validation(root));

    root.prestage->step = 0.1;       /* GN_CRS2_LM never reads a step */
    REQUIRE_THROWS_WITH(run_scale_validation(root),
                        Catch::Contains("the PRESTAGE exploration (EXPLORE block): "
                                        "NLOPT:GN_CRS2_LM does not use "
                                        "STEP"));

    root.prestage = std::make_unique<OptimizerSpec>(make_spec("NLOPT", "GN_MLSL_LDS"));
    root.prestage->inner = std::make_unique<OptimizerSpec>(make_spec("NLOPT", "LD_SLSQP"));
    root.prestage->inner->step = 0.1;   /* LD_SLSQP never reads a step */
    REQUIRE_THROWS_WITH(run_scale_validation(root),
                        Catch::Contains("the local search of the INNER block "
                                        "of the EXPLORE block: "
                                        "NLOPT:LD_SLSQP does not use "
                                        "STEP"));

    root.prestage->inner = std::make_unique<OptimizerSpec>(make_spec("NLOPT", "LN_SBPLX"));
    root.prestage->inner->step = 0.1;   /* LN_SBPLX consumes it */
    REQUIRE_NOTHROW(run_scale_validation(root));
}

TEST_CASE("scale_validation: width audit journals ratio and pinned dims",
          "[solvers][scale][journal]")
{
    JournalCapture j;
    auto sp = make_spec("NLOPT", "LN_SBPLX", {0.0, 0.0, 1.0}, {1.0, 1e-3, 1.0 + 1e-15});
    sp.parameter_labels = {"CGRID2B[1]", "AMPGRIDMB[5]", "SEMBFUNC[13]"};
    audit_search_space_widths(sp);
    const std::string t = j.text();
    CHECK(t.find("max/min ratio") != std::string::npos);
    CHECK(t.find("CGRID2B[1]") != std::string::npos);    /* widest */
    CHECK(t.find("SEMBFUNC[13]") != std::string::npos);  /* narrowest + pinned */
    /* It said "-- below 1e-12 of its magnitude, i.e. effectively pinned;
     * drop the OPTIM line or widen the box" (an instruction). */
    CHECK(t.find("SEMBFUNC[13] has the width ") != std::string::npos);
    CHECK(t.find(" between its bounds, below 1e-12 of its magnitude, so the "
                 "solver cannot move it in double precision; without its "
                 "OPTIM line it keeps the value of the configuration") !=
          std::string::npos);
    CHECK(t.find("bounds: 3 fitted value(s); width min ") !=
          std::string::npos);
}

/* Pins: in a SOLVER block, whose stage fits a value by its FIT line, the
 * WARNING of a width the search cannot move names that line: "search
 * space: SEMBFUNC[13] has the width ... between its bounds, ...; without
 * its FIT line it keeps the value of the configuration".
 * Before the wording of tadah train: "has the OPTIM width ...; without its
 * OPTIM line it keeps the value of the training configuration". */
TEST_CASE("scale_validation: the width audit of a SOLVER block names the FIT "
          "line", "[solvers][scale][journal]")
{
    JournalCapture j;
    auto sp = make_spec("NLOPT", "LN_SBPLX", {0.0, 1.0}, {1.0, 1.0 + 1e-15});
    sp.parameter_labels = {"CGRID2B[1]", "SEMBFUNC[13]"};
    sp.solver_block = true;
    audit_search_space_widths(sp);
    const std::string t = j.text();
    CHECK(t.find(" between its bounds, below 1e-12 of its magnitude, so the "
                 "solver cannot move it in double precision; without its FIT "
                 "line it keeps the value of the configuration") !=
          std::string::npos);
    CHECK(t.find("OPTIM") == std::string::npos);
}
