// SPDX-License-Identifier: LGPL-2.1-or-later
// test_analytical_gradient_audit.cpp
//
// The analytical gradient of the tadah hpo loss against central
// differences of the loss, through NFP_Host as GRAD_STRATEGY HYBRID and
// ANALYTICAL call it: host(p) for the loss, host.analytical_gradient(p)
// after host(p) for the gradient and the parameters it hands to finite
// differences (needs_fd).
//
// For every two-body descriptor that reads WATOM, D2_mJoin and none,
// beside the many-body model of each test case, the search space holds
// index 1 of every parameter of the training configuration that the closed
// forms of a descriptor take (WATOM, the grids, the cutoffs, the embedding
// grids, RCUTENV, the component paths of DESCRIPTOR blocks). Each setup is
// run with each C^3 cutoff (Cut_Poly7, Cut_PT) for the two-body descriptor
// and for the many-body model (of the two DESCRIPTOR blocks of DM_mJoin
// blocks, for each block), with FORCE false and true, STRESS false and
// true, and the loss terms
// PC_ERMSE, and PC_ERMSE with PC_FRMSE (LOSS L2, M_BLR BF_Linear, OALGO 4,
// LAMBDA 1e-3), on structures with pairs inside both cutoffs; with
// FORCE true and both loss terms also on structures whose pairs lie inside
// the two-body cutoff only, and inside the many-body cutoff only. The
// energies and forces of the structures are those of a reference pair
// potential (reference_pair), which the descriptors fit closely.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/analytical_gate.h>
#include <tadah/solvers/dloss_dtheta.h>
#include <tadah/solvers/nfp_host.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/runners.h>
#include <tadah/core/registry.h>
#include <tadah/models/below_c3.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/dm/embed_spec.h>

#include <dlib/matrix.h>

#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using tadah::core::Context;
using ParamVec = dlib::matrix<double, 0, 1>;
using Host = tadah::solvers::NFP_Host<ParamVec, ::LammpsRunner>;

std::string num(double v)
{
    std::ostringstream o;
    o.precision(17);
    o << v;
    return o.str();
}

/* A temporary working directory, the cwd while the object lives (the host
 * writes its result files there). */
struct ScratchDir {
    fs::path dir, original_cwd;
    ScratchDir()
    {
        dir = fs::temp_directory_path() /
              ("tadah_gradient_audit_" + std::to_string(::getpid()) + "_" +
               std::to_string(std::chrono::steady_clock::now()
                                  .time_since_epoch().count()));
        fs::create_directories(dir);
        original_cwd = fs::current_path();
        fs::current_path(dir);
    }
    ~ScratchDir()
    {
        std::error_code ec;
        fs::current_path(original_cwd);
        fs::remove_all(dir, ec);
    }
};

/* ---- the descriptors ------------------------------------------------- */

/* The two-body descriptor `name` ("none": INIT2B false) with the cutoff
 * `cutoff` of radius `rc`: grids whose functions reach the pairs of the
 * structures below. The knots of D2_Knot5 end at the cutoff, which tadah
 * hpo takes from the largest knot. */
std::string two_body(const std::string& name, double rc,
                     const std::string& cutoff)
{
    const std::string cut =
        "RCTYPE2B " + cutoff + "\nRCUT2B " + num(rc) + "\n";
    const std::string grid = "CGRID2B 2.8 3.6\nSGRID2B 1.0 1.1\n";
    if (name == "none") return "INIT2B false\n";
    if (name == "D2_Blip" || name == "D2_Blip5" || name == "D2_BP")
        return "INIT2B true\nTYPE2B " + name + " 2 2 Ta Ta\n" + grid + cut;
    if (name == "D2_Knot5")
        return "INIT2B true\nTYPE2B D2_Knot5 2 2 Ta Ta\nCGRID2B " +
               num(0.75 * rc) + " " + num(rc) + "\nKDEG2B 5 5\n" + cut;
    if (name == "D2_LJ") return "INIT2B true\nTYPE2B D2_LJ Ta Ta\n" + cut;
    if (name == "D2_MIE")
        return "INIT2B true\nTYPE2B D2_MIE 12 6 Ta Ta\n" + cut;
    if (name == "D2_ZBL")
        return "INIT2B true\nTYPE2B D2_ZBL 0.5292 0.88534 0.23 0.23 Ta Ta\n" +
               cut;
    if (name == "D2_mJoin")
        return "INIT2B true\nTYPE2B D2_mJoin\nTYPE2B D2_BP 1 1 Ta Ta\n"
               "TYPE2B D2_Blip 1 1 Ta Ta\nRCTYPE2B " + cutoff + " " + cutoff +
               "\nRCUT2B " +
               num(rc) + " " + num(rc) + "\n" + grid;
    FAIL("unknown two-body descriptor " << name);
    return {};
}

/* A DESCRIPTOR block `id` (a DM_Embed component) of the density basis
 * `density` and the embedding basis `embedding`, the cutoff `cutoff` of
 * radius `rc`. */
std::string block(const std::string& id, const std::string& density,
                  const std::string& embedding, double rc,
                  const std::string& cutoff)
{
    return "DESCRIPTOR " + id + " DM_Embed\nPAIRS Ta Ta\nDENSITY\n" +
           density + "CUTOFF\nTYPE " + cutoff + "\nRADIUS " + num(rc) +
           "\nENDCUTOFF\nENDDENSITY\nEMBEDDING\n" + embedding +
           "REFERENCE ZERO\nENDEMBEDDING\nENDDESCRIPTOR\n";
}

const std::string kReamLine = "TYPEMB DM_REAM 3 3 3 3 5 5 0 0 Ta Ta\n";
const std::string kReamGrids =
    "CGRIDMB 2.8 3.6 4.4\nSGRIDMB 3.0 3.0 3.0\nAMPGRIDMB 0.5 0.3 0.1\n"
    "CEMBFUNC -0.2 0.3 0.8 1.3 1.8\nSEMBFUNC 2.0 2.0 2.0 2.0 2.0\n";

/* The many-body model `name` ("none": INITMB false) with the cutoff
 * `cutoff` of radius `rc`: DM_REAM in the density form after its name,
 * "DESCRIPTOR" one DESCRIPTOR block (DM_Embed), "DM_mBlip L1" and
 * "DM_mBlipEnv L1" these with L up to 1, "DM_mJoin lines" DM_mBlip
 * and DM_REAM joined, "DM_mJoin blocks" two DESCRIPTOR blocks, the second
 * with the cutoff `second`. */
