// SPDX-License-Identifier: LGPL-2.1-or-later
/* train.log BOUNDS section (SEARCH SPACE before the wording of tadah
 * train) under the SearchSpace: policy lines,
 * width ratio, per-dim rows with scale/origin/real and internal bounds. */
#include "catch2/catch.hpp"
#include "scratch_tmpdir.h"
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/optimizer_spec.h>
#include <tadah/solvers/search_space.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

using namespace tadah::solvers;

namespace {

std::string slurp(const std::filesystem::path& p)
{
    std::ifstream f(p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

struct JournalCapture {
    std::filesystem::path path =
        solvers_test::unique_temp_path("tadah_ss_journal_", ".log");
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

OptimizerSpec bound_spec(bool normalise)
{
    DimSpec a; a.key = "RCUT2B";  a.label = "RCUT2B";     a.lo = 4.0;  a.hi = 6.0;
    DimSpec b; b.key = "SGRID2B"; b.label = "SGRID2B[1]"; b.lo = 0.05; b.hi = 5.0;
    DimSpec c; c.key = "FIXWEIGHT"; c.label = "FIXWEIGHT[4]"; c.lo = -26.5; c.hi = 26.5;
    c.tf.kind = ScaleKind::Asinh; c.tf.c = 1.0;
    ScalePolicy pol; pol.normalise = normalise; pol.log_ratio = 100.0;
    OptimizerSpec sp;
    sp.lib = "NLOPT"; sp.algo = "LN_SBPLX";
    sp.stop.maxeval = 60;
    sp.log_threshold = 100.0;
    sp.bind_space(std::make_shared<const SearchSpace>(SearchSpace::build({a, b, c}, pol)));
    sp.optim_init = {{5.6, 0.1, 0.0}};
    return sp;
}

}  // namespace

TEST_CASE("SEARCH SPACE section prints policy, width ratio and per-dim rows",
          "[solvers][nfplog][search_space]")
{
    SECTION("OPTIM_SCALE NONE") {
        JournalCapture j;
        auto sp = bound_spec(false);
        NFPLog::instance().write_optimizer_section(sp, sp.parameter_labels);
        const std::string t = j.text();
        CHECK(t.find("-- BOUNDS") != std::string::npos);
        CHECK(t.find("SEARCH SPACE") == std::string::npos);
        CHECK(t.find("OPTIM_SCALE NONE") != std::string::npos);
        CHECK(t.find("LOG_HP 100 (1 dim(s) auto-LOG)") != std::string::npos);
        CHECK(t.find("1 ASINH") != std::string::npos);
        CHECK(t.find("Real width ratio") != std::string::npos);
        CHECK(t.find("RCUT2B") != std::string::npos);
        CHECK(t.find("LOG (auto)") != std::string::npos);
        CHECK(t.find("ASINH c=1") != std::string::npos);
        CHECK(t.find("OPTIM") != std::string::npos);           /* origin column */
        CHECK(t.find("Space version         : 1") != std::string::npos);
    }
    SECTION("OPTIM_SCALE AUTO") {
        JournalCapture j;
        auto sp = bound_spec(true);
        NFPLog::instance().write_optimizer_section(sp, sp.parameter_labels);
        const std::string t = j.text();
        CHECK(t.find("OPTIM_SCALE AUTO") != std::string::npos);
        CHECK(t.find("every fitted value is mapped to [0,1] between its "
                     "bounds") != std::string::npos);
        CHECK(t.find("-> 1.0 for every dim after scaling") != std::string::npos);
        /* internal bounds are [0, 1] */
        CHECK(t.find("[0.000e+00, 1.000e+00]") != std::string::npos);
    }
}

TEST_CASE("SEARCH SPACE legacy layout for a spec without a bound space",
          "[solvers][nfplog][search_space]")
{
    JournalCapture j;
    OptimizerSpec sp;
    sp.lib = "NLOPT"; sp.algo = "LN_BOBYQA";
    sp.low = {0.0, 0.0}; sp.high = {1.0, 2.0};
    sp.log_scaled = {false, true};
    NFPLog::instance().write_optimizer_section(sp, {"A", "B"});
    const std::string t = j.text();
    CHECK(t.find("(bounds in the internal space of the solver)") != std::string::npos);
    CHECK(t.find("(log-scale -- bounds are ln(value))") != std::string::npos);
}
