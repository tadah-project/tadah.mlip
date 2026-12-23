// SPDX-License-Identifier: LGPL-2.1-or-later
// F2: knot-family RCUT auto-derivation in the HPO loop.
//  * detail::apply_knot_rcut_derivation — per-eval re-derivation hook
//  * detail::nn_safe_rcutmax — one-time NN cutoff incl. knot-grid bounds
//  * validate_nfp_setup — startup normalisation + OPTIM RCUT warnings
//  * hidden [rcut_e2e][.] — an OPTIM'd knot pushed beyond the stated RCUT
//    evaluates identically to a host whose master context already sits at
//    that cutoff (proves the prebuilt NN list covers the grown cutoff and
//    the per-eval hook applies it); the potential of an evaluation states
//    the end of the last support as the cutoff of a D2_Blip5 line under
//    Cut_Dummy and as the RADIUS of a DM_Embed density under TYPE NONE.
//  * the same rules for those two support cutoffs at startup, per
//    evaluation and in the one-time neighbour cutoff.

#include "catch2/catch.hpp"
#include "search_run.h"
#include "scratch_tmpdir.h"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/eam/pot_curve_edit.h>
#include <tadah/solvers/bump_support_gate.h>
#include <tadah/solvers/candidate_context.h>
#include <tadah/solvers/nfp_host.h>
#include <tadah/solvers/rho_gates.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/rcut_derivation.h>
#include <tadah/solvers/startup_validation.h>
#include <tadah/solvers/runners.h>

#include <dlib/matrix.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;
using tadah::core::Context;
using tadah::solvers::NFPTargets;
using tadah::solvers::validate_nfp_setup;
using tadah::solvers::detail::apply_knot_rcut_derivation;
using tadah::solvers::detail::nn_safe_rcutmax;
using ParamVec = dlib::matrix<double, 0, 1>;
using Host     = tadah::solvers::NFP_Host<ParamVec, ::LammpsRunner>;

struct ScratchDir {
    fs::path dir;
    fs::path original_cwd;
    ScratchDir() {
        dir = solvers_test::unique_temp_path("tadah_nfp_rcut_");
        fs::create_directories(dir);
        original_cwd = fs::current_path();
        fs::current_path(dir);
    }
    ~ScratchDir() {
        std::error_code ec;
        fs::current_path(original_cwd);
        fs::remove_all(dir, ec);
    }
};

/* Same minimal 4-atom BCC Ta fixture as test_nfp_host_e2e.cpp. */
void write_minimal_ta_dbfile(const fs::path& path, double offset_x) {
    std::ofstream os(path);
    os << "test_bcc_ta\n"
       << "1.0 1.0 1.0\n"
       << "-0.001 0.0\n"
       << "3.301 0.0 0.0\n"
       << "0.0 3.301 0.0\n"
       << "0.0 0.0 6.602\n"
       << "0.0 0.0 0.0\n"
       << "0.0 0.0 0.0\n"
       << "0.0 0.0 0.0\n"
       << "Ta " << (0.0 + offset_x) << " 0.0 0.0  0.0 0.0 0.0\n"
       << "Ta " << (1.6505 + offset_x) << " 1.6505 1.6505  0.0 0.0 0.0\n"
       << "Ta " << (0.0 + offset_x) << " 0.0 3.301  0.0 0.0 0.0\n"
       << "Ta " << (1.6505 + offset_x) << " 1.6505 4.9515  0.0 0.0 0.0\n"
       << "\n";
}

/* Knot-family (D2_Knot5 + DM_REAM bcode 2) Ta context.
 * first_knot parameterises the largest pair knot; RCUT2B is emitted
 * consistently (= the largest knot) unless stale_rcut2b overrides it. */
Context make_knot_ctx(double first_knot = 5.0, double stale_rcut2b = -1.0) {
    Context c;
    c.add("ATOM",     "Ta");
    c.add("WATOM",    1.0);
    c.add("INIT2B",   "true");
    c.add("TYPE2B",   "D2_Knot5");
    c.add("TYPE2B",   3);
    c.add("TYPE2B",   0);
    c.add("TYPE2B",   "Ta");
    c.add("TYPE2B",   "Ta");
    c.add("CGRID2B",  first_knot);
    c.add("CGRID2B",  3.0);
    c.add("CGRID2B",  4.2);
    c.add("RCUT2B",   stale_rcut2b > 0 ? stale_rcut2b
                                       : std::max(first_knot, 4.2));
    c.add("RCTYPE2B", "Cut_Dummy");
    c.add("INITMB",   "true");
    c.add("TYPEMB",   "DM_REAM");
    c.add("TYPEMB",   2);
    c.add("TYPEMB",   2); c.add("TYPEMB", 0); c.add("TYPEMB", 2);
    c.add("TYPEMB",   3); c.add("TYPEMB", 0);
    c.add("TYPEMB",   0); c.add("TYPEMB", 0);
    c.add("TYPEMB",   "Ta");
    c.add("TYPEMB",   "Ta");
    c.add("CGRIDMB",  4.8);
    c.add("CGRIDMB",  2.5);
    c.add("AMPGRIDMB", 0.01);
    c.add("AMPGRIDMB", -1.2);
    c.add("RHOFORM",  "SIGNED");  // a negative amplitude
    c.add("CEMBFUNC", "0.9 -2.9 0.1");
    c.add("RCUTMB",   4.8);
    c.add("RCTYPEMB", "Cut_Dummy");
    c.add("DIMER",    "false");
    c.add("DIMER",    0);
    c.add("DIMER",    "false");
    c.add("FORCE",    "false");
    c.add("STRESS",   "false");
    c.add("ESIGMA", 1.0);
    c.add("FSIGMA", 0.1);
    c.add("FSIGMA", 0.0);
    c.add("SSIGMA", 0.5);
    c.add("SSIGMA", 0.0);
    c.add("BIAS",     "false");
    c.add("NORM",     "false");
    c.add("VERBOSE",  0);
    c.add("MODEL",    "M_BLR");
    c.add("MODEL",    "BF_Linear");
    c.add("LAMBDA",   1e-3);
    c.add("OALGO",    4);
    return c;
}

