// SPDX-License-Identifier: LGPL-2.1-or-later
/*
 * Every optimiser driver records why its search ended (NFPLog::set_status),
 * in one vocabulary: "<LIB>:<ALGO>: <reason>" with a fixed reason text
 * (MAXEVAL reached, MAXTIME exceeded, STOPVAL reached, FTOL_ABS reached,
 * tol_gradinf reached, T_MIN reached, FTOL plateau, all grid points
 * evaluated, no optimisable dimensions), and the journal's stop line gives the numbers.
 * The run's trailer ("Solver status") is that status; a normal end
 * with none is an internal error (run_driver.h).
 *
 * DLIB:GFS and the ANNEAL family had endings that set no status, and the
 * trailer then read COMPLETED: a spent MAXEVAL, the annealers' every stop
 * (STOPVAL and MAXTIME included).
 *
 * The drivers run here on stub hosts through their HostT-generic
 * implementations (run_anneal_impl, run_anneal_pt_impl, run_anneal_pa_impl,
 * run_dlib_global_impl). The status
 * tests of the annealers' other stops are next to their stop-line tests
 * (test_anneal.cpp, test_anneal_pt.cpp, test_anneal_pa.cpp); DLIB:BFGS,
 * TADAH:RANDOM and TADAH:GRID, which need an NFP_Host, are tested end to
 * end in test_nfp_termination.cpp.
 */

#include "catch2/catch.hpp"
#include "scratch_tmpdir.h"

#include <tadah/solvers/algorithms.h>
#include <tadah/solvers/algorithms_pa.h>
#include <tadah/solvers/algorithms_pt.h>
#include <tadah/solvers/dlib_adapter.h>
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/optimizer_spec.h>
#include <tadah/solvers/phase_specs.h>

#include <dlib/matrix.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using Vec = dlib::matrix<double, 0, 1>;

namespace {

namespace fs = std::filesystem;
using tadah::solvers::NFPLog;
using tadah::solvers::OptimizerSpec;

struct NoRunner {};   // GradientProvider's Runner is only a type tag

/* An open journal; status() is the status the driver recorded. */
struct LoggedRun {
    fs::path path;
    LoggedRun() : path(solvers_test::unique_temp_path("end_status_", ".log"))
    {
        NFPLog::instance().reset_for_test();
        NFPLog::instance().open(path.string(), "test", "/", 0);
    }
    ~LoggedRun() {
        NFPLog::instance().finish("test-end");
        NFPLog::instance().reset_for_test();
        std::error_code ec;
        fs::remove(path, ec);
    }
    std::string status() const { return NFPLog::instance().status(); }
    std::string read() const {
        std::ifstream is(path);
        std::ostringstream oss;
        oss << is.rdbuf();
        return oss.str();
    }
};

OptimizerSpec make_spec(const std::string& lib, const std::string& algo,
                        std::vector<double> low, std::vector<double> high,
                        std::vector<double> start)
{
    OptimizerSpec sp;
    sp.lib  = lib;
    sp.algo = algo;
    sp.low  = std::move(low);
    sp.high = std::move(high);
    sp.is_int.assign(sp.low.size(), false);
    sp.log_scaled.assign(sp.low.size(), false);
    sp.analyse_logscale();
    sp.optim_init = {std::move(start)};
    return sp;
}

/* Thread-safe counting stub over `f`; `sleep` before each evaluation. */
struct StubHost {
    std::function<double(const Vec&)> f;
    std::chrono::milliseconds sleep{0};
    mutable std::mutex m;
    mutable std::size_t calls = 0;
    double operator()(const Vec& x) const {
        if (sleep.count() > 0) std::this_thread::sleep_for(sleep);
        {
            std::lock_guard<std::mutex> lk(m);
            ++calls;
        }
        return f(x);
    }
    std::size_t n() const {
        std::lock_guard<std::mutex> lk(m);
        return calls;
    }
};

/* 1 + sum_i (x_i - 0.1 (i+1))^2: a smooth bowl, minimum 1 at (0.1, 0.2, ...). */
double bowl(const Vec& x)
{
    double s = 0.0;
    for (long i = 0; i < x.size(); ++i) {
        const double d = x(i) - 0.1 * static_cast<double>(i + 1);
        s += d * d;
    }
    return 1.0 + s;
}

}  // namespace

/* ======================================================================
 * TADAH:ANNEAL
 * ==================================================================== */

