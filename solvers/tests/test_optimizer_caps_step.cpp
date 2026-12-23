// SPDX-License-Identifier: LGPL-2.1-or-later
/* OptimizerCaps STEP policy (StepUse) -- table-driven registry facts.
 * The registry is the single source of truth for which backends honour
 * an OPTIMIZER-block STEP and how; scale_validation.cpp and the journal
 * derive their behaviour from it, so these facts are pinned here. */
#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"
#include "luksan_tests.h"
#include <tadah/solvers/optimizer_caps.h>
#include <tadah/solvers/optimizer_spec.h>

#include <nlopt.h>

#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace tadah::solvers;

TEST_CASE("OptimizerCaps: StepUse classification per backend",
          "[solvers][caps][step]")
{
    struct Row { const char* lib; const char* algo; StepUse use; };
    const std::vector<Row> rows = {
        {"NLOPT", "LN_SBPLX",        StepUse::PerDimVector},
        {"NLOPT", "LN_NELDERMEAD",   StepUse::PerDimVector},
        {"NLOPT", "LN_BOBYQA",       StepUse::PerDimRescale},
        {"NLOPT", "LN_COBYLA",       StepUse::PerDimRescale},
        /* LN_NEWUOA and LN_NEWUOA_BOUND (MinCollapsed too) are refused:
         * see the test cases below. LN_NEWUOA was a row of this table, as
         * a registered MinCollapsed backend, until it was refused. */
        {"NLOPT", "LN_PRAXIS",       StepUse::MinCollapsed},
        {"NLOPT", "LD_MMA",          StepUse::TrustHalfWidth},
        {"NLOPT", "LD_CCSAQ",        StepUse::TrustHalfWidth},
        {"NLOPT", "G_MLSL_LDS",      StepUse::ForwardedToInner},
        {"NLOPT", "G_MLSL",          StepUse::ForwardedToInner},
        {"NLOPT", "LD_AUGLAG",       StepUse::ForwardedToInner},
        {"NLOPT", "GN_CRS2_LM",      StepUse::Ignored},
        {"NLOPT", "GN_ISRES",        StepUse::Ignored},
        {"NLOPT", "GN_ESCH",         StepUse::Ignored},
        {"NLOPT", "GN_DIRECT",       StepUse::Ignored},
        {"NLOPT", "GD_STOGO",        StepUse::Ignored},
        {"NLOPT", "LD_LBFGS",        StepUse::Ignored},
        {"NLOPT", "LD_SLSQP",        StepUse::Ignored},
        {"NLOPT", "LD_TNEWTON",      StepUse::Ignored},
        {"TADAH", "GRID",            StepUse::GridCount},
        {"TADAH", "RANDOM",          StepUse::Rejected},
        {"TADAH", "ANNEAL",          StepUse::WidthFraction},
        {"TADAH", "ANNEAL_PT",       StepUse::WidthFraction},
        {"TADAH", "ANNEAL_PA",       StepUse::WidthFraction},
        {"ASA",   "ASA",             StepUse::Rejected},
        {"DLIB",  "GFS",             StepUse::Rejected},
        {"DLIB",  "BFGS",            StepUse::Rejected},
    };
    for (const auto& r : rows) {
        INFO(r.lib << ":" << r.algo);
        /* The rows of NLopt's Luksan solvers: the refusal where the build
         * has none. */
        if (std::string(r.lib) == "NLOPT" && !luksan_built_or_refused(r.algo))
            continue;
        const auto& c = optimizer_caps(r.lib, r.algo);
        CHECK(c.step_use == r.use);
        CHECK(std::string(c.step_note).size() > 10);
    }
}