/* Blip twin: D2_Blip / DM_REAM bcode 0 with width keys. Every bump support
 * ends EXACTLY at its channel's rcut (c + 2/eta == RCUT) so the fixture
 * passes the bump-support startup gate (spilling seeds are a hard error
 * since the gate landed). */
Context make_blip_ctx() {
    Context c;
    c.add("ATOM",     "Ta");
    c.add("WATOM",    1.0);
    c.add("INIT2B",   "true");
    c.add("TYPE2B",   "D2_Blip");
    c.add("TYPE2B",   3);
    c.add("TYPE2B",   3);
    c.add("TYPE2B",   "Ta");
    c.add("TYPE2B",   "Ta");
    c.add("CGRID2B",  "4.0 3.0 4.2");
    c.add("SGRID2B",  "2.0 1.0 2.5");
    c.add("RCUT2B",   5.0);
    c.add("RCTYPE2B", "Cut_Dummy");
    c.add("INITMB",   "true");
    c.add("TYPEMB",   "DM_REAM");
    c.add("TYPEMB",   0);
    c.add("TYPEMB",   2); c.add("TYPEMB", 2); c.add("TYPEMB", 2);
    c.add("TYPEMB",   3); c.add("TYPEMB", 3);
    c.add("TYPEMB",   0); c.add("TYPEMB", 0);
    c.add("TYPEMB",   "Ta");
    c.add("TYPEMB",   "Ta");
    c.add("CGRIDMB",  "2.8 2.5");
    c.add("SGRIDMB",  "1.0 1.1");
    c.add("AMPGRIDMB", "0.01 -1.2");
    c.add("RHOFORM",  "SIGNED");  // a negative amplitude
    c.add("CEMBFUNC", "0.9 2.9 0.1");
    c.add("SEMBFUNC", "1.5 2.0 1.8");
    c.add("RCUTMB",   4.8);
    c.add("RCTYPEMB", "Cut_Dummy");
    c.add("VERBOSE",  0);
    c.add("MODEL",    "M_BLR");
    c.add("MODEL",    "BF_Linear");
    return c;
}

/* A pair term of a nested fit: D2_Blip5, 17 bumps of centres
 * 2 to 6 A and eta 3 (support half-width 3/3 = 1 A, so the last support
 * ends at 7 A), under Cut_Dummy at the stated RCUT2B `rcut`, or under
 * `rctype`; no many-body term. */
Context make_blip5_ctx(double rcut, const char* rctype = "Cut_Dummy") {
    Context c;
    c.add("ATOM",     "Ta");
    c.add("WATOM",    1.0);
    c.add("INIT2B",   "true");
    c.add("TYPE2B",   "D2_Blip5 17 17 Ta Ta");
    c.add("CGRID2B",  "LIN 17 2.0 6.0");
    c.add("SGRID2B",  "LIN 17 3.0 3.0");
    c.add("RCUT2B",   rcut);
    c.add("RCTYPE2B", rctype);
    c.add("INITMB",   "false");
    c.add("FORCE",    "false");
    c.add("STRESS",   "false");
    c.add("BIAS",     "false");
    c.add("NORM",     "false");
    c.add("VERBOSE",  0);
    c.add("MODEL",    "M_BLR BF_Linear");
    c.add("LAMBDA",   1e-3);
    c.add("OALGO",    4);
    return c;
}

/* A DM_Embed many-body term of a nested fit: a Blip5
 * density of centre 0 and eta `eta` (support half-width 3/eta) under CUTOFF
 * TYPE NONE with the stated RADIUS `radius`, three Blip5 embedding
 * functions; no pair term. */
Context make_none_ctx(const std::string& eta, const std::string& radius) {
    tadah::core::PeriodicTable::initialize();
    std::istringstream in(
        "VERBOSE 0\nATOM Ta\nWATOM 1.0\nMODEL M_BLR BF_Linear\n"
        "LAMBDA 1e-3\nOALGO 4\nBIAS false\nNORM false\nFORCE false\n"
        "STRESS false\nINIT2B false\nINITMB true\n"
        "DESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\nDENSITY\nBASIS Blip5\n"
        "FORM NONNEG\nCENTRES 0.0\nETA " + eta + "\nAMPLITUDES 1.0\n"
        "CUTOFF\nTYPE NONE\nRADIUS " + radius + "\nENDCUTOFF\nENDDENSITY\n"
        "EMBEDDING\nBASIS Blip5\nCENTRES 0 1 2\nETA 1.2247 1.2247 1.2247\n"
        "REFERENCE ZERO\nENDEMBEDDING\nENDDESCRIPTOR\n");
    return tadah::core::CoreUserConfigParser().parse(in);
}

/* A DM_Embed many-body term of a nested fit whose density is four Poly4
 * functions from INNER 2.1 - 0.3 to RADIUS 5.5 under CUTOFF TYPE NONE, three
 * Gaussian embedding functions; no pair term. */
Context make_poly4_none_ctx() {
    tadah::core::PeriodicTable::initialize();
    std::istringstream in(
        "VERBOSE 0\nATOM Ta\nWATOM 1.0\nMODEL M_BLR BF_Linear\n"
        "LAMBDA 1e-3\nOALGO 4\nBIAS false\nNORM false\nFORCE false\n"
        "STRESS false\nINIT2B false\nINITMB true\n"
        "DESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\nDENSITY\nBASIS Poly4\n"
        "FORM SIGNED\nINNER 2.1\nAMPLITUDES 0.5 -0.2 0.1 0.05\n"
        "CUTOFF\nTYPE NONE\nRADIUS 5.5\nENDCUTOFF\nENDDENSITY\n"
        "EMBEDDING\nBASIS Gaussian\nCENTRES 0 0.5 1\nETA 2 2 2\n"
        "REFERENCE ZERO\nENDEMBEDDING\nENDDESCRIPTOR\n");
    return tadah::core::CoreUserConfigParser().parse(in);
}

