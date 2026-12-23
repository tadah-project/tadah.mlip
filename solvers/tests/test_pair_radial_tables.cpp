// SPDX-License-Identifier: LGPL-2.1-or-later
// test_pair_radial_tables.cpp
//
// RADTABLES through the real pair style (LammpsRunner, pair_coeff * *
// EXTERN), on a displaced bcc cell of 128 atoms:
//   - with RADTABLES true the generic kernels evaluate the two-body
//     descriptor from its radial tables, and their energies and forces
//     agree with those of RADTABLES false (the analytic descriptor) to 1e-9
//     relative: a nonlinear model (M_BLR BF_Polynomial2 on D2_Blip5 17, the
//     full-list kernel) on one element and on two (Ta W, WATOM 3 2), the
//     linear D2_Blip5 + DM_Embed potential of two elements with EAMFAST
//     false (the many-body half-list kernel) and its two-body term alone
//     (the two-body kernel), and the nonlinear model on a D2_mJoin of two
//     D2_Blip5 lines, which holds no pair of elements itself; the LAMMPS
//     log states the tables;
//   - the EAM tables keep precedence: the linear D2_Blip5 + DM_Embed
//     potential with RADTABLES true and EAMFAST true (its default) takes the
//     EAM tables, no radial tables, the energies and forces of RADTABLES
//     false bit for bit, and the log says why the radial tables are unused;
//   - with RADTABLES true a many-body descriptor of radial functions takes
//     them from its radial table, and the energies and forces agree with
//     those of RADTABLES false to 1e-9: D2_Blip5 17 with DM_GPS_SQ
//     (Gaussian radial functions, L = 2), linear (the half-list kernel) and
//     nonlinear on one and two elements (the full-list kernel), and
//     D2_Blip5 17 with DM_mSQRT, linear; the log states both tables;
//   - a many-body descriptor without radial functions (DM_Embed, with and
//     without a two-body descriptor) stays analytic with RADTABLES true,
//     and the log says so; so it says for a potential with no descriptor of
//     radial functions (D2_Dummy, INITMB false, EAMFAST false) and for a
//     DIMER potential (N2), both evaluated analytically with RADTABLES true;
//   - with RADTABLES false, its default, energies and forces are bit for
//     bit those of a potential without the key, and the kernels evaluate
//     the analytic descriptors (LammpsTadah::d2() is DC_Selector::d2b, the
//     many-body descriptor has no radial source);
//   - a potential whose table does not certify at the node cap (D2_Blip,
//     and the many-body DM_PS_SQ, whose third derivatives jump at their
//     knots) is refused by pair_coeff with the reason, and the pair style
//     keeps no potential;
//   - training and prediction ignore RADTABLES: a model trained with
//     RADTABLES true has the weights of one trained without it, bit for
//     bit, and predicts the same energy and forces bit for bit; the
//     potential it writes keeps RADTABLES true, and pair_style tadah, which
//     then takes the tables, agrees with the prediction to 1e-9.
//
// Before the change: RADTABLES was an unknown key (refused in a potential);
// then it left every many-body descriptor analytic.

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"
#include "lammps_styles.h"
#include "scratch_tmpdir.h"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/trainer.h>
#include <tadah/solvers/runners.h>
#include <tadah/solvers/script_file.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <atom.h>
#include <force.h>
#include <input.h>
#include <pair.h>
#include <pair_tadah.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

using tadah::core::Context;

/* D2_Blip5 17 on every pair of the elements `atom` (Cut_Poly 6.708), with
 * the pair weights `watom`, two-body term alone. */
std::string blip5_head(const std::string& atom, const std::string& watom) {
    return "POTENTIAL_FORMAT 1\n"
           "ATOM " + atom + "\n" +
           "BIAS false\n"
           "CGRID2B 2 2.25 2.5 2.75 3 3.25 3.5 3.75 4 4.25 4.5 4.75 5 5.25 "
           "5.5 5.75 6\n"
           "DIMER false 0 false\n"
           "INIT2B true\n"
           "INITMB false\n"
           "LSCALE 1\n"
           "NORM false\n"
           "RCTYPE2B Cut_Poly\n"
           "RCUT2B 6.70800157986389678\n"
           "SGRID2B 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3 3\n"
           "TYPE2B D2_Blip5 17 17 * *\n"
           "WATOM " + watom + "\n";
}

/* Weights of BF_Polynomial2 on n descriptor components: n (n + 1) / 2
 * smooth values of either sign. */
std::string quadratic_weights(int n) {
    std::ostringstream o;
    o.precision(17);
    o << "WEIGHTS";
    for (int b = 0; b < n * (n + 1) / 2; ++b)
        o << " " << 0.004 * std::sin(0.7 * b + 0.3);
    return o.str() + "\n";
}

/* The nonlinear model M_BLR BF_Polynomial2 on D2_Blip5 17. */
std::string nonlinear(const std::string& atom, const std::string& watom) {
    return blip5_head(atom, watom) + "MODEL M_BLR BF_Polynomial2\n" +
           quadratic_weights(17);
}