/* Pins: the STEP note of an MLSL or AUGLAG (StepUse::ForwardedToInner),
 * which `tadah explain` and the optimiser reference print, names NLopt's
 * default local search LN_COBYLA only for the algorithms NLopt runs it for
 * (default_inner: GN_MLSL, GN_MLSL_LDS, LN_AUGLAG, LN_AUGLAG_EQ); the GD_
 * and LD_ forms run LD_MMA, and AUGLAG, AUGLAG_EQ, G_MLSL and G_MLSL_LDS
 * need an INNER block. Each gives the step of an LN_BOBYQA or LN_COBYLA
 * local search without STEP as 0.25 of the width between the bounds of each fitted value.
 * The note of LN_BOBYQA and LN_COBYLA says where LN_BOBYQA moves a start
 * next to a bound (onto the bound within half a step of it, otherwise to one
 * step from it) and speaks of search parameters, not dimensions.
 * Before the fix: one note served every MLSL and AUGLAG, "(the INNER
 * block's, or the default LN_COBYLA) takes 0.25 of each width", also for
 * GD_MLSL, whose default is LD_MMA; the LN_BOBYQA note said "onto the
 * bound, or to one step from it" without saying which, and "each
 * dimension takes 0.25 of its width". */
TEST_CASE("OptimizerCaps: the STEP note names a default local search only "
          "where NLopt runs one", "[solvers][caps][step]")
{
    const auto forwarded = filter_optimizer_caps([](const OptimizerCaps& c) {
        return c.step_use == StepUse::ForwardedToInner;
    });
    REQUIRE(forwarded.size() == 12u);
    for (const auto* c : forwarded) {
        INFO(c->lib << ":" << c->algo << ": " << c->step_note);
        const std::string note = c->step_note;
        const bool cobyla_default = c->default_inner &&
                                    std::string(c->default_inner) == "LN_COBYLA";
        CHECK((note.find("the default LN_COBYLA") != std::string::npos) ==
              cobyla_default);
        CHECK(note.find("takes 0.25 of the width between the bounds of each "
                        "fitted value") != std::string::npos);
        CHECK(note.find("each width") == std::string::npos);
    }
    for (const char* algo : {"LN_BOBYQA", "LN_COBYLA"}) {
        const auto& c = optimizer_caps("NLOPT", algo);
        const std::string note = c.step_note;
        INFO(algo << ": " << note);
        CHECK(note.find("LN_BOBYQA moves a start that lies within a step of a "
                        "bound by at most half a step: onto the bound when it "
                        "lies within half a step of it, otherwise to one step "
                        "from it") != std::string::npos);
        CHECK(note.find("0.25 of the width between its bounds") !=
              std::string::npos);
        CHECK(note.find("dimension") == std::string::npos);
    }
}

/* Pins: the STEP note of LN_SBPLX and LN_NELDERMEAD, which keep no first
 * step of their own and take tadah's inward rule, says when the first step
 * of a dimension is turned inward and that the journal says so: "With STEP
 * set, a start within one step of the upper bound and not of the lower one
 * takes that dimension's first step inward, and the journal says so" (with
 * STEP unset NLopt's own default step applies: test_step_plan.cpp).
 * Before the fix: the note did not say it: the check fails. */
TEST_CASE("OptimizerCaps: the STEP note of LN_SBPLX and LN_NELDERMEAD names "
          "the inward first step", "[solvers][caps][step]")
{
    for (const char* algo : {"LN_SBPLX", "LN_NELDERMEAD"}) {
        const std::string note = optimizer_caps("NLOPT", algo).step_note;
        INFO(algo << ": " << note);
        CHECK(note.find("With STEP set, a start within one step of the upper "
                        "bound and not of the lower one takes that "
                        "dimension's first step inward, and the journal says "
                        "so") != std::string::npos);
    }
}