std::string many_body(const std::string& name, double rc,
                      const std::string& cutoff, const std::string& second)
{
    const std::string cut =
        "RCTYPEMB " + cutoff + "\nRCUTMB " + num(rc) + "\n";
    const std::string grid = "CGRIDMB 2.8 3.6\nSGRIDMB 1.0 1.1\n";
    const std::string emb = "CEMBFUNC 1.0 2.0\nSEMBFUNC 1.0 1.0\n";
    const std::string blip5 =
        "BASIS Blip5\nFORM SIGNED\nCENTRES 2.8 3.6 4.4\nETA 3 3 3\n"
        "AMPLITUDES 0.5 0.3 0.1\n";
    const std::string gauss = "BASIS Gaussian\nCENTRES 0 0.5 1\nETA 2 2 2\n";
    if (name == "none") return "INITMB false\n";
    if (name == "DM_Blip")
        return "INITMB true\nTYPEMB DM_Blip 0 2 2 Ta Ta\n" + grid + cut;
    if (name == "DM_EAD")
        return "INITMB true\nTYPEMB DM_EAD 1 2 2 Ta Ta\n" + grid + cut;
    /* The Gaussian centre of DM_mBlip and DM_mBlipEnv is 0.1, so that the
     * box of the audit, [0.05, 0.15], keeps to the lower limit of a centre
     * (CGRIDMB >= 0), which tadah hpo holds a box to, and the central
     * difference stays inside it; it was 0, with the box [-0.05, 0.05]. */
    if (name == "DM_mBlip")
        return "INITMB true\nTYPEMB DM_mBlip 0 1 1 2 2 Ta Ta\n"
               "CGRIDMB 0.1\nSGRIDMB 0.2\n" + emb + cut;
    if (name == "DM_mBlipEnv")
        return "INITMB true\nTYPEMB DM_mBlipEnv 0 1 1 2 2 Ta Ta\n"
               "CGRIDMB 0.1\nSGRIDMB 0.2\n" + emb + "RCUTENV 4.0\n" + cut;
    /* The same with L from 0 to 1, whose prefactor holds RCUTMB. */
    if (name == "DM_mBlip L1" || name == "DM_mBlipEnv L1") {
        const std::string type = name.substr(0, name.size() - 3);
        return "INITMB true\nTYPEMB " + type + " 1 1 1 2 2 Ta Ta\n"
               "CGRIDMB 0.1\nSGRIDMB 0.2\n" + emb +
               (type == "DM_mBlipEnv" ? "RCUTENV 4.0\n" : "") + cut;
    }
    if (name == "DM_mRLR" || name == "DM_mSQRT")
        return "INITMB true\nTYPEMB " + name + " 0 2 2 2 2 Ta Ta\n" + grid +
               emb + cut;
    if (name.rfind("DM_REAM ", 0) == 0)
        return "INITMB true\n" + kReamLine + kReamGrids + "RHOFORM " +
               name.substr(8) + "\n" + cut;
    if (name == "DM_PS_SQ")
        return "INITMB true\nTYPEMB DM_PS_SQ 1 2 2 Ta Ta\n" + grid + cut;
    if (name == "DESCRIPTOR")
        return "INITMB true\n" + block("ta", blip5, gauss, rc, cutoff);
    if (name == "DM_mJoin lines")
        return "INITMB true\nTYPEMB DM_mJoin\n"
               "TYPEMB DM_mBlip 0 1 1 2 2 Ta Ta\n" + kReamLine +
               "RCTYPEMB " + cutoff + " " + cutoff + "\nRCUTMB " + num(rc) +
               " " + num(rc) +
               "\nCGRIDMB 0.1 2.8 3.6 4.4\nSGRIDMB 0.2 3.0 3.0 3.0\n"
               "AMPGRIDMB 0.5 0.3 0.1\n"
               "CEMBFUNC 1.0 2.0 -0.2 0.3 0.8 1.3 1.8\n"
               "SEMBFUNC 1.0 1.0 2.0 2.0 2.0 2.0 2.0\nRHOFORM SIGNED\n";
    if (name == "DM_mJoin blocks")
        return "INITMB true\n" + block("ta", blip5, gauss, rc, cutoff) +
               block("tb",
                     "BASIS Blip\nFORM SIGNED\nCENTRES 3.0 3.8\nETA 1.5 1.5\n"
                     "AMPLITUDES 0.4 0.2\n",
                     "BASIS Blip\nCENTRES 0.2 0.9\nETA 1 1\n", rc, second);
    FAIL("unknown many-body model " << name);
    return {};
}

/* ---- the structures ------------------------------------------------- */

/* A structure of Ta atoms in an orthorhombic cell (`sides`, A) at
 * `positions`. */
struct Cell {
    std::array<double, 3> sides;
    std::vector<std::array<double, 3>> positions;
};

/* The reference pair potential the energies and forces of the structures
 * come from, a Morse potential (0.6 eV, 1.4 /A, 2.86 A) tapered to 0 at
 * 4.5 A by (cos(pi r / 4.5) + 1) / 2: the descriptors fit it closely, so
 * the loss is a misfit of a few meV per atom, not of the arbitrary targets
 * a model cannot reach, and its round-off stays small beside its
 * derivatives. Returns phi(r) and phi'(r). */
std::pair<double, double> reference_pair(double r)
{
    const double rc = 4.5, d = 0.6, a = 1.4, r0 = 2.86;
    if (r >= rc) return {0.0, 0.0};
    const double pi = std::acos(-1.0);
    const double e = std::exp(-a * (r - r0));
    const double phi = d * ((1.0 - e) * (1.0 - e) - 1.0);
    const double dphi = 2.0 * d * a * (1.0 - e) * e;
    const double fc = 0.5 * (std::cos(pi * r / rc) + 1.0);
    const double dfc = -0.5 * pi / rc * std::sin(pi * r / rc);
    return {phi * fc, dphi * fc + phi * dfc};
}

/* The dataset file `path` of `cells` (eweight fweight sweight 1, stresses
 * 0), the energy and the forces of each from reference_pair() over every
 * periodic image within its range. */
void write_db(const fs::path& path, const std::vector<Cell>& cells)
{
    std::ofstream os(path);
    os.precision(17);
    for (std::size_t c = 0; c < cells.size(); ++c) {
        const Cell& cell = cells[c];
        const std::size_t n = cell.positions.size();
        std::array<int, 3> images{};
        for (int k = 0; k < 3; ++k)
            images[k] = static_cast<int>(std::ceil(4.5 / cell.sides[k]));
        double energy = 0.0;
        std::vector<std::array<double, 3>> force(n, {0.0, 0.0, 0.0});
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = 0; j < n; ++j)
                for (int a = -images[0]; a <= images[0]; ++a)
                    for (int b = -images[1]; b <= images[1]; ++b)
                        for (int g = -images[2]; g <= images[2]; ++g) {
                            if (i == j && a == 0 && b == 0 && g == 0)
                                continue;
                            const std::array<double, 3> shift = {
                                a * cell.sides[0], b * cell.sides[1],
                                g * cell.sides[2]};
                            std::array<double, 3> d{};
                            double r2 = 0.0;
                            for (int k = 0; k < 3; ++k) {
                                d[k] = cell.positions[i][k] -
                                       cell.positions[j][k] - shift[k];
                                r2 += d[k] * d[k];
                            }
                            const double r = std::sqrt(r2);
                            const auto [phi, dphi] = reference_pair(r);
                            energy += 0.5 * phi;
                            for (int k = 0; k < 3; ++k)
                                force[i][k] -= dphi * d[k] / r;
                        }
        os << "cell " << c + 1 << "\n1.0 1.0 1.0\n" << energy << " 0.0\n"
           << cell.sides[0] << " 0 0\n0 " << cell.sides[1] << " 0\n0 0 "
           << cell.sides[2] << "\n0 0 0\n0 0 0\n0 0 0\n";
        for (std::size_t i = 0; i < n; ++i)
            os << "Ta " << cell.positions[i][0] << " " << cell.positions[i][1]
               << " " << cell.positions[i][2] << " " << force[i][0] << " "
               << force[i][1] << " " << force[i][2] << "\n";
        os << "\n";
    }
}