/* The nonlinear model on D2_mJoin of D2_Blip5 3 and D2_Blip5 2 on Ta Ta. */
std::string nonlinear_mjoin() {
    return "POTENTIAL_FORMAT 1\n"
           "ATOM Ta\nBIAS false\nDIMER false 0 false\nINIT2B true\n"
           "INITMB false\nLSCALE 1\nMODEL M_BLR BF_Polynomial2\nNORM false\n"
           "TYPE2B D2_mJoin\n"
           "TYPE2B D2_Blip5 3 3 Ta Ta\nRCUT2B 5.5\nRCTYPE2B Cut_Poly\n"
           "CGRID2B 2.5 3.5 4.5\nSGRID2B 3 3 3\n"
           "TYPE2B D2_Blip5 2 2 Ta Ta\nRCUT2B 5.5\nRCTYPE2B Cut_Poly\n"
           "CGRID2B 3 4\nSGRID2B 3 3\n"
           "WATOM 1\n" + quadratic_weights(5);
}
/* The same on D2_Blip (cubic blips, Cut_Cos 5.5), whose third derivative
 * jumps at its knots. */
std::string nonlinear_blip() {
    return "POTENTIAL_FORMAT 1\n"
           "ATOM Ta\nBIAS false\nCGRID2B 2.5 3 3.5 4 4.5 5\n"
           "DIMER false 0 false\nINIT2B true\nINITMB false\nLSCALE 1\n"
           "MODEL M_BLR BF_Polynomial2\nNORM false\nRCTYPE2B Cut_Cos\n"
           "RCUT2B 5.5\nSGRID2B 1 1 1 1 1 1\nTYPE2B D2_Blip 6 6 Ta Ta\n"
           "WATOM 1\n" + quadratic_weights(6);
}

/* DM_GPS_SQ: four Gaussian radial functions, L = 2 (12 components). */
const char* const kGps =
    "TYPEMB DM_GPS_SQ 2 4 4 * *\nCGRIDMB 2.6 3.2 3.8 4.4\n"
    "SGRIDMB 1.5 1.5 1.5 1.5\nRCTYPEMB Cut_Cos\nRCUTMB 5.5\n";
/* DM_mSQRT: three Gaussian radial functions, L = 0 (3 components). */
const char* const kMsqrt =
    "TYPEMB DM_mSQRT 0 3 3 3 3 * *\nCGRIDMB 2.6 3.4 4.2\n"
    "SGRIDMB 1.5 1.5 1.5\nCEMBFUNC 1 1 1\nSEMBFUNC 0.1 0.1 0.1\n"
    "RCTYPEMB Cut_Poly\nRCUTMB 5.5\n";

/* D2_Blip5 17 and the many-body block `mb` of nmb components on the
 * elements `atom`, with the pair weights `watom`: a linear model, or the
 * nonlinear M_BLR BF_Polynomial2. */
std::string with_mb(const std::string& atom, const std::string& watom,
                    const std::string& mb, int nmb, bool linear) {
    std::string text = blip5_head(atom, watom);
    const std::size_t at = text.find("INITMB false\n");
    text.replace(at, 13, "INITMB true\n");
    text += mb;
    if (!linear) return text + "MODEL M_BLR BF_Polynomial2\n" +
                        quadratic_weights(17 + nmb);
    std::ostringstream o;
    o.precision(17);
    o << "MODEL M_BLR BF_Linear\nWEIGHTS";
    for (int b = 0; b < 17 + nmb; ++b) o << " " << 0.05 * std::sin(0.9 * b + 0.1);
    return text + o.str() + "\n";
}

/* B2 of test_eam_species_fastpath.cpp: Ta and W, D2_Blip5 17 and a
 * DM_Embed density, WATOM 3 2, linear; `mb` false: its two-body term
 * alone; `two_body` false: its many-body term alone (INIT2B false). */
std::string b2(bool mb, bool two_body = true) {
    const std::string embed =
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
        "ENDDESCRIPTOR\n";
    const std::string w2 =
        "-0.810747055425495411 -0.729650401975454499 -0.74091825689505475 "
        "-0.549453945348042816 -0.460764967155902372 -0.253534550510723156 "
        "-0.175739483669944241 0.0765052647058320767 0.0443317361213336758 "
        "0.144851897042910793 0.151482311343474119 0.136509350641446314 "
        "0.268770550554046472 0.153111152649938798 0.727010878252562276 "
        "0.0828186569051410082 2.28621633116850331";
    const std::string wmb =
        " -8.33031784709504208 "
        "-2.14094504672318653 -6.96935187568785341 -6.09825602233969288 "
        "-4.31664479666641121 -2.47304313420057031 -0.536110519859230639 "
        "1.38073681769224477 3.45377675441823895 5.13682870138277181 "
        "7.51463615886327219";
    std::string text = blip5_head("Ta W", "3 2") + "MODEL M_BLR BF_Linear\n";
    if (!mb) return text + "WEIGHTS " + w2 + "\n";
    const std::size_t at = text.find("INITMB false\n");
    text.replace(at, 13, "INITMB true\n");
    if (!two_body) {
        const std::size_t at2 = text.find("INIT2B true\n");
        text.replace(at2, 12, "INIT2B false\n");
        return embed + text + "TYPEMB @ta\nWEIGHTS" + wmb + "\n";
    }
    return embed + text + "TYPEMB @ta\nWEIGHTS " + w2 + wmb + "\n";
}