TEST_CASE("OptimizerCaps: step_use_consumes and names",
          "[solvers][caps][step]")
{
    CHECK(step_use_consumes(StepUse::PerDimVector));
    CHECK(step_use_consumes(StepUse::PerDimRescale));
    CHECK(step_use_consumes(StepUse::MinCollapsed));
    CHECK(step_use_consumes(StepUse::TrustHalfWidth));
    CHECK(step_use_consumes(StepUse::ForwardedToInner));
    CHECK_FALSE(step_use_consumes(StepUse::Rejected));
    CHECK_FALSE(step_use_consumes(StepUse::Ignored));
    CHECK_FALSE(step_use_consumes(StepUse::GridCount));
    CHECK_FALSE(step_use_consumes(StepUse::WidthFraction));
    CHECK(std::string(step_use_name(StepUse::PerDimRescale)).find("rescaling")
          != std::string::npos);
    CHECK(std::string(step_use_name(StepUse::GridCount)).find("GRID_POINTS")
          != std::string::npos);
}

TEST_CASE("OptimizerCaps: every registered backend carries a STEP note",
          "[solvers][caps][step]")
{
    auto all = filter_optimizer_caps([](const OptimizerCaps&) { return true; });
    REQUIRE(all.size() > 30);
    for (const auto* c : all) {
        INFO(c->lib << ":" << c->algo);
        CHECK(c->step_note != nullptr);
        CHECK(std::string(c->step_note).size() > 0);
        if (c->ignores_bounds) CHECK(std::string(c->bounds_note).size() > 0);
    }
}

TEST_CASE("OptimizerCaps: no registered backend ignores the bounds",
          "[solvers][caps][bounds]")
{
    /* Pins: no registered backend proposes points outside the OPTIM box
     * (NLopt's LN_NEWUOA, which does, is refused). */
    const auto unbounded = filter_optimizer_caps(
        [](const OptimizerCaps& c) { return c.ignores_bounds; });
    CHECK(unbounded.empty());
    CHECK_FALSE(optimizer_caps("NLOPT", "LN_BOBYQA").ignores_bounds);
    CHECK_FALSE(optimizer_caps("DLIB", "BFGS").ignores_bounds);
    CHECK_FALSE(optimizer_caps("TADAH", "ANNEAL").ignores_bounds);
}

TEST_CASE("OptimizerCaps: NLOPT:LN_NEWUOA_BOUND is refused, naming the "
          "replacement", "[solvers][caps][refused]")
{
    /* NLopt 2.10 plans every LN_NEWUOA_BOUND step with a nested LD_MMA run
     * that has no time limit and sees no stop request; once a non-finite
     * value reaches its model -- HUGE_VAL, NLopt's convention for a forced
     * stop, which HPO's objective returns after every stop it makes, or a
     * model that overflows on a flat loss -- each step takes 10-60 s
     * without evaluating the loss (docs/issues/nlopt_newuoa_bound_stall.md).
     *
     * Pins: the caps lookup refuses it with the reason and the
     * replacement, LN_BOBYQA alone (not refused); no registry list offers
     * it (filter_optimizer_caps, and through it every "alternatives"
     * list); the ALGO help says it is refused instead of describing its
     * STEP and its stops.
     * Before the fix: optimizer_caps() returned its caps (MinCollapsed,
     * keeps to the box), the filter found it, and the help printed its
     * stops and its STEP line. Until LN_NEWUOA was refused too, the
     * reason ended "..., or NLOPT:LN_NEWUOA where the search may leave the
     * OPTIM box", and the EndsWith check below fails on it. */
    CHECK_THROWS_WITH(optimizer_caps("NLOPT", "LN_NEWUOA_BOUND"),
                      Catch::StartsWith("NLOPT:LN_NEWUOA_BOUND is refused: ") &&
                      Catch::Contains("nested LD_MMA run") &&
                      Catch::Contains("non-finite value") &&
                      Catch::Contains("infinite loss") &&
                      Catch::EndsWith("The recommended replacement is "
                                      "NLOPT:LN_BOBYQA, Powell's "
                                      "bound-constrained successor of NEWUOA "
                                      "(its STEP rescales each dimension "
                                      "instead of setting one radius)"));
    /* Pins: the reason says from which evaluation a stop stalls the run:
     * from its (2n+1)-th on, the last of the 2n+1 starting points NEWUOA
     * evaluates before its first step -- a stop on one of the first 2n
     * returns at once (docs/issues/nlopt_newuoa_bound_stall.md, case F with
     * STOPAT).
     * Before the review fix: "after every stop HPO makes through the
     * objective (...)", with no such bound. The reason names the command,
     * tadah hpo; before the help was rewritten for a user it said "HPO",
     * and this check fails on that text. */
    CHECK_THROWS_WITH(optimizer_caps("NLOPT", "LN_NEWUOA_BOUND"),
                      Catch::Contains("after every stop that tadah makes "
                                      "through the objective: a signal, a "
                                      "RESTART stagnation stop, or an error "
                                      "that ends the run. This holds from a "
                                      "run's (2n+1)-th evaluation on, the "
                                      "last of NEWUOA's starting points for n "
                                      "fitted values,"));
    CHECK(filter_optimizer_caps([](const OptimizerCaps& c) {
              return c.lib == "NLOPT" && c.algo == "LN_NEWUOA_BOUND";
          }).empty());
    CHECK_NOTHROW(optimizer_caps("NLOPT", "LN_BOBYQA"));
    /* An unregistered name has its own message: "OptimizerCaps: an unknown
     * optimiser is named with what is wrong". */

    std::ostringstream out;
    std::streambuf* const old = std::cout.rdbuf(out.rdbuf());
    OptimizerSpec::print_caps("NLOPT", "LN_NEWUOA_BOUND");
    std::cout.rdbuf(old);
    INFO("help:\n" << out.str());
    CHECK_THAT(out.str(),
               Catch::StartsWith("Options for NLOPT:LN_NEWUOA_BOUND\n"
                                 "   * REFUSED: ") &&
               Catch::Contains("The recommended replacement is "
                               "NLOPT:LN_BOBYQA") &&
               !Catch::Contains("STEP <double>") &&
               !Catch::Contains("Stops that end a search"));
}

