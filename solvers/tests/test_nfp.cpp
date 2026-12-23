// SPDX-License-Identifier: LGPL-2.1-or-later
#include "catch2/catch.hpp"
#include "scratch_tmpdir.h"

#include <tadah/solvers/dlib_adapter.h>
#include <tadah/solvers/gradient_provider.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/init_strategy.h>
#include <tadah/solvers/lammps_sim.h>
#include <tadah/solvers/optimizer_caps.h>
#include <tadah/core/context.h>

#include <atomic>
#include <cmath>
#include <dlib/matrix.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

/* HPO integration tests
 *
 * Full regression coverage of NFP_Host requires actual training data
 * (StructureDB files) which are not bundled with the source tree.
 * NFP_Host builds a Trainer, and so the descriptors, for every evaluation
 * (the descriptors have no in-place update); M_Core::reset_trained(), the
 * way to retrain a model in place, is tested in MODELS
 * (test_m_core_reset_trained.cpp).
 *
 * What belongs here when data is available
 * -----------------------------------------
 * 1. NFP_Host self-consistency test
 *    Run 5 iterations of HPO on a tiny dataset (e.g. 3 structures).
 *    For each best iteration recorded in best_outvar, load the
 *    corresponding best_pot from BestPots/ and verify that
 *    tadah-predict gives the same ERSQ as HPO reported.
 *    This is the integration-level regression for the RCUT prefilter bug.
 *
 * 2. flush_remaining() test
 *    Start HPO, interrupt at iteration N by throwing from the objective
 *    function, then call flush_remaining() and verify that all N results
 *    were written to the output files (no truncated output).
 *
 * 3. Standalone optimiser parser coverage
 *    Keep a self-contained config for DLIB:BFGS so the parser/validator
 *    contract stays locked down independently of larger integration data.
 */

namespace {

struct ScopedTempFile {
  std::filesystem::path path;

  explicit ScopedTempFile(const std::string& body)
  : path(solvers_test::unique_temp_path("tadah_nfp_", ".in"))
  {
    std::ofstream os(path);
    REQUIRE(os.good());
    os << body;
    os.close();
    REQUIRE(os.good());
  }

  ~ScopedTempFile() {
    std::error_code ec;
    std::filesystem::remove(path, ec);
  }
};

}  // namespace

TEST_CASE("ANNEAL capability help exposes corrected public contracts",
          "[solvers][anneal][help]")
{
    auto capture = [](const std::string& algo) {
        std::ostringstream out;
        std::streambuf* const old = std::cout.rdbuf(out.rdbuf());
        tadah::solvers::OptimizerSpec::print_caps("TADAH", algo);
        std::cout.rdbuf(old);
        return out.str();
    };

    /* The key listings are generated from the registry
     * (blueprint/anneal_keys.toml), so these checks pin the emitter
     * format and a few registry facts, not hand-written prose.
     * The help is text for a user: the keys a family does not read are
     * "refused" ("Dead knobs are hard errors" before the help was
     * rewritten), ANNEAL_PA lists none of the INIT_JITTER calibration keys
     * of ANNEAL_PT, which it refuses (it listed six, each "TADAH:ANNEAL_PA
     * accepts it and does not use it"), and no key's help gives history
     * (INIT_JITTER_LADDER OFF was "(pre-1.5.0 behaviour)"); the help says
     * what a key does, not what the reader is to do ("Adapts ...", not
     * "Adapt ..."; POPULATION is read by TADAH:ANNEAL_PA, not "use
     * TADAH:ANNEAL_PA"): these checks fail on the text before that
     * rewrite. The key texts are in full words, without shorthand
     * ("OFF = every slot uses the same sigma", "ANNEAL_PT INIT_MODE JITTER
     * AUTO measures at most ..." before the reference rendered them). */
    const std::string serial = capture("ANNEAL");
    CHECK(serial.find("PARAM T_INIT") != std::string::npos);
    /* The default in words of the registry (default_doc), with the token
     * the key takes ("(default auto)" before it). */
    CHECK(serial.find("PARAM CHAIN_LENGTH (default: AUTO, from MAXEVAL)")
          != std::string::npos);
    CHECK(serial.find("PARAM RT (default 0.85)") != std::string::npos);
    CHECK(serial.find("Keys it does not read are refused: STEP")
          != std::string::npos);
    CHECK(serial.find("POPULATION, which TADAH:ANNEAL_PA reads")
          != std::string::npos);

    const std::string pt = capture("ANNEAL_PT");
    CHECK(pt.find("PARAM SWAP_WINDOW (default 20)") != std::string::npos);
    CHECK(pt.find("PARAM STEP_MODE <FIXED|FROZEN|ADAPTIVE> (default FROZEN)")
          != std::string::npos);
    CHECK(pt.find("best-stall") != std::string::npos);
    CHECK(pt.find("With REPLICAS fixed") != std::string::npos);
    CHECK(pt.find("PARAM RT") == std::string::npos);
    CHECK(pt.find("OFF gives every replica the same displacement")
          != std::string::npos);
    CHECK(pt.find("pre-1.5.0") == std::string::npos);
    for (const char* doc :
         {"ON adapts the inner temperatures of the ladder",
          "ON stops the adaptation of the ladder once",
          "the largest number of dimensions measured",
          "the largest number of measured dimensions probed again",
          "Scales the first displacement of each replica"}) {
        INFO(doc);
        CHECK(pt.find(doc) != std::string::npos);
    }

    const std::string pa = capture("ANNEAL_PA");
    CHECK(pa.find("all-fail skips") != std::string::npos);
    CHECK(pa.find("POPULATION <R> population size") != std::string::npos);
    CHECK(pa.find("PARAM INIT_MODE <JITTER|UNIFORM> (default JITTER)")
          != std::string::npos);
    CHECK(pa.find("PARAM INIT_JITTER_") == std::string::npos);
    CHECK(pa.find("does not use it") == std::string::npos);
    CHECK(pa.find("driver") == std::string::npos);
}

TEST_CASE("HPO placeholder — see comments above for planned tests", "[solvers]")
{
    // No self-contained integration tests yet.
    SUCCEED();
}