const char* const kN2Dimer = R"(POTENTIAL_FORMAT 1
ALPHA      1.0
ATOM      N
BETA      1.0
BIAS      false
CGRID2B     2.61066139096906     0.102282581669174     11.9012832034265     1.56876280610699
CGRIDMB     0.0047213950373977     1.63499413497487     0.00355931367024822     0.00361552428610945
DIMER     true     1.1014     true
INIT2B      true
INITMB      true
LAMBDA      1e-11
MODEL     M_BLR     BF_Polynomial2
NORM      false
NUMERIC      15
RCTYPE2B      Cut_Cos
RCTYPEMB      Cut_Cos
RCUT2B      12.0
RCUTMB      12.0
SGRID2B     1.02994852292367     7.79076437642021     0.0404023556055661     0.0134051926882054
SGRIDMB     0.108542496599043     0.781220614205158     0.641210266525736     0.314482746078487
TYPE2B      D2_Blip     4     4     *     *
TYPEMB      DM_Blip     1     4     4     *     *
WEIGHTS     0.00445086389172505     1.00378291362207e-05     -15.9344558555831     15.6937903259764     -0.836205309596988     -0.141981149593015     -7.45081049608157     0.123600090851046     0.0857644060871572     -0.209101032703681     -40.2816489956399     -1.80220843968726     -2.55575189882311e-07     3.28238480132507e-07     -3.95278592763395e-07     5.00416898717367e-07     -7.53881567477933e-08     6.54086529543389e-07     4.21307161103432e-07     -2.94058530912738e-07     -5.82737292073481e-07     5.57984064738969e-07     -1.21702009421608e-08     52.8243237738234     -114.190596040572     3.95280685849392     -61.9069220774056     46.0333186059243     60.9479447557331     -0.0166638222546779     438.261724061192     -193.650473526688     352.263835028459     61.794014336796     -4.68878411330738     56.6820518480946     -38.0195299644728     -60.0552177292047     -0.0139624551612181     -371.079908034338     -231.429187171372     -341.154437531118     0.121529261603785     -2.17714535002752     -3.11787443767483     2.98125476313837     0.079687306132553     8.1714536593802     149.213269003904     15.3678419492162     0.422361776792     -4.78418404882885     -1.36117669766873     0.535102619893635     -10.2536278051023     -88.9036123059436     -0.51403132790596     -15.7944156411714     25.3656589635711     -6.06941241174525     -152.027369003374     -45.3730912759781     154.061043016328     0.791138191086959     0.568424850518922     21.0334923247851     215.770429265422     4.59632817517586     0.0214715643650998     -0.710370564113948     106.858247653415     3.3324114494258     34.2156643304449     160.545973931592     -17.3553521718853     4.38885263985965     86.1015341166423     -12.6781424039517
)";

/* Two N2 molecules 4 A apart (atoms 1-2 and 3-4, bonded) in a 30 A box. */
std::vector<std::string> dimer_cell() {
    return {
        "clear", "units metal", "boundary p p p", "newton off",
        "atom_style bond", "atom_modify map array",
        "region box block 0 30 0 30 0 30 units box",
        "create_box 1 box bond/types 1 extra/bond/per/atom 1 "
        "extra/special/per/atom 1",
        "create_atoms 1 single 10 10 10 units box",
        "create_atoms 1 single 11.1014 10 10 units box",
        "create_atoms 1 single 14 10 10 units box",
        "create_atoms 1 single 15.1014 10 10 units box",
        "mass 1 14.0067", "bond_style zero", "bond_coeff 1 1.1014",
        "create_bonds single/bond 1 1 2", "create_bonds single/bond 1 3 4",
        "pair_style tadah", "pair_coeff * * EXTERN N", "neighbor 1.0 nsq",
        "variable e equal pe", "run 0 post no",
    };
}

Context parse(const std::string& text) {
    std::istringstream in(text);
    return tadah::core::CoreUserConfigParser().parse(in);
}

/* A 4x4x4 bcc cell (128 atoms, a = 3.30 A) of `ntypes` types (with two,
 * 30 % of the atoms of type 2), moved at random by up to 0.15 A. */