TEST_CASE("OptimizerCaps: backend_refusal names the refused backends, and "
          "every NLopt algorithm is registered or refused",
          "[solvers][caps][refused]")
{
    /* Pins: backend_refusal() returns the reason for (NLOPT,
     * LN_NEWUOA_BOUND) -- and the other refused backends, below -- but for
     * no registered one -- the library is part of the key -- and
     * reject_refused_backend() throws "LIB:ALGO is refused: <reason>",
     * with "<where>: " in front when given, the text optimizer_caps()
     * throws; every algorithm NLopt names is either registered or refused,
     * never both and never neither.
     * Added with the fix, which introduces both functions (the tests
     * commit could not call them). */
    const char* reason = backend_refusal("NLOPT", "LN_NEWUOA_BOUND");
    REQUIRE(reason != nullptr);
    const std::string refused =
        std::string("NLOPT:LN_NEWUOA_BOUND is refused: ") + reason;
    CHECK(backend_refusal("NLOPT", "LN_BOBYQA") == nullptr);
    /* (LN_NEWUOA was checked here as not refused; it is refused now: see
     * the next test case.) */
    CHECK(backend_refusal("NLOPT", "NOT_AN_ALGO") == nullptr);
    CHECK(backend_refusal("TADAH", "LN_NEWUOA_BOUND") == nullptr);
    CHECK_THROWS_WITH(optimizer_caps("NLOPT", "LN_NEWUOA_BOUND"), refused);
    CHECK_THROWS_WITH(reject_refused_backend("NLOPT", "LN_NEWUOA_BOUND"),
                      refused);
    CHECK_THROWS_WITH(reject_refused_backend("NLOPT", "LN_NEWUOA_BOUND",
                                             "the EXPLORE block"),
                      "the EXPLORE block: " + refused);
    CHECK_NOTHROW(reject_refused_backend("NLOPT", "LN_BOBYQA", "anywhere"));
    CHECK(find_optimizer_caps("NLOPT", "LN_NEWUOA_BOUND") == nullptr);

    std::size_t registered = 0;
    for (int i = 0; i < NLOPT_NUM_ALGORITHMS; ++i) {
        const char* name =
            nlopt_algorithm_to_string(static_cast<nlopt_algorithm>(i));
        if (!name || !name[0]) continue;
        INFO(name);
        const bool is_registered = find_optimizer_caps("NLOPT", name) != nullptr;
        const bool is_refused = backend_refusal("NLOPT", name) != nullptr;
        CHECK(is_registered != is_refused);
        if (is_registered) ++registered;
    }
    CHECK(registered ==
          filter_optimizer_caps([](const OptimizerCaps& c) {
              return c.lib == "NLOPT";
          }).size());
}