TEST_CASE("NFPTargets accepts OPTIM WATOM with pair-triple input",
          "[solvers][watom][pair_triple][optim]")
{
    /* Regression for the stod-on-symbol crash: when WATOM is in
     * pair-triple format (`sym sym val ...`), NFPTargets::get_labels
     * must not call stod on the symbol tokens. arg_pos counts the
     * numeric (weight) entries only, so (1) selects the first triple's
     * value, (2) the second, etc. Bounds apply to that value. */
    ScopedTempFile input(R"(OPTIM WATOM (1) 0.1 5.0
OPTIMIZER
LIB DLIB
ALGO BFGS
MAXEVAL 5
ENDOPTIMIZER
)");

    tadah::core::Context ctx;
    ctx.add("ATOM", "C"); ctx.add("ATOM", "H");
    ctx.add("WATOM", "C"); ctx.add("WATOM", "H"); ctx.add("WATOM", 1.0);
    ctx.add("WATOM", "H"); ctx.add("WATOM", "H"); ctx.add("WATOM", 1.0);
    ctx.add("WATOM", "C"); ctx.add("WATOM", "C"); ctx.add("WATOM", 1.0);

    REQUIRE_NOTHROW(tadah::solvers::NFPTargets(ctx, input.path.string()));

    tadah::solvers::NFPTargets trg(ctx, input.path.string());
    REQUIRE(trg.optimap.count("WATOM") == 1);
    const auto& w = trg.optimap.at("WATOM");

    /* Pair-triple config keeps symbols at positions 0,1,3,4,6,7 and
     * weights at 2,5,8. (1) targets the first weight slot (idx 2). */
    REQUIRE(w.opt.size() == 9);
    CHECK(w.opt[0] == false);  // "C" symbol
    CHECK(w.opt[1] == false);  // "H" symbol
    CHECK(w.opt[2] == true);   // C-H weight — optimised
    CHECK(w.opt[3] == false);
    CHECK(w.opt[5] == false);  // H-H weight — not optimised
    CHECK(w.opt[8] == false);  // C-C weight — not optimised
    CHECK(w.lowbound[2] == Approx(0.1));
    CHECK(w.highbound[2] == Approx(5.0));
}

TEST_CASE("NFPTargets pair-triple WATOM with three OPTIM indices",
          "[solvers][watom][pair_triple][optim]")
{
    /* Optimise all three pair weights with the same bounds. Indices are
     * comma-separated inside the parens; arg_pos counts the numeric
     * (weight) entries only. (1,2,3) or the equivalent range (1-3)
     * selects the three weight slots. */
    ScopedTempFile input(R"(OPTIM WATOM (1-3) 0.1 5.0
OPTIMIZER
LIB DLIB
ALGO BFGS
MAXEVAL 5
ENDOPTIMIZER
)");

    tadah::core::Context ctx;
    ctx.add("ATOM", "C"); ctx.add("ATOM", "H");
    ctx.add("WATOM", "C"); ctx.add("WATOM", "H"); ctx.add("WATOM", 1.0);
    ctx.add("WATOM", "H"); ctx.add("WATOM", "H"); ctx.add("WATOM", 1.0);
    ctx.add("WATOM", "C"); ctx.add("WATOM", "C"); ctx.add("WATOM", 1.0);

    tadah::solvers::NFPTargets trg(ctx, input.path.string());
    const auto& w = trg.optimap.at("WATOM");
    REQUIRE(w.opt.size() == 9);
    CHECK(w.opt[2] == true);
    CHECK(w.opt[5] == true);
    CHECK(w.opt[8] == true);
    /* Symbol slots stay inactive. */
    CHECK(w.opt[0] == false);
    CHECK(w.opt[1] == false);
    CHECK(w.opt[3] == false);
    CHECK(w.opt[4] == false);
    CHECK(w.opt[6] == false);
    CHECK(w.opt[7] == false);
}

TEST_CASE("OPTIM FIXWEIGHT indices name model weights (mapped through FIXINDEX)",
          "[solvers][fixweight][optim]")
{
    /* FIXINDEX 4,1,7: slot 1 pins w4, slot 2 pins w1, slot 3 pins w7.
     * OPTIM FIXWEIGHT (7) selects the weight named 7, i.e. slot 3. */
    ScopedTempFile input(R"(OPTIM FIXWEIGHT (7) -1.0 1.0
OPTIMIZER
LIB DLIB
ALGO BFGS
MAXEVAL 5
ENDOPTIMIZER
)");

    tadah::core::Context ctx;
    ctx.add("FIXINDEX", "4,1,7");
    ctx.add("FIXWEIGHT", 0.4);
    ctx.add("FIXWEIGHT", 0.1);
    ctx.add("FIXWEIGHT", 0.7);

    tadah::solvers::NFPTargets trg(ctx, input.path.string());
    const auto& o = trg.optimap.at("FIXWEIGHT");
    REQUIRE(o.opt.size() == 3);
    CHECK(o.opt[0] == false);
    CHECK(o.opt[1] == false);
    CHECK(o.opt[2] == true);
    CHECK(o.lowbound[2] == Approx(-1.0));
    CHECK(o.highbound[2] == Approx(1.0));
    /* The label names the pinned MODEL WEIGHT (the OPTIM index), not the
     * slot: slot 3 pins weight 7. */
    REQUIRE(trg.spec.parameter_labels.size() == 1);
    CHECK(trg.spec.parameter_labels[0] == "FIXWEIGHT[7]");
    REQUIRE(trg.spec.space);
    CHECK(trg.spec.space->at(0).user_index == 7);
}