/* Ta atoms at the corners of a triangle with sides `a`, `b`, `c` (A) in a
 * box of 20 A, out of the plane of the axes. */
Cell triangle(double a, double b, double c)
{
    const double x = (a * a + b * b - c * c) / (2.0 * a);
    const double y = std::sqrt(b * b - x * x);
    return {{20.0, 20.0, 20.0},
            {{5.0, 5.0, 5.0},
             {5.0 + a * 0.8, 5.0 + a * 0.6, 5.0},
             {5.0 + x * 0.8 - y * 0.36, 5.0 + x * 0.6 + y * 0.48,
              5.0 + y * 0.8}}};
}

/* Ta atoms at distance `r` along (0.6, 0.48, 0.64) in a box of 20 A. */
Cell pair_cell(double r)
{
    const double n = std::sqrt(0.6 * 0.6 + 0.48 * 0.48 + 0.64 * 0.64);
    return {{20.0, 20.0, 20.0},
            {{5.0, 5.0, 5.0},
             {5.0 + r * 0.6 / n, 5.0 + r * 0.48 / n, 5.0 + r * 0.64 / n}}};
}

/* The data of a setup: the training and the validation structures and the
 * cutoffs of the two-body and the many-body descriptor. */
struct Data {
    const char* name;
    std::vector<Cell> train, val;
    double rc2, rcm;
};

/* A two-atom bcc Ta cell of side `a`, the second atom moved by `d` off
 * the centre. */
Cell bcc2(double a, std::array<double, 3> d)
{
    return {{a, a, a},
            {{0.0, 0.0, 0.0},
             {0.5 * a + d[0], 0.5 * a + d[1], 0.5 * a + d[2]}}};
}

/* Bcc Ta cells off their sites, dimers and trimers: pairs at many
 * distances inside both cutoffs (4.5 A), more structures than the
 * descriptors have entries, so that the fits with energy rows only are
 * well posed. */
Data pairs_inside_both()
{
    const Cell c4{{3.31, 3.31, 6.62},
                  {{0.04, 0.0, 0.02},
                   {1.66, 1.61, 1.7},
                   {0.0, 0.07, 3.27},
                   {1.6, 1.68, 4.99}}};
    const Cell c4b{{3.27, 3.27, 6.54},
                   {{0.0, 0.03, 0.0},
                    {1.6, 1.68, 1.61},
                    {0.06, 0.0, 3.3},
                    {1.66, 1.6, 4.86}}};
    return {"pairs inside both cutoffs (4.5 A)",
            {bcc2(3.2, {0.07, -0.04, 0.02}), bcc2(3.25, {-0.08, 0.05, 0.0}),
             bcc2(3.3, {0.07, -0.04, 0.01}), bcc2(3.35, {0.02, 0.09, -0.05}),
             bcc2(3.4, {-0.06, 0.0, 0.08}), c4, c4b, pair_cell(2.6),
             pair_cell(2.9), pair_cell(3.3), pair_cell(3.8), pair_cell(4.2),
             triangle(2.7, 3.1, 3.9), triangle(2.8, 3.4, 4.2),
             triangle(3.0, 3.0, 3.0), triangle(2.6, 3.6, 4.0)},
            {bcc2(3.32, {-0.05, 0.05, 0.03}), bcc2(3.22, {0.04, 0.06, -0.07}),
             triangle(2.8, 3.3, 4.1), pair_cell(3.1)},
            4.5,
            4.5};
}

/* Dimers and trimers whose pairs lie between 3 A and 4.5 A: inside the
 * cutoff of one descriptor (4.5 A) and beyond that of the other (3 A). */
Data pairs_between(const char* name, double rc2, double rcm)
{
    return {name,
            {pair_cell(3.2), pair_cell(3.5), pair_cell(3.7), pair_cell(3.9),
             pair_cell(4.1), pair_cell(4.3), triangle(3.4, 3.8, 4.2),
             triangle(3.2, 3.6, 4.4), triangle(3.3, 3.5, 3.9),
             triangle(3.6, 4.0, 4.4)},
            {pair_cell(3.6), triangle(3.3, 3.9, 4.3)},
            rc2,
            rcm};
}

/* ---- the setup ------------------------------------------------------- */

/* A search parameter: its OPTIM key (a component path in lower case) and
 * its value in the training configuration (index 1). */
struct Parameter {
    std::string key;
    double value;
};

/* The search parameters of `c` that the closed forms of a descriptor take:
 * index 1 of each key the configuration sets, and of each component path.
 * D2_Knot5's RCUT2B is not one: tadah hpo takes its cutoff from the
 * largest knot, whatever the OPTIM line gives. */
std::vector<Parameter> parameters(const Context& c, bool knot5)
{
    std::vector<Parameter> out;
    for (const char* key :
         {"WATOM", "CGRID2B", "SGRID2B", "RCUT2B", "CGRIDMB", "SGRIDMB",
          "RCUTMB", "AMPGRIDMB", "CEMBFUNC", "SEMBFUNC", "RCUTENV"}) {
        if (!c.has_stored(key)) continue;
        if (knot5 && std::string(key) == "RCUT2B") continue;
        out.push_back({key, c.get<double>(key, 0)});
    }
    for (const auto& b : tadah::models::embed_bindings(c)) {
        std::string path = b.path;
        std::transform(path.begin(), path.end(), path.begin(),
                       [](unsigned char ch) { return std::tolower(ch); });
        out.push_back({path, b.values.at(0)});
    }
    return out;
}

/* One run of the audit: the training configuration's settings. */
struct Run {
    bool force, stress, frmse;
};

/* The cutoffs of a run: of the two-body descriptor, of the many-body model
 * and of the second DESCRIPTOR block of "DM_mJoin blocks". */
struct Cutoffs {
    std::string two_body, many_body, second;
};

/* The loss and its gradient at the values of the configuration, the
 * parameters on needs_fd and the parameters the ANALYTICAL startup check
 * lists, for `d2` beside `dm` on `data` with the settings of `run`. */
struct Outcome {
    std::vector<std::string> labels;   // "WATOM(1)", in the host's order
    std::vector<double> gradient;      // analytical, 0 on needs_fd
    std::vector<double> d1, d2;        // central differences, h and h/2
    std::vector<double> loss_scale;    // the largest |loss| evaluated
    std::vector<double> steps;         // h
    std::vector<double> d1_small, d2_small;  // the same, h/100 and h/200
    std::vector<double> loss_scale_small;    // (empty unless asked for)
    std::vector<double> noise;  // loss_noise along it; 0 if not measured
    std::set<std::string> needs_fd, without_derivative;
    std::string baseline;  // Structure::baseline of the first training one
};

/* The round-off of `f`, the loss at equally spaced values of a parameter
 * so close that it is a straight line there: the standard deviation of
 * its residuals from the least-squares line, with f.size() - 2 degrees of
 * freedom. */
double loss_noise(const std::vector<double>& f)
{
    const double n = static_cast<double>(f.size());
    double mx = 0.0, my = 0.0;
    for (std::size_t j = 0; j < f.size(); ++j) {
        mx += static_cast<double>(j) / n;
        my += f[j] / n;
    }
    double sxx = 0.0, sxy = 0.0;
    for (std::size_t j = 0; j < f.size(); ++j) {
        const double dx = static_cast<double>(j) - mx;
        sxx += dx * dx;
        sxy += dx * (f[j] - my);
    }
    double ss = 0.0;
    for (std::size_t j = 0; j < f.size(); ++j) {
        const double e =
            f[j] - my - sxy / sxx * (static_cast<double>(j) - mx);
        ss += e * e;
    }
    return std::sqrt(ss / (n - 2.0));
}

