// SPDX-License-Identifier: LGPL-2.1-or-later
// test_radial_table.cpp
//
// The radial tables of RADTABLES (radial_table.h, d2_tabulated.h,
// dm_tabulated.h):
//   - the tables of D2_Blip5 (17 functions, Cut_Poly), D2_BP (Gaussians,
//     Cut_Cos), D2_Knot5 (Cut_Dummy) and D2_Bessel (16 functions,
//     Cut_Dummy; sin(a r)/r, defined for r > 0, whose limit at 0 node 0
//     holds) reproduce every function of the
//     descriptor's own calc_aed and calc_dXijdri, its pair weight included,
//     to 1e-9 of the function's largest value and derivative on 20000
//     points of [0, rc], through the descriptor interface (aed and fd at
//     the descriptor's indices, scaled, aed accumulated and fd written),
//     and are C^3 at every node: value and first three derivatives of the
//     segments on both sides agree to 1e-10 of the largest at the nodes;
//   - two elements with pair weights (WATOM 3 2) take one table per pair,
//     the tables of Ta-W and W-Ta one, each against its analytic pair;
//   - a D2_mJoin of two D2_Blip5 lines, which holds no pair of elements
//     itself (its joined descriptors do), takes the table of their pair and
//     reproduces both; a descriptor that is zero for every pair of the
//     elements it is given (D2_Blip5 on W W, given Ta) has no table and is
//     refused;
//   - a function whose second derivative jumps (C^1) has no table at the
//     node cap, and one that is not finite at r = 0 none at all, each with
//     the reason; so have D2_Blip, whose third derivative jumps at its
//     knots, and D2_Bessel with RIN2B, the fourth derivative of whose
//     inner switch jumps at both of its ends (its derivative misses 1e-9
//     there), and D2_Tabulated refuses them naming the pair of elements;
//   - the AVX2 and portable kernels give the same values and derivatives
//     to rounding, and the tables use the AVX2 kernel exactly where the
//     CPU has AVX2 and FMA (cpu_has_avx2_fma(), in any build on x86-64);
//   - the radial table of a many-body descriptor (DM_Tabulated, its radial
//     source) reproduces the radial functions of DM_GPS_SQ (Gaussians,
//     Cut_Cos), DM_BSPS_SQ (spherical Bessel functions, Cut_Dummy) and
//     DM_mSQRT (the Gaussians of DM_mEAD, Cut_Poly) to 1e-9 in value and
//     derivative, is C^3 at its nodes to 1e-10, and the descriptor's
//     densities (calc_rho, calc_rho_pair) and force descriptors
//     (calc_dXijdri, calc_dXijdri_dXjidri) from it agree with the analytic
//     ones to 1e-9; without the source they are the analytic ones bit for
//     bit; a descriptor without radial functions (DM_EAD) takes no source,
//     and DM_PS_SQ, whose cubic blips have a third derivative that jumps,
//     is refused at the node cap with the reason;
//   - banded storage (the tables of D2_Blip5, 17 and 33 functions) gives
//     the values, derivatives and segment derivatives of full storage bit
//     for bit, with both kernels, in a band of at most 12 functions, the
//     same for 17 and 33 functions.
//
// Before the change: none of this existed (no radial tables; then no
// radial source of a many-body descriptor and no banded storage).

#include "catch2/catch.hpp"

#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/tadah.lammps/d2_tabulated.h>
#include <tadah/tadah.lammps/lammps_tadah.h>
#include <tadah/tadah.lammps/radial_table.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using tadah::D2_Tabulated;
using tadah::LammpsTadah;
using tadah::RadialKernel;
using tadah::RadialTable;
using tadah::RadialTableCheck;

/* A two-body potential of the TYPE2B line `type2b` with its grids, on the
 * elements `atom`, unit weights. */
std::unique_ptr<LammpsTadah> potential(const std::string& atom,
                                       const std::string& watom,
                                       const std::string& type2b,
                                       const std::string& grids,
                                       const std::string& cutoff,
                                       const std::string& rcut, int nw) {
    tadah::core::PeriodicTable::initialize();
    std::string w;
    for (int k = 0; k < nw; ++k) w += " 1";
    const std::string text =
        "POTENTIAL_FORMAT 1\n"
        "ATOM " + atom + "\n" + "WATOM " + watom + "\n" +
        "BIAS false\nDIMER false 0 false\nINIT2B true\nINITMB false\n"
        "LSCALE 1\nMODEL M_BLR BF_Linear\nNORM false\n" +
        "RCTYPE2B " + cutoff + "\nRCUT2B " + rcut + "\n" + "TYPE2B " +
        type2b + "\n" + grids + "WEIGHTS" + w + "\n";
    std::istringstream in(text);
    return std::make_unique<LammpsTadah>(
        tadah::core::CoreUserConfigParser().parse(in));
}