TEST_CASE("OPTIM FIXWEIGHT of FIXINDEX 1-K selects every slot",
          "[solvers][fixweight][optim]")
{
    /* FIXINDEX 1-K pins every weight, so weight index == slot, and
     * per-coefficient OPTIM lines select every slot. */
    ScopedTempFile input(R"(OPTIM FIXWEIGHT (1-5) -1.0 1.0
OPTIMIZER
LIB DLIB
ALGO BFGS
MAXEVAL 5
ENDOPTIMIZER
)");

    tadah::core::Context ctx;
    ctx.add("FIXINDEX", "1-5");
    for (int i = 0; i < 5; ++i) ctx.add("FIXWEIGHT", 0.1 * (i + 1));

    tadah::solvers::NFPTargets trg(ctx, input.path.string());
    const auto& o = trg.optimap.at("FIXWEIGHT");
    REQUIRE(o.opt.size() == 5);
    for (size_t i = 0; i < 5; ++i) CHECK(o.opt[i] == true);
    REQUIRE(trg.spec.parameter_labels.size() == 5);
    CHECK(trg.spec.parameter_labels[0] == "FIXWEIGHT[1]");
    CHECK(trg.spec.parameter_labels[4] == "FIXWEIGHT[5]");
}

TEST_CASE("OPTIM FIXWEIGHT rejects weights not pinned by FIXINDEX",
          "[solvers][fixweight][optim]")
{
    ScopedTempFile input(R"(OPTIM FIXWEIGHT (3) -1.0 1.0
OPTIMIZER
LIB DLIB
ALGO BFGS
MAXEVAL 5
ENDOPTIMIZER
)");

    tadah::core::Context ctx;
    ctx.add("FIXINDEX", "4,1");
    ctx.add("FIXWEIGHT", 0.4);
    ctx.add("FIXWEIGHT", 0.1);

    /* Before the fix: "weight 3 is not pinned by FIXINDEX (4,1). ...". */
    REQUIRE_THROWS_WITH(tadah::solvers::NFPTargets(ctx, input.path.string()),
                        Catch::Contains("OPTIM FIXWEIGHT (3): coefficient 3 "
                                        "is not in FIXINDEX (4,1)"));
}

TEST_CASE("OPTIM FIXWEIGHT without FIXINDEX in the training config throws",
          "[solvers][fixweight][optim]")
{
    ScopedTempFile input(R"(OPTIM FIXWEIGHT (1) -1.0 1.0
OPTIMIZER
LIB DLIB
ALGO BFGS
MAXEVAL 5
ENDOPTIMIZER
)");

    tadah::core::Context ctx;
    ctx.add("FIXWEIGHT", 0.4);

    REQUIRE_THROWS_WITH(tadah::solvers::NFPTargets(ctx, input.path.string()),
                        Catch::Contains("requires FIXINDEX"));
}

TEST_CASE("OPTIM WEIGHTS is rejected with a FIXWEIGHT hint",
          "[solvers][fixweight][optim]")
{
    ScopedTempFile input(R"(OPTIM WEIGHTS (1) -1.0 1.0
OPTIMIZER
LIB DLIB
ALGO BFGS
MAXEVAL 5
ENDOPTIMIZER
)");

    tadah::core::Context ctx;
    ctx.add("WEIGHTS", 0.4);

    /* Before the fix: "OPTIM WEIGHTS is not a valid search target: the
     * linear WEIGHTS are re-fitted ... a silent no-op. ...". */
    REQUIRE_THROWS_WITH(tadah::solvers::NFPTargets(ctx, input.path.string()),
                        Catch::Contains("OPTIM WEIGHTS: WEIGHTS holds the "
                                        "coefficients each evaluation fits") &&
                        Catch::Contains("OPTIM FIXWEIGHT (<coefficient>)"));
}

TEST_CASE("HPO parses standalone DLIB BFGS optimizer blocks",
          "[solvers][optim][dlib][bfgs]")
{
    ScopedTempFile input(R"(OPTIMIZER
LIB DLIB
ALGO BFGS
MAXEVAL 25
PARAM fd_step 1e-6
PARAM tol_gradinf 1e-5
ENDOPTIMIZER
)");

    tadah::core::Context ctx;
    tadah::solvers::NFPTargets trg(ctx, input.path.string());

    CHECK(trg.spec.lib == "DLIB");
    CHECK(trg.spec.algo == "BFGS");
    REQUIRE(trg.spec.stop.maxeval.has_value());
    CHECK(*trg.spec.stop.maxeval == 25u);
    REQUIRE(trg.spec.param.count("fd_step") == 1);
    CHECK(trg.spec.param.at("fd_step") == Approx(1.0e-6));
    REQUIRE(trg.spec.param.count("tol_gradinf") == 1);
    CHECK(trg.spec.param.at("tol_gradinf") == Approx(1.0e-5));
}

TEST_CASE("DLIB BFGS validator rejects INNER blocks",
          "[solvers][optim][dlib][bfgs][validation]")
{
    tadah::solvers::OptimizerSpec sp;
    sp.lib = "DLIB";
    sp.algo = "BFGS";
    sp.low = {-1.0, -2.0};
    sp.high = {1.0, 2.0};
    sp.is_int = {false, false};
    sp.optim_init = {{0.0, 0.5}};
    sp.inner = std::make_unique<tadah::solvers::OptimizerSpec>();
    sp.inner->lib = "NLOPT";
    sp.inner->algo = "LN_BOBYQA";

    CHECK_THROWS_WITH(tadah::solvers::detail::validate_dlib_bfgs_spec(sp),
                      Catch::Contains("standalone algorithm") &&
                      Catch::Contains("INNER"));
}

TEST_CASE("DLIB BFGS validator accepts standalone bounded specs",
          "[solvers][optim][dlib][bfgs][validation]")
{
    tadah::solvers::OptimizerSpec sp;
    sp.lib = "DLIB";
    sp.algo = "BFGS";
    sp.low = {-1.0, -2.0};
    sp.high = {1.0, 2.0};
    sp.is_int = {false, false};
    sp.optim_init = {{0.0, 0.5}};
    sp.stop.maxeval = 10;
    sp.param["fd_step"] = 1.0e-6;

    CHECK_NOTHROW(tadah::solvers::detail::validate_dlib_bfgs_spec(sp));
}

