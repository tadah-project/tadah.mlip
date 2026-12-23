// SPDX-License-Identifier: LGPL-2.1-or-later
#include "catch2/catch.hpp"
#include "scratch_tmpdir.h"

#include <tadah/core/context.h>
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/nfp_targets.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

/* NOISE_CALIBRATION gate -- run_nfp() repeats the seed point N times
 * before the optimiser starts when the knob asks for at least two
 * evaluations (one evaluation has no spread to measure). The predicate
 * lives in should_run_noise_calibration() so the gating is unit-testable
 * without invoking the full optimiser. */

namespace {

struct ScopedTempFile {
    std::filesystem::path path;
    explicit ScopedTempFile(const std::string& body)
    : path(solvers_test::unique_temp_path("tadah_noise_cal_", ".in"))
    {
        std::ofstream os(path);
        REQUIRE(os.good());
        os << body;
    }
    ~ScopedTempFile() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

}  // namespace

TEST_CASE("NOISE_CALIBRATION gate runs for N >= 2 only",
          "[noise]")
{
    using tadah::solvers::should_run_noise_calibration;

    SECTION("N >= 2 -> run") {
        CHECK(should_run_noise_calibration(/*noise_n=*/2));
        CHECK(should_run_noise_calibration(/*noise_n=*/10));
        CHECK(should_run_noise_calibration(/*noise_n=*/100));
    }
    SECTION("N < 2 -> skip") {
        CHECK_FALSE(should_run_noise_calibration(/*noise_n=*/0));
        CHECK_FALSE(should_run_noise_calibration(/*noise_n=*/1));
    }
}

TEST_CASE("NFPTargets parses NOISE.CALIBRATION value into spec",
          "[noise]")
{
    /* Sanity check: the parser populates spec.noise.calibration_n so the
     * gate has a value to inspect at run_nfp() time. */
    ScopedTempFile cfg(R"(OPTIMIZER
NOISE
  CALIBRATION 5
ENDNOISE
STRATEGY
  TYPE PLAIN
  LIB NLOPT
  ALGO LN_BOBYQA
ENDSTRATEGY
ENDOPTIMIZER
)");
    tadah::core::Context ctx;
    tadah::solvers::NFPTargets trg(ctx, cfg.path.string());
    CHECK(trg.spec.noise.calibration_n == 5u);
    using tadah::solvers::should_run_noise_calibration;
    CHECK(should_run_noise_calibration(trg.spec.noise.calibration_n));
}

TEST_CASE("NFPTargets default NOISE.CALIBRATION is below the gate",
          "[noise]")
{
    ScopedTempFile cfg(R"(OPTIMIZER
STRATEGY
  TYPE PLAIN
  LIB NLOPT
  ALGO LN_BOBYQA
ENDSTRATEGY
ENDOPTIMIZER
)");
    tadah::core::Context ctx;
    tadah::solvers::NFPTargets trg(ctx, cfg.path.string());
    /* Default should not trigger calibration. */
    using tadah::solvers::should_run_noise_calibration;
    CHECK_FALSE(should_run_noise_calibration(trg.spec.noise.calibration_n));
}

/* Pins: the NOISE CALIBRATION section of the journal, for losses whose
 * relative spread is above 1% (1.0, 1.1, 0.9), ends with a note that
 * states what a noise floor does and what lowers it, without addressing
 * the reader, in the terms of the solver: "Note: large noise floor
 * (>1%). A local algorithm does not reach an FTOL_REL tighter than the
 * suggested value; averaging several LAMMPS runs, or sampling the MD
 * longer, lowers the noise floor." (the note wraps after "reach" and
 * "several").
 * Before the fix: the note ended "...will not be reachable; consider
 * averaging multiple LAMMPS runs or tightening MD sampling.", an
 * instruction: both checks fail; then "A local search does not reach
 * an", a search for a run of the solver: the first fails. */
TEST_CASE("NOISE CALIBRATION: the note of a large noise floor states what "
          "lowers it", "[solvers][noise][journal]")
{
    namespace fs = std::filesystem;
    const fs::path log = solvers_test::unique_temp_path("tadah_noise_note_", ".log");
    tadah::solvers::NFPLog::instance().reset_for_test();
    tadah::solvers::NFPLog::instance().open(log.string(), "test", "/", 0);
    tadah::solvers::NFPLog::instance().write_noise_calibration_section(
        {1.0, 1.1, 0.9}, 2e-1);
    tadah::solvers::NFPLog::instance().finish("test-end");
    tadah::solvers::NFPLog::instance().reset_for_test();
    std::ifstream is(log);
    std::ostringstream oss;
    oss << is.rdbuf();
    std::error_code ec;
    fs::remove(log, ec);
    const std::string journal = oss.str();
    INFO(journal);
    CHECK(journal.find(
              "  Note: large noise floor (>1%). A local algorithm does not "
              "reach\n"
              "        an FTOL_REL tighter than the suggested value; averaging "
              "several\n"
              "        LAMMPS runs, or sampling the MD longer, lowers the noise floor.\n") !=
          std::string::npos);
    CHECK(journal.find("consider") == std::string::npos);
}