/* A D2_Poly4 pair term of 6 functions under Cut_Dummy at RCUT2B 5.3; no
 * many-body term. */
Context make_poly4_pair_ctx() {
    tadah::core::PeriodicTable::initialize();
    std::istringstream in(
        "VERBOSE 0\nATOM Ta\nWATOM 1.0\nMODEL M_BLR BF_Linear\n"
        "LAMBDA 1e-3\nOALGO 4\nBIAS false\nNORM false\nFORCE false\n"
        "STRESS false\nINIT2B true\nINITMB false\n"
        "TYPE2B D2_Poly4 6 Ta Ta\nRCTYPE2B Cut_Dummy\nRCUT2B 5.3\n"
        "RIN2B 2.1\n");
    return tadah::core::CoreUserConfigParser().parse(in);
}

/* As make_poly4_none_ctx(), the density four Bessel functions of envelope
 * exponent 6 ending at RADIUS 5.5, without an inner switch. */
Context make_bessel_none_ctx() {
    tadah::core::PeriodicTable::initialize();
    std::istringstream in(
        "VERBOSE 0\nATOM Ta\nWATOM 1.0\nMODEL M_BLR BF_Linear\n"
        "LAMBDA 1e-3\nOALGO 4\nBIAS false\nNORM false\nFORCE false\n"
        "STRESS false\nINIT2B false\nINITMB true\n"
        "DESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\nDENSITY\nBASIS Bessel\n"
        "FORM SIGNED\nAMPLITUDES 0.5 -0.2 0.1 0.05\n"
        "CUTOFF\nTYPE NONE\nRADIUS 5.5\nENDCUTOFF\nENDDENSITY\n"
        "EMBEDDING\nBASIS Gaussian\nCENTRES 0 0.5 1\nETA 2 2 2\n"
        "REFERENCE ZERO\nENDEMBEDDING\nENDDESCRIPTOR\n");
    return tadah::core::CoreUserConfigParser().parse(in);
}

/* A D2_Bessel pair term of 6 functions under Cut_Dummy at RCUT2B 5.3; no
 * many-body term. */
Context make_bessel_pair_ctx() {
    tadah::core::PeriodicTable::initialize();
    std::istringstream in(
        "VERBOSE 0\nATOM Ta\nWATOM 1.0\nMODEL M_BLR BF_Linear\n"
        "LAMBDA 1e-3\nOALGO 4\nBIAS false\nNORM false\nFORCE false\n"
        "STRESS false\nINIT2B true\nINITMB false\n"
        "TYPE2B D2_Bessel 6 Ta Ta\nRCTYPE2B Cut_Dummy\nRCUT2B 5.3\n");
    return tadah::core::CoreUserConfigParser().parse(in);
}

/* validate_nfp_setup() on `ctx` and `trg`, with what it writes on standard
 * error. */
std::string startup_stderr(Context& ctx, const NFPTargets& trg) {
    std::ostringstream err;
    std::streambuf* old = std::cerr.rdbuf(err.rdbuf());
    try {
        validate_nfp_setup(ctx, trg, true, true);
    } catch (...) {
        std::cerr.rdbuf(old);
        throw;
    }
    std::cerr.rdbuf(old);
    return err.str();
}

/* A candidate point indexed p(i), as update_candidate_context takes it. */
struct Point {
    std::vector<double> v;
    double operator()(std::size_t i) const { return v.at(i); }
};

struct ScopedTempFile {
    fs::path path;
    explicit ScopedTempFile(const std::string& body)
    : path(solvers_test::unique_temp_path("tadah_rcut_", ".in")) {
        std::ofstream os(path);
        REQUIRE(os.good());
        os << body;
    }
    ~ScopedTempFile() {
        std::error_code ec;
        fs::remove(path, ec);
    }
};

constexpr const char* kOptimizerBlock =
    "OPTIMIZER\nLIB DLIB\nALGO BFGS\nMAXEVAL 1\nENDOPTIMIZER\n";

}  // namespace

TEST_CASE("rcut derivation: per-eval hook tracks the largest knot",
          "[rcut_autoderive]") {
    tadah::core::PeriodicTable::initialize();
    Context ctx = make_knot_ctx();

    SECTION("no change -> no churn") {
        REQUIRE_FALSE(apply_knot_rcut_derivation(ctx, true, true));
        REQUIRE(ctx.get<double>("RCUT2B") == 5.0);
    }
    SECTION("an OPTIM'd knot moves the derived cutoff with it") {
        ctx.remove("CGRID2B");
        ctx.add("CGRID2B", 5.7);   // the optimiser pushed knot 1 outward
        ctx.add("CGRID2B", 3.0);
        ctx.add("CGRID2B", 4.2);
        REQUIRE(apply_knot_rcut_derivation(ctx, true, true));
        REQUIRE(ctx.get<double>("RCUT2B") == Approx(5.7));
        REQUIRE(ctx.get<double>("RCUT2BMAX") == Approx(5.7));
        REQUIRE(ctx.get<double>("RCUTMAX") == Approx(5.7));
        // shrinking works too (prediction-exact for knots)
        ctx.remove("CGRID2B");
        ctx.add("CGRID2B", "4.5 3.0 4.2");
        REQUIRE(apply_knot_rcut_derivation(ctx, true, true));
        REQUIRE(ctx.get<double>("RCUT2B") == Approx(4.5));
    }
    SECTION("flags off (bump channels) -> untouched") {
        Context blip = make_blip_ctx();
        REQUIRE_FALSE(apply_knot_rcut_derivation(blip, false, false));
        REQUIRE(blip.get<double>("RCUT2B") == 5.0);
    }
}

