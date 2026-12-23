// SPDX-License-Identifier: LGPL-2.1-or-later
// test_eam_species_fastpath.cpp
//
// The EAM tables of pair_style tadah (EAMFAST, the default) for linear
// potentials of several elements, with BIAS or with NORM, against the
// generic kernel (EAMFAST false), through the real pair style
// (LammpsRunner, pair_coeff * * EXTERN):
//   - B2 (ATOM Ta W, D2_Blip5 17 on every pair, DM_Embed with WATOM 3 2),
//     B2bias (the same with BIAS true: an intercept energy per element) on
//     a displaced bcc Ta-W cell, and the one-element NORM true, BIAS true
//     potential on a displaced bcc Ta cell take the tables; energies agree
//     to 1e-12 eV/atom and forces to 1e-9 of the largest force;
//   - B2bias with a density cutoff of 3.0, or a pair cutoff of 3.0,
//     against the other cutoff near 6 (each table then keeps a grid of its
//     own: tadah::eam_grid), with the same agreement;
//   - B2bias under `pair_style tadah table cubic` takes the cubic tables,
//     and B2's two-body term alone (INITMB false), with BIAS false and
//     true, the pair-function tables, with the same agreement;
//   - pair_coeff lines that map the types to the elements in the other
//     order, two types to one element, or every type to one element give
//     the generic kernel's energies and forces, and one that maps a type to
//     NULL (under pair_style hybrid, the type's atoms in pair_style zero)
//     those of the generic kernel on the cell without that type's atoms;
//   - a nonlinear model, a DIMER potential and a many-body term that is not
//     a function of a sum of pair densities keep the generic kernel, and
//     the LAMMPS log says why;
//   - under pair_style hybrid (Ta NULL, the type-2 atoms in pair_style
//     zero), the generic kernels of B2 (EAMFAST false) and of a nonlinear
//     many-body model give the energies and forces of pair_style tadah on
//     the cell without the type-2 atoms, to the tolerances above, and the
//     hybrid style's communication sizes cover those of pair_style tadah,
//     the EAM tables' too.
//
// Before the fix: pair_style tadah tabulated only a potential of one
// LAMMPS type without BIAS, so the first two cases ran the generic kernel
// (eam_fast false) and the third had no log line. Under pair_style hybrid
// the hybrid style kept the communication sizes that pair_style tadah had
// before its pair_coeff (0), so the generic kernels wrote their per-atom
// values past the end of the reverse-communication buffer.

#include "catch2/catch.hpp"
#include "scratch_tmpdir.h"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/runners.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <atom.h>
#include <force.h>
#include <pair.h>
#include <pair_tadah.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

/* B2: Ta and W, one pair function for every pair of elements, a density
 * w_ij g(r) at an atom of element i from a neighbour of element j (WATOM
 * 3 2: the pair weights of Ta-Ta, W-W and Ta-W differ; w_ij = w_ji, so
 * the densities at Ta from W and at W from Ta are one table), BIAS
 * false. */
const char* kB2 =
    "POTENTIAL_FORMAT 1\n"
    "DESCRIPTOR ta DM_Embed\n"
    "  PAIRS * *\n"
    "  DENSITY\n"
    "    BASIS Gaussian\n"
    "    CENTRES 0\n"
    "    ETA 0.1555689203144609\n"
    "    FORM NONNEG\n"
    "    AMPLITUDES 1\n"
    "    CUTOFF\n"
    "      TYPE Cut_Poly\n"
    "      RADIUS 5.458369291051874\n"
    "    ENDCUTOFF\n"
    "  ENDDENSITY\n"
    "  EMBEDDING\n"
    "    BASIS Blip5\n"
    "    CENTRES 0 1 2 3 4 5 6 7 8 9 10\n"
    "    ETA 1.2247 1.2247 1.2247 1.2247 1.2247 1.2247 1.2247 1.2247 "
    "1.2247 1.2247 1.2247\n"
    "    REFERENCE ZERO\n"
    "    ENVELOPE\n"
    "      TYPE OFF\n"
    "    ENDENVELOPE\n"
    "  ENDEMBEDDING\n"
    "ENDDESCRIPTOR\n"
    "ATOM Ta W\n"
    "CGRID2B 2 2.25 2.5 2.75 3 3.25 3.5 3.75 4 4.25 4.5 4.75 5 5.25 5.5 "
    "5.75 6\n"
    "DIMER false 0 false\n"
    "INIT2B true\n"
    "INITMB true\n"
    "LSCALE 1\n"
    "MODEL M_BLR BF_Linear\n"
    "NORM false\n"
    "RCTYPE2B Cut_Poly\n"
    "RCUT2B 6.70800157986389678\n"
    "SGRID2B 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3\n"
    "TYPE2B D2_Blip5 17 17 * *\n"
    "TYPEMB @ta\n"
    "WATOM 3 2\n";