std::unique_ptr<LammpsTadah> blip5(const std::string& atom = "Ta",
                                   const std::string& watom = "1") {
    return potential(
        atom, watom, "D2_Blip5 17 17 * *",
        "CGRID2B 2 2.25 2.5 2.75 3 3.25 3.5 3.75 4 4.25 4.5 4.75 5 5.25 5.5 "
        "5.75 6\nSGRID2B 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3\n",
        "Cut_Poly", "6.70800157986389678", 17);
}

std::unique_ptr<LammpsTadah> bp() {
    return potential("Ta", "1", "D2_BP 9 9 Ta Ta",
                     "CGRID2B 0 0.7 1.4 2.1 2.8 3.5 4.2 4.9 5.6\n"
                     "SGRID2B 0.5 1 1.5 2 2.5 3 3.5 4 4.5\n",
                     "Cut_Cos", "5.5", 9);
}

std::unique_ptr<LammpsTadah> knot5() {
    return potential("Ta", "1", "D2_Knot5 8 0 Ta Ta",
                     "CGRID2B 2.2 2.6 3.0 3.5 4.0 4.5 5.0 5.5\n",
                     "Cut_Dummy", "5.5", 8);
}

std::unique_ptr<LammpsTadah> bessel() {
    return potential("Ta", "1", "D2_Bessel 16 Ta Ta", "", "Cut_Dummy", "6.0",
                     16);
}

std::unique_ptr<LammpsTadah> bessel_switched() {
    return potential("Ta", "1", "D2_Bessel 16 Ta Ta", "RIN2B 2.0\n",
                     "Cut_Dummy", "6.0", 16);
}

/* A potential of the whole text `body` after the common head, on Ta. */
std::unique_ptr<LammpsTadah> parsed(const std::string& body) {
    tadah::core::PeriodicTable::initialize();
    std::istringstream in(
        "POTENTIAL_FORMAT 1\nATOM Ta\nWATOM 1\nBIAS false\n"
        "DIMER false 0 false\nINIT2B true\nINITMB false\nLSCALE 1\n"
        "MODEL M_BLR BF_Linear\nNORM false\n" + body);
    return std::make_unique<LammpsTadah>(
        tadah::core::CoreUserConfigParser().parse(in));
}

/* D2_mJoin of D2_Blip5 3 and D2_Blip5 2 on Ta Ta (Cut_Poly 5.5). */
std::unique_ptr<LammpsTadah> mjoin() {
    return parsed("TYPE2B D2_mJoin\n"
                  "TYPE2B D2_Blip5 3 3 Ta Ta\nRCUT2B 5.5\nRCTYPE2B Cut_Poly\n"
                  "CGRID2B 2.5 3.5 4.5\nSGRID2B 3 3 3\n"
                  "TYPE2B D2_Blip5 2 2 Ta Ta\nRCUT2B 5.5\nRCTYPE2B Cut_Poly\n"
                  "CGRID2B 3 4\nSGRID2B 3 3\n"
                  "WEIGHTS 1 1 1 1 1\n");
}

std::unique_ptr<LammpsTadah> blip() {
    return potential("Ta", "1", "D2_Blip 6 6 Ta Ta",
                     "CGRID2B 2.5 3 3.5 4 4.5 5\nSGRID2B 1 1 1 1 1 1\n",
                     "Cut_Cos", "5.5", 6);
}

/* Every function of the table of (Zi, Zj), through the decorator, against
 * the descriptor's own calc_aed and calc_dXijdri, on 20000 points of
 * [0, rc] and at the limit from above 0: within 1e-9 of the function's largest |value| and
 * |derivative| there. The decorator is called with scale 0.5 on an aed
 * that holds 1 at every index (it adds) and an fd of 7 (it writes). */