TEST_CASE("rcut derivation: exact, so the cutoff is a function of theta "
          "alone (no evaluation-history hysteresis)",
          "[rcut_autoderive][lossless]") {
    /* The trainer context persists per thread, so the RCUT2B the hook sees
     * is the previous evaluation's. A tolerance there (was 1e-12 relative)
     * kept a stale cutoff for knot moves below it: the same theta got a
     * cutoff that depended on which theta that thread evaluated before. */
    tadah::core::PeriodicTable::initialize();
    const double target = 5.0 + 3e-12;
    auto set_knot = [](Context& c, double k) {
        c.remove("CGRID2B");
        c.add("CGRID2B", k);
        c.add("CGRID2B", 3.0);
        c.add("CGRID2B", 4.2);
    };
    SECTION("a sub-1e-12 knot move is applied exactly") {
        Context ctx = make_knot_ctx();
        set_knot(ctx, target);
        REQUIRE(apply_knot_rcut_derivation(ctx, true, true));
        REQUIRE(ctx.get<double>("RCUT2B") == target);
        REQUIRE(ctx.get<double>("RCUT2BMAX") == target);
        REQUIRE_FALSE(apply_knot_rcut_derivation(ctx, true, true));
    }
    SECTION("two histories ending at the same theta agree bit-for-bit") {
        Context a = make_knot_ctx();   // thread A: 5.0 -> target
        set_knot(a, 5.0);
        apply_knot_rcut_derivation(a, true, true);
        set_knot(a, target);
        apply_knot_rcut_derivation(a, true, true);

        Context b = make_knot_ctx();   // thread B: 5+1e-11 -> target
        set_knot(b, 5.0 + 1e-11);
        apply_knot_rcut_derivation(b, true, true);
        set_knot(b, target);
        apply_knot_rcut_derivation(b, true, true);

        REQUIRE(a.get<double>("RCUT2B") == b.get<double>("RCUT2B"));
        REQUIRE(a.get<double>("RCUT2BMAX") == b.get<double>("RCUT2BMAX"));
        REQUIRE(a.get<double>("RCUT2B") == target);
    }
}