/* The weights of B2 after its intercept columns, if any. */
const char* kB2Weights =
    "-0.810747055425495411 -0.729650401975454499 -0.74091825689505475 "
    "-0.549453945348042816 -0.460764967155902372 -0.253534550510723156 "
    "-0.175739483669944241 0.0765052647058320767 0.0443317361213336758 "
    "0.144851897042910793 0.151482311343474119 0.136509350641446314 "
    "0.268770550554046472 0.153111152649938798 0.727010878252562276 "
    "0.0828186569051410082 2.28621633116850331 -8.33031784709504208 "
    "-2.14094504672318653 -6.96935187568785341 -6.09825602233969288 "
    "-4.31664479666641121 -2.47304313420057031 -0.536110519859230639 "
    "1.38073681769224477 3.45377675441823895 5.13682870138277181 "
    "7.51463615886327219";

std::string b2() {
    return std::string(kB2) + "BIAS false\nWEIGHTS " + kB2Weights + "\n";
}

/* B2bias: B2 with BIAS true, intercept energies -1.5 eV (Ta) and -2.5 eV
 * (W). */
std::string b2bias() {
    return std::string(kB2) + "BIAS true\nWEIGHTS -1.5 -2.5 " + kB2Weights +
           "\n";
}

/* B2's two-body term alone (INITMB false): a pair function for each pair
 * of elements (WATOM 3 2 weights the pairs of Ta, of W and of Ta and W
 * differently), with BIAS false or with the intercept energies of
 * b2bias(). */
std::string pair2b(bool bias) {
    std::string text = kB2;
    const std::size_t a = text.find("DESCRIPTOR ta");
    const std::size_t b = text.find("ENDDESCRIPTOR\n") + 14;
    text.erase(a, b - a);
    const std::size_t m = text.find("INITMB true\n");
    text.replace(m, 12, "INITMB false\n");
    const std::size_t t = text.find("TYPEMB @ta\n");
    text.erase(t, 11);
    std::istringstream w(kB2Weights);
    std::string weights, x;
    for (int k = 0; k < 17 && w >> x; ++k) weights += " " + x;  // D2_Blip5 17
    return text + (bias ? "BIAS true\nWEIGHTS -1.5 -2.5" : "BIAS false\nWEIGHTS") +
           weights + "\n";
}

/* One element, NORM true and BIAS true, as tadah train writes a linear
 * model with NORM: the weights act on the raw descriptors, the
 * normalisation's constant is in the intercept weight. */