void require_table_reproduces(const tadah::models::D2_Base& d,
                              const D2_Tabulated& tab, int Zi, int Zj) {
    const RadialTable* t = tab.table(Zi, Zj);
    REQUIRE(t != nullptr);
    const std::size_t m = d.size(), first = d.get_fidx();
    REQUIRE(static_cast<std::size_t>(t->m) == m);
    const double rc = d.get_rcut();
    constexpr int N = 20000;
    std::vector<double> av(m * (N + 1)), ad(m * (N + 1)), tv(m * (N + 1)),
        td(m * (N + 1));
    std::vector<double> sv(m, 0.0), sd(m, 0.0);
    tadah::core::aed_type a(first + m), b(first + m);
    tadah::core::fd_type fa(first + m), fb(first + m);
    for (int i = 0; i <= N; ++i) {
        const double r = i == 0 ? std::nextafter(0.0, 1.0) : rc * (i - 0.5) / N;
        a.set_zero();
        fa.set_zero();
        d.calc_aed(Zi, Zj, r, r * r, a, 1.0);
        d.calc_dXijdri(Zi, Zj, r, r * r, fa, 1.0);
        for (std::size_t k = 0; k < first + m; ++k) {
            b(k) = 1.0;
            for (int q = 0; q < 3; ++q) fb(k, q) = 7.0;
        }
        tab.calc_aed(Zi, Zj, r, r * r, b, 0.5);
        tab.calc_dXijdri(Zi, Zj, r, r * r, fb, 0.5);
        for (std::size_t k = 0; k < first; ++k) {
            REQUIRE(b(k) == 1.0);
            REQUIRE(fb(k, 0) == 7.0);
        }
        for (std::size_t j = 0; j < m; ++j) {
            av[j * (N + 1) + i] = a(first + j);
            ad[j * (N + 1) + i] = fa(first + j, 0);
            tv[j * (N + 1) + i] = 2.0 * (b(first + j) - 1.0);
            td[j * (N + 1) + i] = 2.0 * fb(first + j, 0);
            REQUIRE(fb(first + j, 1) == 7.0);   // x only
            sv[j] = std::max(sv[j], std::fabs(a(first + j)));
            sd[j] = std::max(sd[j], std::fabs(fa(first + j, 0)));
        }
    }
    for (std::size_t j = 0; j < m; ++j) {
        double ev = 0.0, ed = 0.0;
        for (int i = 0; i <= N; ++i) {
            ev = std::max(ev, std::fabs(tv[j * (N + 1) + i] - av[j * (N + 1) + i]));
            ed = std::max(ed, std::fabs(td[j * (N + 1) + i] - ad[j * (N + 1) + i]));
        }
        CAPTURE(d.label(), Zi, Zj, j, sv[j], sd[j], ev, ed, t->nr);
        REQUIRE(sv[j] > 0.0);
        REQUIRE(ev <= 1e-9 * sv[j]);
        REQUIRE(ed <= 1e-9 * sd[j]);
    }
    // calc_all writes what calc_aed and calc_dXijdri write
    for (const double r : {0.0, 0.37 * rc, 0.81 * rc, std::nextafter(rc, 0.0)}) {
        a.set_zero();
        fa.set_zero();
        b.set_zero();
        fb.set_zero();
        tab.calc_aed(Zi, Zj, r, r * r, a, 1.0);
        tab.calc_dXijdri(Zi, Zj, r, r * r, fa, 1.0);
        tab.calc_all(Zi, Zj, r, r * r, b, fb, 1.0);
        for (std::size_t j = first; j < first + m; ++j) {
            REQUIRE(b(j) == a(j));
            REQUIRE(fb(j, 0) == fa(j, 0));
        }
    }
    // beyond the cutoff nothing is written
    b.set_zero();
    fb.set_zero();
    tab.calc_all(Zi, Zj, std::nextafter(rc, 2 * rc), rc * rc, b, fb, 1.0);
    for (std::size_t j = 0; j < first + m; ++j) {
        REQUIRE(b(j) == 0.0);
        REQUIRE(fb(j, 0) == 0.0);
    }
}

/* Value and first three derivatives of the segments on both sides of
 * every interior node agree to 1e-10 of the largest of each over the
 * nodes. */
void require_c3(const RadialTable& t) {
    for (int j = 0; j < t.m; ++j) {
        for (int q = 0; q <= 3; ++q) {
            double scale = 0.0, diff = 0.0;
            for (int k = 1; k < t.nr - 1; ++k) {
                const double lo = t.derivative(k - 1, j, 1.0, q);
                const double hi = t.derivative(k, j, 0.0, q);
                scale = std::max(scale, std::fabs(hi));
                diff = std::max(diff, std::fabs(lo - hi));
            }
            CAPTURE(j, q, scale, diff);
            REQUIRE(diff <= 1e-10 * scale);
        }
    }
}

}  // namespace

TEST_CASE("RADTABLES: the radial tables of D2_Blip5, D2_BP, D2_Knot5 and "
          "D2_Bessel reproduce every function to 1e-9 and are C^3 at their "
          "nodes",
          "[radtables][lammps]") {
    struct Case {
        const char* section;
        const char* name;
        std::unique_ptr<LammpsTadah> (*make)();
    };
    const Case cases[] = {
        {"D2_Blip5", "D2_Blip5", [] { return blip5(); }},
        {"D2_BP", "D2_BP", [] { return bp(); }},
        {"D2_Knot5", "D2_Knot5", [] { return knot5(); }},
        {"D2_Bessel", "D2_Bessel", [] { return bessel(); }},
    };
    for (const Case& c : cases) {
        SECTION(c.section) {
            const auto lt = c.make();
            const tadah::models::D2_Base& d = *lt->S.d2b;
            REQUIRE(d.label() == c.name);
            const D2_Tabulated tab(d, {73});
            REQUIRE(tab.tables().size() == 1);
            REQUIRE(tab.checks()[0].ok);
            CHECK(tab.checks()[0].max_rel_val <= 1e-9);
            CHECK(tab.checks()[0].max_rel_der <= 1e-9);
            REQUIRE(tab.size() == d.size());
            REQUIRE(tab.get_rcut() == d.get_rcut());
            require_table_reproduces(d, tab, 73, 73);
            require_c3(tab.tables()[0]);
            // an element the potential does not have: nothing written
            REQUIRE(tab.table(73, 74) == nullptr);
            CHECK(tab.report().find("radial tables of " + std::string(c.name) +
                                    " ON (septic, ") == 0);
        }
    }
}