TEST_CASE("HPO parses INIT block",
          "[solvers][optim][init_strategy]")
{
    ScopedTempFile input(R"(OPTIMIZER
INIT
  STRATEGY CONFIG
  STRATEGY RANDOM 4
  K_TOTAL 4
  SEED 12345
  WARM_ON_MISMATCH skip
ENDINIT
STRATEGY
  TYPE PLAIN
  LIB DLIB
  ALGO BFGS
  MAXEVAL 25
ENDSTRATEGY
ENDOPTIMIZER
)");
    /* K_TOTAL 4 caps the 5 points of CONFIG and RANDOM 4 (K_TOTAL 5, which
     * capped nothing, is refused: "K_TOTAL that caps nothing, K_TOTAL 0 and
     * METHOD RANDOM 0 are refused at their line"). */
    tadah::core::Context ctx;
    tadah::solvers::NFPTargets trg(ctx, input.path.string());

    const auto& isp = trg.spec.init_strategy_spec;
    REQUIRE(isp.chain.size() == 2);
    CHECK(isp.chain[0].method == "CONFIG");
    CHECK(isp.chain[1].method == "RANDOM");
    REQUIRE(isp.chain[1].args.size() == 1);
    CHECK(isp.chain[1].args[0] == "4");
    REQUIRE(isp.k_total.has_value());
    CHECK(*isp.k_total == 4u);
    REQUIRE(isp.seed.has_value());
    CHECK(*isp.seed == 12345u);
    CHECK(isp.warm_on_mismatch == "skip");
}

TEST_CASE("HPO INCLUDE_CONFIG keyword is rejected with a helpful message",
          "[solvers][optim][init_strategy]")
{
    /* INCLUDE_CONFIG was removed: the in-config point is included only
     * when the INIT block lists `METHOD CONFIG`. The old keyword fails with
     * a message pointing at METHOD CONFIG (the canonical INIT keyword)
     * rather than a generic "unknown key" error.
     * Pins: the message states the rule without history or reader address
     * ("is now included only when you list ...; omit it ...").
     * Before the fix: it said "now", "you" and "omit it". */
    ScopedTempFile input(R"(OPTIMIZER
INIT
  INCLUDE_CONFIG false
ENDINIT
STRATEGY
  TYPE PLAIN
  LIB DLIB
  ALGO BFGS
ENDSTRATEGY
ENDOPTIMIZER
)");
    tadah::core::Context ctx;
    bool caught = false;
    std::string msg;
    try {
        tadah::solvers::NFPTargets trg(ctx, input.path.string());
    } catch (const std::exception& e) {
        caught = true;
        msg = e.what();
    }
    CHECK(caught);
    CHECK(msg.find("METHOD CONFIG") != std::string::npos);
    CHECK_THAT(msg, Catch::Contains(
        "'INCLUDE_CONFIG' was removed from the grammar: the values "
        "of the training configuration for the search parameters are a "
        "starting point only when the INIT block has a `METHOD CONFIG` "
        "line."));
    CHECK_THAT(msg, !Catch::Contains(" now ") && !Catch::Contains("you"));
}

TEST_CASE("HPO WARM_ON_MISMATCH rejects invalid values",
          "[solvers][optim][init_strategy]")
{
    ScopedTempFile bad(R"(OPTIMIZER
INIT
  WARM_ON_MISMATCH bogus
ENDINIT
STRATEGY
  TYPE PLAIN
  LIB DLIB
  ALGO BFGS
ENDSTRATEGY
ENDOPTIMIZER
)");
    tadah::core::Context ctx;
    CHECK_THROWS(tadah::solvers::NFPTargets(ctx, bad.path.string()));
}

TEST_CASE("HPO unknown INIT.STRATEGY method is rejected at resolve time",
          "[solvers][optim][init_strategy]")
{
    ScopedTempFile input(R"(OPTIMIZER
INIT
  STRATEGY BOGUS
ENDINIT
STRATEGY
  TYPE PLAIN
  LIB DLIB
  ALGO BFGS
ENDSTRATEGY
ENDOPTIMIZER
)");
    tadah::core::Context ctx;
    CHECK_THROWS(tadah::solvers::NFPTargets(ctx, input.path.string()));
}

TEST_CASE("HPO ConfigInitStrategy reproduces empty-spec defaults",
          "[solvers][optim][init_strategy]")
{
    /* No OPTIM lines → bounds are empty → ConfigInitStrategy returns
     * exactly one zero-dimensional point. */
    ScopedTempFile input(R"(OPTIMIZER
STRATEGY
  TYPE PLAIN
  LIB DLIB
  ALGO BFGS
ENDSTRATEGY
ENDOPTIMIZER
)");
    tadah::core::Context ctx;
    tadah::solvers::NFPTargets trg(ctx, input.path.string());
    REQUIRE(trg.spec.optim_init.size() == 1);
    CHECK(trg.spec.optim_init.front().empty());
}

TEST_CASE("HPO parser accepts ROOT-level keys after ENDOPTIMIZER",
          "[solvers][parser][regression]")
{
    /* Regression for the post-STRATEGY-rewrite bug where ROOT-level keys
     * (LOSS, FAILSCORE, OUTPUT, BOUTPUT, DIGITS, OPTIM, PC_*, BDUMP)
     * threw `unknown key '<X>' in this block`. The parser's fall-through
     * guard had become `if (block == OUTER) { fall through }` (matching
     * only the OPTIMIZER scope), so once `ENDOPTIMIZER` set
     * `block = ROOT`, every subsequent ROOT-level key hit the catch-all
     * throw before reaching its handler. Real-world target files (every
     * one with a top-level key after its OPTIMIZER block) failed to
     * parse with `Error on line N: unknown key 'LOSS' in this block`.
     *
     * This test exercises the most common ROOT-level keys to ensure
     * they all parse without throwing. */
    ScopedTempFile input(R"(OPTIMIZER
STRATEGY
  TYPE PLAIN
  LIB DLIB
  ALGO BFGS
  MAXEVAL 6
ENDSTRATEGY
ENDOPTIMIZER

LOSS L2
FAILSCORE 1e16
OUTPUT 1
BOUTPUT 1
DIGITS 6

PC_ERMSE 0 0.0001
PC_FRMSE 0 1
)");
    tadah::core::Context ctx;
    /* Pre-fix: this throws.  Post-fix: parses cleanly. */
    CHECK_NOTHROW(tadah::solvers::NFPTargets(ctx, input.path.string()));
}