const char* kNorm =
    "POTENTIAL_FORMAT 1\n"
    "DESCRIPTOR ta DM_Embed\n"
    "  PAIRS Ta Ta\n"
    "  DENSITY\n"
    "    BASIS Gaussian\n"
    "    CENTRES 2.88\n"
    "    ETA 8\n"
    "    FORM NONNEG\n"
    "    AMPLITUDES 1\n"
    "    CUTOFF\n"
    "      TYPE Cut_Poly\n"
    "      RADIUS 5\n"
    "    ENDCUTOFF\n"
    "  ENDDENSITY\n"
    "  EMBEDDING\n"
    "    BASIS Blip5\n"
    "    CENTRES 0.5 0.75 1 1.25 1.5\n"
    "    ETA 2.45 2.45 2.45 2.45 2.45\n"
    "    REFERENCE ZERO\n"
    "    ENVELOPE\n"
    "      TYPE OFF\n"
    "    ENDENVELOPE\n"
    "  ENDEMBEDDING\n"
    "ENDDESCRIPTOR\n"
    "ATOM Ta\n"
    "BIAS true\n"
    "CGRID2B 1 2.43333333333333357 3.8666666666666667 5.29999999999999982\n"
    "DIMER false 0 false\n"
    "INIT2B true\n"
    "INITMB true\n"
    "LSCALE 1\n"
    "MODEL M_BLR BF_Linear\n"
    "NMEAN 1 0.7263502934310333 0.757180675692514571 0.571562681400100026 "
    "0.010083595286359848 0.115242818349223841 0.799668770618427893 "
    "0.964957818095012798 0.569533858194006481 0.158111412210511587\n"
    "NORM true\n"
    "NSTDEV 0 0.0126394116213449856 0.0135122679610815734 "
    "0.00510207177931286653 0.000495931641098129356 0.0727490577128311056 "
    "0.0654342558687461134 0.0337865472241251769 0.0823096540577634012 "
    "0.0439019793535722208\n"
    "RCTYPE2B Cut_Poly\n"
    "RCUT2B 5.29999999999999982\n"
    "SGRID2B 0.150000000000000022 0.323165203504782617 0.696238325041916961 "
    "1.50000000000000044\n"
    "TYPE2B D2_Blip5 4 4 Ta Ta\n"
    "TYPEMB @ta\n"
    "WATOM 0.308999999999999997\n"
    "WEIGHTS -7.54743639652170017 81.4632530094007592 -75.233247884456091 "
    "-8.33873357072307542 -16.6988742378894486 3.19511509228572521 "
    "-1.99842734828438484 4.38983163165570112 -2.39873626732000789 "
    "3.81232863020726009\n";

tadah::core::Context parse(const std::string& text) {
    std::istringstream in(text);
    return tadah::core::CoreUserConfigParser().parse(in);
}

/* A 4x4x4 bcc cell (128 atoms, a = 3.30 A) of `ntypes` types, the atoms
 * moved at random by up to 0.15 A: with two types 30 % of the atoms of
 * type 2; with three 30 % of type 3 and half of the rest of type 2. The
 * `pair` lines give the pair style. */
std::vector<std::string> cell(int ntypes, const std::vector<std::string>& pair) {
    std::vector<std::string> s = {
        "clear",
        "units metal",
        "boundary p p p",
        "atom_style atomic",
        "atom_modify map array",
        "lattice bcc 3.30",
        "region box block 0 4 0 4 0 4",
        "create_box " + std::to_string(ntypes) + " box",
        "create_atoms 1 box",
    };
    if (ntypes == 2) s.push_back("set type 1 type/fraction 2 0.3 4321");
    if (ntypes == 3) {
        s.push_back("set type 1 type/fraction 3 0.3 4321");
        s.push_back("set type 1 type/fraction 2 0.5 8765");
    }
    s.push_back("displace_atoms all random 0.15 0.15 0.15 1234 units box");
    s.push_back("mass * 180.948");
    s.insert(s.end(), pair.begin(), pair.end());
    s.push_back("neighbor 2.0 bin");
    s.push_back("variable e equal pe");
    s.push_back("run 0 post no");
    return s;
}

std::vector<std::string> tadah_coeff(const std::string& elements) {
    return {"pair_style tadah", "pair_coeff * * EXTERN " + elements};
}

/* The pair style tadah of the instance, inside pair_style hybrid too. */
LAMMPS_NS::PairTadah* pair_tadah(LAMMPS_NS::LAMMPS* lmp) {
    return dynamic_cast<LAMMPS_NS::PairTadah*>(
        lmp->force->pair_match("tadah", 1));
}