/* The outcome of the host of the training configuration `ctx`, whose
 * HPOTARGET is config.hpo and VALIDATION config.val in the current
 * directory, at the values of its search parameters: the loss, the
 * analytical gradient after it, and central differences of the loss with
 * the steps h = step(label) max(1, |value|) and h/2, and with `small` also
 * with h/100 and h/200. For each parameter off needs_fd whose central
 * difference R is below 1e-2 of the largest |R| of the run, also the
 * round-off of the loss along it (loss_noise), from the loss at the
 * value and 11 more at steps of 1e-7 max(1, |value|) (derivative_matches
 * says why). */
template <class Step>
Outcome measure(Context& ctx, const Step& step, bool small = false)
{
    tadah::solvers::NFPTargets trg(ctx, "config.hpo");
    auto host_data = tadah::solvers::load_nfp_data(ctx, trg, "config.val");
    Host host(ctx, trg, std::move(host_data));

    const std::vector<tadah::solvers::ParamRef> prefs =
        tadah::solvers::make_param_ref_table(trg);
    ParamVec p(static_cast<long>(prefs.size()));
    Outcome out;
    for (const auto& r : prefs) {
        const auto& opti = trg.optimap.at(r.theta_name);
        p(static_cast<long>(r.flat_idx)) =
            tadah::core::to_double(opti.config.at(r.token));
        out.labels.push_back(r.theta_name + "(" + std::to_string(r.arg_pos) +
                             ")");
    }

    const double f0 = host(p);
    REQUIRE(std::isfinite(f0));
    ParamVec g;
    std::vector<int> needs_fd;
    REQUIRE(host.analytical_gradient(p, g, needs_fd));
    for (int i : needs_fd)
        out.needs_fd.insert(out.labels.at(static_cast<std::size_t>(i)));
    if (!ctx.get<bool>("STRESS")) {
        for (const auto& w : tadah::solvers::parameters_without_analytical_derivative(
                 host.master_context(), trg, host.train_stdb(),
                 host.val_stdb()))
            out.without_derivative.insert(w.key + "(" +
                                          std::to_string(w.index) + ")");
    }
    for (std::size_t i = 0; i < prefs.size(); ++i) {
        const long k = static_cast<long>(prefs[i].flat_idx);
        out.gradient.push_back(g(k));
        const double h = step(out.labels[i]) * std::max(1.0, std::abs(p(k)));
        /* The central differences with the steps hh and hh/2, and the
         * largest |loss| evaluated. */
        auto differences = [&](double hh, double& d1, double& d2,
                               double& largest) {
            auto at = [&](double s) {
                ParamVec q = p;
                q(k) += s;
                return host(q);
            };
            largest = std::abs(f0);
            std::vector<double> f;
            for (double s : {hh, -hh, 0.5 * hh, -0.5 * hh}) {
                f.push_back(at(s));
                largest = std::max(largest, std::abs(f.back()));
            }
            d1 = (f[0] - f[1]) / (2.0 * hh);
            d2 = (f[2] - f[3]) / hh;
        };
        double d1 = 0.0, d2 = 0.0, largest = 0.0;
        differences(h, d1, d2, largest);
        out.d1.push_back(d1);
        out.d2.push_back(d2);
        out.loss_scale.push_back(largest);
        out.steps.push_back(h);
        if (small) {
            differences(0.01 * h, d1, d2, largest);
            out.d1_small.push_back(d1);
            out.d2_small.push_back(d2);
            out.loss_scale_small.push_back(largest);
        }
    }
    auto richardson = [&](std::size_t i) {
        return out.d2[i] + (out.d2[i] - out.d1[i]) / 3.0;
    };
    double largest_r = 0.0;
    for (std::size_t i = 0; i < prefs.size(); ++i)
        if (!out.needs_fd.count(out.labels[i]))
            largest_r = std::max(largest_r, std::abs(richardson(i)));
    out.noise.assign(prefs.size(), 0.0);
    for (std::size_t i = 0; i < prefs.size(); ++i) {
        if (out.needs_fd.count(out.labels[i]) ||
            std::abs(richardson(i)) >= 1e-2 * largest_r)
            continue;
        const long k = static_cast<long>(prefs[i].flat_idx);
        const double dx = 1e-7 * std::max(1.0, std::abs(p(k)));
        std::vector<double> f{f0};
        for (int j = 1; j <= 11; ++j) {
            ParamVec q = p;
            q(k) += j * dx;
            f.push_back(host(q));
        }
        out.noise[i] = loss_noise(f);
    }
    if (host.train_stdb().size() > 0)
        out.baseline = host.train_stdb()(0).baseline;
    host.flush_remaining();
    return out;
}

/* The cutoffs of the audit before each C^3 cutoff ran for each block:
 * Cut_Poly7 for the two-body descriptor and a many-body line, Cut_PT for a
 * DESCRIPTOR block. */
Cutoffs earlier_cutoffs(const std::string& dm)
{
    const bool blocks = dm == "DESCRIPTOR" || dm == "DM_mJoin blocks";
    const std::string m = blocks ? "Cut_PT" : "Cut_Poly7";
    return {"Cut_Poly7", m, m};
}

bool same_cutoffs(const Cutoffs& a, const Cutoffs& b)
{
    return a.two_body == b.two_body && a.many_body == b.many_body &&
           a.second == b.second;
}

/* The outcome of `d2` beside `dm` on `data` with the settings of `run` and
 * the cutoffs `cut`. The central differences take the step 1e-3 (of the
 * value, at least 1e-3), as the audit did before each C^3 cutoff ran for
 * each block; with other cutoffs (`earlier` false), two cases need more:
 *   - WATOM of D2_BP beside DM_EAD with a Cut_PT two-body cutoff takes
 *     5e-3. WATOM scales the columns of the descriptors, which the fit
 *     absorbs but for its ridge, so its derivative there is 1e-5 of the
 *     others of the run (-1.19e-4 and 1.28e-4), and a round-off of the
 *     loss of some 1e7 ulp moves the central difference at 1e-3 by 1.5e-3
 *     and 6e-4 of it, beyond the bound. The loss is smooth in WATOM, and
 *     the step five times larger has five times less of that round-off:
 *     the bound is then 2.8e-4 and 5.6e-4 of the derivative.
 *   - A configuration below C^3 with force rows (FORCE true or PC_FRMSE)
 *     also gets central differences at a hundredth of the step (`small`):
 *     its loss is only C^1 in the parameters of its forms below C^3 (a
 *     force row holds the derivative of a basis function, and D2_Blip and
 *     the Blip basis are C^2 at their knots), so its central difference
 *     errs by O(h) there, which derivative_matches does not cover; the
 *     audit holds such a derivative by converges(). */
