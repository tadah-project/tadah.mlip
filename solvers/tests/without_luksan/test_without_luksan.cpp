// SPDX-License-Identifier: LGPL-2.1-or-later
/* The optimiser registry of a build without NLopt's Luksan solvers (a
 * configure with -DNLOPT_LUKSAN=OFF): test_solvers_without_luksan compiles
 * optimizer_caps.cpp once more, with TADAH_NLOPT_LUKSAN=0, so every build
 * runs these cases whatever its own NLOPT_LUKSAN (solvers/tests/CMakeLists.txt).
 * That configure itself is checked by solvers_configure_without_luksan
 * (check_configure_without_luksan.cmake).
 * Before the fix: every NLopt algorithm was registered whatever NLopt held,
 * and a run of LD_LBFGS, LD_VAR1, LD_VAR2 or an LD_TNEWTON form in such a
 * build failed only once its setup was done, after NLopt had printed
 * "ERROR - attempting to use NLOPT_LD_LBFGS, but Luksan code disabled". */
#define CATCH_CONFIG_MAIN
#include "catch2/catch.hpp"
#include <tadah/solvers/optimizer_caps.h>

#include <nlopt.h>

#include <algorithm>
#include <string>
#include <vector>

using namespace tadah::solvers;

namespace {

const std::vector<std::string> kLuksan = {
    "LD_LBFGS",   "LD_VAR1",           "LD_VAR2",
    "LD_TNEWTON", "LD_TNEWTON_RESTART", "LD_TNEWTON_PRECOND",
    "LD_TNEWTON_PRECOND_RESTART"};

const std::string kMissing =
    "NLopt's Luksan solvers, which run LD_LBFGS, LD_VAR1, LD_VAR2 and the "
    "four LD_TNEWTON forms, are not in this build: it was configured with "
    "NLOPT_LUKSAN=OFF";

const std::string kReplacements =
    "The recommended replacements are NLOPT:LD_MMA and DLIB:BFGS, "
    "gradient-based local algorithms too";

}  // namespace

/* Pins: the build says it has no Luksan solvers; each NLopt algorithm that
 * runs one is refused, with the clause that says why and the replacements,
 * both registered; it is in no registry list and among the refused names
 * of the ALGO help; every other NLopt algorithm keeps its place (LD_MMA,
 * LD_SLSQP, LN_SBPLX), and the other refusals stay. */
TEST_CASE("A build without NLopt's Luksan solvers refuses the optimisers "
          "that run them", "[solvers][caps][refused][luksan]")
{
    CHECK_FALSE(nlopt_has_luksan());
    const std::vector<std::string> refused = refused_backend_names();
    for (const std::string& algo : kLuksan) {
        INFO(algo);
        CHECK(nlopt_runs_luksan(algo));
        REQUIRE(nlopt_luksan_missing(algo) != nullptr);
        CHECK(std::string(nlopt_luksan_missing(algo)) == kMissing);
        const char* reason = backend_refusal("NLOPT", algo);
        REQUIRE(reason != nullptr);
        CHECK(std::string(reason) == kMissing + ". " + kReplacements);
        CHECK_THROWS_WITH(optimizer_caps("NLOPT", algo),
                          "NLOPT:" + algo + " is refused: " + reason);
        CHECK_THROWS_WITH(reject_refused_backend("NLOPT", algo,
                                                 "the REFINE block"),
                          "the REFINE block: NLOPT:" + algo +
                              " is refused: " + reason);
        CHECK(find_optimizer_caps("NLOPT", algo) == nullptr);
        CHECK(std::find(refused.begin(), refused.end(), "NLOPT:" + algo) !=
              refused.end());
        /* The library is part of the key. */
        CHECK(backend_refusal("DLIB", algo) == nullptr);
    }
    CHECK(std::is_sorted(refused.begin(), refused.end()));
    CHECK(filter_optimizer_caps([](const OptimizerCaps& c) {
              return c.lib == "NLOPT" && nlopt_runs_luksan(c.algo);
          }).empty());

    for (const char* other : {"LD_MMA", "LD_CCSAQ", "LD_SLSQP", "LN_SBPLX"}) {
        INFO(other);
        CHECK_FALSE(nlopt_runs_luksan(other));
        CHECK(nlopt_luksan_missing(other) == nullptr);
        CHECK(backend_refusal("NLOPT", other) == nullptr);
        CHECK_NOTHROW(optimizer_caps("NLOPT", other));
    }
    CHECK_NOTHROW(optimizer_caps("DLIB", "BFGS"));
    CHECK(optimizer_caps("DLIB", "BFGS").is_gradient_based);
    CHECK(optimizer_caps("NLOPT", "LD_MMA").is_gradient_based);
    CHECK(backend_refusal("NLOPT", "LN_NEWUOA_BOUND") != nullptr);
    CHECK(std::find(refused.begin(), refused.end(),
                    "NLOPT:LN_NEWUOA_BOUND") != refused.end());

    std::size_t registered = 0;
    for (int i = 0; i < NLOPT_NUM_ALGORITHMS; ++i) {
        const char* name =
            nlopt_algorithm_to_string(static_cast<nlopt_algorithm>(i));
        if (!name || !name[0]) continue;
        INFO(name);
        const bool is_registered =
            find_optimizer_caps("NLOPT", name) != nullptr;
        const bool is_refused = backend_refusal("NLOPT", name) != nullptr;
        CHECK(is_registered != is_refused);
        if (is_registered) ++registered;
    }
    CHECK(registered > 20u);
}

/* Pins: the refusal of NLOPT_LD_LBFGS_NOCEDAL, which NLopt names but does
 * not implement, names replacements this build has, not NLOPT:LD_LBFGS.
 * Before the fix: "The recommended replacement is NLOPT:LD_LBFGS, NLopt's
 * L-BFGS" in every build. */
TEST_CASE("A build without NLopt's Luksan solvers names other replacements "
          "for NLOPT_LD_LBFGS_NOCEDAL", "[solvers][caps][refused][luksan]")
{
    const char* reason = backend_refusal("NLOPT", "NLOPT_LD_LBFGS_NOCEDAL");
    REQUIRE(reason != nullptr);
    CHECK_THAT(std::string(reason),
               Catch::StartsWith("NLopt 2.10 does not implement it") &&
               Catch::Contains("NLopt's L-BFGS, NLOPT:LD_LBFGS, is not in "
                               "this build: it is one of NLopt's Luksan "
                               "solvers, which a build configured with "
                               "NLOPT_LUKSAN=OFF leaves out. ") &&
               Catch::EndsWith(kReplacements));
}