std::vector<std::string> cell(int ntypes, const std::string& elements) {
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
    s.push_back("displace_atoms all random 0.15 0.15 0.15 1234 units box");
    s.push_back("mass * 180.948");
    s.push_back("pair_style tadah");
    s.push_back("pair_coeff * * EXTERN " + elements);
    s.push_back("neighbor 2.0 bin");
    s.push_back("variable e equal pe");
    s.push_back("run 0 post no");
    return s;
}

struct Run {
    bool tables = false;   // LammpsTadah::d2_tab_on
    bool analytic = false; // LammpsTadah::d2() is DC_Selector::d2b
    bool mb_tables = false;  // the many-body descriptor has a radial source
    bool eam = false;      // LammpsTadah::eam_fast
    double e = 0.0;
    int n = 0;
    std::vector<double> f;   // by atom ID
    std::string log;
};

/* The script `lines` (ending in run 0) with the potential `text`; the
 * LAMMPS log read back. */
Run run_lines(const std::string& text, const std::vector<std::string>& lines) {
    const Context pot = parse(text);
    const std::string log =
        solvers_test::unique_temp_path("radtables_", ".log").string();
    Run r;
    {
        LammpsRunner runner;
        auto lmp = runner.create_instance(
            {"lmp", "-log", log, "-screen", "none"});
        REQUIRE(lmp != nullptr);
        REQUIRE(runner.run_script(lmp, lines, pot));
        auto* pt = dynamic_cast<LAMMPS_NS::PairTadah*>(lmp->force->pair);
        REQUIRE(pt != nullptr);
        const tadah::LammpsTadah* lt = pt->lammps_tadah();
        r.tables = lt->d2_tab_on;
        r.analytic = &lt->d2() == lt->S.d2b;
        r.mb_tables = lt->initmb && lt->S.dmb->radial_source() != nullptr;
        r.eam = lt->eam_fast;
        r.e = std::stod(runner.get_variable(lmp, "e"));
        r.n = static_cast<int>(lmp->atom->natoms);
        REQUIRE(lmp->atom->nlocal == r.n);   // serial
        r.f.assign(3 * static_cast<std::size_t>(r.n), 0.0);
        for (int i = 0; i < r.n; ++i)
            for (int k = 0; k < 3; ++k)
                r.f[3 * (lmp->atom->tag[i] - 1) + k] = lmp->atom->f[i][k];
    }
    std::ifstream in(log);
    std::stringstream ss;
    ss << in.rdbuf();
    r.log = ss.str();
    std::remove(log.c_str());
    return r;
}

/* run 0 of the cell with the potential `text`. */
Run run(const std::string& text, int ntypes, const std::string& elements) {
    return run_lines(text, cell(ntypes, elements));
}

bool has_line(const std::string& log, const std::string& text) {
    return log.find(text) != std::string::npos;
}

/* The tables (on) against the analytic descriptor (off): energy to 1e-9
 * relative, forces to 1e-9 of the largest force component, above fmin. */
void require_agree(const Run& on, const Run& off, double fmin,
                   const std::string& head = "D2_Blip5 ON (septic, 17 "
                                             "functions): ") {
    REQUIRE(on.tables);
    REQUIRE_FALSE(on.analytic);
    REQUIRE_FALSE(off.tables);
    REQUIRE(off.analytic);
    REQUIRE_FALSE(off.mb_tables);
    REQUIRE(on.f.size() == off.f.size());
    double fmax = 0.0, dmax = 0.0;
    for (std::size_t k = 0; k < off.f.size(); ++k) {
        fmax = std::max(fmax, std::fabs(off.f[k]));
        dmax = std::max(dmax, std::fabs(on.f[k] - off.f[k]));
    }
    CAPTURE(on.e, off.e, fmax, dmax);
    REQUIRE(fmax > fmin);
    REQUIRE(std::fabs(on.e - off.e) <= 1e-9 * std::fabs(off.e));
    REQUIRE(dmax <= 1e-9 * fmax);
    // the run of the tables states them (its energy may equal that of the
    // analytic descriptor to the last bit: the tables' errors lie far
    // below 1e-9)
    REQUIRE(has_line(on.log, "Tadah! radial tables of " + head));
    REQUIRE_FALSE(has_line(off.log, "radial tables"));
}

void require_bitwise(const Run& a, const Run& b) {
    REQUIRE(a.e == b.e);
    REQUIRE(a.f == b.f);
}

}  // namespace