TEST_CASE("RADTABLES: two elements with pair weights take one table per "
          "pair of elements", "[radtables][lammps]") {
    const auto lt = blip5("Ta W", "3 2");
    const tadah::models::D2_Base& d = *lt->S.d2b;
    const D2_Tabulated tab(d, {73, 74});
    REQUIRE(tab.tables().size() == 3);   // Ta-Ta, Ta-W (= W-Ta), W-W
    REQUIRE(tab.table(73, 74) == tab.table(74, 73));
    REQUIRE(tab.table(73, 73) != tab.table(74, 74));
    REQUIRE(tab.table(73, 73) != tab.table(73, 74));
    for (const auto& zz : {std::pair<int, int>{73, 73}, {73, 74}, {74, 73},
                           {74, 74}})
        require_table_reproduces(d, tab, zz.first, zz.second);
}

TEST_CASE("RADTABLES: a D2_mJoin takes the tables of the pairs its joined "
          "descriptors hold; a descriptor zero for every pair is refused",
          "[radtables][lammps]") {
    SECTION("D2_mJoin of two D2_Blip5") {
        const auto lt = mjoin();
        const tadah::models::D2_Base& d = *lt->S.d2b;
        REQUIRE(d.label() == "D2_mJoin");
        REQUIRE(d.size() == 5);
        REQUIRE_FALSE(d.is_init_for_atoms(73, 73));   // the join holds none
        const D2_Tabulated tab(d, {73});
        REQUIRE(tab.tables().size() == 1);
        REQUIRE(tab.checks()[0].ok);
        require_table_reproduces(d, tab, 73, 73);
        // at r = 3.1 three functions are far from 0, of both lines
        tadah::core::aed_type a(5), b(5);
        tadah::core::fd_type fa(5), fb(5);
        a.set_zero(); b.set_zero(); fa.set_zero(); fb.set_zero();
        d.calc_all(73, 73, 3.1, 3.1 * 3.1, a, fa, 1.0);
        tab.calc_all(73, 73, 3.1, 3.1 * 3.1, b, fb, 1.0);
        int away = 0;
        for (std::size_t k = 0; k < 5; ++k) {
            CAPTURE(k, a(k), b(k), fa(k, 0), fb(k, 0));
            if (std::fabs(a(k)) > 1e-3) ++away;
            REQUIRE(std::fabs(b(k) - a(k)) <= 1e-9 * std::fabs(a(k)) + 1e-15);
            REQUIRE(std::fabs(fb(k, 0) - fa(k, 0)) <=
                    1e-9 * std::fabs(fa(k, 0)) + 1e-15);
        }
        REQUIRE(away >= 3);
        CHECK(tab.report().find("radial tables of D2_mJoin ON (septic, 5 "
                                "functions): 1 table of ") == 0);
    }
    SECTION("D2_Blip5 on W W, given Ta alone") {
        const auto lt = potential(
            "Ta W", "1 1", "D2_Blip5 3 3 W W",
            "CGRID2B 2.5 3.5 4.5\nSGRID2B 3 3 3\n", "Cut_Poly", "5.5", 3);
        const tadah::models::D2_Base& d = *lt->S.d2b;
        // both elements: the table of W-W alone
        REQUIRE(D2_Tabulated(d, {73, 74}).tables().size() == 1);
        try {
            const D2_Tabulated tab(d, {73});
            FAIL("a descriptor zero for every pair took a table");
        } catch (const std::runtime_error& e) {
            REQUIRE(std::string(e.what()) ==
                    "the two-body descriptor D2_Blip5 has no radial table: "
                    "it is zero for every pair of the elements Ta");
        }
    }
}