/* The ALGO help of LIB:ALGO, as OptimizerSpec::print_caps prints it. */
static std::string caps_help(const std::string& lib, const std::string& algo)
{
    std::ostringstream out;
    std::streambuf* const old = std::cout.rdbuf(out.rdbuf());
    OptimizerSpec::print_caps(lib, algo);
    std::cout.rdbuf(old);
    return out.str();
}

/* A refusal's reason ends with the recommended replacement, said of the
 * optimiser ("The recommended replacement is ..."), not to the reader
 * ("Use ..."): the checks of that ending fail on the text before the help
 * was rewritten so.
 * NLopt 2.10 runs LN_NEWUOA without the OPTIM box (optimize.c calls newuoa
 * with lb = ub = NULL): a 2-D run of MAXEVAL 25 made 20 evaluations outside
 * the box, and the best potential, at RCUT2B 8.11 for a [4, 6] box, was one
 * of them (docs/issues/nlopt_newuoa_ignores_bounds.md); in 1-D NLopt refuses
 * it once the run has started ("dimension 1 must be >= 2").
 * Pins: HPO refuses it as it refuses LN_NEWUOA_BOUND (the OPTIM box is a
 * contract): backend_refusal() says why -- NLopt runs it without the box,
 * so the best potential can lie outside the bounds; it needs two OPTIM
 * dimensions -- and names NLOPT:LN_BOBYQA; the caps lookup throws
 * "NLOPT:LN_NEWUOA is refused: <reason>"; no caps list offers it; the ALGO
 * help says REFUSED. The reason says in words that NLopt passes NEWUOA no
 * bounds (it quoted NLopt's source before the help was rewritten for a
 * user: the "it passes NEWUOA no bounds" check fails on that text).
 * Before the fix: registered (ignores_bounds, a startup WARNING), with no
 * refusal: backend_refusal() was nullptr and the REQUIRE fails. */
TEST_CASE("OptimizerCaps: NLOPT:LN_NEWUOA, which ignores the bounds, is "
          "refused, naming LN_BOBYQA", "[solvers][caps][refused]")
{
    const char* reason = backend_refusal("NLOPT", "LN_NEWUOA");
    REQUIRE(reason != nullptr);
    CHECK_THAT(std::string(reason),
               Catch::Contains("without the bounds") &&
               Catch::Contains("it passes NEWUOA none") &&
               Catch::Contains("the potential can lie outside the bounds of "
                               "the FIT lines") &&
               Catch::Contains("two fitted values or more") &&
               Catch::EndsWith("The recommended replacement is "
                               "NLOPT:LN_BOBYQA, Powell's "
                               "bound-constrained successor of NEWUOA (its "
                               "STEP rescales each dimension instead of "
                               "setting one radius)"));
    CHECK_THROWS_WITH(optimizer_caps("NLOPT", "LN_NEWUOA"),
                      std::string("NLOPT:LN_NEWUOA is refused: ") + reason);
    CHECK(find_optimizer_caps("NLOPT", "LN_NEWUOA") == nullptr);
    CHECK(filter_optimizer_caps([](const OptimizerCaps& c) {
              return c.algo == "LN_NEWUOA";
          }).empty());
    CHECK_THAT(caps_help("NLOPT", "LN_NEWUOA"),
               Catch::StartsWith("Options for NLOPT:LN_NEWUOA\n"
                                 "   * REFUSED: ") &&
               Catch::Contains("The recommended replacement is "
                               "NLOPT:LN_BOBYQA") &&
               !Catch::Contains("WARNING") &&
               !Catch::Contains("Stops that end a search"));
}