Outcome audit(const std::string& d2, const std::string& dm, const Data& data,
              const Run& run, const Cutoffs& cut)
{
    Host::reset_globals_for_test();
    Host::reset_best_state_for_fresh_run();
    ScratchDir sd;
    write_db("train.db", data.train);
    write_db("val.db", data.val);
    std::ofstream("config.val") << "DBFILE val.db\n";

    std::istringstream in(
        "DBFILE train.db\nATOM Ta\nWATOM 1.3\nMODEL M_BLR BF_Linear\n"
        "VERBOSE 0\nBIAS false\nNORM false\nOALGO 4\nLAMBDA 1e-3\n"
        "FORCE " + std::string(run.force ? "true" : "false") +
        "\nSTRESS " + std::string(run.stress ? "true" : "false") + "\n" +
        two_body(d2, data.rc2, cut.two_body) +
        many_body(dm, data.rcm, cut.many_body, cut.second) +
        "HPOTARGET config.hpo\nVALIDATION config.val\n");
    Context ctx = tadah::core::CoreUserConfigParser().parse(in);

    const std::vector<Parameter> params = parameters(ctx, d2 == "D2_Knot5");
    {
        std::ofstream os("config.hpo");
        os.precision(17);
        os << "OPTIMIZER\nLIB DLIB\nALGO BFGS\nMAXEVAL 1\n"
              "GRAD_STRATEGY HYBRID\nENDOPTIMIZER\nLOSS L2\n"
              "FAILSCORE 1e16\nPC_ERMSE 0 1\n";
        if (run.frmse) os << "PC_FRMSE 0 1\n";
        for (const Parameter& p : params) {
            const double d = 0.05 * std::max(1.0, std::abs(p.value));
            os << "OPTIM " << p.key << " (1) " << p.value - d << " "
               << p.value + d << "\n";
        }
    }
    const bool earlier = same_cutoffs(cut, earlier_cutoffs(dm));
    const bool small = !earlier && (run.force || run.frmse) &&
                       !tadah::models::below_c3_refusal(ctx).empty();
    Outcome out = measure(
        ctx,
        [&](const std::string& label) {
            return !earlier && d2 == "D2_BP" && dm == "DM_EAD" &&
                           cut.two_body == "Cut_PT" && label == "WATOM(1)"
                       ? 5e-3
                       : 1e-3;
        },
        small);
    Host::reset_globals_for_test();
    Host::reset_best_state_for_fresh_run();
    return out;
}

/* Whether the analytical derivative `a` of the loss is its central
 * difference (d1 with the step h, d2 with h/2, the loss at most `loss`).
 *
 * Tolerance. The central difference D(h) of a loss with three continuous
 * derivatives errs by c h^2 + O(h^4), so D(h) - D(h/2) is three times the
 * error of D(h/2), and R = D(h/2) + (D(h/2) - D(h))/3 removes the h^2 term.
 * The bound is 2|D(h) - D(h/2)|, many times the remainder of R, plus the
 * round-off of the loss divided by the step, plus 1e-4 of |R|. Every
 * evaluation fits the coefficients by least squares, whose round-off is
 * allowed 1e4 ulp of the loss; the step, 1e-3 of the value (at least
 * 1e-3), keeps that term near 2e-9 of the loss per unit of the parameter.
 * The analytical gradient solves the normal equations of the fit once
 * more, and its round-off grows with their condition number (the nearly
 * collinear embedding columns of DM_REAM make it some 1e-5 of the
 * derivative): 1e-4 of |R|, which also covers the O(h^4) term of R. A
 * gradient without the part of a descriptor (the WATOM derivative of a
 * two-body descriptor beside DM_REAM) misses by far more.
 * The round-off of the loss is often more than 1e4 ulp: measured along
 * each parameter (loss_noise, sigma), its median is 1.4e2 to 3.4e4 ulp
 * by test case and parameter kind, and it reaches 5.3e6 ulp. 1e-4 of |R| holds it
 * wherever |R| is at least 1e-2 of the largest |R| of the run; below, as
 * for WATOM (some 1e-5 of the others: the fit absorbs it but for its
 * ridge), sigma / h can pass the bound. Where sigma is measured (`noise`,
 * from 12 losses, 10 degrees of freedom), the bound is at least
 * 1.9 t sigma / h: R = (4 D(h/2) - D(h)) / 3 takes the round-off of four
 * losses with a standard deviation of sqrt(65/18) sigma / h = 1.9 sigma / h,
 * and t = 10.52 is the two-sided 1e-6 quantile of Student's t with 10
 * degrees of freedom, so that a right derivative passes but for a chance of
 * 1e-6. Where that term is below the bound above, the bound is unchanged. */
bool derivative_matches(double a, double d1, double d2, double loss,
                        double h, double& bound, double& r,
                        double noise = 0.0)
{
    r = d2 + (d2 - d1) / 3.0;
    bound = 2.0 * std::abs(d1 - d2) +
            1e4 * std::numeric_limits<double>::epsilon() * loss / h +
            1e-4 * std::abs(r);
    bound = std::max(bound, 1.9 * 10.52 * noise / h);
    return std::abs(a - r) <= bound;
}

/* Whether the central difference converges to the analytical derivative
 * `a` of a loss that is only C^1 in its parameter: with the step a hundred
 * times smaller (d1_small, d2_small), its distance from `a` falls at least
 * thirtyfold (R as in derivative_matches). Its error is then O(h): in the
 * audit it falls 68 to 270 fold, from 1e-2 of the derivative to 3.6e-5 for
 * CGRID2B(1) of D2_Blip beside DM_EAD with FORCE true; an analytical
 * derivative off by more than a thirtieth of the error at the larger step
 * does not fall so far. */
bool converges(double a, double d1, double d2, double d1_small,
               double d2_small, double& distance, double& distance_small)
{
    distance = std::abs(a - (d2 + (d2 - d1) / 3.0));
    distance_small = std::abs(a - (d2_small + (d2_small - d1_small) / 3.0));
    return distance_small <= distance / 30.0;
}

/* The C^3 cutoffs: each spatial cutoff whose zero at its radius has an
 * order above smoothness::required (Cut_Poly7, Cut_PT), the cutoffs a
 * training configuration takes. */
std::vector<std::string> c3_cutoffs()
{
    std::vector<std::string> out;
    for (const std::string& name : tadah::models::spatial_cutoff_names()) {
        double rc = 4.5;
        std::unique_ptr<tadah::models::Cut_Base> c(
            tadah::core::factory<tadah::models::Cut_Base, double&>(name, rc));
        if (c->zero_order() > tadah::models::smoothness::required)
            out.push_back(name);
    }
    return out;
}

const std::vector<std::string>& two_body_descriptors()
{
    static const std::vector<std::string> v = {
        "D2_Blip", "D2_Blip5", "D2_BP",    "D2_Knot5", "D2_LJ",
        "D2_MIE",  "D2_ZBL",   "D2_mJoin", "none"};
    return v;
}

/* The audit of the many-body model `dm` beside every two-body descriptor,
 * with each C^3 cutoff (c3_cutoffs()) for the two-body descriptor and for
 * the many-body model, and for each of the two blocks of "DM_mJoin
 * blocks":
 *   - STRESS true: every parameter on needs_fd (the analytical gradient
 *     does not differentiate stress rows);
 *   - STRESS false: a parameter not on needs_fd has an analytical
 *     derivative equal to the central difference of the loss
 *     (derivative_matches), and the parameters the ANALYTICAL startup
 *     check lists (parameters_without_analytical_derivative) are exactly
 *     those on needs_fd: ANALYTICAL refuses what HYBRID takes by finite
 *     differences.
 * Some derivatives are compared. */
