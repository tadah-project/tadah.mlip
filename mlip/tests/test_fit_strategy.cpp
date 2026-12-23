// SPDX-License-Identifier: LGPL-2.1-or-later
// The strategies of a fit (fit::StrategyRegistry): SINGLE, the plain fit of
// `tadah train`, in every build; a strategy registered as not built is
// refused with the message the program gave for it. The ranks of the
// program (fit::program_ranks), which MLIP asks through a hook.
#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/mlip/engines/train_engine.h>
#include <tadah/mlip/fit/ranks.h>
#include <tadah/mlip/fit/single_strategy.h>
#include <tadah/mlip/fit/strategy.h>
#include <tadah/mlip/task.h>

#include <memory>
#include <stdexcept>
#include <string>

using tadah::core::Context;
using tadah::mlip::Task;
using tadah::mlip::engines::TrainEngine;
using tadah::mlip::fit::program_ranks;
using tadah::mlip::fit::Ranks;
using tadah::mlip::fit::RunInput;
using tadah::mlip::fit::RunOutcome;
using tadah::mlip::fit::set_rank_hook;
using tadah::mlip::fit::SingleStrategy;
using tadah::mlip::fit::Strategy;
using tadah::mlip::fit::StrategyRegistry;

namespace {

// A strategy that counts its runs, keeps the input of the last one and
// ends with status 3.
struct CountingStrategy : Strategy {
  static int runs;
  static RunInput last;
  RunOutcome run(const RunInput &input) override {
    ++runs;
    last = input;
    return RunOutcome{3};
  }
};
int CountingStrategy::runs = 0;
RunInput CountingStrategy::last;

// SINGLE replaced by a CountingStrategy while it lives; the plain fit again
// after it.
struct CountingSingle {
  CountingSingle() {
    StrategyRegistry::registerStrategy(
        "SINGLE", [] { return std::make_unique<CountingStrategy>(); });
  }
  ~CountingSingle() {
    StrategyRegistry::registerStrategy(
        "SINGLE", [] { return std::make_unique<SingleStrategy>(); });
  }
};

// The message of the exception `f` throws, or "" when it throws none.
template <class F> std::string thrown(F &&f) {
  try {
    f();
  } catch (const std::exception &e) {
    return e.what();
  }
  return "";
}

}  // namespace

/* Pins: the registry gives a SingleStrategy for SINGLE with nothing
 * registered by the test, a new instance at each call, and has no message
 * of a strategy not built for it; a name nothing is registered for gives an
 * empty pointer and no message. A RunOutcome is EXIT_SUCCESS unless the run
 * says otherwise.
 * Before the fix: does not compile (tadah/mlip/fit/strategy.h does not
 * exist; TrainEngine::run held the plain fit). */
TEST_CASE("StrategyRegistry gives SINGLE, the plain fit, in every build",
          "[strategy]") {
  const std::unique_ptr<Strategy> a = StrategyRegistry::create("SINGLE");
  const std::unique_ptr<Strategy> b = StrategyRegistry::create("SINGLE");
  REQUIRE(a);
  REQUIRE(b);
  CHECK(dynamic_cast<SingleStrategy *>(a.get()) != nullptr);
  CHECK(a.get() != b.get());
  CHECK(StrategyRegistry::notBuiltMessage("SINGLE").empty());

  CHECK_FALSE(StrategyRegistry::create("TEST.strategy.unknown"));
  CHECK(StrategyRegistry::notBuiltMessage("TEST.strategy.unknown").empty());
  CHECK(RunOutcome().status == EXIT_SUCCESS);
}

/* Pins: a strategy registered as not built (registerNotBuilt) with a
 * message: notBuiltMessage() returns that message and create() throws it,
 * as written, and runs nothing. registerStrategy() and registerNotBuilt()
 * replace each other: a strategy registered after the not-built entry is
 * created and runs (its status is the outcome's), and has no message; a
 * not-built entry registered after it refuses it again.
 * Before the fix: does not compile (StrategyRegistry does not exist). */
TEST_CASE("StrategyRegistry refuses a strategy registered as not built with "
          "its message",
          "[strategy]") {
  const std::string msg =
      "the strategy TEST needs a part this program was built without";
  StrategyRegistry::registerNotBuilt("TEST.strategy.notbuilt", msg);
  CHECK(StrategyRegistry::notBuiltMessage("TEST.strategy.notbuilt") == msg);
  CountingStrategy::runs = 0;
  CHECK(thrown([] { StrategyRegistry::create("TEST.strategy.notbuilt"); }) ==
        msg);

  StrategyRegistry::registerStrategy(
      "TEST.strategy.notbuilt",
      [] { return std::make_unique<CountingStrategy>(); });
  CHECK(StrategyRegistry::notBuiltMessage("TEST.strategy.notbuilt").empty());
  const std::unique_ptr<Strategy> s =
      StrategyRegistry::create("TEST.strategy.notbuilt");
  REQUIRE(s);
  CHECK(s->run(RunInput()).status == 3);
  CHECK(CountingStrategy::runs == 1);

  StrategyRegistry::registerNotBuilt("TEST.strategy.notbuilt", msg);
  CHECK(thrown([] { StrategyRegistry::create("TEST.strategy.notbuilt"); }) ==
        msg);
  CHECK(CountingStrategy::runs == 1);
}

/* Pins: with no hook set, the program runs on one rank, and this process
 * is rank 0; a hook set (set_rank_hook) gives its answer, and an empty one
 * removes it, so the answer is one rank again.
 * Before the fix: does not compile (tadah/mlip/fit/ranks.h does not
 * exist). */
TEST_CASE("program_ranks answers one rank when no hook is set",
          "[strategy][ranks]") {
  set_rank_hook({});
  Ranks r = program_ranks();
  CHECK(r.size == 1);
  CHECK(r.rank == 0);

  set_rank_hook([] { return Ranks{4, 2}; });
  r = program_ranks();
  CHECK(r.size == 4);
  CHECK(r.rank == 2);

  set_rank_hook({});
  r = program_ranks();
  CHECK(r.size == 1);
  CHECK(r.rank == 0);
}

/* Pins: TrainEngine::run (tadah train) runs the strategy that the registry
 * gives for SINGLE, once, on the task's context and the task's key
 * provenance, and returns the status of its outcome: with SINGLE replaced
 * by a strategy that counts its runs and ends with status 3, run() returns
 * 3 and that strategy ran once on a context with the task's OUTFILE and
 * with no provenance (a task built in code has none). The plain fit is
 * SINGLE again after the replacement ends.
 * Before the fix: does not compile (StrategyRegistry does not exist;
 * TrainEngine::run held the plain fit). */
TEST_CASE("TrainEngine::run runs the strategy SINGLE of the registry",
          "[strategy][train]") {
  Context c;
  c.add("OUTFILE", "TEST.strategy.pot.tadah");
  Task task("TRAIN", c);
  CountingStrategy::runs = 0;
  CountingStrategy::last = RunInput();
  {
    CountingSingle replaced;
    CHECK(TrainEngine().run(task) == 3);
  }
  CHECK(CountingStrategy::runs == 1);
  CHECK(CountingStrategy::last.context.get<std::string>("OUTFILE") ==
        "TEST.strategy.pot.tadah");
  CHECK(CountingStrategy::last.provenance == nullptr);
  const std::unique_ptr<Strategy> single = StrategyRegistry::create("SINGLE");
  CHECK(dynamic_cast<SingleStrategy *>(single.get()) != nullptr);
}