TEST_CASE("HPO parser still rejects unknown keys inside OPTIMIZER blocks",
          "[solvers][parser][regression]")
{
    /* Companion check: keys that genuinely have no home should still
     * error at parse time, not silently fall through to the ROOT
     * handler (where they would also fail, but with a less specific
     * "unknown key" message). */
    SECTION("unknown key inside STRATEGY") {
        ScopedTempFile input(R"(OPTIMIZER
STRATEGY
  TYPE PLAIN
  LIB DLIB
  ALGO BFGS
  BOGUS_KEY 42
ENDSTRATEGY
ENDOPTIMIZER
)");
        tadah::core::Context ctx;
        CHECK_THROWS(tadah::solvers::NFPTargets(ctx, input.path.string()));
    }
    SECTION("unknown key inside INIT") {
        ScopedTempFile input(R"(OPTIMIZER
INIT
  STRATEGY RANDOM 1
  BOGUS_KEY 42
ENDINIT
STRATEGY
  TYPE PLAIN
  LIB DLIB
  ALGO BFGS
ENDSTRATEGY
ENDOPTIMIZER
)");
        tadah::core::Context ctx;
        CHECK_THROWS(tadah::solvers::NFPTargets(ctx, input.path.string()));
    }
    SECTION("unknown key inside NOISE") {
        ScopedTempFile input(R"(OPTIMIZER
NOISE
  BOGUS_KEY 42
ENDNOISE
STRATEGY
  TYPE PLAIN
  LIB DLIB
  ALGO BFGS
ENDSTRATEGY
ENDOPTIMIZER
)");
        tadah::core::Context ctx;
        CHECK_THROWS(tadah::solvers::NFPTargets(ctx, input.path.string()));
    }
}

TEST_CASE("LammpsSim validates dynamic varloss and outvar names built from --invar values",
          "[solvers][lammps_sim][dynamic_vars]")
{
    ScopedTempFile script(R"(
variable P_GPa equal ${P}
variable P_is_zero equal abs(v_P_GPa) < 1.0e-12
variable P_int equal round(v_P_GPa)
variable P_is_integer equal abs(v_P_GPa-v_P_int) < 1.0e-12
variable P_mGPa equal round(v_P_GPa*1000.0)
variable P_int_str format P_int %.0f
variable P_mGPa_str format P_mGPa %.0f

if "${P_is_zero} != 0" then "variable quantity string E" else "variable quantity string H"
if "${P_is_integer} != 0" then "variable Ptag string ${P_int_str}" else "variable Ptag string ${P_mGPa_str}mGPa"

variable a0 equal $(lx)
clear

if "${phase} == fcc" then "jump SELF phase_fcc"
if "${phase} == hcp" then "jump SELF phase_hcp"

label phase_fcc
variable dummy equal v_a0
jump SELF finalize

label phase_hcp
variable dummy equal v_a0
jump SELF finalize

label finalize
variable d${quantity}_${phase}_bcc_${Ptag} equal v_dummy-v_a0
variable pen_${phase}_P${Ptag} equal v_d${quantity}_${phase}_bcc_${Ptag}
)");

    SECTION("integer pressure preserves legacy P0 names") {
        std::string cmd = "--script " + script.path.string() +
                          " --varloss pen_fcc_P0 0.0 100 --invar P 0 --invar phase fcc --outvar dE_fcc_bcc_0";
        CHECK_NOTHROW(tadah::solvers::LammpsSim(cmd, "1", 1.0e16, tadah::LossFunction{}));
    }

    SECTION("non-integer pressure resolves milli-GPa dynamic names") {
        std::string cmd = "--script " + script.path.string() +
                          " --varloss pen_fcc_P12500mGPa 0.0 100 --invar P 12.5 --invar phase fcc --outvar dH_fcc_bcc_12500mGPa";
        CHECK_NOTHROW(tadah::solvers::LammpsSim(cmd, "1", 1.0e16, tadah::LossFunction{}));
    }
}

TEST_CASE("LammpsSim still rejects dynamically-resolved variables with wrong style",
          "[solvers][lammps_sim][dynamic_vars][validation]")
{
    ScopedTempFile script(R"(
variable P_GPa equal ${P}
variable P_is_zero equal abs(v_P_GPa) < 1.0e-12
variable P_int equal round(v_P_GPa)
variable P_is_integer equal abs(v_P_GPa-v_P_int) < 1.0e-12
variable P_mGPa equal round(v_P_GPa*1000.0)
variable P_int_str format P_int %.0f
variable P_mGPa_str format P_mGPa %.0f

if "${P_is_zero} != 0" then "variable quantity string E" else "variable quantity string H"
if "${P_is_integer} != 0" then "variable Ptag string ${P_int_str}" else "variable Ptag string ${P_mGPa_str}mGPa"

variable d${quantity}_${phase}_bcc_${Ptag} equal 1.23
variable pen_${phase}_P${Ptag} string nope
)");

    std::string cmd = "--script " + script.path.string() +
                      " --varloss pen_fcc_P0 0.0 100 --invar P 0 --invar phase fcc --outvar dE_fcc_bcc_0";

    CHECK_THROWS_WITH(tadah::solvers::LammpsSim(cmd, "1", 1.0e16, tadah::LossFunction{}),
                      Catch::Contains("pen_fcc_P0") && Catch::Contains("style 'string'"));
}