void audit_beside_every_two_body(const std::string& dm)
{
    tadah::core::PeriodicTable::initialize();
    const std::vector<std::string> cutoffs = c3_cutoffs();
    REQUIRE(cutoffs.size() >= 2);
    std::vector<Cutoffs> cuts;
    for (const std::string& c2 : cutoffs)
        for (const std::string& cm : cutoffs) {
            if (dm != "DM_mJoin blocks") {
                cuts.push_back({c2, cm, cm});
                continue;
            }
            for (const std::string& second : cutoffs)
                cuts.push_back({c2, cm, second});
        }
    std::size_t compared = 0;
    for (const std::string& d2 : two_body_descriptors()) {
        if (d2 == "none" && dm == "none") continue;
        std::vector<std::pair<Data, Run>> runs;
        for (const bool stress : {false, true})
            for (const bool force : {false, true})
                for (const bool frmse : {false, true})
                    runs.push_back({pairs_inside_both(),
                                    Run{force, stress, frmse}});
        runs.push_back({pairs_between("pairs inside the two-body cutoff only "
                                      "(4.5 A; many-body 3 A)",
                                      4.5, 3.0),
                        Run{true, false, true}});
        runs.push_back({pairs_between("pairs inside the many-body cutoff only "
                                      "(4.5 A; two-body 3 A)",
                                      3.0, 4.5),
                        Run{true, false, true}});
        for (const Cutoffs& cut : cuts)
            for (const auto& [data, run] : runs) {
                INFO(d2 << " + " << dm << ", " << data.name << ", FORCE "
                        << run.force << ", STRESS " << run.stress
                        << (run.frmse ? ", PC_ERMSE and PC_FRMSE"
                                      : ", PC_ERMSE"));
                INFO("cutoffs: " << cut.two_body << " (two-body), "
                                 << cut.many_body << " (many-body)"
                                 << (dm == "DM_mJoin blocks"
                                         ? ", " + cut.second + " (block tb)"
                                         : std::string()));
                const Outcome o = audit(d2, dm, data, run, cut);
                std::string fd_list, listed;
                for (const auto& l : o.needs_fd) fd_list += " " + l;
                for (const auto& l : o.without_derivative) listed += " " + l;
                INFO("needs_fd:" << fd_list
                                 << "; ANALYTICAL refuses:" << listed);
                if (run.stress) {
                    CHECK(o.needs_fd.size() == o.labels.size());
                    continue;
                }
                CHECK(o.needs_fd == o.without_derivative);
                for (std::size_t i = 0; i < o.labels.size(); ++i) {
                    if (o.needs_fd.count(o.labels[i])) continue;
                    ++compared;
                    double bound = 0.0, r = 0.0;
                    const bool ok = derivative_matches(
                        o.gradient[i], o.d1[i], o.d2[i], o.loss_scale[i],
                        o.steps[i], bound, r, o.noise[i]);
                    INFO(o.labels[i] << ": analytical " << o.gradient[i]
                                     << ", central difference " << r
                                     << " (h: " << o.d1[i] << ", h/2: "
                                     << o.d2[i] << "), bound " << bound
                                     << ", round-off of the loss "
                                     << o.noise[i]);
                    if (ok || o.d1_small.empty()) {
                        CHECK(ok);
                        continue;
                    }
                    /* A loss only C^1 in the parameter (audit()). */
                    double distance = 0.0, distance_small = 0.0;
                    const bool converged = converges(
                        o.gradient[i], o.d1[i], o.d2[i], o.d1_small[i],
                        o.d2_small[i], distance, distance_small);
                    INFO("distance from the central difference: "
                         << distance << " at h, " << distance_small
                         << " at h/100");
                    CHECK(converged);
                }
            }
    }
    INFO("analytical derivatives compared: " << compared);
    CHECK(compared > 0);
}

/* The directory of the files of the nested-fit tutorial
 * (docs/source/nfp/files). */
fs::path tutorial_files()
{
    return fs::absolute(TADAH_SOLVERS_TUTORIAL_DIR);
}

/* The gradient example of the tutorial (examples/gradient_observable): its
 * model (ta.arch: D2_Blip5 and a DESCRIPTOR block, Cut_Poly7 for both),
 * data and settings, its search space (RCUT2B, the density's RADIUS and
 * ETA) and its loss terms but PC_OBSERVABLE, which needs LAMMPS, under
 * GRAD_STRATEGY ANALYTICAL at the values of ta.arch, with and without the
 * core `core` (CORE lines; "" for none). The step of the central
 * differences is 1e-4 (of the value, at least 1e-4), which makes the bound
 * of derivative_matches 1.4e-4 to 3.4e-4 of each derivative; at the step
 * 1e-3 of the other cases it is 3e-3 to 2.4e-2 (the h^2 term: the density's
 * ETA, 0.14, takes a step of 7e-3 of itself there). */
Outcome tutorial_example(const std::string& core)
{
    Host::reset_globals_for_test();
    Host::reset_best_state_for_fresh_run();
    const fs::path files = tutorial_files();
    const fs::path data = files / "data";
    std::ifstream arch_file(files / "examples" / "gradient_observable" /
                            "ta.arch");
    REQUIRE(arch_file);
    std::stringstream arch;
    arch << arch_file.rdbuf();
    ScratchDir sd;
    std::ofstream("config.val")
        << "DBFILE " << (data / "ta_md_val.tadahdb").string() << "\n";
    std::istringstream in(
        arch.str() + core + "ATOM Ta\nVERBOSE 0\n" +
        "DBFILE " + (data / "ta_md_train.tadahdb").string() + "\n" +
        "DBFILE " + (data / "ta_strain_max20.tadahdb").string() + "\n" +
        "FORCE true\nSTRESS false\nESIGMA 2\nFSIGMA 0.1\nLAMBDA 1e-6\n"
        "OALGO 4\nHPOTARGET config.hpo\nVALIDATION config.val\n");
    Context ctx = tadah::core::CoreUserConfigParser().parse(in);
    std::ofstream("config.hpo")
        << "OPTIMIZER\nLIB DLIB\nALGO BFGS\nMAXEVAL 1\n"
           "GRAD_STRATEGY ANALYTICAL\nENDOPTIMIZER\nLOSS L2\n"
           "FAILSCORE 1e16\nPC_ERMSE 0 0.25\nPC_FRMSE 0 100\n"
           "OPTIM RCUT2B (1) 6.0 7.5\n"
           "OPTIM ta.density.cutoff.radius (1) 4.0 7.0\n"
           "OPTIM ta.density.eta (1) 0.05 1.0\n";
    REQUIRE(tadah::models::below_c3_refusal(ctx).empty());
    Outcome out = measure(ctx, [](const std::string&) { return 1e-4; });
    Host::reset_globals_for_test();
    Host::reset_best_state_for_fresh_run();
    return out;
}

/* The audit of tutorial_example(`core`): no parameter on needs_fd, each
 * derivative the central difference of the loss (derivative_matches); the
 * fit fits the data less the core when there is one. */
void audit_tutorial_example(const std::string& core)
{
    tadah::core::PeriodicTable::initialize();
    const Outcome o = tutorial_example(core);
    CHECK(o.baseline.empty() == core.empty());
    CHECK(o.needs_fd.empty());
    CHECK(o.without_derivative.empty());
    REQUIRE(o.labels.size() == 3);
    for (std::size_t i = 0; i < o.labels.size(); ++i) {
        double bound = 0.0, r = 0.0;
        const bool ok = derivative_matches(o.gradient[i], o.d1[i], o.d2[i],
                                           o.loss_scale[i], o.steps[i], bound,
                                           r, o.noise[i]);
        INFO(o.labels[i] << ": analytical " << o.gradient[i]
                         << ", central difference " << r << " (h: "
                         << o.d1[i] << ", h/2: " << o.d2[i] << "), bound "
                         << bound);
        CHECK(ok);
    }
}

}  // namespace