/* Pins: a LIB:ALGO that is neither registered nor refused is named with what
 * is wrong with it, and with where the optimisers are listed: "unknown
 * optimiser NLOPT:NOT_AN_ALGO: LIB NLOPT has no ALGO NOT_AN_ALGO; `tadah
 * explain ALGO` lists the optimisers" for a library HPO knows, "unknown
 * optimiser FOO:BFGS: there is no LIB FOO (LIB is ASA, DLIB, NLOPT or
 * TADAH); ..." for one it does not (LIB is read as written: nlopt is not
 * NLOPT). The parser reports it at the line that closes the block
 * (test_startup_validation_strategy.cpp).
 * Before the fix: "unknown optimizer NLOPT:NOT_AN_ALGO (not registered in
 * optimizer_caps)" for both kinds. */
TEST_CASE("OptimizerCaps: an unknown algorithm is named with what is wrong",
          "[solvers][caps][unknown]")
{
    CHECK_THROWS_WITH(optimizer_caps("NLOPT", "NOT_AN_ALGO"),
                      "unknown algorithm NLOPT:NOT_AN_ALGO: LIB NLOPT has no "
                      "ALGO NOT_AN_ALGO; `tadah explain ALGO` lists the "
                      "algorithms");
    CHECK_THROWS_WITH(optimizer_caps("DLIB", "LBFGS"),
                      "unknown algorithm DLIB:LBFGS: LIB DLIB has no ALGO "
                      "LBFGS; `tadah explain ALGO` lists the algorithms");
    CHECK_THROWS_WITH(optimizer_caps("FOO", "BFGS"),
                      "unknown algorithm FOO:BFGS: there is no LIB FOO (LIB is "
                      "ASA, DLIB, NLOPT or TADAH); `tadah explain ALGO` "
                      "lists the algorithms");
    CHECK_THROWS_WITH(optimizer_caps("nlopt", "LD_LBFGS"),
                      Catch::StartsWith("unknown algorithm nlopt:LD_LBFGS: "
                                        "there is no LIB nlopt (LIB is ASA, "));
}

/* NLopt 2.10 names NLOPT_LD_LBFGS_NOCEDAL (nlopt_algorithm_to_string, the
 * name the caps registry registers each NLopt algorithm under) but does not
 * implement it: nlopt_optimize() returns NLOPT_INVALID_ARGS for it (its
 * algorithm switch has no case for it, optimize.c), so every HPO run of it
 * ended "FAILED -- nlopt invalid argument" after its setup. The
 * registry-wide end-status test (test_nfp_termination.cpp) runs every
 * registered backend and found it.
 * Pins: NLopt refuses it -- so the refusal follows NLopt, and an NLopt that
 * implements it fails here --; HPO refuses it like LN_NEWUOA_BOUND:
 * backend_refusal() says NLopt does not implement it and names
 * NLOPT:LD_LBFGS, the caps lookup throws "NLOPT:NLOPT_LD_LBFGS_NOCEDAL is
 * refused: <reason>", no caps list offers it, and the ALGO help says
 * REFUSED.
 * Before the fix: registered, with no refusal; the lookup succeeded. */