struct Run {
    bool fast = false;   // the EAM tables
    int element = -1;    // LammpsTadah::eam_element
    double e = 0.0;
    int n = 0;
    int ntype2 = 0;          // atoms of LAMMPS type 2
    std::vector<double> f;   // by atom ID (0 for an ID not held)
    std::string log;
    // comm_forward, comm_reverse and comm_reverse_off of force->pair (under
    // pair_style hybrid the hybrid style) and of pair_style tadah
    std::array<int, 3> comm_pair{}, comm_tadah{};
};

/* run 0 of `script` with the potential `text` (EAMFAST false appended for
 * the generic kernel); the LAMMPS log is read back. With run0 false the
 * script ends at its pair_coeff line: no energy or forces. */
Run run(const std::string& text, bool eamfast,
        std::vector<std::string> script, bool run0 = true) {
    if (!run0) script.resize(script.size() - 3);   // neighbor, variable, run
    const tadah::core::Context pot =
        parse(eamfast ? text : text + "EAMFAST false\n");
    const std::string log =
        solvers_test::unique_temp_path("eam_species_", ".log").string();
    Run r;
    {
        LammpsRunner runner;
        auto lmp = runner.create_instance(
            {"lmp", "-log", log, "-screen", "none"});
        REQUIRE(lmp != nullptr);
        REQUIRE(runner.run_script(lmp, script, pot));
        const LAMMPS_NS::PairTadah* pt = pair_tadah(lmp.get());
        REQUIRE(pt != nullptr);
        r.fast = pt->lammps_tadah()->eam_fast;
        r.element = pt->lammps_tadah()->eam_element;
        const LAMMPS_NS::Pair* p = lmp->force->pair;
        r.comm_pair = {p->comm_forward, p->comm_reverse, p->comm_reverse_off};
        r.comm_tadah = {pt->comm_forward, pt->comm_reverse,
                        pt->comm_reverse_off};
        if (run0) {
            r.e = std::stod(runner.get_variable(lmp, "e"));
            r.n = static_cast<int>(lmp->atom->natoms);
            REQUIRE(lmp->atom->nlocal == r.n);   // serial
            r.f.assign(3 * static_cast<std::size_t>(lmp->atom->map_tag_max),
                       0.0);
            for (int i = 0; i < r.n; ++i) {
                r.ntype2 += lmp->atom->type[i] == 2;
                for (int k = 0; k < 3; ++k)
                    r.f[3 * (lmp->atom->tag[i] - 1) + k] = lmp->atom->f[i][k];
            }
        }
    }
    std::ifstream in(log);
    std::stringstream ss;
    ss << in.rdbuf();
    r.log = ss.str();
    std::remove(log.c_str());
    return r;
}

/* Two runs agree: energies to 1e-12 eV/atom, forces to 1e-9 of the largest
 * force component of `gen`, which exceeds `fmin` eV/A. */
void require_same_results(const Run& fast, const Run& gen, double fmin) {
    // an atom ID that one run does not hold counts as a zero force there
    const std::size_t m = std::max(fast.f.size(), gen.f.size());
    auto at = [](const std::vector<double>& f, std::size_t k) {
        return k < f.size() ? f[k] : 0.0;
    };
    double fmax = 0.0, dmax = 0.0;
    for (std::size_t k = 0; k < m; ++k) {
        fmax = std::max(fmax, std::fabs(at(gen.f, k)));
        dmax = std::max(dmax, std::fabs(at(fast.f, k) - at(gen.f, k)));
    }
    CAPTURE(fast.e, gen.e, fmax, dmax);
    REQUIRE(fmax > fmin);
    REQUIRE(std::fabs(fast.e - gen.e) / gen.n <= 1e-12);
    REQUIRE(dmax <= 1e-9 * fmax);
}

/* The tables against the generic kernel, with forces above 1 eV/A. */
void require_same(const Run& fast, const Run& gen) {
    REQUIRE(fast.fast);
    REQUIRE_FALSE(gen.fast);
    require_same_results(fast, gen, 1.0);
}

/* Under pair_style hybrid: the hybrid style's communication sizes, by which
 * Comm::init sizes the buffers, cover those of pair_style tadah. */