/* Pins: derivative_matches and converges on losses of known derivative,
 * with the steps and sizes of the audit: an analytical value 0.1 % off
 * fails. derivative_matches: the WATOM case of D2_BP beside DM_EAD
 * (derivative -1.185e-4, loss 3.9e-2, value 1.3, steps 5e-3 and 1e-3) and
 * a derivative of 1 at the step 1e-3; a smooth loss, f(x) = f0 + g x +
 * x^2/2 + 1e-4 x^3/6. A round-off of the loss whose term 1.9 t sigma / h
 * lies below that bound leaves it as it is; one above it (the WATOM case
 * of D2_Blip5 beside DM_mSQRT: derivative 2.1e-6, loss 4, step 1.3e-3,
 * the losses off by +-2e-11, which moves R by 1.5e-8, beyond the bound
 * of 7.1e-9 without it) passes with it, and an analytical value off by
 * more than that term fails. loss_noise: the round-off of a straight line
 * with known residuals. converges: CGRID2B(1) of D2_Blip beside DM_EAD
 * (derivative -0.03964, step 1e-3, an O(h) error of 1e-2 of it). */
TEST_CASE("analytical gradient audit: the bounds of the comparison",
          "[solvers][analytical_gradient][audit]")
{
    /* The central differences of f at 0 with the steps h and h/2. */
    auto differences = [](double f0, double g, double h, double& d1,
                          double& d2) {
        auto f = [&](double x) {
            return f0 + g * x + 0.5 * x * x + 1e-4 * x * x * x / 6.0;
        };
        d1 = (f(h) - f(-h)) / (2.0 * h);
        d2 = (f(0.5 * h) - f(-0.5 * h)) / h;
    };
    struct Case {
        double f0, g, h;
    };
    for (const Case& c : {Case{3.9e-2, -1.185e-4, 6.5e-3},
                          Case{3.9e-2, -1.185e-4, 1.3e-3},
                          Case{1.0, 1.0, 1e-3}}) {
        double d1 = 0.0, d2 = 0.0, bound = 0.0, r = 0.0;
        differences(c.f0, c.g, c.h, d1, d2);
        INFO("derivative " << c.g << ", step " << c.h);
        CHECK(derivative_matches(c.g, d1, d2, c.f0, c.h, bound, r));
        INFO("bound " << bound);
        CHECK_FALSE(derivative_matches(c.g * 1.001, d1, d2, c.f0, c.h,
                                       bound, r));
        CHECK_FALSE(derivative_matches(c.g * 0.999, d1, d2, c.f0, c.h,
                                       bound, r));
        /* A round-off whose term is below the bound: the same bound. */
        double with_noise = 0.0;
        const double sigma = 0.9 * bound * c.h / (1.9 * 10.52);
        CHECK(derivative_matches(c.g, d1, d2, c.f0, c.h, with_noise, r,
                                 sigma));
        CHECK(with_noise == bound);
    }

    {
        /* Losses off by the round-off: +2s at h, -2s at -h, +s at h/2, -s
         * at -h/2 shift D(h) and D(h/2) alike, by 2s/h, and R with them. */
        const double f0 = 4.0, g = 2.1e-6, h = 1.3e-3, s = 1e-11;
        auto f = [&](double x) {
            return f0 + g * x + 0.5 * x * x + 1e-4 * x * x * x / 6.0;
        };
        const double d1 = (f(h) + 2 * s - (f(-h) - 2 * s)) / (2.0 * h);
        const double d2 = (f(0.5 * h) + s - (f(-0.5 * h) - s)) / h;
        double bound = 0.0, r = 0.0;
        CHECK_FALSE(derivative_matches(g, d1, d2, f0, h, bound, r));
        INFO("bound without the round-off " << bound);
        CHECK(derivative_matches(g, d1, d2, f0, h, bound, r, s));
        INFO("bound with it " << bound);
        CHECK(bound == Approx(1.9 * 10.52 * s / h));
        const double term = bound;
        for (const double off : {1.2, -1.2})
            CHECK_FALSE(derivative_matches(g + off * term, d1, d2, f0, h,
                                           bound, r, s));
    }

    {
        /* 12 points of a line with residuals +-s, alternating: their sum of
         * squares is 12 s^2 less what the line takes of it. */
        const double s = 3e-12;
        std::vector<double> f;
        for (int j = 0; j < 12; ++j)
            f.push_back(4.0 + 1e-9 * j + (j % 2 ? s : -s));
        const double noise = loss_noise(f);
        CHECK(noise > 0.9 * s);
        CHECK(noise < 1.2 * s);
    }

    /* D(h) = a + c h, c h = 1e-2 a at h = 1e-3. */
    const double a = -0.03964, c = 1e-2 * a / 1e-3, h = 1e-3;
    auto d = [&](double s) { return a + c * s; };
    double distance = 0.0, distance_small = 0.0;
    CHECK(converges(a, d(h), d(0.5 * h), d(0.01 * h), d(0.005 * h),
                    distance, distance_small));
    for (const double off : {1.001, 0.999})
        CHECK_FALSE(converges(a * off, d(h), d(0.5 * h), d(0.01 * h),
                              d(0.005 * h), distance, distance_small));
}

/* Pins: the analytical gradient of the loss of a nested fit of the
 * tutorial (tutorial_example) under GRAD_STRATEGY ANALYTICAL at its first
 * evaluation, without and with a core whose switch spans the nearest
 * neighbours of the data (2.0-2.9 A): every parameter differentiated, each
 * derivative the central difference of the loss (RCUT2B(1) -0.8768, the
 * density's RADIUS 11.09 and ETA -62.52; with the core -253.4, -799.4 and
 * 6904; the bounds 1.4e-4 to 3.4e-4 of each). They pass before the change
 * too: no closed form was wrong. Run time: about 3 s each. */
TEST_CASE("analytical gradient audit: the gradient example of the tutorial",
          "[solvers][analytical_gradient][audit][tutorial]")
{
    audit_tutorial_example("");
}

TEST_CASE("analytical gradient audit: the gradient example of the tutorial "
          "with a core",
          "[solvers][analytical_gradient][audit][tutorial][core]")
{
    audit_tutorial_example("CORE ZBL Ta Ta 2.0 2.9\n");
}