/* Pins: a MAXTIME that passes during a rung ends the search with the stop
 * line "ANNEAL stopped: MAXTIME exceeded" and the status
 * "TADAH:ANNEAL: MAXTIME exceeded", after fewer evaluations than MAXEVAL.
 * Before the fix: the stop line, and no status (the trailer said
 * COMPLETED). */
TEST_CASE("End status: TADAH:ANNEAL records a MAXTIME stop",
          "[solvers][stop_status][anneal]")
{
    auto sp = make_spec("TADAH", "ANNEAL", {-1.0}, {1.0}, {0.5});
    sp.seed = 3;
    sp.stop.maxeval = 1000;
    sp.stop.maxtime = 0.05;
    sp.param["T_INIT"] = 1.0;          // no T0 probes
    sp.param["CHAIN_LENGTH"] = 100.0;  // MAXTIME passes inside the first rung

    LoggedRun lr;
    StubHost host{bowl, std::chrono::milliseconds(20)};
    tadah::solvers::run_anneal_impl<Vec>(sp, host);
    CHECK(host.n() < 1000u);
    CHECK(lr.read().find("ANNEAL stopped: MAXTIME exceeded") !=
          std::string::npos);
    CHECK(lr.status() == "TADAH:ANNEAL: MAXTIME exceeded");
}

/* The rung loop of serial ANNEAL tested MAXTIME after each rung and again
 * in its loop condition. A deadline that passed between the two left the
 * loop with no stop reason: "ANNEAL stopped: loop completed normally" and
 * no status. The scripted clock passes the deadline right after the
 * post-rung check of the first rung (the seed and one rung of
 * CHAIN_LENGTH 3 evaluated, then one more clock reading).
 * Pins: the search ends after those 4 evaluations, on MAXTIME: the stop
 * line "ANNEAL stopped: MAXTIME exceeded" and the status
 * "TADAH:ANNEAL: MAXTIME exceeded"; no "loop completed normally".
 * Before the fix: the same 4 evaluations, "ANNEAL stopped: loop completed
 * normally" and no status. */
TEST_CASE("End status: TADAH:ANNEAL records a MAXTIME that passes between "
          "two of its checks", "[solvers][stop_status][anneal]")
{
    constexpr std::size_t kChain = 3;
    auto sp = make_spec("TADAH", "ANNEAL", {-1.0}, {1.0}, {0.5});
    sp.seed = 3;
    sp.stop.maxeval = 1000;
    sp.stop.maxtime = 10.0;
    sp.param["T_INIT"] = 1.0;
    sp.param["CHAIN_LENGTH"] = static_cast<double>(kChain);

    LoggedRun lr;
    StubHost host{bowl};
    std::size_t readings_after_rung = 0;
    const tadah::solvers::AnnealElapsedSeconds clock = [&]() -> double {
        if (host.n() < 1 + kChain) return 0.0;   // the seed and rung 1
        return readings_after_rung++ == 0 ? 0.0 : 1e9;
    };
    tadah::solvers::run_anneal_impl<Vec>(sp, host, clock);
    CHECK(host.n() == 1 + kChain);
    const std::string journal = lr.read();
    CHECK(journal.find("ANNEAL stopped: MAXTIME exceeded") !=
          std::string::npos);
    CHECK(journal.find("loop completed normally") == std::string::npos);
    CHECK(lr.status() == "TADAH:ANNEAL: MAXTIME exceeded");
}