TEST_CASE("RADTABLES: functions that miss the tolerance at the node cap, "
          "or are not finite, have no table", "[radtables][lammps]") {
    SECTION("a C^1 function: its second derivative jumps at r = 1.2345") {
        const auto f = [](double r, double* v, double* d) {
            const double x = r - 1.2345;
            v[0] = std::exp(-r);
            d[0] = -std::exp(-r);
            v[1] = x * std::fabs(x);
            d[1] = 2.0 * std::fabs(x);
        };
        RadialTable t;
        const RadialTableCheck chk =
            tadah::build_radial_table(t, 2, 5.0, f, RadialKernel::Portable);
        CAPTURE(chk.why);
        REQUIRE_FALSE(chk.ok);
        REQUIRE(chk.finite);
        REQUIRE(chk.nr == 8189);   // 2048, 4095, 8189 nodes tried
        REQUIRE(chk.worst == 1);
        REQUIRE(std::fabs(chk.worst_r - 1.2345) < 2 * 5.0 / 8188);
        REQUIRE(chk.why.find("function 2 misses rel tol 1e-9 near r=1.234") == 0);
        REQUIRE(t.c.empty());
        REQUIRE(t.nr == 0);
    }
    SECTION("a function not finite at r = 0") {
        const auto f = [](double r, double* v, double* d) {
            v[0] = 1.0 / r;
            d[0] = -1.0 / (r * r);
        };
        RadialTable t;
        const RadialTableCheck chk =
            tadah::build_radial_table(t, 1, 5.0, f, RadialKernel::Portable);
        REQUIRE_FALSE(chk.ok);
        REQUIRE_FALSE(chk.finite);
        REQUIRE(chk.nr == 2048);
        REQUIRE(chk.why == "a function is not finite on [0, 5]");
    }
    SECTION("D2_Blip, whose third derivative jumps at its knots") {
        const auto lt = blip();
        try {
            const D2_Tabulated tab(*lt->S.d2b, {73});
            FAIL("D2_Blip took a table");
        } catch (const std::runtime_error& e) {
            const std::string what = e.what();
            CAPTURE(what);
            REQUIRE(what.find("the radial table of D2_Blip for Ta-Ta has no "
                              "certified range at 8189 nodes: function ") == 0);
            REQUIRE(what.find(" misses rel tol 1e-9 near r=") !=
                    std::string::npos);
        }
    }
    SECTION("D2_Bessel with RIN2B, whose inner switch is C^3 only") {
        const auto lt = bessel_switched();
        try {
            const D2_Tabulated tab(*lt->S.d2b, {73});
            FAIL("D2_Bessel with RIN2B took a table");
        } catch (const std::runtime_error& e) {
            const std::string what = e.what();
            CAPTURE(what);
            REQUIRE(what.find("the radial table of D2_Bessel for Ta-Ta has "
                              "no certified range at 8189 nodes: function ") ==
                    0);
            REQUIRE(what.find(" misses rel tol 1e-9 near r=") !=
                    std::string::npos);
        }
    }
}

TEST_CASE("RADTABLES: the AVX2 and portable kernels agree, and the tables "
          "take the AVX2 kernel where the CPU has it", "[radtables][lammps]") {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    REQUIRE(tadah::radial_avx2_built());
#endif
    const bool avx2 = tadah::radial_avx2_built() && tadah::cpu_has_avx2_fma();
    REQUIRE((tadah::best_radial_kernel() == RadialKernel::Avx2) == avx2);
    const auto lt = blip5();
    D2_Tabulated tab(*lt->S.d2b, {73});
    REQUIRE(tab.kernel() == tadah::best_radial_kernel());
    REQUIRE(tab.tables()[0].kernel == tadah::best_radial_kernel());
    CHECK(tab.report().find(avx2 ? "; AVX2 kernel" : "; portable kernel") !=
          std::string::npos);
    if (!avx2) return;   // the AVX2 kernel needs the instructions

    RadialTable p = tab.tables()[0], x = tab.tables()[0];
    p.use_kernel(RadialKernel::Portable);
    x.use_kernel(RadialKernel::Avx2);
    REQUIRE(p.eval_all_fn != x.eval_all_fn);
    const int m = p.m, mp = p.mpad;
    std::vector<double> pv(mp), pd(mp), xv(mp), xd(mp), pv2(mp), xv2(mp);
    std::vector<double> sv(m, 0.0), sd(m, 0.0), ev(m, 0.0), ed(m, 0.0);
    for (int i = 0; i <= 5000; ++i) {
        const double r = p.rc * i / 5000.0 * (1 - 1e-12);
        p.eval_all(r, pv.data(), pd.data());
        x.eval_all(r, xv.data(), xd.data());
        p.eval_val(r, pv2.data());
        x.eval_val(r, xv2.data());
        for (int j = 0; j < m; ++j) {
            // the values alone: the same Horner steps
            REQUIRE(std::fabs(pv2[j] - pv[j]) <= 1e-15 * std::fabs(pv[j]) + 1e-300);
            REQUIRE(std::fabs(xv2[j] - xv[j]) <= 1e-15 * std::fabs(xv[j]) + 1e-300);
            sv[j] = std::max(sv[j], std::fabs(pv[j]));
            sd[j] = std::max(sd[j], std::fabs(pd[j]));
            ev[j] = std::max(ev[j], std::fabs(pv[j] - xv[j]));
            ed[j] = std::max(ed[j], std::fabs(pd[j] - xd[j]));
        }
        for (int j = m; j < mp; ++j) {   // the padding stays 0
            REQUIRE(xv[j] == 0.0);
            REQUIRE(xd[j] == 0.0);
        }
    }
    for (int j = 0; j < m; ++j) {
        CAPTURE(j, sv[j], sd[j], ev[j], ed[j]);
        REQUIRE(ev[j] <= 1e-13 * sv[j]);
        REQUIRE(ed[j] <= 1e-13 * sd[j]);
    }
}