void require_hybrid_comm(const Run& r) {
    CAPTURE(r.comm_pair, r.comm_tadah);
    for (int k = 0; k < 3; ++k) CHECK(r.comm_pair[k] >= r.comm_tadah[k]);
}

bool has_line(const std::string& log, const std::string& text) {
    return log.find(text) != std::string::npos;
}

}  // namespace

TEST_CASE("pair_style tadah: the EAM tables of a potential of two elements, "
          "with BIAS, and of one with NORM, give the generic kernel's "
          "energies and forces",
          "[eamfast][multispecies_bias][lammps]") {
    tadah::core::PeriodicTable::initialize();

    SECTION("B2, Ta and W") {
        const auto s = cell(2, tadah_coeff("Ta W"));
        const Run fast = run(b2(), true, s);
        require_same(fast, run(b2(), false, s));
        CHECK(fast.element == -1);   // the tables of each pair of elements
        CHECK(has_line(fast.log, "Tadah! EAM-collapse fast path ON"));
        CHECK(has_line(fast.log, "Ta-Ta rho table certified for r in ["));
        CHECK(has_line(fast.log, "Ta-W rho table certified for r in ["));
        CHECK(has_line(fast.log, "W-W rho table certified for r in ["));
        CHECK_FALSE(has_line(fast.log, "rho at"));
    }
    SECTION("B2bias, Ta and W: the intercept energy of each element") {
        const auto s = cell(2, tadah_coeff("Ta W"));
        const Run fast = run(b2bias(), true, s);
        require_same(fast, run(b2bias(), false, s));
        // 1.5 eV per Ta and 2.5 eV per W below B2
        const Run plain = run(b2(), true, s);
        REQUIRE(fast.ntype2 > 0);
        CHECK(fast.e - plain.e ==
              Approx(-1.5 * (fast.n - fast.ntype2) - 2.5 * fast.ntype2)
                  .epsilon(1e-12));
    }
    SECTION("B2bias, Ta and W, with one cutoff of 3.0 against about 6") {
        /* Each table on a grid of its own (tadah::eam_grid); the nearest
         * neighbours (2.86 apart) lie inside the shorter cutoff, most
         * pairs beyond it. */
        auto replaced = [](std::string text, const std::string& from,
                           const std::string& to) {
            const std::size_t a = text.find(from);
            REQUIRE(a != std::string::npos);
            return text.replace(a, from.size(), to);
        };
        const auto s = cell(2, tadah_coeff("Ta W"));
        for (const std::string& text :
             {replaced(b2bias(), "RADIUS 5.458369291051874", "RADIUS 3.0"),
              replaced(b2bias(), "RCUT2B 6.70800157986389678",
                       "RCUT2B 3.0")}) {
            CAPTURE(text);
            const Run fast = run(text, true, s);
            require_same(fast, run(text, false, s));
            CHECK(fast.element == -1);
        }
    }
    SECTION("B2bias, Ta and W, under table cubic") {
        const auto s = cell(2, {"pair_style tadah table cubic",
                                "pair_coeff * * EXTERN Ta W"});
        const Run fast = run(b2bias(), true, s);
        require_same(fast, run(b2bias(), false, s));
        CHECK(fast.element == -1);
        CHECK(has_line(fast.log, "Tadah! EAM-collapse fast path ON (cubic"));
    }
    SECTION("NORM true, BIAS true, one element") {
        const auto s = cell(1, tadah_coeff("Ta"));
        const Run fast = run(kNorm, true, s);
        require_same(fast, run(kNorm, false, s));
        CHECK(fast.element == 0);
    }
}