/* With REANNEAL (the default) a schedule that cools below T_MIN with
 * budget left re-anneals from the best point, unless the next start
 * temperature, T_INIT * REANNEAL_SCALE^n, is below T_MIN / RT. A MAXTIME
 * that passed after the schedule's last post-rung check, before the
 * re-anneal test, ended the search without a re-anneal and left its stop
 * "T < T_MIN". The schedule: T_INIT 1, RT 0.2, T_MIN 0.03, CHAIN_LENGTH 3
 * -- rungs at T = 1, 0.2 and 0.04, then 0.008 < T_MIN. With the default
 * REANNEAL_SCALE 0.25 the first re-anneal would start at 0.25, above T_MIN
 * / RT = 0.15; with REANNEAL_SCALE 0.1 at 0.1, below it: no re-anneal
 * follows, whatever the time. The scripted clock passes the deadline right
 * after the post-rung check of the third rung (the seed and three rungs
 * evaluated, then one more clock reading).
 * Pins: the stop is the one that prevented a re-anneal. With a re-anneal
 * due (REANNEAL_SCALE 0.25) the search ends after those 10 evaluations on
 * MAXTIME: the stop line "ANNEAL stopped: MAXTIME exceeded" and the status
 * "TADAH:ANNEAL: MAXTIME exceeded". With none due (REANNEAL_SCALE 0.1) the
 * schedule's end is the stop, as under REANNEAL OFF: the same 10
 * evaluations, "ANNEAL stopped: T < T_MIN", "TADAH:ANNEAL: T_MIN reached".
 * Without the deadline the default search re-anneals ("ANNEAL re-anneal #1:
 * T_start=2.500e-01") and MAXEVAL 13 ends it (a pin: as before the fix).
 * Before the fix: the REANNEAL_SCALE 0.1 case ended "ANNEAL stopped:
 * MAXTIME exceeded" and "TADAH:ANNEAL: MAXTIME exceeded", though MAXTIME
 * prevented nothing (MAXTIME was tested before the start temperature);
 * before that (main) the REANNEAL_SCALE 0.25 case ended "T < T_MIN" and
 * "TADAH:ANNEAL: T_MIN reached". REANNEAL OFF: passes as well (a pin). */
TEST_CASE("End status: TADAH:ANNEAL records the MAXTIME that prevented a "
          "re-anneal, not T_MIN", "[solvers][stop_status][anneal]")
{
    constexpr std::size_t kChain = 3;
    auto sp = make_spec("TADAH", "ANNEAL", {-1.0}, {1.0}, {0.5});
    sp.seed = 3;
    sp.stop.maxeval = 13;
    sp.stop.maxtime = 10.0;
    sp.param["T_INIT"] = 1.0;
    sp.param["T_MIN"] = 0.03;
    sp.param["RT"] = 0.2;
    sp.param["CHAIN_LENGTH"] = static_cast<double>(kChain);

    /* Runs `spec` under the deadline; returns the journal. */
    const auto run_with_deadline = [&](const OptimizerSpec& spec,
                                       LoggedRun& lr) {
        StubHost host{bowl};
        std::size_t readings_after_schedule = 0;
        const tadah::solvers::AnnealElapsedSeconds clock = [&]() -> double {
            if (host.n() < 1 + 3 * kChain) return 0.0;  // seed, three rungs
            return readings_after_schedule++ == 0 ? 0.0 : 1e9;
        };
        tadah::solvers::run_anneal_impl<Vec>(spec, host, clock);
        CHECK(host.n() == 1 + 3 * kChain);
        return lr.read();
    };

    SECTION("the deadline passes before a re-anneal that would follow") {
        LoggedRun lr;
        const std::string journal = run_with_deadline(sp, lr);
        CHECK(journal.find("ANNEAL re-anneal #") == std::string::npos);
        CHECK(journal.find("ANNEAL stopped: MAXTIME exceeded after 10 "
                           "evaluation(s) (3 rung(s) completed)") !=
              std::string::npos);
        CHECK(journal.find("T < T_MIN") == std::string::npos);
        CHECK(lr.status() == "TADAH:ANNEAL: MAXTIME exceeded");
    }
    SECTION("no re-anneal would follow: the deadline is not the stop") {
        sp.param["REANNEAL_SCALE"] = 0.1;
        LoggedRun lr;
        const std::string journal = run_with_deadline(sp, lr);
        CHECK(journal.find("ANNEAL re-anneal #") == std::string::npos);
        CHECK(journal.find("ANNEAL stopped: T < T_MIN after 10 evaluation(s)") !=
              std::string::npos);
        CHECK(journal.find("MAXTIME exceeded") == std::string::npos);
        CHECK(lr.status() == "TADAH:ANNEAL: T_MIN reached");
    }
    SECTION("REANNEAL OFF: the deadline is not the stop") {
        sp.param_raw["REANNEAL"] = "OFF";
        LoggedRun lr;
        const std::string journal = run_with_deadline(sp, lr);
        CHECK(journal.find("ANNEAL stopped: T < T_MIN after 10 evaluation(s)") !=
              std::string::npos);
        CHECK(journal.find("MAXTIME exceeded") == std::string::npos);
        CHECK(lr.status() == "TADAH:ANNEAL: T_MIN reached");
    }
    SECTION("without the deadline it re-anneals") {
        LoggedRun lr;
        StubHost host{bowl};
        const tadah::solvers::AnnealElapsedSeconds clock = [] { return 0.0; };
        tadah::solvers::run_anneal_impl<Vec>(sp, host, clock);
        CHECK(host.n() == 13u);
        const std::string journal = lr.read();
        CHECK(journal.find("ANNEAL re-anneal #1: T_start=2.500e-01") !=
              std::string::npos);
        CHECK(lr.status() == "TADAH:ANNEAL: MAXEVAL reached");
    }
}