/* Pins: the analytical gradient of the loss (audit_beside_every_two_body):
 * every parameter on needs_fd under STRESS true; under STRESS false, each
 * parameter not on needs_fd differentiated as the central difference of
 * the loss, and needs_fd the parameters the ANALYTICAL startup check
 * refuses; for each two-body descriptor that reads WATOM, D2_mJoin and
 * none beside the many-body model of the test case.
 * Before the fix: every test case fails but the first and DM_mRLR. The
 * WATOM derivative of a two-body descriptor beside DM_REAM (each form), a
 * DESCRIPTOR block, DM_mJoin (lines or blocks) and DM_PS_SQ was not on
 * needs_fd and lacked the part of the many-body descriptor (D2_Knot5 and
 * DM_REAM NONNEG, FORCE false, PC_ERMSE: -1.7e-3 against a central
 * difference of -354; on the structures whose pairs lie inside the
 * many-body cutoff only, 0), and so did that of D2_mJoin beside DM_Blip,
 * DM_EAD and DM_mSQRT (FORCE false, PC_ERMSE alone), and beside DM_mBlip
 * and DM_mBlipEnv on the structures inside the two-body cutoff only, the
 * part of D2_mJoin missing. Beside DM_mRLR that part changes the loss by
 * less than the bound (it scales entries the fit absorbs but for its
 * ridge); the walker's rows show it (MLIP test_dphi_dtheta_rows_fd.cpp).
 * The first test case passes as well (a pin).
 * With each C^3 cutoff for each block, before WATOM of D2_BP took the step
 * 5e-3 and a derivative whose loss is only C^1 was held by converges():
 * DM_EAD, DM_PS_SQ and DM_mJoin blocks fail. CGRID2B(1) of D2_Blip with FORCE true beside DM_EAD
 * (Cut_Poly7 two-body, Cut_PT many-body): analytical -0.03964058, central
 * difference -0.03925798 at the step 1e-3, -0.03960182 at 1e-4,
 * -0.03963916 at 1e-5 (an O(h) error: the loss is C^1 there); the centre
 * of the Blip density of block tb with FORCE true likewise (-0.5580975
 * against -0.5579579 at 1e-3); WATOM(1) of D2_BP beside DM_EAD (Cut_PT
 * two-body, FORCE false): analytical -1.1852379e-4, central difference
 * -1.1869726e-4 at 1e-3, -1.18536e-4 at 5e-3 (round-off). No closed form
 * was wrong. Run time: about 5 min for the fourteen test cases, 100 s of
 * them for DM_mJoin of two DESCRIPTOR blocks (eight sets of cutoffs). */
TEST_CASE("analytical gradient audit: no many-body descriptor beside each "
          "two-body descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("none");
}

TEST_CASE("analytical gradient audit: DM_Blip beside each two-body "
          "descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_Blip");
}

TEST_CASE("analytical gradient audit: DM_EAD beside each two-body "
          "descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_EAD");
}

TEST_CASE("analytical gradient audit: DM_mBlip beside each two-body "
          "descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_mBlip");
}

TEST_CASE("analytical gradient audit: DM_mBlipEnv beside each two-body "
          "descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_mBlipEnv");
}

TEST_CASE("analytical gradient audit: DM_mRLR beside each two-body "
          "descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_mRLR");
}

TEST_CASE("analytical gradient audit: DM_mSQRT beside each two-body "
          "descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_mSQRT");
}

TEST_CASE("analytical gradient audit: DM_REAM RHOFORM SIGNED beside each "
          "two-body descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_REAM SIGNED");
}

TEST_CASE("analytical gradient audit: DM_REAM RHOFORM NONNEG beside each "
          "two-body descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_REAM NONNEG");
}

TEST_CASE("analytical gradient audit: DM_REAM RHOFORM MONOTONE beside each "
          "two-body descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_REAM MONOTONE");
}

TEST_CASE("analytical gradient audit: DM_PS_SQ beside each two-body "
          "descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_PS_SQ");
}

TEST_CASE("analytical gradient audit: a DESCRIPTOR block beside each "
          "two-body descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DESCRIPTOR");
}

TEST_CASE("analytical gradient audit: DM_mJoin of DM_mBlip and DM_REAM "
          "beside each two-body descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_mJoin lines");
}

TEST_CASE("analytical gradient audit: DM_mJoin of two DESCRIPTOR blocks "
          "beside each two-body descriptor",
          "[solvers][analytical_gradient][audit][watom]")
{
    audit_beside_every_two_body("DM_mJoin blocks");
}

/* Pins: the derivative of a loss of PC_ERMSE and PC_FRMSE in RCUTMB, FORCE
 * true, equals the central difference of the loss over refitted models
 * (derivative_matches) for DM_mBlip and DM_mBlipEnv, L 0 and L 0 to 1, with
 * the many-body cutoff Cut_PolyS and Cut_CosS of 4.46 A, D2_Blip5 with
 * Cut_Poly7 beside them. No pair of the data lies within 0.05 A of the
 * cutoff radius or of the start of its last 1 A, where the second
 * derivative of the cutoff function, or its slope, changes abruptly.
 * Before the fix: fails, the pairs on the flat part of the cutoff were
 * left out of the derivative of the force rows. */
TEST_CASE("analytical gradient audit: RCUTMB of DM_mBlip and DM_mBlipEnv "
          "with a cutoff that is flat below its last 1 A",
          "[solvers][analytical_gradient][audit][rcutmb]")
{
    tadah::core::PeriodicTable::initialize();
    Data data = pairs_inside_both();
    data.rcm = 4.46;
    for (const std::string dm :
         {"DM_mBlip", "DM_mBlip L1", "DM_mBlipEnv", "DM_mBlipEnv L1"})
        for (const std::string cutoff : {"Cut_PolyS", "Cut_CosS"}) {
            INFO(dm << ", " << cutoff);
            const Outcome o = audit("D2_Blip5", dm, data,
                                    Run{true, false, true},
                                    {"Cut_Poly7", cutoff, cutoff});
            const auto it =
                std::find(o.labels.begin(), o.labels.end(), "RCUTMB(1)");
            REQUIRE(it != o.labels.end());
            const std::size_t i =
                static_cast<std::size_t>(it - o.labels.begin());
            CHECK(o.needs_fd.count("RCUTMB(1)") == 0);
            CHECK(o.without_derivative.count("RCUTMB(1)") == 0);
            double bound = 0.0, r = 0.0;
            const bool ok =
                derivative_matches(o.gradient[i], o.d1[i], o.d2[i],
                                   o.loss_scale[i], o.steps[i], bound, r,
                                   o.noise[i]);
            INFO("analytical " << o.gradient[i] << ", central difference "
                               << r << " (h: " << o.d1[i] << ", h/2: "
                               << o.d2[i] << "), bound " << bound);
            CHECK(ok);
            /* The comparison resolves the derivative. */
            CHECK(bound < 0.02 * std::abs(r));
        }
}

/* Pins: RCUTMB of DM_mBlip and DM_mBlipEnv with Cut_Dummy, which jumps at
 * its radius, FORCE true, goes to finite differences under HYBRID
 * (needs_fd), and the startup check of ANALYTICAL lists it.
 * Before the fix: passes as well (a pin). */
TEST_CASE("analytical gradient audit: RCUTMB of DM_mBlip and DM_mBlipEnv "
          "with Cut_Dummy goes to finite differences",
          "[solvers][analytical_gradient][audit][rcutmb]")
{
    tadah::core::PeriodicTable::initialize();
    Data data = pairs_inside_both();
    data.rcm = 4.46;
    for (const std::string dm :
         {"DM_mBlip", "DM_mBlip L1", "DM_mBlipEnv", "DM_mBlipEnv L1"}) {
        INFO(dm);
        const Outcome o =
            audit("D2_Blip5", dm, data, Run{true, false, true},
                  {"Cut_Poly7", "Cut_Dummy", "Cut_Dummy"});
        CHECK(o.needs_fd.count("RCUTMB(1)") == 1);
        CHECK(o.without_derivative.count("RCUTMB(1)") == 1);
    }
}