TEST_CASE("LammpsSim validation does not eagerly evaluate formula substitutions",
          "[solvers][lammps_sim][validation]")
{
    ScopedTempFile script(R"(
clear
units metal
dimension 3
boundary f f f
atom_style atomic

region box block -10 10 -10 10 -10 10
create_box 1 box
create_atoms 1 single 0 0 0

compute eng all pe/atom
compute eatoms all reduce sum c_eng
run 0

variable tmp equal c_eatoms
variable Eiso equal ${tmp}

clear
units metal
dimension 3
boundary p p p
atom_style atomic

lattice bcc ${hot_a0}
region box block 0 4 0 4 0 4 units lattice
create_box 1 box
create_atoms 1 region box

compute eng all pe/atom
compute eatoms all reduce sum c_eng

variable lxnow equal lx
variable a0 equal ${lxnow}/4.0
variable Ecoh equal 0.0
)");

    std::string cmd = "--script " + script.path.string() +
                      " --varloss Ecoh 8.10 800 --invar hot_a0 3.30";

    CHECK_NOTHROW(tadah::solvers::LammpsSim(cmd, "1", 1.0e16, tadah::LossFunction{}));
}

TEST_CASE("HPO parses GRAD_STRATEGY",
          "[solvers][optim][grad_strategy][parse]")
{
    /* default (unset) */
    {
        ScopedTempFile input(R"(OPTIMIZER
LIB DLIB
ALGO BFGS
MAXEVAL 5
ENDOPTIMIZER
)");
        tadah::core::Context ctx;
        tadah::solvers::NFPTargets trg(ctx, input.path.string());
        CHECK_FALSE(trg.spec.grad_strategy.has_value());
    }
    /* NUMERICAL */
    {
        ScopedTempFile input(R"(OPTIMIZER
LIB DLIB
ALGO BFGS
GRAD_STRATEGY NUMERICAL
MAXEVAL 5
ENDOPTIMIZER
)");
        tadah::core::Context ctx;
        tadah::solvers::NFPTargets trg(ctx, input.path.string());
        REQUIRE(trg.spec.grad_strategy.has_value());
        CHECK(*trg.spec.grad_strategy == tadah::solvers::GradStrategy::Numerical);
    }
    /* ANALYTICAL */
    {
        ScopedTempFile input(R"(OPTIMIZER
LIB DLIB
ALGO BFGS
GRAD_STRATEGY ANALYTICAL
MAXEVAL 5
ENDOPTIMIZER
)");
        tadah::core::Context ctx;
        tadah::solvers::NFPTargets trg(ctx, input.path.string());
        REQUIRE(trg.spec.grad_strategy.has_value());
        CHECK(*trg.spec.grad_strategy == tadah::solvers::GradStrategy::Analytical);
    }
    /* HYBRID */
    {
        ScopedTempFile input(R"(OPTIMIZER
LIB DLIB
ALGO BFGS
GRAD_STRATEGY HYBRID
MAXEVAL 5
ENDOPTIMIZER
)");
        tadah::core::Context ctx;
        tadah::solvers::NFPTargets trg(ctx, input.path.string());
        REQUIRE(trg.spec.grad_strategy.has_value());
        CHECK(*trg.spec.grad_strategy == tadah::solvers::GradStrategy::Hybrid);
    }
    /* AUTODIFF — an early keyword, removed with a tailored
     * migration message pointing at ANALYTICAL/HYBRID. */
    {
        ScopedTempFile input(R"(OPTIMIZER
LIB DLIB
ALGO BFGS
GRAD_STRATEGY AUTODIFF
MAXEVAL 5
ENDOPTIMIZER
)");
        tadah::core::Context ctx;
        CHECK_THROWS_WITH(tadah::solvers::NFPTargets(ctx, input.path.string()),
                          Catch::Contains("AUTODIFF") &&
                          Catch::Contains("ANALYTICAL"));
    }
    /* invalid */
    {
        ScopedTempFile input(R"(OPTIMIZER
LIB DLIB
ALGO BFGS
GRAD_STRATEGY BOGUS
MAXEVAL 5
ENDOPTIMIZER
)");
        tadah::core::Context ctx;
        CHECK_THROWS_WITH(tadah::solvers::NFPTargets(ctx, input.path.string()),
                          Catch::Contains("GRAD_STRATEGY"));
    }
}

/* =========================================================================
 * GradientProvider tests — exercise the unified gradient seam against a
 * stub host. These cover finite-difference parity vs. analytic, MAXEVAL
 * accounting, bad-eval propagation, and the ANALYTICAL/HYBRID dispatch.
 * ========================================================================= */

namespace {
using DlibVec = dlib::matrix<double, 0, 1>;

/* Stub host: f(x, y) = sin(x) + y².
 * Gradient at (x, y) = (cos(x), 2y). */
struct StubHostSinXY2 {
    mutable std::atomic<unsigned long> call_count{0};
    double operator()(const DlibVec& x) const {
        call_count.fetch_add(1);
        return std::sin(x(0)) + x(1) * x(1);
    }
};

/* Stub host that is non-finite at one specific point — used to test
 * bad-eval propagation (gradient returns false). */
struct StubHostBadAtOrigin {
    double operator()(const DlibVec& x) const {
        if (std::abs(x(0)) < 1e-9 && std::abs(x(1)) < 1e-9)
            return std::numeric_limits<double>::quiet_NaN();
        return x(0) * x(0) + x(1) * x(1);
    }
};

tadah::solvers::OptimizerSpec make_provider_test_spec() {
    tadah::solvers::OptimizerSpec sp;
    sp.lib  = "DLIB";
    sp.algo = "BFGS";
    sp.low  = {-5.0, -5.0};
    sp.high = { 5.0,  5.0};
    sp.is_int = {false, false};
    sp.log_scaled = {false, false};   // sp.out is identity
    return sp;
}
}  // namespace

/* NUMERICAL and HYBRID take their finite differences in Tadah
 * (fd_stencil.h), with either step rule. */
TEST_CASE("GradientProvider Numerical matches analytic on f=sin(x)+y^2",
          "[solvers][grad_provider][parity]")
{
    auto sp = make_provider_test_spec();
    StubHostSinXY2 host;
    std::atomic<unsigned long> counter{0};

    auto gp = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, /*maxeval=*/0);

    DlibVec x;
    x.set_size(2);
    x(0) = 1.0;
    x(1) = 0.5;

    /* Cost parity. */
    const double y = gp.cost(x);
    CHECK(y == Approx(std::sin(1.0) + 0.25));

    /* Gradient parity vs. analytic d/dx (sin(x)+y²) = (cos(x), 2y). */
    DlibVec g;
    REQUIRE(gp.gradient(x, g));
    REQUIRE(g.size() == 2);
    CHECK(g(0) == Approx(std::cos(1.0)).margin(1e-6));
    CHECK(g(1) == Approx(1.0)         .margin(1e-6));
}