TEST_CASE("OptimizerCaps: NLOPT_LD_LBFGS_NOCEDAL, which NLopt does not "
          "implement, is refused", "[solvers][caps][refused]")
{
    nlopt_opt opt = nlopt_create(NLOPT_LD_LBFGS_NOCEDAL, 1);
    REQUIRE(opt != nullptr);
    const auto square = [](unsigned, const double* x, double* g, void*) {
        if (g) g[0] = 2.0 * x[0];
        return x[0] * x[0];
    };
    nlopt_set_min_objective(opt, square, nullptr);
    nlopt_set_maxeval(opt, 10);
    double x = 0.5, f = 0.0;
    CHECK(nlopt_optimize(opt, &x, &f) == NLOPT_INVALID_ARGS);
    nlopt_destroy(opt);

    /* The replacement it names is NLopt's L-BFGS where the build has
     * NLopt's Luksan solvers, and the optimisers it has otherwise. */
    const std::string kLbfgsReplacement =
        nlopt_has_luksan()
            ? "The recommended replacement is NLOPT:LD_LBFGS"
            : "The recommended replacements are NLOPT:LD_MMA and DLIB:BFGS";
    const char* reason = backend_refusal("NLOPT", "NLOPT_LD_LBFGS_NOCEDAL");
    REQUIRE(reason != nullptr);
    CHECK_THAT(std::string(reason),
               Catch::Contains("NLopt 2.10 does not implement it") &&
               Catch::Contains(kLbfgsReplacement));
    CHECK_THROWS_WITH(optimizer_caps("NLOPT", "NLOPT_LD_LBFGS_NOCEDAL"),
                      std::string("NLOPT:NLOPT_LD_LBFGS_NOCEDAL is refused: ") +
                          reason);
    CHECK(find_optimizer_caps("NLOPT", "NLOPT_LD_LBFGS_NOCEDAL") == nullptr);
    CHECK(filter_optimizer_caps([](const OptimizerCaps& c) {
              return c.algo == "NLOPT_LD_LBFGS_NOCEDAL";
          }).empty());

    std::ostringstream out;
    std::streambuf* const old = std::cout.rdbuf(out.rdbuf());
    OptimizerSpec::print_caps("NLOPT", "NLOPT_LD_LBFGS_NOCEDAL");
    std::cout.rdbuf(old);
    CHECK_THAT(out.str(),
               Catch::StartsWith("Options for NLOPT:NLOPT_LD_LBFGS_NOCEDAL\n"
                                 "   * REFUSED: ") &&
               Catch::Contains(kLbfgsReplacement));
}

/* Pins: the default build has NLopt's Luksan solvers (NLOPT_LUKSAN ON, the
 * default of NLopt and of solvers/CMakeLists.txt): the seven NLopt algorithms
 * that run one are registered, none is refused, the refusal of
 * NLOPT_LD_LBFGS_NOCEDAL names LD_LBFGS. A build without them refuses each:
 * without_luksan/test_without_luksan.cpp. Added with the option, which
 * introduces the functions. */
TEST_CASE("OptimizerCaps: a build with NLopt's Luksan solvers registers the "
          "optimisers that run them", "[solvers][caps][luksan]")
{
    if (!nlopt_has_luksan()) TADAH_SKIP("this build has no Luksan solvers");
    for (const char* algo : {"LD_LBFGS", "LD_VAR1", "LD_VAR2", "LD_TNEWTON",
                             "LD_TNEWTON_RESTART", "LD_TNEWTON_PRECOND",
                             "LD_TNEWTON_PRECOND_RESTART"}) {
        INFO(algo);
        CHECK(nlopt_runs_luksan(algo));
        CHECK(nlopt_luksan_missing(algo) == nullptr);
        CHECK(backend_refusal("NLOPT", algo) == nullptr);
        CHECK_NOTHROW(optimizer_caps("NLOPT", algo));
    }
    CHECK_FALSE(nlopt_runs_luksan("LD_MMA"));
    CHECK_FALSE(nlopt_runs_luksan("NLOPT_LD_LBFGS_NOCEDAL"));
    CHECK_THAT(std::string(backend_refusal("NLOPT", "NLOPT_LD_LBFGS_NOCEDAL")),
               Catch::EndsWith("The recommended replacement is "
                               "NLOPT:LD_LBFGS, NLopt's L-BFGS"));
}