TEST_CASE("pair_style tadah: RADTABLES true evaluates the two-body "
          "descriptor from its tables, with the energies and forces of the "
          "analytic descriptor to 1e-9",
          "[radtables][lammps]") {
    tadah::core::PeriodicTable::initialize();
    const std::string on = "RADTABLES true\n";
    SECTION("nonlinear model, one element: the full-list kernel") {
        const std::string t = nonlinear("Ta", "1");
        const Run a = run(t + on, 1, "Ta");
        require_agree(a, run(t, 1, "Ta"), 0.05);
        CHECK(has_line(a.log, "Tadah! radial tables of D2_Blip5 ON (septic, "
                              "17 functions): 1 table of 2048 nodes"));
    }
    SECTION("nonlinear model, two elements with pair weights") {
        const std::string t = nonlinear("Ta W", "3 2");
        const Run a = run(t + on, 2, "Ta W");
        require_agree(a, run(t, 2, "Ta W"), 0.05);
        CHECK(has_line(a.log, "Tadah! radial tables of D2_Blip5 ON (septic, "
                              "17 functions): 3 tables of 2048 nodes"));
    }
    SECTION("linear many-body potential of two elements, EAMFAST false") {
        const std::string t = b2(true) + "EAMFAST false\n";
        require_agree(run(t + on, 2, "Ta W"), run(t, 2, "Ta W"), 1.0);
    }
    SECTION("its two-body term alone, EAMFAST false") {
        const std::string t = b2(false) + "EAMFAST false\n";
        require_agree(run(t + on, 2, "Ta W"), run(t, 2, "Ta W"), 1.0);
    }
    SECTION("nonlinear model on a D2_mJoin of two D2_Blip5") {
        const std::string t = nonlinear_mjoin();
        require_agree(run(t + on, 1, "Ta"), run(t, 1, "Ta"), 0.01,
                      "D2_mJoin ON (septic, 5 functions): 1 table of ");
    }
}

TEST_CASE("pair_style tadah: RADTABLES true takes the radial functions of "
          "a many-body descriptor from its table, with the energies and "
          "forces of the analytic descriptor to 1e-9",
          "[radtables][lammps]") {
    tadah::core::PeriodicTable::initialize();
    const std::string on = "RADTABLES true\n";
    const std::string gps = "Tadah! radial tables of DM_GPS_SQ ON (septic, 4 "
                            "functions): 1 table of 2048 nodes";
    SECTION("DM_GPS_SQ, linear, one element: the half-list kernel") {
        const std::string t = with_mb("Ta", "1", kGps, 12, true);
        const Run a = run(t + on, 1, "Ta");
        REQUIRE(a.mb_tables);
        require_agree(a, run(t, 1, "Ta"), 0.05);
        CHECK(has_line(a.log, gps));
    }
    SECTION("DM_GPS_SQ, nonlinear, one element: the full-list kernel") {
        const std::string t = with_mb("Ta", "1", kGps, 12, false);
        const Run a = run(t + on, 1, "Ta");
        REQUIRE(a.mb_tables);
        require_agree(a, run(t, 1, "Ta"), 0.05);
        CHECK(has_line(a.log, gps));
    }
    SECTION("DM_GPS_SQ, linear and nonlinear, two elements with pair "
            "weights") {
        for (const bool linear : {true, false}) {
            CAPTURE(linear);
            const std::string t = with_mb("Ta W", "3 2", kGps, 12, linear);
            const Run a = run(t + on, 2, "Ta W");
            REQUIRE(a.mb_tables);
            require_agree(a, run(t, 2, "Ta W"), 0.05);
            CHECK(has_line(a.log, gps));
        }
    }
    SECTION("DM_mSQRT, linear, one element") {
        const std::string t = with_mb("Ta", "1", kMsqrt, 3, true);
        const Run a = run(t + on, 1, "Ta");
        REQUIRE(a.mb_tables);
        require_agree(a, run(t, 1, "Ta"), 0.05);
        CHECK(has_line(a.log, "Tadah! radial tables of DM_mSQRT ON (septic, 3 "
                              "functions): 1 table of "));
    }
}