TEST_CASE("GradientProvider Numerical respects MAXEVAL",
          "[solvers][grad_provider][maxeval]")
{
    auto sp = make_provider_test_spec();
    StubHostSinXY2 host;
    std::atomic<unsigned long> counter{0};
    const unsigned long cap = 3;

    auto gp = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, cap);

    DlibVec x;
    x.set_size(2);
    x(0) = 1.0;
    x(1) = 0.5;

    /* Two cost calls + at least one gradient (which would normally need
     * 2*N=4 cost calls under CENTRAL diff). With MAXEVAL=3, at least
     * the second cost or the gradient must signal exhaustion. */
    CHECK(std::isfinite(gp.cost(x)));   // counter -> 1
    CHECK(std::isfinite(gp.cost(x)));   // counter -> 2
    CHECK(std::isfinite(gp.cost(x)));   // counter -> 3

    /* Counter is now at the cap; further cost returns +inf. */
    CHECK_FALSE(std::isfinite(gp.cost(x)));
    CHECK(counter.load() <= cap + 1);  // tolerate one race-window overshoot

    /* Gradient hits the cap (returns false) without spawning further
     * host calls beyond the gate. */
    DlibVec g;
    CHECK_FALSE(gp.gradient(x, g));
}

TEST_CASE("GradientProvider Numerical propagates non-finite host eval",
          "[solvers][grad_provider][bad_eval]")
{
    auto sp = make_provider_test_spec();
    StubHostBadAtOrigin host;
    std::atomic<unsigned long> counter{0};

    auto gp = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, /*maxeval=*/0);

    DlibVec x;
    x.set_size(2);
    x(0) = 0.0;
    x(1) = 0.0;

    /* Cost at the bad point returns +inf. */
    CHECK_FALSE(std::isfinite(gp.cost(x)));

    /* Gradient at the bad point returns false (the loss at the centre is
     * not finite). */
    DlibVec g;
    CHECK_FALSE(gp.gradient(x, g));
}

TEST_CASE("GradientProvider Analytical without callback throws wiring error",
          "[solvers][grad_provider][analytical]")
{
    auto sp = make_provider_test_spec();
    sp.grad_strategy = tadah::solvers::GradStrategy::Analytical;
    StubHostSinXY2 host;
    std::atomic<unsigned long> counter{0};

    /* No analytical_grad_fn passed -> the gradient lambda must throw a
     * wiring-error diagnostic, not silently fall back. */
    auto gp = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, /*maxeval=*/0);

    DlibVec x; x.set_size(2); x(0)=1.0; x(1)=0.5;
    CHECK(std::isfinite(gp.cost(x)));
    DlibVec g;
    CHECK_THROWS_WITH(gp.gradient(x, g),
                      Catch::Contains("ANALYTICAL") &&
                      Catch::Contains("internal wiring"));
}

TEST_CASE("GradientProvider Analytical with full callback matches analytic",
          "[solvers][grad_provider][analytical][parity]")
{
    auto sp = make_provider_test_spec();
    sp.grad_strategy = tadah::solvers::GradStrategy::Analytical;
    StubHostSinXY2 host;
    std::atomic<unsigned long> counter{0};

    /* Callback fills both indices analytically: d/dx (sin(x)+y²) = (cos x, 2y). */
    auto agf = [](const DlibVec& x, DlibVec& g, std::vector<int>& nfd) -> bool {
        g.set_size(2);
        g(0) = std::cos(x(0));
        g(1) = 2.0 * x(1);
        (void)nfd;  // empty
        return true;
    };

    auto gp = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, /*maxeval=*/0, agf);

    DlibVec x; x.set_size(2); x(0)=1.0; x(1)=0.5;
    DlibVec g;
    REQUIRE(gp.gradient(x, g));
    CHECK(g(0) == Approx(std::cos(1.0)).margin(1e-12));
    CHECK(g(1) == Approx(1.0)         .margin(1e-12));
    /* One eval counted for the entire analytical pass. */
    CHECK(counter.load() == 1u);
}

/* Pins: under GRAD_STRATEGY ANALYTICAL a parameter left to finite
 * differences at a point the host trained throws, naming the parameter by
 * its label (OptimizerSpec::parameter_labels, the KEY[n] of the journal:
 * "(SGRID2B[1])"), or by its dimension where the spec has no labels (a
 * spec built outside the parser: "(dim[2])"), the causes and HYBRID.
 * Before the fix: the message named the index of the optimiser's vector,
 * "(indices: [1])", for both. */
TEST_CASE("GradientProvider Analytical with leftover needs_fd throws strict diagnostic",
          "[solvers][grad_provider][analytical][strict]")
{
    auto sp = make_provider_test_spec();
    sp.grad_strategy = tadah::solvers::GradStrategy::Analytical;
    StubHostSinXY2 host;
    std::atomic<unsigned long> counter{0};

    /* Callback fills index 0 but punts index 1 onto needs_fd. Strict
     * Analytical mode must throw, naming the missing parameter. */
    auto agf = [](const DlibVec& x, DlibVec& g, std::vector<int>& nfd) -> bool {
        g.set_size(2);
        g(0) = std::cos(x(0));
        g(1) = 0.0;        // placeholder
        nfd.push_back(1);
        return true;
    };

    auto gp = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, /*maxeval=*/0, agf);

    DlibVec x; x.set_size(2); x(0)=1.0; x(1)=0.5;
    DlibVec g;
    /* The message names the parameter and the possible causes, and points
     * at HYBRID; it used to send the user to a "dtheta_registry" that does
     * not exist. */
    CHECK_THROWS_WITH(gp.gradient(x, g),
                      Catch::Contains("ANALYTICAL") &&
                      Catch::Contains("HYBRID") &&
                      Catch::Contains("no analytical gradient for 1 "
                                      "parameter at this point (dim[2]): ") &&
                      !Catch::Contains("indices") &&
                      Catch::Contains("a loss term") &&
                      /* (it ended "... point. Use GRAD_STRATEGY=HYBRID to
                       * fill these with finite differences.") */
                      Catch::EndsWith("point; GRAD_STRATEGY HYBRID fills "
                                      "these with finite differences.") &&
                      !Catch::Contains("dtheta_registry"));

    /* The labels of a parsed spec. */
    sp.parameter_labels = {"CGRID2B[1]", "SGRID2B[1]"};
    auto labelled = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, /*maxeval=*/0, agf);
    CHECK_THROWS_WITH(labelled.gradient(x, g),
                      Catch::Contains("no analytical gradient for 1 "
                                      "parameter at this point (SGRID2B[1]): ") &&
                      !Catch::Contains("indices"));
}