namespace {

using tadah::DM_Tabulated;

/* A many-body potential of the TYPEMB block `mb` (its TYPEMB line and
 * keys) on Ta, with nw unit weights. */
std::unique_ptr<LammpsTadah> many_body(const std::string& mb, int nw) {
    tadah::core::PeriodicTable::initialize();
    std::string w;
    for (int k = 0; k < nw; ++k) w += " 1";
    std::istringstream in(
        "POTENTIAL_FORMAT 1\nATOM Ta\nWATOM 1.3\nBIAS false\n"
        "DIMER false 0 false\nINIT2B false\nINITMB true\nLSCALE 1\n"
        "MODEL M_BLR BF_Linear\nNORM false\n" + mb + "WEIGHTS" + w + "\n");
    return std::make_unique<LammpsTadah>(
        tadah::core::CoreUserConfigParser().parse(in));
}

/* Every radial function of `d` from its table against its analytic form,
 * on 20000 points of [0, rc] and at the limit from above 0: within 1e-9 of
 * the function's largest |value| and |derivative| there; the source
 * scales by s, and gives the values alone as it gives them with the
 * derivatives. */
void require_source_reproduces(const tadah::models::DM_Base& d,
                               const DM_Tabulated& src) {
    const std::size_t m = d.radial_size();
    REQUIRE(static_cast<std::size_t>(src.table().m) == m);
    const double rc = d.get_rcut();
    constexpr int N = 20000;
    std::vector<double> av(m), ad(m), tv(m), td(m), tv2(m);
    std::vector<double> sv(m, 0.0), sd(m, 0.0), ev(m, 0.0), ed(m, 0.0);
    for (int i = 0; i <= N; ++i) {
        const double r = i == 0 ? std::nextafter(0.0, 1.0) : rc * (i - 0.5) / N;
        d.radial_functions(r, av.data(), ad.data());
        src.eval(r, 0.5, tv.data(), td.data());
        src.eval(r, 0.5, tv2.data());
        for (std::size_t j = 0; j < m; ++j) {
            REQUIRE(tv2[j] == tv[j]);
            sv[j] = std::max(sv[j], std::fabs(av[j]));
            sd[j] = std::max(sd[j], std::fabs(ad[j]));
            ev[j] = std::max(ev[j], std::fabs(2.0 * tv[j] - av[j]));
            ed[j] = std::max(ed[j], std::fabs(2.0 * td[j] - ad[j]));
        }
    }
    for (std::size_t j = 0; j < m; ++j) {
        CAPTURE(d.label(), j, sv[j], sd[j], ev[j], ed[j], src.table().nr);
        REQUIRE(sv[j] > 0.0);
        REQUIRE(ev[j] <= 1e-9 * sv[j]);
        REQUIRE(ed[j] <= 1e-9 * sd[j]);
    }
}

/* The densities (calc_rho, calc_rho_pair) and force descriptors
 * (calc_dXijdri, calc_dXijdri_dXjidri) of `d` with its radial source
 * against those without it, for pairs of Ta along a skew direction at 400
 * distances of (0, rc]: within 1e-9 of the largest entry of each. Without
 * the source they are bit for bit those of the analytic descriptor. */
void require_descriptor_agrees(tadah::models::DM_Base& d,
                               const DM_Tabulated& src) {
    const std::size_t nrho = d.rhoi_size() + d.rhoip_size();
    const std::size_t nfd = d.get_fidx() + d.size();
    const double rc = d.get_rcut();
    const double ux = 0.48, uy = -0.6, uz = std::sqrt(1.0 - ux * ux - uy * uy);
    struct Out {
        std::vector<double> rho, rho2, fd;
    };
    const auto eval = [&](const double r) {
        const tadah::core::Vec3d v(r * ux, r * uy, r * uz);
        tadah::core::rho_type ri, rj, pi, pj;
        d.init_rhoi(ri);
        d.init_rhoi(rj);
        d.init_rhoi(pi);
        d.init_rhoi(pj);
        d.calc_rho(73, 73, r, r * r, v, ri, 0.7);
        d.calc_rho_pair(73, r, r * r, v, pi, pj, 0.7);
        // F'(rho) of both atoms: smooth values of either sign
        for (std::size_t k = d.rhoi_size(); k < nrho; ++k) {
            ri(k) = std::sin(0.37 * k + 0.2);
            rj(k) = std::cos(0.53 * k + 0.1);
        }
        tadah::core::fd_type f1(nfd), f2(nfd);
        f1.set_zero();
        f2.set_zero();
        d.calc_dXijdri(73, 73, r, r * r, v, ri, f1, 0.7);
        d.calc_dXijdri_dXjidri(73, 73, r, r * r, v, ri, rj, f2, 0.7);
        Out o;
        for (std::size_t k = 0; k < d.rhoi_size(); ++k) {
            o.rho.push_back(ri(k));
            o.rho2.push_back(pi(k));
            o.rho2.push_back(pj(k));
        }
        for (std::size_t k = 0; k < nfd; ++k)
            for (int q = 0; q < 3; ++q) {
                o.fd.push_back(f1(k, q));
                o.fd.push_back(f2(k, q));
            }
        return o;
    };
    const auto close = [](const std::vector<double>& a,
                          const std::vector<double>& b, const double scale) {
        REQUIRE(a.size() == b.size());
        for (std::size_t k = 0; k < a.size(); ++k) {
            CAPTURE(k, a[k], b[k], scale);
            REQUIRE(std::fabs(a[k] - b[k]) <= 1e-9 * scale);
        }
    };
    std::vector<Out> an, tab;
    double srho = 0.0, sfd = 0.0;
    REQUIRE(d.radial_source() == nullptr);
    for (int i = 1; i <= 400; ++i) {
        const double r = rc * i / 400.0 * (1 - 1e-12);
        an.push_back(eval(r));
        for (const double x : an.back().rho) srho = std::max(srho, std::fabs(x));
        for (const double x : an.back().fd) sfd = std::max(sfd, std::fabs(x));
    }
    REQUIRE(srho > 0.0);
    REQUIRE(sfd > 0.0);
    d.set_radial_source(&src);
    REQUIRE(d.radial_source() == &src);
    for (int i = 1; i <= 400; ++i)
        tab.push_back(eval(rc * i / 400.0 * (1 - 1e-12)));
    d.set_radial_source(nullptr);
    for (int i = 1; i <= 400; ++i) {
        CAPTURE(d.label(), i);
        close(tab[i - 1].rho, an[i - 1].rho, srho);
        close(tab[i - 1].rho2, an[i - 1].rho2, srho);
        close(tab[i - 1].fd, an[i - 1].fd, sfd);
        // without the source: the analytic descriptor, bit for bit
        const Out again = eval(rc * i / 400.0 * (1 - 1e-12));
        REQUIRE(again.rho == an[i - 1].rho);
        REQUIRE(again.rho2 == an[i - 1].rho2);
        REQUIRE(again.fd == an[i - 1].fd);
    }
}

}  // namespace