TEST_CASE("pair_style tadah: RADTABLES true leaves analytic a potential "
          "without a two-body descriptor, and a DIMER potential",
          "[radtables][lammps]") {
    tadah::core::PeriodicTable::initialize();
    SECTION("INIT2B false, EAMFAST false") {
        const std::string t = b2(true, false) + "EAMFAST false\n";
        const Run a = run(t + "RADTABLES true\n", 2, "Ta W");
        const Run b = run(t, 2, "Ta W");
        REQUIRE_FALSE(a.eam);
        REQUIRE_FALSE(a.tables);
        REQUIRE(a.analytic);
        require_bitwise(a, b);
        // its many-body descriptor, DM_Embed, has no radial source
        REQUIRE_FALSE(a.mb_tables);
        CHECK(has_line(a.log, "Tadah! radial tables unused for DM_Embed: this "
                              "many-body descriptor is evaluated "
                              "analytically"));
    }
    SECTION("no descriptor of radial functions: D2_Dummy, INITMB false, "
            "EAMFAST false") {
        const std::string t =
            "POTENTIAL_FORMAT 1\nATOM Ta\nBIAS true\nDIMER false 0 false\n"
            "INIT2B true\nINITMB false\nLSCALE 1\nMODEL M_BLR BF_Linear\n"
            "NORM false\nRCTYPE2B Cut_Cos\nRCUT2B 5.0\nTYPE2B D2_Dummy Ta Ta\n"
            "WATOM 1\nWEIGHTS -8.1\nEAMFAST false\n";
        const Run a = run(t + "RADTABLES true\n", 1, "Ta");
        const Run b = run(t, 1, "Ta");
        REQUIRE_FALSE(a.tables);
        REQUIRE_FALSE(a.mb_tables);
        REQUIRE(a.analytic);
        require_bitwise(a, b);
        CHECK(has_line(a.log, "Tadah! radial tables unused: the potential has "
                              "no two-body descriptor"));
    }
    SECTION("D2_Blip5 and DM_Embed, EAMFAST false") {
        const std::string t = b2(true) + "EAMFAST false\n";
        const Run a = run(t + "RADTABLES true\n", 2, "Ta W");
        REQUIRE(a.tables);
        REQUIRE_FALSE(a.mb_tables);
        CHECK(has_line(a.log, "Tadah! radial tables unused for DM_Embed: this "
                              "many-body descriptor is evaluated "
                              "analytically"));
    }
    SECTION("a DIMER potential") {
        if (!lammps_has("atom", "bond"))
            TADAH_SKIP("this LAMMPS has no atom_style bond (the MOLECULE "
                       "package)");
        const std::string t = kN2Dimer;
        const Run a = run_lines(t + "RADTABLES true\n", dimer_cell());
        const Run b = run_lines(t, dimer_cell());
        REQUIRE_FALSE(a.tables);
        REQUIRE(a.analytic);
        require_bitwise(a, b);
        CHECK(has_line(a.log, "Tadah! radial tables unused: a DIMER potential "
                              "has a kernel of its own"));
    }
}

TEST_CASE("pair_style tadah: the EAM tables keep precedence over RADTABLES",
          "[radtables][lammps]") {
    tadah::core::PeriodicTable::initialize();
    for (const bool mb : {true, false}) {
        CAPTURE(mb);
        const Run a = run(b2(mb) + "RADTABLES true\n", 2, "Ta W");
        const Run b = run(b2(mb), 2, "Ta W");
        REQUIRE(a.eam);
        REQUIRE_FALSE(a.tables);
        REQUIRE(a.analytic);
        require_bitwise(a, b);
        CHECK(has_line(a.log, "Tadah! radial tables unused: the EAM tables "
                              "evaluate this potential"));
    }
}

TEST_CASE("pair_style tadah: RADTABLES false, its default, keeps the "
          "analytic descriptor bit for bit", "[radtables][lammps]") {
    tadah::core::PeriodicTable::initialize();
    for (const std::string& t :
         {nonlinear("Ta W", "3 2"), b2(true) + "EAMFAST false\n",
          b2(false) + "EAMFAST false\n",
          with_mb("Ta W", "3 2", kGps, 12, true),
          with_mb("Ta W", "3 2", kGps, 12, false),
          with_mb("Ta W", "3 2", kMsqrt, 3, true)}) {
        const Run a = run(t, 2, "Ta W");
        const Run b = run(t + "RADTABLES false\n", 2, "Ta W");
        REQUIRE(a.analytic);
        REQUIRE(b.analytic);
        REQUIRE_FALSE(a.tables);
        REQUIRE_FALSE(b.tables);
        REQUIRE_FALSE(a.mb_tables);
        REQUIRE_FALSE(b.mb_tables);
        require_bitwise(a, b);
        CHECK_FALSE(has_line(a.log, "radial tables"));
    }
}

TEST_CASE("pair_style tadah: a potential whose radial table does not "
          "certify at the node cap is refused", "[radtables][lammps]") {
    tadah::core::PeriodicTable::initialize();
    const Context pot = parse(nonlinear_blip() + "RADTABLES true\n");
    LammpsRunner runner;
    auto lmp = runner.create_instance({"lmp", "-log", "none", "-screen", "none"});
    REQUIRE(lmp != nullptr);
    std::vector<std::string> lines = cell(1, "Ta");
    lines.resize(lines.size() - 3);   // up to pair_coeff
    const tadah::solvers::ScriptFile script(lines);
    std::string error;
    REQUIRE_FALSE(runner.run_script(lmp, script, pot, nullptr, &error));
    CAPTURE(error);
    REQUIRE(has_line(error, "pair_style tadah: RADTABLES true, but the radial "
                            "table of D2_Blip for Ta-Ta has no certified "
                            "range at 8189 nodes: function "));
    REQUIRE(has_line(error, "; with RADTABLES false the potential is "
                            "evaluated analytically"));
    auto* pt = dynamic_cast<LAMMPS_NS::PairTadah*>(lmp->force->pair);
    REQUIRE(pt != nullptr);
    REQUIRE(pt->lammps_tadah() == nullptr);
}