TEST_CASE("pair_style tadah: the pair-function tables of a two-body "
          "potential of two elements, with BIAS too, give the generic "
          "kernel's energies and forces",
          "[eamfast][multispecies_bias][lammps]") {
    tadah::core::PeriodicTable::initialize();
    const auto s = cell(2, tadah_coeff("Ta W"));

    SECTION("BIAS false") {
        const Run fast = run(pair2b(false), true, s);
        require_same(fast, run(pair2b(false), false, s));
        CHECK(fast.element == -1);
        CHECK(has_line(fast.log, "Ta-W phi table certified for r in ["));
    }
    SECTION("BIAS true: the intercept energy of each element") {
        const Run fast = run(pair2b(true), true, s);
        require_same(fast, run(pair2b(true), false, s));
        const Run plain = run(pair2b(false), true, s);
        REQUIRE(fast.ntype2 > 0);
        CHECK(fast.e - plain.e ==
              Approx(-1.5 * (fast.n - fast.ntype2) - 2.5 * fast.ntype2)
                  .epsilon(1e-12));
    }
}

TEST_CASE("pair_style tadah: the EAM tables follow the mapping of the "
          "LAMMPS types to the elements",
          "[eamfast][multispecies_bias][lammps]") {
    tadah::core::PeriodicTable::initialize();
    const std::string pot = b2bias();

    SECTION("the other order: W Ta") {
        const auto s = cell(2, tadah_coeff("W Ta"));
        const Run fast = run(pot, true, s);
        require_same(fast, run(pot, false, s));
        CHECK(fast.element == -1);
    }
    SECTION("two types to one element: Ta Ta W") {
        const auto s = cell(3, tadah_coeff("Ta Ta W"));
        const Run fast = run(pot, true, s);
        require_same(fast, run(pot, false, s));
        CHECK(fast.element == -1);
    }
    SECTION("every type to one element: W W") {
        const auto s = cell(2, tadah_coeff("W W"));
        const Run fast = run(pot, true, s);
        require_same(fast, run(pot, false, s));
        CHECK(fast.element == 1);   // W, the second element of ATOM
    }
    SECTION("a type left out: Ta NULL under pair_style hybrid") {
        // The atoms of type 2 do not interact (pair_style zero): the
        // generic kernel on the cell without them is the reference.
        const auto s = cell(2, {"pair_style hybrid tadah zero 7.0",
                                "pair_coeff * * tadah EXTERN Ta NULL",
                                "pair_coeff 1 2 zero",
                                "pair_coeff 2 2 zero"});
        auto ref = cell(2, {"group w type 2", "delete_atoms group w compress no",
                            "pair_style tadah", "pair_coeff * * EXTERN Ta W"});
        const Run fast = run(pot, true, s);
        const Run gen = run(pot, false, ref);
        REQUIRE(gen.n == fast.n - fast.ntype2);
        require_same(fast, gen);
        CHECK(fast.element == 0);
    }
}

namespace {

/* Two-body D2_BP of Ta (3 Gaussians, Cut_Cos at 5 A) with `model` and
 * `extra` lines, and `n` weights. */
std::string small_pot(const std::string& model, const std::string& extra,
                      int n) {
    std::string s = "POTENTIAL_FORMAT 1\nATOM Ta\nBIAS false\nNORM false\n"
                    "INIT2B true\nTYPE2B D2_BP 3 3 * *\n"
                    "CGRID2B 2.4 3.1 3.9\nSGRID2B 1.0 1.2 0.9\n"
                    "RCTYPE2B Cut_Cos\nRCUT2B 5.0\nMODEL " + model + "\n" +
                    extra + "WEIGHTS";
    for (int k = 0; k < n; ++k)
        s += " " + std::to_string(0.05 * std::sin(0.3 + 1.1 * k));
    return s + "\n";
}

}  // namespace