TEST_CASE("GradientProvider Hybrid runs masked FD on needs_fd indices",
          "[solvers][grad_provider][hybrid][parity]")
{
    auto sp = make_provider_test_spec();
    sp.grad_strategy = tadah::solvers::GradStrategy::Hybrid;
    StubHostSinXY2 host;
    std::atomic<unsigned long> counter{0};

    /* Callback fills index 0 analytically, punts index 1 to FD. */
    auto agf = [](const DlibVec& x, DlibVec& g, std::vector<int>& nfd) -> bool {
        g.set_size(2);
        g(0) = std::cos(x(0));
        g(1) = 0.0;        // placeholder
        nfd.push_back(1);
        return true;
    };

    auto gp = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, /*maxeval=*/0, agf);

    DlibVec x; x.set_size(2); x(0)=1.0; x(1)=0.5;
    DlibVec g;
    REQUIRE(gp.gradient(x, g));
    CHECK(g(0) == Approx(std::cos(1.0)).margin(1e-12));
    /* FD on index 1 with default fd_step=1e-6 hits 2y = 1.0 to FD precision. */
    CHECK(g(1) == Approx(1.0).margin(1e-5));
    /* 1 (the loss at the point, which gradient() evaluates first: its kind
     * decides every difference) + 1 (analytical pass) + 2 (central-diff for
     * index 1) = 4. Before the fix: 3, without the loss at the point. */
    CHECK(counter.load() == 4u);
}

TEST_CASE("GradientProvider Hybrid respects MAXEVAL on FD pass",
          "[solvers][grad_provider][hybrid][maxeval]")
{
    auto sp = make_provider_test_spec();
    sp.grad_strategy = tadah::solvers::GradStrategy::Hybrid;
    StubHostSinXY2 host;
    std::atomic<unsigned long> counter{0};

    auto agf = [](const DlibVec& x, DlibVec& g, std::vector<int>& nfd) -> bool {
        g.set_size(2);
        g(0) = std::cos(x(0));
        g(1) = 0.0;
        nfd.push_back(1);
        return true;
    };

    /* Cap = 2: the loss at the point and the analytical pass consume them;
     * no FD sample fits before the cap → gradient returns false (graceful
     * termination).
     * Before the fix: passes as well (a pin; the analytical pass and one of
     * the two FD samples consumed the cap: gradient() did not evaluate the
     * loss at the point first). */
    auto gp = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, /*maxeval=*/2, agf);

    DlibVec x; x.set_size(2); x(0)=1.0; x(1)=0.5;
    DlibVec g;
    CHECK_FALSE(gp.gradient(x, g));
}

TEST_CASE("GradientProvider Hybrid takes finite differences on every "
          "parameter when none has an analytical derivative",
          "[solvers][grad_provider][hybrid][all_fd]")
{
    auto sp = make_provider_test_spec();
    sp.grad_strategy = tadah::solvers::GradStrategy::Hybrid;
    StubHostSinXY2 host;
    std::atomic<unsigned long> counter{0};

    /* Callback returns success but routes EVERY index to needs_fd -- a
     * setup the analytical gradient does not cover (OALGO other than 4,
     * FIXINDEX, ...), a candidate rejected before training, a PC_LAMMPS
     * chain that failed. HYBRID skipped the finite differences there and
     * returned g = 0, so DLIB:BFGS ended COMPLETED at its start after two
     * evaluations (data/ta/target_files/dlib_bfgs.hpo without its
     * PC_LAMMPS line, GRAD_STRATEGY HYBRID).
     * The fix: difference every parameter, as the host's journal line
     * already said it would. */
    auto agf = [](const DlibVec& x, DlibVec& g, std::vector<int>& nfd) -> bool {
        g.set_size(2);
        g(0) = 0.0;
        g(1) = 0.0;
        nfd.push_back(0);
        nfd.push_back(1);
        (void)x;
        return true;
    };

    auto gp = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, /*maxeval=*/0, agf);

    DlibVec x; x.set_size(2); x(0)=1.0; x(1)=0.5;
    DlibVec g;
    REQUIRE(gp.gradient(x, g));
    CHECK(g(0) == Approx(std::cos(1.0)).margin(1e-6));
    CHECK(g(1) == Approx(1.0).margin(1e-6));
    /* The loss at the point and the central pair of each parameter: an
     * analytical pass that formed no component is no evaluation. Before
     * the fix: 5, without the loss at the point; then 6, the pass counted
     * though it formed nothing. */
    CHECK(counter.load() == 5u);
}

TEST_CASE("GradientProvider Hybrid without callback throws wiring error",
          "[solvers][grad_provider][hybrid]")
{
    auto sp = make_provider_test_spec();
    sp.grad_strategy = tadah::solvers::GradStrategy::Hybrid;
    StubHostSinXY2 host;
    std::atomic<unsigned long> counter{0};

    auto gp = tadah::solvers::make_gradient_provider<DlibVec, void>(
        sp, host, &counter, /*maxeval=*/0);

    DlibVec x; x.set_size(2); x(0)=1.0; x(1)=0.5;
    DlibVec g;
    CHECK_THROWS_WITH(gp.gradient(x, g),
                      Catch::Contains("HYBRID") &&
                      Catch::Contains("internal wiring"));
}