TEST_CASE("pair_style tadah: a potential whose many-body radial table does "
          "not certify at the node cap is refused", "[radtables][lammps]") {
    tadah::core::PeriodicTable::initialize();
    // DM_PS_SQ: cubic blips, whose third derivative jumps at their knots
    const char* const ps =
        "TYPEMB DM_PS_SQ 2 3 3 * *\nCGRIDMB 2.5 3.5 4.5\nSGRIDMB 1 1 1\n"
        "RCTYPEMB Cut_Cos\nRCUTMB 5.5\n";
    const Context pot = parse(with_mb("Ta", "1", ps, 9, true) +
                              "RADTABLES true\n");
    LammpsRunner runner;
    auto lmp = runner.create_instance({"lmp", "-log", "none", "-screen", "none"});
    REQUIRE(lmp != nullptr);
    std::vector<std::string> lines = cell(1, "Ta");
    lines.resize(lines.size() - 3);   // up to pair_coeff
    const tadah::solvers::ScriptFile script(lines);
    std::string error;
    REQUIRE_FALSE(runner.run_script(lmp, script, pot, nullptr, &error));
    CAPTURE(error);
    REQUIRE(has_line(error, "pair_style tadah: RADTABLES true, but the radial "
                            "table of DM_PS_SQ has no certified range at 8189 "
                            "nodes: function "));
    REQUIRE(has_line(error, "; with RADTABLES false the potential is "
                            "evaluated analytically"));
    auto* pt = dynamic_cast<LAMMPS_NS::PairTadah*>(lmp->force->pair);
    REQUIRE(pt != nullptr);
    REQUIRE(pt->lammps_tadah() == nullptr);
}

namespace {

using tadah::core::Element;
using tadah::mlip::Atom;
using tadah::mlip::NNFinder;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;
using tadah::mlip::Trainer;
using tadah::mlip::memory::MLIPWorkspaceManager;

constexpr double kRcut = 5.0;

/* M_BLR BF_Polynomial2 on D2_Blip5 3 (Cut_Cos 5 A), forces and stresses,
 * with RADTABLES true when `tables`. */
Context training_context(bool tables) {
    Context c;
    c.add("ATOM", "Ta");
    c.add("WATOM", 1);
    c.add("INIT2B", "true");
    c.add("INITMB", "false");
    for (const char* t : {"D2_Blip5", "3", "3", "Ta", "Ta"}) c.add("TYPE2B", t);
    c.add("CGRID2B", "2.8 3.5 4.2");
    c.add("SGRID2B", "2.0 2.0 2.0");
    for (const char* t : {"DM_Dummy", "Ta", "Ta"}) c.add("TYPEMB", t);
    c.add("RCTYPE2B", "Cut_Cos");
    c.add("RCTYPEMB", "Cut_Cos");
    c.add("RCUT2B", kRcut);
    c.add("RCUTMB", kRcut);
    c.add("DIMER", "false");
    c.add("DIMER", 0);
    c.add("DIMER", "false");
    c.add("FORCE", "true");
    c.add("STRESS", "true");
    c.add("ESIGMA", 1.0);
    c.add("FSIGMA", 0.1);
    c.add("FSIGMA", 0.0);
    c.add("SSIGMA", 0.5);
    c.add("SSIGMA", 0.0);
    c.add("BIAS", "false");
    c.add("NORM", "false");
    c.add("VERBOSE", 0);
    c.add("MODEL", "M_BLR");
    c.add("MODEL", "BF_Polynomial2");
    c.add("LAMBDA", 0);
    c.add("OALGO", 1);
    if (tables) c.add("RADTABLES", "true");
    return c;
}

Structure make_cell(double a, double shear,
                    const std::vector<std::array<double, 3>>& frac) {
    Structure st;
    st.cell.load(a, 0.0, 0.0, shear * a, a, 0.0, 0.0, 0.0, a);
    for (const auto& f : frac) {
        double r[3];
        for (int k = 0; k < 3; ++k)
            r[k] = f[0] * st.cell(0, k) + f[1] * st.cell(1, k) +
                   f[2] * st.cell(2, k);
        st.add_atom(Atom(Element("Ta"), r[0], r[1], r[2], 0, 0, 0));
    }
    return st;
}

StructureDB training_db() {
    std::vector<Structure> cells = {
        make_cell(3.30, 0.05,
                  {{0.00, 0.01, 0.02}, {0.48, 0.52, 0.05}, {0.27, 0.55, 0.51}}),
        make_cell(3.45, -0.04,
                  {{0.01, -0.02, 0.00}, {0.52, 0.47, 0.03},
                   {0.49, 0.02, 0.53}, {-0.03, 0.51, 0.48}}),
        make_cell(3.15, 0.07,
                  {{0.02, -0.01, 0.00}, {0.33, 0.31, 0.36}, {0.68, 0.64, 0.70}}),
        make_cell(3.60, 0.00,
                  {{0.00, 0.00, 0.03}, {0.46, 0.50, 0.01},
                   {0.53, 0.04, 0.47}, {0.02, 0.55, 0.52}}),
    };
    StructureDB db;
    for (std::size_t s = 0; s < cells.size(); ++s) {
        Structure& st = cells[s];
        const double ds = static_cast<double>(s);
        st.energy = -8.1 * static_cast<double>(st.natoms()) +
                    0.37 * std::sin(1.3 * ds + 0.2);
        for (std::size_t a = 0; a < st.natoms(); ++a)
            for (int k = 0; k < 3; ++k)
                st.atoms[a].force[k] = 0.25 * std::sin(
                    0.7 * static_cast<double>(a) + 1.1 * k + 0.3 * ds);
        for (int x = 0; x < 3; ++x)
            for (int y = x; y < 3; ++y) {
                const double v = 0.02 * std::cos(0.9 * x + 1.7 * y + 0.5 * ds);
                st.stress(x, y) = v;
                st.stress(y, x) = v;
            }
        db.add(st);
    }
    return db;
}

std::string num(double v) {
    std::ostringstream o;
    o.precision(17);
    o << v;
    return o.str();
}

}  // namespace