TEST_CASE("RADTABLES: the radial table of a many-body descriptor reproduces "
          "its radial functions to 1e-9, is C^3 at its nodes, and gives its "
          "densities and forces to 1e-9",
          "[radtables][lammps]") {
    struct Case {
        const char* name;
        std::string mb;
        int nw;
    };
    const Case cases[] = {
        // Gaussian radial functions (GaussianRadial), Cut_Cos
        {"DM_GPS_SQ",
         "TYPEMB DM_GPS_SQ 2 6 6 Ta Ta\nCGRIDMB 0 1 2 3 4 5\n"
         "SGRIDMB 1 1.5 2 2.5 3 3.5\nRCTYPEMB Cut_Cos\nRCUTMB 5.5\n",
         18},
        // spherical Bessel radial functions (BesselRadial), Cut_Dummy
        {"DM_BSPS_SQ",
         "TYPEMB DM_BSPS_SQ 2 8 Ta Ta\nRCTYPEMB Cut_Dummy\nRCUTMB 5.5\n", 24},
        // the Gaussians of DM_mEAD, Cut_Poly
        {"DM_mSQRT",
         "TYPEMB DM_mSQRT 0 3 3 3 3 Ta Ta\nCGRIDMB 2.6 3.4 4.2\n"
         "SGRIDMB 1.5 1.5 1.5\nCEMBFUNC 1 1 1\nSEMBFUNC 1 1 1\n"
         "RCTYPEMB Cut_Poly\nRCUTMB 5.5\n",
         3},
    };
    for (const Case& c : cases) {
        SECTION(c.name) {
            const auto lt = many_body(c.mb, c.nw);
            tadah::models::DM_Base& d = *lt->S.dmb;
            REQUIRE(d.label() == c.name);
            REQUIRE(d.radial_size() > 0);
            const DM_Tabulated src(d);
            REQUIRE(src.check().ok);
            CHECK(src.check().max_rel_val <= 1e-9);
            CHECK(src.check().max_rel_der <= 1e-9);
            REQUIRE(src.table().rc == d.get_rcut());
            REQUIRE(src.kernel() == tadah::best_radial_kernel());
            require_source_reproduces(d, src);
            require_c3(src.table());
            require_descriptor_agrees(d, src);
            CHECK(src.report().find("radial tables of " + std::string(c.name) +
                                    " ON (septic, " +
                                    std::to_string(d.radial_size()) +
                                    " functions): 1 table of ") == 0);
        }
    }
}