TEST_CASE("rcut derivation: NN-safe cutoff covers OPTIM'd knot bounds",
          "[rcut_autoderive]") {
    tadah::core::PeriodicTable::initialize();

    SECTION("knot channel: CGRID2B highbound extends the NN cutoff") {
        Context ctx = make_knot_ctx();
        ScopedTempFile tf("OPTIM CGRID2B (1) 5.5 6.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        REQUIRE(nn_safe_rcutmax(ctx, trg) == Approx(6.0));
    }
    SECTION("legacy behaviour: OPTIM RCUT2B highbound still counts") {
        Context ctx = make_knot_ctx();
        ScopedTempFile tf("OPTIM RCUT2B (1) 5.0 5.6\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        REQUIRE(nn_safe_rcutmax(ctx, trg) == Approx(5.6));
    }
    SECTION("bump channel: CGRID2B bounds do NOT extend the cutoff") {
        Context ctx = make_blip_ctx();
        ScopedTempFile tf("OPTIM CGRID2B (1) 5.5 6.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        REQUIRE(nn_safe_rcutmax(ctx, trg) == Approx(5.0));
    }
    SECTION("no OPTIM lines on cutoff-relevant keys -> stated RCUTMAX") {
        Context ctx = make_knot_ctx();
        ScopedTempFile tf("OPTIM WATOM (1) 0.1 5.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        REQUIRE(nn_safe_rcutmax(ctx, trg) == Approx(5.0));
    }
}

TEST_CASE("rcut derivation: startup validation normalises stale knot RCUT",
          "[rcut_autoderive]") {
    tadah::core::PeriodicTable::initialize();

    SECTION("stale RCUT2B is corrected before the host is built") {
        // table-cutoff style: stated 5.3 vs largest knot 5.0; RCUTMB is
        // stale too (4.9 vs largest density knot 4.8)
        Context ctx = make_knot_ctx(5.0, /*stale_rcut2b=*/5.3);
        ctx.remove("RCUTMB");
        ctx.add("RCUTMB", 4.9);
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM WATOM (1) 0.1 5.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        validate_nfp_setup(ctx, trg, true, true);
        REQUIRE(ctx.get<double>("RCUT2B") == Approx(5.0));
        REQUIRE(ctx.get<double>("RCUTMB") == Approx(4.8));
        REQUIRE(ctx.get<double>("RCUTMAX") == Approx(5.0));
    }
    SECTION("OPTIM RCUT2B on a knot channel warns but proceeds") {
        Context ctx = make_knot_ctx();
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM RCUT2B (1) 4.5 5.5\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        REQUIRE_NOTHROW(validate_nfp_setup(ctx, trg, true, true));
    }
    SECTION("bump channels: RCUT never modified; spilling boxes hard-error") {
        // A CGRID2B box crossing RCUT is no longer a warning: the
        // bump-support gate rejects it (the overhang would be
        // hard-truncated at the cutoff).
        Context ctx = make_blip_ctx();
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM CGRID2B (1) 5.5 6.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        REQUIRE_THROWS_WITH(validate_nfp_setup(ctx, trg, true, true),
                            Catch::Contains("BUMPGATE: a compact bump reaches past its cutoff"));
        REQUIRE(ctx.get<double>("RCUT2B") == 5.0);  // stays authoritative
    }
    SECTION("bump channels: compliant boxes pass, RCUT untouched") {
        Context ctx = make_blip_ctx();
        ctx.add("DBFILE", "dummy.db");
        // binding eta = min(seed 2.0, lowbound 2.0) = 2.0; corner
        // 4.0 + 2/2.0 = 5.0 == RCUT2B (exact edge passes)
        ScopedTempFile tf("OPTIM CGRID2B (1) 3.7 4.0\n"
                          "OPTIM SGRID2B (1) 2.0 8.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        REQUIRE_NOTHROW(validate_nfp_setup(ctx, trg, true, true));
        REQUIRE(ctx.get<double>("RCUT2B") == 5.0);
    }
}

/* Pins: under Cut_Dummy the cutoff of a D2_Blip5 line is the end of its
 * last support, max(c + 3/eta), as the cutoff of a knot line is its
 * largest knot (centres 2 to 6 A, eta 3, so 7 A):
 *  - at startup, before the host sizes its neighbour list, a stated
 *    RCUT2B 7.246 or 6.5 becomes 7, with the WARNING "tadah train: RCUT2B
 *    7.246 is above the end of the last support (7): every bump vanishes
 *    at the end of its support, so under Cut_Dummy the cutoff of a
 *    D2_Blip5 line is 7, which the CGRID2B centres and SGRID2B widths
 *    set." ("... 6.5 is below the end of the last support (7): under
 *    Cut_Dummy the cutoff of a D2_Blip5 line is the end of its last
 *    support, 7, ..."); a FIT RCUT2B line warns that it has no effect;
 *  - on every evaluation the cutoff follows a moved centre or width;
 *  - the one-time neighbour cutoff covers the largest end the bounds of
 *    the centres and widths reach (FIT CGRID2B (17) 5.5 6.5 and SGRID2B
 *    (17) 2.5 3.5: 6.5 + 3/2.5 = 7.7), and those bounds raise no BUMPGATE
 *    error, as no support reaches past the cutoff it sets;
 *  - under a smooth cutoff (Cut_Cos) RCUT2B is the stated one.
 * Before the fix: RCUT2B stayed 7.246 (6.5: the BUMPGATE error), nothing
 * was said, the cutoff stayed with a moved bump, the neighbour cutoff was
 * the stated RCUT2B, and the bounds above were a BUMPGATE error. */
TEST_CASE("rcut derivation: under Cut_Dummy the cutoff of a D2_Blip5 line "
          "is the end of its last support", "[rcut_autoderive][support]") {
    tadah::core::PeriodicTable::initialize();

    SECTION("a stated RCUT2B above the end is corrected at startup, and "
            "FIT RCUT2B warns") {
        Context ctx = make_blip5_ctx(7.246);
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM RCUT2B (1) 6.0 7.5\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        const std::string err = startup_stderr(ctx, trg);
        CHECK(ctx.get<double>("RCUT2B") == 7.0);
        CHECK(ctx.get<double>("RCUTMAX") == 7.0);
        CHECK_THAT(err, Catch::Contains(
            "WARNING: tadah train: RCUT2B 7.246 is above the end of the last "
            "support (7): every bump vanishes at the end of its support, so "
            "under Cut_Dummy the cutoff of a D2_Blip5 line is 7, which the "
            "CGRID2B centres and SGRID2B widths set."));
        CHECK_THAT(err, Catch::Contains(
            "WARNING: FIT RCUT2B has no effect for D2_Blip5 under Cut_Dummy: "
            "the cutoff is the end of the last bump support"));
    }
    SECTION("a stated RCUT2B below the end is corrected at startup") {
        Context ctx = make_blip5_ctx(6.5);
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM WATOM (1) 0.1 5.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        const std::string err = startup_stderr(ctx, trg);
        CHECK(ctx.get<double>("RCUT2B") == 7.0);
        CHECK(nn_safe_rcutmax(ctx, trg) == 7.0);
        CHECK_THAT(err, Catch::Contains(
            "WARNING: tadah train: RCUT2B 6.5 is below the end of the last "
            "support (7): under Cut_Dummy the cutoff of a D2_Blip5 line is "
            "the end of its last support, 7, which the CGRID2B centres and "
            "SGRID2B widths set."));
    }
    SECTION("every evaluation derives it from its centres and widths") {
        Context ctx = make_blip5_ctx(7.0);
        REQUIRE_FALSE(apply_knot_rcut_derivation(ctx, true, false));
        ctx.remove("SGRID2B");
        ctx.add("SGRID2B", "LIN 16 3.0 3.0");
        ctx.add("SGRID2B", 2.5);
        REQUIRE(apply_knot_rcut_derivation(ctx, true, false));
        CHECK(ctx.get<double>("RCUT2B") == 6.0 + 3.0 / 2.5);
        CHECK(ctx.get<double>("RCUTMAX") == 6.0 + 3.0 / 2.5);
    }
    SECTION("the neighbour cutoff covers the bounds, which no BUMPGATE "
            "refuses") {
        Context ctx = make_blip5_ctx(7.0);
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM CGRID2B (17) 5.5 6.5\n"
                          "OPTIM SGRID2B (17) 2.5 3.5\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        CHECK(nn_safe_rcutmax(ctx, trg) == 6.5 + 3.0 / 2.5);
        CHECK(tadah::solvers::detail::build_bump_gate_table(ctx, trg).empty());
        REQUIRE_NOTHROW(startup_stderr(ctx, trg));
        trg.BUMPGATE_STRICT = true;
        REQUIRE_NOTHROW(startup_stderr(ctx, trg));
    }
    SECTION("under a smooth cutoff RCUT2B is the stated one") {
        Context ctx = make_blip5_ctx(7.246, "Cut_Cos");
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM WATOM (1) 0.1 5.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        startup_stderr(ctx, trg);
        CHECK(ctx.get<double>("RCUT2B") == 7.246);
    }
}

/* Pins: under CUTOFF TYPE NONE the RADIUS of a DM_Embed density is the end
 * of its last support (a Blip5 density of centre 0, so
 * 3/eta):
 *  - at startup a stated RADIUS 5 with eta 0.8 becomes 3.75, with the
 *    WARNING "tadah train: DESCRIPTOR ta: RADIUS 5 is above the end of the
 *    last density support (3.75): under CUTOFF TYPE NONE the radius is
 *    that end, 3.75, which the density CENTRES and their ETA or WIDTHS
 *    set.";
 *  - a candidate's radius follows its eta (0.942: 3/0.942), and RCUTMAX
 *    with it;
 *  - the one-time neighbour cutoff covers the widest support the bounds
 *    reach (FIT ta.density.eta (1) 0.43 1.5: 3/0.43), the density gates
 *    take the range of the radius over the bounds (3/1.5 to 3/0.43), and
 *    no BUMPGATE table is armed for the density;
 *  - a FIT of the radius under NONE stays refused.
 * Before the fix: RADIUS stayed 5 in every candidate, nothing was said,
 * the neighbour cutoff was 5, and a candidate whose support passed 5 was
 * rejected by BUMPGATE. */
TEST_CASE("rcut derivation: under CUTOFF TYPE NONE the RADIUS of a "
          "DM_Embed density is the end of its last support",
          "[rcut_autoderive][support][unified-dm]") {
    SECTION("a stated RADIUS above the end is corrected at startup") {
        Context ctx = make_none_ctx("0.8", "5.0");
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM WATOM (1) 0.1 5.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        const std::string err = startup_stderr(ctx, trg);
        REQUIRE(tadah::models::embed_specs(ctx).size() == 1u);
        CHECK(tadah::models::embed_specs(ctx)[0].radius == 3.75);
        CHECK(ctx.get<double>("RCUTMAX") == 3.75);
        CHECK_THAT(err, Catch::Contains(
            "WARNING: tadah train: DESCRIPTOR ta: RADIUS 5 is above the end "
            "of the last density support (3.75): under CUTOFF TYPE NONE the "
            "radius is that end, 3.75, which the density CENTRES and their "
            "ETA or WIDTHS set."));
    }
    SECTION("a candidate's radius follows its supports; the neighbour "
            "cutoff covers the bounds") {
        Context ctx = make_none_ctx("0.8", "3.75");
        ScopedTempFile tf("OPTIM ta.density.eta (1) 0.43 1.5\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        CHECK(nn_safe_rcutmax(ctx, trg) == 3.0 / 0.43);
        CHECK(tadah::solvers::detail::build_bump_gate_table(ctx, trg).empty());
        const auto reach =
            tadah::solvers::detail::knot_aware_reachable_rcut(ctx, trg);
        CHECK(reach.min_reachable == 3.0 / 1.5);
        CHECK(reach.max_reachable == 3.0 / 0.43);
        Context cand = ctx;
        tadah::solvers::detail::update_candidate_context(
            cand, trg, Point{{0.942}}, false, false);
        CHECK(tadah::models::embed_specs(cand)[0].radius == 3.0 / 0.942);
        CHECK(cand.get<double>("RCUTMAX") == 3.0 / 0.942);
        ScopedTempFile radius("OPTIM ta.density.cutoff.radius (1) 3 7\n"
                              "PC_ERMSE 0 1\n" + std::string(kOptimizerBlock));
        CHECK_THROWS(NFPTargets(ctx, radius.path.string()));
    }
}

/* Pins: the Poly4 forms keep their stated cutoffs in a nested fit. A
 * DM_Embed density of BASIS Poly4 under CUTOFF TYPE NONE, whose functions
 * end at RADIUS and which has no centres, keeps RADIUS 5.5 at startup, in
 * the radius a candidate reaches and in a candidate's context; D2_Poly4
 * under Cut_Dummy keeps RCUT2B 5.3 (only D2_Blip5 takes its cutoff from its
 * supports).
 * Before the fix: the derived RADIUS of the Poly4 density was -infinity. */
TEST_CASE("rcut derivation: the Poly4 forms keep their stated cutoff",
          "[rcut_autoderive][support][poly4]") {
    SECTION("a DM_Embed density of BASIS Poly4 under TYPE NONE") {
        Context ctx = make_poly4_none_ctx();
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM ta.embedding.eta (1) 1.0 3.0\n"
                          "PC_ERMSE 0 1\n" + std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        const std::string err = startup_stderr(ctx, trg);
        CHECK(err.find("RADIUS") == std::string::npos);
        REQUIRE(tadah::models::embed_specs(ctx).size() == 1u);
        CHECK(tadah::models::embed_specs(ctx)[0].radius == 5.5);
        CHECK(ctx.get<double>("RCUTMAX") == 5.5);
        CHECK(nn_safe_rcutmax(ctx, trg) == 5.5);
        const auto reach =
            tadah::solvers::detail::knot_aware_reachable_rcut(ctx, trg);
        CHECK(reach.min_reachable == 5.5);
        CHECK(reach.max_reachable == 5.5);
        Context cand = ctx;
        tadah::solvers::detail::update_candidate_context(
            cand, trg, Point{{2.5}}, false, false);
        const auto specs = tadah::models::embed_specs(cand);
        CHECK(specs[0].embedding.scales.at(0) == 2.5);
        CHECK(specs[0].radius == 5.5);
        CHECK(cand.get<double>("RCUTMAX") == 5.5);
    }
    SECTION("D2_Poly4 under Cut_Dummy") {
        Context ctx = make_poly4_pair_ctx();
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM WATOM (1) 0.1 5.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        const std::string err = startup_stderr(ctx, trg);
        CHECK(err.find("RCUT2B") == std::string::npos);
        CHECK(ctx.get<double>("RCUT2B") == 5.3);
        CHECK_FALSE(tadah::models::potedit::derived_rcut(ctx, "2B"));
    }
}

/* Pins: the Bessel forms keep their stated cutoffs in a nested fit, as the
 * Poly4 forms do. A DM_Embed density of BASIS Bessel under CUTOFF TYPE
 * NONE, whose functions end at RADIUS and which has no centres, keeps
 * RADIUS 5.5 at startup, in the radius a candidate reaches and in a
 * candidate's context; D2_Bessel under Cut_Dummy keeps RCUT2B 5.3.
 * Before the change: no such density or descriptor. */
TEST_CASE("rcut derivation: the Bessel forms keep their stated cutoff",
          "[rcut_autoderive][support][bessel]") {
    SECTION("a DM_Embed density of BASIS Bessel under TYPE NONE") {
        Context ctx = make_bessel_none_ctx();
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM ta.embedding.eta (1) 1.0 3.0\n"
                          "PC_ERMSE 0 1\n" + std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        const std::string err = startup_stderr(ctx, trg);
        CHECK(err.find("RADIUS") == std::string::npos);
        REQUIRE(tadah::models::embed_specs(ctx).size() == 1u);
        CHECK(tadah::models::embed_specs(ctx)[0].radius == 5.5);
        CHECK(ctx.get<double>("RCUTMAX") == 5.5);
        CHECK(nn_safe_rcutmax(ctx, trg) == 5.5);
        const auto reach =
            tadah::solvers::detail::knot_aware_reachable_rcut(ctx, trg);
        CHECK(reach.min_reachable == 5.5);
        CHECK(reach.max_reachable == 5.5);
        Context cand = ctx;
        tadah::solvers::detail::update_candidate_context(
            cand, trg, Point{{2.5}}, false, false);
        const auto specs = tadah::models::embed_specs(cand);
        CHECK(specs[0].embedding.scales.at(0) == 2.5);
        CHECK(specs[0].radius == 5.5);
        CHECK(cand.get<double>("RCUTMAX") == 5.5);
    }
    SECTION("D2_Bessel under Cut_Dummy") {
        Context ctx = make_bessel_pair_ctx();
        ctx.add("DBFILE", "dummy.db");
        ScopedTempFile tf("OPTIM WATOM (1) 0.1 5.0\nPC_ERMSE 0 1\n" +
                          std::string(kOptimizerBlock));
        NFPTargets trg(ctx, tf.path.string());
        const std::string err = startup_stderr(ctx, trg);
        CHECK(err.find("RCUT2B") == std::string::npos);
        CHECK(ctx.get<double>("RCUT2B") == 5.3);
        CHECK_FALSE(tadah::models::potedit::derived_rcut(ctx, "2B"));
    }
}

/* Hidden e2e like the other NFP_Host cases (thread-local trainer cache):
 *   ./test_solvers "[rcut_e2e]" */
TEST_CASE("rcut e2e: OPTIM'd knot beyond the stated RCUT evaluates exactly",
          "[rcut_e2e][.]")
{
    tadah::core::PeriodicTable::initialize();
    ScratchDir sd;

    const fs::path train_db = sd.dir / "train.db";
    const fs::path val_db   = sd.dir / "val.db";
    const fs::path val_cfg  = sd.dir / "config.val";
    const fs::path nfp_cfg  = sd.dir / "config.hpo";
    write_minimal_ta_dbfile(train_db, 0.0);
    write_minimal_ta_dbfile(val_db,   0.07);
    { std::ofstream os(val_cfg); os << "DBFILE " << val_db.string() << "\n"; }
    {
        /* The box holds Host A's seed knot (5.0): a seed outside its OPTIM
         * box is refused at startup. */
        std::ofstream os(nfp_cfg);
        os << "OPTIM CGRID2B (1) 5.0 6.0\nPC_ERMSE 0 1\n" << kOptimizerBlock;
    }

    /* Host A: master knot 1 sits at 5.0 (RCUT2B 5.0) but the OPTIM bound
     * reaches 6.0 — the bcc fixture HAS neighbour pairs between 5.0 and 6.0
     * (e.g. 5.717), so an undersized NN list would corrupt the design
     * matrix silently. */
    double loss_a;
    {
        Host::reset_globals_for_test();
        Context ctx = make_knot_ctx(5.0);
        ctx.add("DBFILE", train_db.string());
        solvers_test::set_target_file(ctx, nfp_cfg.string());
        NFPTargets trg(ctx, nfp_cfg.string());
        validate_nfp_setup(ctx, trg, true, true);
        auto host_data = tadah::solvers::load_nfp_data(ctx, trg, val_cfg.string());
        Host host(ctx, trg, std::move(host_data));
        ParamVec p(1);
        p(0) = 6.0;
        loss_a = host(p);
        REQUIRE(std::isfinite(loss_a));
        // the per-eval hook stamped the derived cutoff into the eval ctx
        const auto *tr = Host::tls_trainer_for_test();
        REQUIRE(tr != nullptr);
        REQUIRE(tr->context.get<double>("RCUT2B") == Approx(6.0));
        REQUIRE(tr->context.get<double>("RCUT2BMAX") == Approx(6.0));
    }

    /* Host B: reference — the master context already sits at knot 6.0 with
     * a consistent RCUT2B, so its NN list is exact by construction. */
    double loss_b;
    {
        Host::reset_globals_for_test();
        Context ctx = make_knot_ctx(6.0);
        ctx.add("DBFILE", train_db.string());
        solvers_test::set_target_file(ctx, nfp_cfg.string());
        NFPTargets trg(ctx, nfp_cfg.string());
        validate_nfp_setup(ctx, trg, true, true);
        auto host_data = tadah::solvers::load_nfp_data(ctx, trg, val_cfg.string());
        Host host(ctx, trg, std::move(host_data));
        ParamVec p(1);
        p(0) = 6.0;
        loss_b = host(p);
        REQUIRE(std::isfinite(loss_b));
    }

    REQUIRE(loss_a == Approx(loss_b).epsilon(1e-12));
}

/* Pins: the potential of an evaluation states the support cutoffs that
 * the evaluation used: with the pair term above (D2_Blip5, centres 2
 * to 6 A, eta 3, Cut_Dummy) and FIT RCUT2B (1) 6.0 7.5, the candidate
 * RCUT2B 7.246 gives a potential of RCUT2B 7, the end of the last support,
 * and startup warns that the FIT RCUT2B line has no effect; with the
 * density above (Blip5, centre 0, CUTOFF TYPE NONE) and FIT
 * ta.density.eta (1) 0.43 1.5, the candidate eta 0.942 gives a potential of
 * RADIUS 3/0.942; with a Poly4 density under NONE and FIT
 * ta.embedding.eta (1) 1.0 3.0, the candidate's loss is finite and its
 * potential keeps RADIUS 5.5, where the Poly4 functions end. The training
 * structure has pairs beyond 7 A.
 * Before the fix: the potential stated RCUT2B 7.246 and RADIUS 5, and the
 * startup said nothing of the FIT RCUT2B line; the Poly4 density's RADIUS
 * became -infinity. */
TEST_CASE("rcut e2e: the potential of an evaluation states the end of the "
          "last support as its cutoff", "[rcut_e2e][.]")
{
    tadah::core::PeriodicTable::initialize();
    ScratchDir sd;
    const fs::path train_db = sd.dir / "train.db";
    const fs::path val_db   = sd.dir / "val.db";
    const fs::path val_cfg  = sd.dir / "config.val";
    write_minimal_ta_dbfile(train_db, 0.0);
    write_minimal_ta_dbfile(val_db,   0.07);
    { std::ofstream os(val_cfg); os << "DBFILE " << val_db.string() << "\n"; }

    {
        Host::reset_globals_for_test();
        const fs::path nfp_cfg = sd.dir / "config_rc.hpo";
        {
            std::ofstream os(nfp_cfg);
            os << "OPTIM RCUT2B (1) 6.0 7.5\nPC_ERMSE 0 1\n" << kOptimizerBlock;
        }
        Context ctx = make_blip5_ctx(7.0);
        ctx.add("DBFILE", train_db.string());
        solvers_test::set_target_file(ctx, nfp_cfg.string());
        NFPTargets trg(ctx, nfp_cfg.string());
        const std::string err = startup_stderr(ctx, trg);
        CHECK_THAT(err, Catch::Contains("FIT RCUT2B has no effect for "
                                        "D2_Blip5 under Cut_Dummy"));
        auto host_data =
            tadah::solvers::load_nfp_data(ctx, trg, val_cfg.string());
        Host host(ctx, trg, std::move(host_data));
        ParamVec p(1);
        p(0) = 7.246;
        REQUIRE(std::isfinite(host(p)));
        const auto* tr = Host::tls_trainer_for_test();
        REQUIRE(tr != nullptr);
        auto pot = const_cast<tadah::mlip::Trainer*>(tr)->get_param_file();
        CHECK(pot.get<double>("RCUT2B") == 7.0);
    }
    {
        Host::reset_globals_for_test();
        const fs::path nfp_cfg = sd.dir / "config_none.hpo";
        {
            std::ofstream os(nfp_cfg);
            os << "OPTIM ta.density.eta (1) 0.43 1.5\nPC_ERMSE 0 1\n"
               << kOptimizerBlock;
        }
        Context ctx = make_none_ctx("0.8", "5.0");
        ctx.add("DBFILE", train_db.string());
        solvers_test::set_target_file(ctx, nfp_cfg.string());
        NFPTargets trg(ctx, nfp_cfg.string());
        startup_stderr(ctx, trg);
        auto host_data =
            tadah::solvers::load_nfp_data(ctx, trg, val_cfg.string());
        Host host(ctx, trg, std::move(host_data));
        ParamVec p(1);
        p(0) = 0.942;
        REQUIRE(std::isfinite(host(p)));
        const auto* tr = Host::tls_trainer_for_test();
        REQUIRE(tr != nullptr);
        auto pot = const_cast<tadah::mlip::Trainer*>(tr)->get_param_file();
        const auto specs = tadah::models::embed_specs(pot);
        REQUIRE(specs.size() == 1u);
        CHECK(specs[0].density.scales.at(0) == 0.942);
        CHECK(specs[0].radius == 3.0 / 0.942);
    }
    {
        /* A Poly4 density under NONE: the candidate's potential keeps
         * RADIUS 5.5 and its predictions are finite. */
        Host::reset_globals_for_test();
        const fs::path nfp_cfg = sd.dir / "config_poly4.hpo";
        {
            std::ofstream os(nfp_cfg);
            os << "OPTIM ta.embedding.eta (1) 1.0 3.0\nPC_ERMSE 0 1\n"
               << kOptimizerBlock;
        }
        Context ctx = make_poly4_none_ctx();
        ctx.add("DBFILE", train_db.string());
        solvers_test::set_target_file(ctx, nfp_cfg.string());
        NFPTargets trg(ctx, nfp_cfg.string());
        startup_stderr(ctx, trg);
        auto host_data =
            tadah::solvers::load_nfp_data(ctx, trg, val_cfg.string());
        Host host(ctx, trg, std::move(host_data));
        ParamVec p(1);
        p(0) = 2.5;
        REQUIRE(std::isfinite(host(p)));
        const auto* tr = Host::tls_trainer_for_test();
        REQUIRE(tr != nullptr);
        auto pot = const_cast<tadah::mlip::Trainer*>(tr)->get_param_file();
        const auto specs = tadah::models::embed_specs(pot);
        REQUIRE(specs.size() == 1u);
        CHECK(specs[0].embedding.scales.at(0) == 2.5);
        CHECK(specs[0].radius == 5.5);
    }
    Host::reset_globals_for_test();
}