TEST_CASE("pair_style tadah: a nonlinear model, a DIMER potential and a "
          "many-body term not of the EAM form keep the generic kernel, and "
          "the log says why",
          "[eamfast][lammps]") {
    tadah::core::PeriodicTable::initialize();
    const std::string prefix = "  Tadah! collapse fast path unavailable: ";
    const std::string suffix = "; using the generic kernel\n";

    SECTION("M_BLR BF_Polynomial2") {
        // 3 descriptors: 6 products
        const Run r = run(small_pot("M_BLR BF_Polynomial2",
                                    "DIMER false 0 false\nINITMB false\n",
                                    6),
                          true, cell(1, tadah_coeff("Ta")), false);
        CHECK_FALSE(r.fast);
        CHECK(has_line(r.log, prefix + "the model M_BLR BF_Polynomial2 is "
                              "not linear (BF_Linear or Kern_Linear)" +
                              suffix));
    }
    SECTION("DIMER true") {
        const Run r = run(small_pot("M_BLR BF_Linear",
                                    "DIMER true 1.1 true\nINITMB false\n",
                                    3),
                          true, cell(1, tadah_coeff("Ta")), false);
        CHECK_FALSE(r.fast);
        // its own kernel, which the line before names
        CHECK(has_line(r.log, "  Tadah! DIMER potential: "));
        CHECK(has_line(r.log, prefix + "DIMER true: the energy of a pair of "
                              "molecules is not a sum of pair and embedding "
                              "energies\n"));
    }
    SECTION("DM_EAD") {
        // 3 two-body and 4 many-body descriptors
        const Run r = run(small_pot("M_BLR BF_Linear",
                                    "DIMER false 0 false\nINITMB true\n"
                                    "TYPEMB DM_EAD 1 2 2 * *\n"
                                    "CGRIDMB 2.6 3.6\nSGRIDMB 1.0 1.1\n"
                                    "RCTYPEMB Cut_Cos\nRCUTMB 5.0\n",
                                    7),
                          true, cell(1, tadah_coeff("Ta")), false);
        CHECK_FALSE(r.fast);
        CHECK(has_line(r.log, prefix + "the many-body term DM_EAD is not a "
                              "function of a sum of pair densities (DM_Embed "
                              "and DM_REAM are)" + suffix));
    }
}

TEST_CASE("pair_style tadah under pair_style hybrid: the hybrid style "
          "reserves the communication buffers of each kernel",
          "[hybrid][lammps]") {
    tadah::core::PeriodicTable::initialize();
    // The atoms of type 2 do not interact (pair_style zero): pair_style
    // tadah on the cell without them is the reference.
    const auto hybrid = cell(2, {"pair_style hybrid tadah zero 7.0",
                                 "pair_coeff * * tadah EXTERN Ta NULL",
                                 "pair_coeff 1 2 zero",
                                 "pair_coeff 2 2 zero"});
    auto ref = [](const std::string& elements) {
        return cell(2, {"group w type 2", "delete_atoms group w compress no",
                        "pair_style tadah",
                        "pair_coeff * * EXTERN " + elements});
    };

    SECTION("the generic kernel of a linear model: B2, EAMFAST false") {
        const Run h = run(b2(), false, hybrid);
        const Run gen = run(b2(), false, ref("Ta W"));
        REQUIRE_FALSE(h.fast);
        REQUIRE(gen.n == h.n - h.ntype2);
        CHECK(h.comm_tadah[1] > 3);   // more than a force an atom
        require_hybrid_comm(h);
        require_same_results(h, gen, 1.0);
    }
    SECTION("the generic kernel of a nonlinear model: DM_EAD, "
            "BF_Polynomial2") {
        // 3 two-body and 4 many-body descriptors: 28 products
        const std::string pot =
            small_pot("M_BLR BF_Polynomial2",
                      "DIMER false 0 false\nINITMB true\n"
                      "TYPEMB DM_EAD 1 2 2 * *\n"
                      "CGRIDMB 2.6 3.6\nSGRIDMB 1.0 1.1\n"
                      "RCTYPEMB Cut_Cos\nRCUTMB 5.0\n",
                      28);
        const Run h = run(pot, true, hybrid);
        const Run gen = run(pot, true, ref("Ta Ta"));
        REQUIRE_FALSE(h.fast);
        REQUIRE(gen.n == h.n - h.ntype2);
        CHECK(h.comm_tadah[0] > 3);
        require_hybrid_comm(h);
        require_same_results(h, gen, 1e-3);
    }
    SECTION("the EAM tables: B2") {
        const Run h = run(b2(), true, hybrid);
        REQUIRE(h.fast);
        CHECK(h.comm_tadah[1] == 1);
        require_hybrid_comm(h);
    }
}
