// SPDX-License-Identifier: LGPL-2.1-or-later
#include "catch2/catch.hpp"
#include "scratch_tmpdir.h"

#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/host_messages.h>
#include <tadah/solvers/result_drain.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

/* How the writer of the result files treats an evaluation whose result does
 * not come (drain_ready_results, result_drain.h; NFP_Host::submit_result
 * calls it): an evaluation can hang in a stage, so that no exception ends
 * it. After a limit the writer passes over it with a journal warning, and
 * the rows of the later evaluations reach the files.
 *
 * The cases give the drain the time and the limit, so they wait for
 * nothing. */

namespace {

struct Row { std::size_t iter; };

/* The writer's state and one drain of it, with the limit of 60 s. */
struct Writer {
    std::map<std::size_t, Row> io_buf;
    std::atomic<std::size_t>   next_flush{1};
    std::atomic<std::int64_t>  stuck_since_ms{0};
    std::int64_t               clock_ms = 1'000'000;   // never 0
    std::vector<std::size_t>   written;
    std::vector<std::string>   warnings;
    std::size_t                throws_at = 0;          // this row's write throws

    void arrive(std::size_t iter) { io_buf.emplace(iter, Row{iter}); }
    void arrive(std::size_t first, std::size_t last)
    {
        for (; first <= last; ++first) arrive(first);
    }
    void tick(std::int64_t ms) { clock_ms += ms; }

    tadah::solvers::ReadyDrainReport drain()
    {
        return tadah::solvers::drain_ready_results(
            io_buf, next_flush, stuck_since_ms, clock_ms, /*limit_ms=*/60'000,
            [&](const Row& r) {
                if (r.iter == throws_at) throw 1;      // no std::exception
                written.push_back(r.iter);
            },
            [&](const std::string& w) { warnings.push_back(w); },
            [] { return std::string{}; });
    }
};

using Iters = std::vector<std::size_t>;

std::string passed_over(std::size_t first, std::size_t next)
{
    return tadah::solvers::result_gap_warning(first, next, 60, "");
}

}  // namespace

TEST_CASE("Writer gap-skip: stuck timer starts on first zero-progress call",
          "[writer][bug6]")
{
    Writer sim;
    /* Push iters 1..10 EXCEPT iter 5 — simulate a hung eval thread that
     * consumed slot 5 but never returned. */
    sim.arrive(1, 4);
    sim.arrive(6, 10);

    /* Call 1 drains 1..4 (written>0 → timer cleared, no gap-detect yet). */
    sim.drain();
    CHECK(sim.next_flush.load() == 5);
    CHECK(sim.written.size() == 4);
    CHECK(sim.stuck_since_ms.load() == 0);     // not yet
    CHECK(sim.warnings.empty());

    /* Call 2 finds the gap with no progress this call — timer starts. */
    sim.drain();
    CHECK(sim.next_flush.load() == 5);
    CHECK(sim.stuck_since_ms.load() != 0);     // timer running
    CHECK(sim.warnings.empty());  // no skip yet (under threshold)
}