TEST_CASE("RADTABLES: training and prediction evaluate the descriptors "
          "analytically", "[radtables][lammps]") {
    tadah::core::PeriodicTable::initialize();
    struct Fit {
        std::vector<double> w;
        Structure p;
        Context pot;
    };
    const Structure held = make_cell(
        3.38, 0.04, {{0.03, 0.02, 0.01}, {0.45, 0.53, 0.08}, {0.31, 0.58, 0.49}});
    const auto fit = [&](bool tables) {
        MLIPWorkspaceManager ws;
        Context c = training_context(tables);
        Trainer tr(c, ws);
        StructureDB db = training_db();
        tr.train(db);
        Fit out;
        out.pot = tr.model->get_param_file();
        out.w.resize(out.pot.size("WEIGHTS"));
        for (std::size_t k = 0; k < out.w.size(); ++k)
            out.w[k] = out.pot.get<double>("WEIGHTS", k);
        Structure st = held;
        NNFinder().calc(st, kRcut);
        Context pc = tr.context;
        out.p = tr.model->predict(pc, st, tr.dc);
        return out;
    };
    const Fit a = fit(true), b = fit(false);
    REQUIRE(a.w.size() == 6);   // 3 (3 + 1) / 2
    REQUIRE(a.w == b.w);
    REQUIRE(a.p.energy == b.p.energy);
    for (std::size_t i = 0; i < held.natoms(); ++i)
        for (int k = 0; k < 3; ++k)
            REQUIRE(a.p.atoms[i].force[k] == b.p.atoms[i].force[k]);
    REQUIRE(a.pot.contains("RADTABLES"));
    REQUIRE(a.pot.get<bool>("RADTABLES"));

    // pair_style tadah takes the tables of that potential and agrees with
    // the prediction
    auto lmp = LammpsRunner().create_instance(
        {"lmp", "-log", "none", "-screen", "none"});
    REQUIRE(lmp != nullptr);
    LAMMPS_NS::PairTadah::stage_extern(
        std::make_shared<tadah::LammpsTadah>(a.pot));
    std::vector<std::string> lines = {
        "units metal", "boundary p p p", "atom_style atomic",
        "atom_modify map array",
        "region box prism 0 " + num(held.cell(0, 0)) + " 0 " +
            num(held.cell(1, 1)) + " 0 " + num(held.cell(2, 2)) + " " +
            num(held.cell(1, 0)) + " " + num(held.cell(2, 0)) + " " +
            num(held.cell(2, 1)) + " units box",
        "create_box 1 box"};
    for (std::size_t i = 0; i < held.natoms(); ++i)
        lines.push_back("create_atoms 1 single " +
                        num(held.atoms[i].position[0]) + " " +
                        num(held.atoms[i].position[1]) + " " +
                        num(held.atoms[i].position[2]) + " units box remap yes");
    for (const char* l : {"mass 1 180.94788", "pair_style tadah",
                          "pair_coeff * * EXTERN Ta", "neighbor 1.0 nsq",
                          "run 0 post no"})
        lines.push_back(l);
    for (const std::string& l : lines) lmp->input->one(l);
    LAMMPS_NS::PairTadah::clear_staged_extern();
    auto* pt = dynamic_cast<LAMMPS_NS::PairTadah*>(lmp->force->pair);
    REQUIRE(pt != nullptr);
    REQUIRE(pt->lammps_tadah()->d2_tab_on);
    CHECK(lmp->force->pair->eng_vdwl == Approx(a.p.energy).epsilon(1e-9));
    double fmax = 0.0, dmax = 0.0;
    for (int i = 0; i < lmp->atom->nlocal; ++i)
        for (int k = 0; k < 3; ++k) {
            const double fp = a.p.atoms[lmp->atom->tag[i] - 1].force[k];
            fmax = std::max(fmax, std::fabs(fp));
            dmax = std::max(dmax, std::fabs(lmp->atom->f[i][k] - fp));
        }
    CAPTURE(fmax, dmax);
    REQUIRE(fmax > 0.01);
    REQUIRE(dmax <= 1e-9 * fmax);
}