/* ======================================================================
 * TADAH:ANNEAL_PT and TADAH:ANNEAL_PA
 * ==================================================================== */

/* Pins: a MAXTIME that passes during an epoch ends ANNEAL_PT with the stop
 * line "ANNEAL_PT stopped: MAXTIME exceeded" and the status
 * "TADAH:ANNEAL_PT: MAXTIME exceeded".
 * Before the fix: the stop line, and no status. */
TEST_CASE("End status: TADAH:ANNEAL_PT records a MAXTIME stop",
          "[solvers][stop_status][anneal_pt]")
{
    auto sp = make_spec("TADAH", "ANNEAL_PT", {-1.0}, {1.0}, {0.5});
    sp.param_raw["STEP_MODE"] = "FIXED";
    sp.seed = 5;
    sp.num_threads = 1;
    sp.stop.maxeval = 100000;
    sp.stop.maxtime = 0.1;
    sp.param["REPLICAS"] = 2.0;
    sp.param["T_HOT"] = 1.0;

    LoggedRun lr;
    StubHost host{bowl, std::chrono::milliseconds(5)};
    tadah::solvers::run_anneal_pt_impl<Vec>(sp, host);
    CHECK(host.n() < 100000u);
    CHECK(lr.read().find("ANNEAL_PT stopped: MAXTIME exceeded") !=
          std::string::npos);
    CHECK(lr.status() == "TADAH:ANNEAL_PT: MAXTIME exceeded");
}

/* Pins: a loss at or below STOPVAL among the T0 calibration probes ends
 * ANNEAL_PT with the stop line "ANNEAL_PT stopped: STOPVAL reached during
 * T0 probes" and the status "TADAH:ANNEAL_PT: STOPVAL reached". The seed
 * (loss 1.25) is above STOPVAL 1.2, the bowl's minimum 1 below it.
 * Before the fix: the stop line, and no status. */
TEST_CASE("End status: TADAH:ANNEAL_PT records a STOPVAL reached during the "
          "T0 probes", "[solvers][stop_status][anneal_pt]")
{
    auto sp = make_spec("TADAH", "ANNEAL_PT", {-1.0}, {1.0}, {0.6});
    sp.param_raw["STEP_MODE"] = "FIXED";
    sp.seed = 5;
    sp.num_threads = 1;
    sp.stop.maxeval = 5000;
    sp.stop.stopval = 1.2;
    sp.param["REPLICAS"] = 2.0;

    LoggedRun lr;
    StubHost host{bowl};
    tadah::solvers::run_anneal_pt_impl<Vec>(sp, host);
    CHECK(lr.read().find("ANNEAL_PT stopped: STOPVAL reached during T0 "
                         "probes") != std::string::npos);
    CHECK(lr.status() == "TADAH:ANNEAL_PT: STOPVAL reached");
}

/* Pins: a population that reaches STOPVAL ends ANNEAL_PA with the stop
 * line "ANNEAL_PA stopped: STOPVAL reached" and the status
 * "TADAH:ANNEAL_PA: STOPVAL reached".
 * Before the fix: the stop line, and no status. */
TEST_CASE("End status: TADAH:ANNEAL_PA records a STOPVAL stop",
          "[solvers][stop_status][anneal_pa]")
{
    auto sp = make_spec("TADAH", "ANNEAL_PA", {-1.0}, {1.0}, {0.9});
    sp.seed = 7;
    sp.num_threads = 1;
    sp.pop = 16;
    sp.stop.maxeval = 100000;
    sp.stop.stopval = 1.0 + 1e-4;
    sp.param["T_HOT"] = 0.5;
    sp.param["CHAIN_LENGTH"] = 2.0;

    LoggedRun lr;
    StubHost host{bowl};
    tadah::solvers::run_anneal_pa_impl<Vec>(sp, host);
    CHECK(host.n() < 100000u);
    CHECK(lr.read().find("ANNEAL_PA stopped: STOPVAL reached") !=
          std::string::npos);
    CHECK(lr.status() == "TADAH:ANNEAL_PA: STOPVAL reached");
}