TEST_CASE("Writer gap-skip: skip fires once timer elapses",
          "[writer][bug6]")
{
    Writer sim;
    sim.arrive(1, 4);
    sim.arrive(6, 10);

    /* Drain 1..4. */
    sim.drain();
    REQUIRE(sim.next_flush.load() == 5);
    REQUIRE(sim.stuck_since_ms.load() == 0);

    /* Second call hits the gap with written=0 → timer starts. */
    sim.drain();
    REQUIRE(sim.next_flush.load() == 5);
    REQUIRE(sim.stuck_since_ms.load() != 0);

    /* Tick 30 s — still under threshold, no skip. */
    sim.tick(30'000);
    sim.drain();
    CHECK(sim.next_flush.load() == 5);
    CHECK(sim.warnings.empty());

    /* Tick another 35 s — total 65 s elapsed since timer started. Skip. */
    sim.tick(35'000);
    sim.drain();
    CHECK(sim.next_flush.load() == 11);  // jumped to smallest=6, then drained 6..10
    CHECK(sim.warnings == std::vector<std::string>{passed_over(5, 6)});
    CHECK(sim.io_buf.empty());
    CHECK(sim.written == Iters{1, 2, 3, 4, 6, 7, 8, 9, 10});
}

TEST_CASE("Writer gap-skip: timer resets on resumed progress",
          "[writer][bug6]")
{
    Writer sim;
    /* Iters 1..4 first, then iter 5 STILL missing. */
    sim.arrive(1, 4);
    sim.arrive(7);

    /* Drain 1..4. */
    sim.drain();
    REQUIRE(sim.next_flush.load() == 5);
    REQUIRE(sim.stuck_since_ms.load() == 0);   // not yet (made progress)

    /* Second call: gap detected, timer starts. */
    sim.drain();
    REQUIRE(sim.next_flush.load() == 5);
    REQUIRE(sim.stuck_since_ms.load() != 0);

    /* Late-arriving iter 5 — eval thread unstuck before timeout. */
    sim.arrive(5);
    sim.arrive(6);
    sim.tick(30'000);
    sim.drain();
    CHECK(sim.next_flush.load() == 8);          // drained 5, 6, 7
    CHECK(sim.stuck_since_ms.load() == 0);      // timer cleared by resumed progress
    CHECK(sim.warnings.empty());   // no skip needed
}

TEST_CASE("Writer gap-skip: multiple consecutive missing iters",
          "[writer][bug6]")
{
    /* Two adjacent hung iters — fix should skip both in one go. */
    Writer sim;
    sim.arrive(1, 4);
    sim.arrive(7, 10);

    /* Drain 1..4. */
    sim.drain();
    REQUIRE(sim.next_flush.load() == 5);

    /* Start the stuck timer. */
    sim.drain();
    REQUIRE(sim.stuck_since_ms.load() != 0);

    /* Tick past threshold and trigger skip. */
    sim.tick(70'000);
    sim.drain();
    CHECK(sim.next_flush.load() == 11);     // jumped from 5 to 7, then drained 7..10
    CHECK(sim.warnings == std::vector<std::string>{passed_over(5, 7)});
    CHECK(sim.io_buf.empty());
}

/* Pins: evaluation 3 is passed over and returns late, then evaluation 8 does
 * not return: 3 is written when it arrives and leaves the buffer, 8 is passed
 * over as 3 was, the rows after it are written, and the journal names both.
 * Each row is written once.
 * Before the fix: the late 3 stayed in the buffer below the cursor, so the
 * writer saw no gap at 8 and wrote no row until the run ended. */
TEST_CASE("Writer gap-skip: an evaluation that hangs after a late one is "
          "passed over too", "[writer]")
{
    Writer sim;
    sim.arrive(1, 2);
    sim.arrive(4, 5);
    sim.drain();                         // 1, 2
    sim.drain();                         // the timer of 3 starts
    sim.tick(61'000);
    CHECK(sim.drain().gap_passed);       // 4, 5
    REQUIRE(sim.warnings == std::vector<std::string>{passed_over(3, 4)});

    sim.arrive(3);                       // late
    sim.arrive(6, 7);
    sim.arrive(9);
    const auto rep = sim.drain();
    CHECK(rep.late == 1);
    CHECK(rep.in_order == 2);
    CHECK(sim.written == Iters{1, 2, 4, 5, 3, 6, 7});
    CHECK(sim.io_buf.size() == 1);       // 9 alone waits: 3 left the buffer
    REQUIRE(sim.warnings.size() == 2);
    CHECK(sim.warnings[1] ==
          "result files: 1 late result(s) of evaluation(s) 3 arrived after "
          "the writer had passed them; they are written out of order");

    CHECK(sim.drain().gap_found);        // the timer of 8 starts
    sim.tick(61'000);
    sim.arrive(10);
    CHECK(sim.drain().gap_passed);
    REQUIRE(sim.warnings.size() == 3);
    CHECK(sim.warnings[2] == passed_over(8, 9));
    CHECK(sim.written == Iters{1, 2, 4, 5, 3, 6, 7, 9, 10});
    CHECK(sim.next_flush.load() == 11);

    /* 8 returns after all, as the run ends: the final drain writes it. */
    sim.arrive(8);
    tadah::solvers::drain_remaining_results(
        sim.io_buf, sim.next_flush,
        [&](const Row& r) { sim.written.push_back(r.iter); },
        [&](const std::string& w) { sim.warnings.push_back(w); });
    CHECK(sim.written == Iters{1, 2, 4, 5, 3, 6, 7, 9, 10, 8});
    CHECK(sim.io_buf.empty());
}

/* Pins: a late row that arrives while another evaluation is missing is
 * written at once and leaves the timer of the missing one running. */
TEST_CASE("Writer gap-skip: a late row does not restart the timer of a "
          "missing evaluation", "[writer]")
{
    Writer sim;
    sim.next_flush.store(8);             // 3 was passed over
    sim.arrive(9);
    CHECK(sim.drain().gap_found);
    sim.tick(40'000);
    sim.arrive(3);
    CHECK(sim.drain().late == 1);
    CHECK(sim.written == Iters{3});
    sim.tick(21'000);
    CHECK(sim.drain().gap_passed);       // 61 s after the timer started
    CHECK(sim.written == Iters{3, 9});
}

/* Pins: a row whose write throws, whatever it throws, is dropped with a
 * warning, and the rows after it are written: a late row, a row that is due
 * and a row behind a passed-over evaluation.
 * Before the fix: after a passed-over evaluation the writer caught
 * std::exception alone. */
TEST_CASE("Writer gap-skip: a row that cannot be written stops no other row",
          "[writer]")
{
    auto dropped = [](std::size_t iter) {
        return "result files: the rows of evaluation " + std::to_string(iter) +
               " are not written: an error that carries no message";
    };
    Writer sim;
    sim.next_flush.store(5);             // 3 and 4 were passed over
    sim.arrive(3, 5);
    sim.throws_at = 3;
    CHECK(sim.drain().dropped == 1);
    CHECK(sim.written == Iters{4, 5});
    CHECK(sim.warnings.back() == dropped(3));

    sim.arrive(6, 7);
    sim.throws_at = 6;
    CHECK(sim.drain().dropped == 1);
    CHECK(sim.written == Iters{4, 5, 7});
    CHECK(sim.warnings.back() == dropped(6));

    sim.arrive(9, 10);                   // 8 is missing
    sim.throws_at = 9;
    sim.drain();
    sim.tick(61'000);
    CHECK(sim.drain().dropped == 1);
    CHECK(sim.written == Iters{4, 5, 7, 10});
    CHECK(sim.warnings.back() == dropped(9));
    CHECK(sim.io_buf.empty());
}

/* Pins: the journal WARNING of the result writer when evaluations did not
 * return within the gap-skip time, as NFP_Host's writer builds it
 * (result_gap_warning, host_messages.h): for evaluation 3459 alone,
 * "result files: evaluation 3459 did not return within 60 s; its rows come
 * later, out of order, if it returns"; for 5 and 6, "result files:
 * evaluations 5 to 6 did not return within 60 s; their rows come later, out
 * of order, if they return"; with stages still running, the line ends
 * " (stages still running: [<stages>])". In the journal it is one WARNING
 * line.
 * Before the fix: the case wrote a text of its own with log.warning() and
 * found it in the journal, so a change of the writer's text could not fail
 * it; without result_gap_warning() this file does not compile. The text
 * said that the rows are not written, which they are once the evaluation
 * returns. */
TEST_CASE("Writer gap-skip: the WARNING names the evaluations that did not "
          "return", "[writer][bug6][log]")
{
    using tadah::solvers::result_gap_warning;
    CHECK(result_gap_warning(3459, 3460, 60, "") ==
          "result files: evaluation 3459 did not return within 60 s; its "
          "rows come later, out of order, if it returns");
    CHECK(result_gap_warning(5, 7, 60, "") ==
          "result files: evaluations 5 to 6 did not return within 60 s; "
          "their rows come later, out of order, if they return");
    CHECK(result_gap_warning(5, 6, 60, "iter 5: train 61 s") ==
          "result files: evaluation 5 did not return within 60 s; its rows "
          "come later, out of order, if it returns (stages still running: "
          "[iter 5: train 61 s])");

    auto& log = tadah::solvers::NFPLog::instance();
    log.reset_for_test();
    const auto path = solvers_test::unique_temp_path("tadah_gap_skip_", ".log");
    log.open(path.string(), "test", "test_cwd", 0);
    REQUIRE(log.is_open());
    log.warning(result_gap_warning(3459, 3460, 60, ""));
    log.finish("TEST_DONE");

    std::ifstream in(path);
    REQUIRE(in.is_open());
    std::ostringstream ss; ss << in.rdbuf();
    const std::string body = ss.str();
    CHECK(body.find("WARNING   result files: evaluation 3459 did not return "
                    "within 60 s; its rows come later, out of order, if it "
                    "returns\n") != std::string::npos);

    std::error_code ec;
    std::filesystem::remove(path, ec);
}