TEST_CASE("RADTABLES: a many-body descriptor without radial functions takes "
          "no source; one whose table does not certify is refused",
          "[radtables][lammps]") {
    SECTION("DM_EAD") {
        const auto lt = many_body(
            "TYPEMB DM_EAD 2 2 2 Ta Ta\nCGRIDMB 2.8 3.6\nSGRIDMB 1.0 1.1\n"
            "RCTYPEMB Cut_Cos\nRCUTMB 4.5\n",
            6);
        tadah::models::DM_Base& d = *lt->S.dmb;
        REQUIRE(d.radial_size() == 0);
        const auto other = many_body(
            "TYPEMB DM_GPS_SQ 2 2 2 Ta Ta\nCGRIDMB 2.8 3.6\nSGRIDMB 1.0 1.1\n"
            "RCTYPEMB Cut_Cos\nRCUTMB 4.5\n",
            6);
        const DM_Tabulated src(*other->S.dmb);
        d.set_radial_source(&src);
        REQUIRE(d.radial_source() == nullptr);
        try {
            const DM_Tabulated none(d);
            FAIL("DM_EAD took a radial table");
        } catch (const std::runtime_error& e) {
            REQUIRE(std::string(e.what()) ==
                    "the many-body descriptor DM_EAD has no radial functions "
                    "to tabulate");
        }
    }
    SECTION("DM_PS_SQ, whose cubic blips have a third derivative that jumps") {
        const auto lt = many_body(
            "TYPEMB DM_PS_SQ 2 3 3 Ta Ta\nCGRIDMB 2.5 3.5 4.5\n"
            "SGRIDMB 1 1 1\nRCTYPEMB Cut_Cos\nRCUTMB 5.5\n",
            9);
        try {
            const DM_Tabulated src(*lt->S.dmb);
            FAIL("DM_PS_SQ took a radial table");
        } catch (const std::runtime_error& e) {
            const std::string what = e.what();
            CAPTURE(what);
            REQUIRE(what.find("the radial table of DM_PS_SQ has no certified "
                              "range at 8189 nodes: function ") == 0);
            REQUIRE(what.find(" misses rel tol 1e-9 near r=") !=
                    std::string::npos);
        }
    }
}

TEST_CASE("RADTABLES: banded storage of functions of compact support "
          "evaluates what full storage does, bit for bit, in a band that "
          "does not grow with the number of functions",
          "[radtables][lammps]") {
    /* The functions of D2_Blip5 on Ta-Ta, as D2_Tabulated samples them. */
    const auto functions = [](const tadah::models::D2_Base& d) {
        const std::size_t first = d.get_fidx(), m = d.size();
        return [&d, first, m](const double r, double* v, double* dv) {
            tadah::core::aed_type aed(first + m);
            tadah::core::fd_type fd(first + m);
            aed.set_zero();
            fd.set_zero();
            d.calc_all(73, 73, r, r * r, aed, fd, 1.0);
            for (std::size_t j = 0; j < m; ++j) {
                v[j] = aed(first + j);
                dv[j] = fd(first + j, 0);
            }
        };
    };
    // 17 and 33 blips 0.25 A apart, from 2 A
    std::string c33 = "CGRID2B", s33 = "SGRID2B";
    for (int k = 0; k < 33; ++k) {
        c33 += " " + std::to_string(2.0 + 0.25 * k);
        s33 += " 3";
    }
    const auto lt17 = blip5();
    const auto lt33 = potential("Ta", "1", "D2_Blip5 33 33 * *",
                                c33 + "\n" + s33 + "\n", "Cut_Poly", "10.75",
                                33);
    std::vector<int> bands;
    std::vector<double> per_segment;
    for (const auto* lt : {lt17.get(), lt33.get()}) {
        const tadah::models::D2_Base& d = *lt->S.d2b;
        const auto f = functions(d);
        const int m = static_cast<int>(d.size());
        for (const RadialKernel k :
             {RadialKernel::Portable, tadah::best_radial_kernel()}) {
            RadialTable band, full;
            REQUIRE(tadah::build_radial_table(band, m, d.get_rcut(), f, k).ok);
            REQUIRE(tadah::build_radial_table(full, m, d.get_rcut(), f, k,
                                              tadah::kRadialTableNodes,
                                              tadah::kRadialTableMaxNodes,
                                              tadah::kCollapseRelTol, false)
                        .ok);
            CAPTURE(m, band.band, band.mpad, band.nr, full.nr);
            REQUIRE(band.banded());
            REQUIRE_FALSE(full.banded());
            REQUIRE(band.nr == full.nr);
            REQUIRE(band.band % tadah::kRadialLanes == 0);
            REQUIRE(band.bytes() * band.mpad == full.bytes() * band.band);
            const int mp = band.mpad;
            std::vector<double> bv(mp), bd(mp), fv(mp), fdv(mp), bv2(mp),
                fv2(mp);
            for (int i = 0; i <= 20000; ++i) {
                const double r = band.rc * i / 20000.0;
                band.eval_all(r, bv.data(), bd.data());
                full.eval_all(r, fv.data(), fdv.data());
                band.eval_val(r, bv2.data());
                full.eval_val(r, fv2.data());
                REQUIRE(bv == fv);
                REQUIRE(bd == fdv);
                REQUIRE(bv2 == fv2);
            }
            for (int s = 0; s < band.nr - 1; s += 7)
                for (int j = 0; j < m; ++j)
                    for (int q = 0; q <= 3; ++q)
                        REQUIRE(band.derivative(s, j, 0.3, q) ==
                                full.derivative(s, j, 0.3, q));
            if (k == RadialKernel::Portable) {
                bands.push_back(band.band);
                per_segment.push_back(static_cast<double>(band.bytes()) /
                                      (band.nr - 1));
            }
        }
    }
    // at most 9 blips cover a segment: a band of 12 for 17 and 33 functions
    CAPTURE(bands[0], bands[1]);
    REQUIRE(bands[0] <= 12);
    REQUIRE(bands[1] == bands[0]);
    REQUIRE(per_segment[1] == per_segment[0]);
}