/* Pins: a population best that stalls ends ANNEAL_PA on the Corana
 * eps-NEPS plateau rule, with the stop line "ANNEAL_PA stopped: FTOL
 * plateau" and the status "TADAH:ANNEAL_PA: FTOL plateau" (a constant
 * objective: every temperature step is flat).
 * Before the fix: the stop line, and no status. */
TEST_CASE("End status: TADAH:ANNEAL_PA records an FTOL plateau",
          "[solvers][stop_status][anneal_pa]")
{
    auto sp = make_spec("TADAH", "ANNEAL_PA", {-1.0}, {1.0}, {0.0});
    sp.seed = 9;
    sp.num_threads = 1;
    sp.pop = 16;
    sp.stop.maxeval = 100000;
    sp.stop.ftol_abs = 1e-6;
    sp.param["T_HOT"] = 1.0;
    sp.param["T_MIN"] = 1e-12;
    sp.param["CHAIN_LENGTH"] = 1.0;

    LoggedRun lr;
    StubHost host{[](const Vec&) { return 1.0; }};
    tadah::solvers::run_anneal_pa_impl<Vec>(sp, host);
    CHECK(host.n() < 100000u);
    CHECK(lr.read().find("ANNEAL_PA stopped: FTOL plateau") !=
          std::string::npos);
    CHECK(lr.status() == "TADAH:ANNEAL_PA: FTOL plateau");
}

/* ======================================================================
 * DLIB:GFS
 * ==================================================================== */

/* Pins: a DLIB:GFS search that spends its MAXEVAL evaluates exactly
 * MAXEVAL points and ends with the stop line "DLIB:GFS stopped: MAXEVAL
 * reached after 6 evaluation(s)" and the status "DLIB:GFS: MAXEVAL
 * reached".
 * Before the fix: the stop line, and no status (STOPVAL and MAXTIME had
 * theirs). */
TEST_CASE("End status: DLIB:GFS records a spent MAXEVAL",
          "[solvers][stop_status][gfs]")
{
    auto sp = make_spec("DLIB", "GFS", {-1.0, -1.0}, {1.0, 1.0}, {0.5, -0.3});
    sp.stop.maxeval = 6;
    sp.num_threads = 1;

    LoggedRun lr;
    StubHost host{bowl};
    tadah::solvers::run_dlib_global_impl(sp, host);
    CHECK(host.n() == 6u);
    CHECK(lr.read().find("DLIB:GFS stopped: MAXEVAL reached after 6 "
                         "evaluation(s)") != std::string::npos);
    CHECK(lr.status() == "DLIB:GFS: MAXEVAL reached");
}

/* DLIB:GFS reads no SEED (dlib draws its random points from a fixed
 * internal seed, which tadah hpo does not set): a SEED of its spec is
 * refused when its search starts, as at startup ("DLIB:GFS does not use
 * SEED: dlib draws its random points from a fixed internal seed, which
 * tadah hpo does not set, so a search with THREADS 1 repeats its points";
 * it ended "; remove it"; it was warned about: "SEED has no effect on the
 * search. Randomise via the INIT block ...").
 * A PRESTAGE refinement's SEED that also seeds the exploration (an
 * exploration without a seed of its own takes the STRATEGY-level one) is
 * said to, in the journal: "DLIB:GFS draws its random points from a fixed
 * internal seed and does not use SEED: SEED seeds the exploration (EXPLORE
 * SEED 7)."; the journal does not say "deterministic".
 * Before the fix: the refinement said "SEED has no effect on the search.
 * Randomise via the INIT block (e.g. METHOD RANDOM K with SEED) instead.",
 * while the journal named the same SEED as the exploration's. Then the
 * refusal said "it draws no random numbers" and the journal "DLIB:GFS
 * (find_min_global, MaxLIPO+TR) is deterministic; SEED has no effect on
 * the refinement: ...", though dlib draws random points: both checks fail
 * on that. */
TEST_CASE("End status: DLIB:GFS says what its SEED does",
          "[solvers][stop_status][gfs][seed]")
{
    auto sp = make_spec("DLIB", "GFS", {-1.0, -1.0}, {1.0, 1.0}, {0.5, -0.3});
    sp.stop.maxeval = 3;
    sp.num_threads = 1;
    sp.seed = 7;
    {
        LoggedRun lr;
        StubHost host{bowl};
        CHECK_THROWS_WITH(tadah::solvers::run_dlib_global_impl(sp, host),
                          "DLIB:GFS does not use SEED: dlib draws its random "
                          "points from a fixed internal seed, which tadah "
                          "does not set, so a solver that proposes one point "
                          "at a time repeats its points");
    }
    OptimizerSpec outer = sp;
    outer.strategy_type = tadah::solvers::StrategyType::PRESTAGE;
    outer.prestage = std::make_unique<OptimizerSpec>(
        make_spec("TADAH", "RANDOM", {-1.0, -1.0}, {1.0, 1.0}, {0.5, -0.3}));
    outer.prestage->seed = 7;
    outer.prestage->seed_from_strategy = true;
    const OptimizerSpec refine =
        tadah::solvers::prestage_refinement_spec(outer, {{0.5, -0.3}});
    {
        LoggedRun lr;
        StubHost host{bowl};
        tadah::solvers::run_dlib_global_impl(refine, host);
        const std::string journal = lr.read();
        CHECK_THAT(journal, Catch::Contains(
                                "DLIB:GFS draws its random points from a "
                                "fixed internal seed and does not use SEED: "
                                "SEED seeds the exploration (EXPLORE SEED "
                                "7)."));
        CHECK_THAT(journal, !Catch::Contains("deterministic"));
        CHECK_THAT(journal, !Catch::Contains("Randomise via the INIT block"));
    }
}

/* dlib takes its run time as a count of nanoseconds, which holds about
 * 292 years (9.2e9 s); MAXTIME takes any positive number of seconds.
 * Pins: with MAXTIME 1e10 s and MAXEVAL 6 the search is not cut short:
 * dlib runs for at most its own FOREVER (200 years), the search makes its
 * 6 evaluations and records "DLIB:GFS: MAXEVAL reached".
 * Before the fix: the run time MAXTIME left overflowed its conversion to
 * nanoseconds (out of range: undefined, a negative count on x86-64), so
 * dlib's deadline had passed when it started: the search ended after its
 * seed, 1 of 6 evaluations, with "DLIB:GFS: MAXTIME exceeded". */
TEST_CASE("End status: DLIB:GFS with a MAXTIME longer than dlib's run time "
          "can hold spends its MAXEVAL", "[solvers][stop_status][gfs]")
{
    auto sp = make_spec("DLIB", "GFS", {-1.0, -1.0}, {1.0, 1.0}, {0.5, -0.3});
    sp.stop.maxeval = 6;
    sp.stop.maxtime = 1e10;
    sp.num_threads = 1;

    LoggedRun lr;
    StubHost host{bowl};
    tadah::solvers::run_dlib_global_impl(sp, host);
    CHECK(host.n() == 6u);
    CHECK(lr.status() == "DLIB:GFS: MAXEVAL reached");
}

/* ======================================================================
 * The ALGO help of DLIB:BFGS
 * ==================================================================== */

/* Pins: the ALGO help says what each DLIB:BFGS stop tests: FTOL_ABS the
 * change of the loss from one iteration to the next, PARAM tol_gradinf the
 * largest component of the gradient.
 * Before the fix: "gradient-inf-norm stop" while dlib's
 * gradient_norm_stop_strategy tested the L2 norm, length(g), and then "the
 * L2 norm of the gradient", until tol_gradinf tested the largest
 * component. */
TEST_CASE("End status: the DLIB:BFGS help says what its stops test",
          "[solvers][stop_status][caps]")
{
    std::ostringstream captured;
    auto* old = std::cout.rdbuf(captured.rdbuf());
    OptimizerSpec::print_caps("DLIB", "BFGS");
    std::cout.rdbuf(old);
    const std::string s = captured.str();
    CHECK(s.find("   * FTOL_ABS     (objective-delta stop, default 1e-7: the "
                 "loss\n                   changed by less from one iteration "
                 "to the next)\n") != std::string::npos);
    CHECK(s.find("   * PARAM tol_gradinf <double>  (stop once the largest "
                 "component of the\n                   gradient falls below "
                 "it; alternative to FTOL_ABS)\n") !=
          std::string::npos);
    CHECK(s.find("inf-norm") == std::string::npos);
    CHECK(s.find("L2 norm") == std::string::npos);
}
