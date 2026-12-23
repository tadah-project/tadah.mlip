// SPDX-License-Identifier: LGPL-2.1-or-later
// The interface of two-body interactions between small molecules
// (tadah/tadah.lammps/molecular_pair.h) and the model of a DIMER potential
// through it (DimerModel), without LAMMPS: one pair of molecules at a time.
//
// The model computes the gradient of the trained function at each atom's
// descriptor once (models::M_Predict::egradient()) and contracts it with
// the descriptors' derivatives; the tests hold that gradient to the one
// fpredict() implies, and the forces of the model to the derivative of its
// energy (central differences), for the published Tadah!N2 potential
// (tests_data/pots/tadah.n2, M_BLR BF_Polynomial2) and variants of it: the
// bond left out of the descriptors, a linear model, two species with BIAS
// and NORM, and kernel models (Kern_RBF, Kern_Quadratic).

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/tadah.lammps/dimer_fused_model.h>
#include <tadah/tadah.lammps/dimer_model.h>
#include <tadah/tadah.lammps/lammps_tadah.h>
#include <tadah/tadah.lammps/molecular_pair.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace tadah::core;
using tadah::DimerFusedModel;
using tadah::DimerModel;
using tadah::LammpsTadah;

namespace {

const char *kN2 = "tests_data/pots/tadah.n2";

std::string num(double v) {
  std::ostringstream o;
  o << std::setprecision(17) << v;
  return o.str();
}

/* The key lines of the published N2 potential, with every line that starts
 * with a key of @p replace replaced by that entry. */
std::vector<std::string> n2_lines(const std::vector<std::string> &replace = {}) {
  std::ifstream in(kN2);
  REQUIRE(in.is_open());
  std::vector<std::string> lines;
  for (std::string line; std::getline(in, line);) {
    if (line.empty() || line[0] == '#') continue;
    const std::string key = line.substr(0, line.find_first_of(" \t"));
    bool kept = true;
    for (const std::string &r : replace)
      if (r.substr(0, r.find(' ')) == key) kept = false;
    if (kept) lines.push_back(line);
  }
  for (const std::string &r : replace) lines.push_back(r);
  return lines;
}

/* @p n values of a smooth deterministic sequence, as a key line. */
std::string values(const std::string &key, std::size_t n, double scale,
                   double phase) {
  std::string l = key;
  for (std::size_t i = 0; i < n; ++i)
    l += " " + num(scale * std::sin(phase + 0.77 * double(i)));
  return l;
}

/* A potential loaded and mapped as pair_coeff * * <file> @p elements does. */
std::unique_ptr<LammpsTadah> load(const std::vector<std::string> &lines,
                                  const std::vector<std::string> &elements = {"N"}) {
  PeriodicTable::initialize();
  std::unique_ptr<LammpsTadah> lt(
      new LammpsTadah(CoreUserConfigParser().parse(lines)));
  std::vector<std::string> args = {"*", "*", "potential"};
  args.insert(args.end(), elements.begin(), elements.end());
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  lt->initialize(static_cast<int>(argv.size()), argv.data());
  return lt;
}

struct Variant {
  std::string name;
  std::vector<std::string> lines;
  std::vector<std::string> elements;
  std::array<int, 4> types;
};

/* The published potential and its variants (see the file comment). The
 * published descriptor has 12 entries: 4 two-body, 8 many-body. */
std::vector<Variant> variants() {
  std::vector<Variant> v;
  v.push_back({"published Tadah!N2", n2_lines(), {"N"}, {1, 1, 1, 1}});
  v.push_back({"DIMER bond false",
               n2_lines({"DIMER true 1.1014 false"}), {"N"}, {1, 1, 1, 1}});
  v.push_back({"M_BLR BF_Linear",
               n2_lines({"MODEL M_BLR BF_Linear", values("WEIGHTS", 12, 3.0, 0.4)}),
               {"N"}, {1, 1, 1, 1}});
  {
    // Two species, BIAS true (2 intercept columns) and NORM true: D = 14.
    std::string mean = "NMEAN 0 0", sdev = "NSTDEV 1 1";
    for (int i = 0; i < 12; ++i) {
      mean += " " + num(0.05 * std::cos(0.3 * i));
      sdev += " " + num(0.5 + 0.1 * i);
    }
    v.push_back({"ATOM N O, BIAS true, NORM true",
                 n2_lines({"ATOM N O", "BIAS true", "NORM true", mean, sdev,
                           values("WEIGHTS", 14 * 15 / 2, 2.0, 0.1)}),
                 {"N", "O"}, {1, 2, 2, 1}});
  }
  v.push_back({"M_KRR Kern_RBF",
               n2_lines({"MODEL M_KRR Kern_RBF 1", "MPARAMS 4.0", "SBASIS 5",
                         values("BASIS", 60, 0.6, 0.2),
                         values("WEIGHTS", 5, 5.0, 1.3)}),
               {"N"}, {1, 1, 1, 1}});
  v.push_back({"M_KRR Kern_Quadratic",
               n2_lines({"MODEL M_KRR Kern_Quadratic 1", "SBASIS 4",
                         values("BASIS", 48, 0.6, 0.9),
                         values("WEIGHTS", 4, 5.0, 0.5)}),
               {"N"}, {1, 1, 1, 1}});
  return v;
}

/* Two molecules of bond length about @p bond: A at the origin, B with its
 * centre at distance @p R in a random direction, random orientations, each
 * bond stretched by up to 0.05 A. */
std::array<double, 12> random_pair(std::mt19937 &rng, double R, double bond) {
  std::normal_distribution<double> g(0.0, 1.0);
  std::uniform_real_distribution<double> u(-0.05, 0.05);
  auto unit = [&]() {
    std::array<double, 3> v;
    double n = 0.0;
    do {
      for (double &c : v) c = g(rng);
      n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    } while (n < 1e-3);
    for (double &c : v) c /= n;
    return v;
  };
  const auto d = unit();
  std::array<double, 12> x{};
  for (int m = 0; m < 2; ++m) {
    const auto o = unit();
    const double b = bond + u(rng);
    for (int k = 0; k < 3; ++k) {
      const double c = m == 0 ? 0.0 : R * d[k];
      x[6 * m + k] = c - 0.5 * b * o[k];
      x[6 * m + 3 + k] = c + 0.5 * b * o[k];
    }
  }
  return x;
}

double total(const double *e) { return e[0] + e[1] + e[2] + e[3]; }

}  // namespace

// Pins: for every model of the variants (BF_Polynomial2, BF_Linear,
// Kern_RBF, Kern_Quadratic, and BF_Polynomial2 with NORM), egradient() --
// the function's own gradient -- equals the gradient that fpredict()
// implies (M_Predict::egradient(), the default) on the descriptors of 20
// random pairs of molecules, to 1e-12 of the largest component, and the
// energy's central difference along each component, to 1e-6 of it.
// Before the fix: no egradient(); the pair style called fpredict() for each
// pair of atoms and each side.
TEST_CASE("egradient() of a model is the gradient fpredict() implies",
          "[molecular_pair][egradient]") {
  std::mt19937 rng(11);
  for (const Variant &var : variants()) {
    DYNAMIC_SECTION(var.name) {
      auto lt = load(var.lines, var.elements);
      const std::size_t D = lt->S.descriptor_size();
      aed_type a(D), g(D), g0(D), ap(D), am(D);
      std::uniform_real_distribution<double> u(-0.8, 0.8);
      for (int t = 0; t < 20; ++t) {
        for (std::size_t c = 0; c < D; ++c) a[c] = u(rng);
        lt->model->egradient(a, g);
        lt->model->tadah::models::M_Predict::egradient(a, g0);
        double scale = 0.0, diff = 0.0, fd_diff = 0.0;
        for (std::size_t c = 0; c < D; ++c) {
          scale = std::max(scale, std::fabs(g0[c]));
          diff = std::max(diff, std::fabs(g[c] - g0[c]));
          const double h = 1e-5;
          ap = a;
          am = a;
          ap[c] += h;
          am[c] -= h;
          const double fd =
              (lt->model->epredict(ap) - lt->model->epredict(am)) / (2 * h);
          fd_diff = std::max(fd_diff, std::fabs(fd - g[c]));
        }
        INFO("largest |gradient| " << scale << ", egradient - fpredict's "
             << diff << ", egradient - central differences " << fd_diff);
        REQUIRE(scale > 1e-3);
        CHECK(diff <= 1e-12 * scale);
        CHECK(fd_diff <= 1e-6 * scale);
      }
    }
  }
}

// Pins: the pair style selects DimerFusedModel for the published Tadah!N2
// (D2_Blip, DM_Blip L 1, Cut_Cos, M_BLR BF_Polynomial2), DimerModel for a
// DIMER potential of another form, each saying why (NORM true; a kernel
// model; DM_Blip with L 2; the two-body cutoff Cut_Tanh; the two-body
// descriptor D2_BP), and no model for a potential of atoms; the model's
// molecule is two atoms at the DIMER bond length (1.1014 A) within 0.1 A,
// its centre cutoff RCUTMAX minus the bond length (12 - 1.1014 A), and the
// neighbour cutoff it needs that plus the largest molecule (12.1 A); a bond
// 0.11 A off is refused.
// Before the fix: DimerModel for every DIMER potential.
TEST_CASE("make_molecular_pair_model selects the DIMER model",
          "[molecular_pair]") {
  auto lt = load(n2_lines());
  auto m = tadah::make_molecular_pair_model(*lt);
  REQUIRE(m != nullptr);
  CHECK(dynamic_cast<DimerFusedModel *>(m.get()) != nullptr);
  CHECK(m->description() ==
        "fused exact kernel (D2_Blip, DM_Blip L 1, Cut_Cos, M_BLR "
        "BF_Polynomial2)");
  CHECK(m->kind().nsites() == 2);
  CHECK(m->kind().max_extent() == Approx(1.2014).epsilon(1e-15));
  CHECK(m->rcut_centre() == Approx(12.0 - 1.1014).epsilon(1e-15));
  CHECK(m->rcut_site() == Approx(12.1).epsilon(1e-14));
  CHECK(m->site_pairs().size() == 6);
  const double ok[6] = {0, 0, 0, 1.1014 + 0.099, 0, 0};
  const double bad[6] = {0, 0, 0, 1.1014 + 0.11, 0, 0};
  CHECK(m->kind().check(ok).empty());
  CHECK(m->kind().check(bad).find("the bond is 1.2114 A long") !=
        std::string::npos);

  const std::vector<std::pair<std::vector<std::string>, std::string>> other = {
      {n2_lines({"NORM true", "NMEAN 0 0 0 0 0 0 0 0 0 0 0 0",
                 "NSTDEV 1 1 1 1 1 1 1 1 1 1 1 1"}),
       "NORM is true"},
      {variants()[4].lines,
       "the model is M_KRR Kern_RBF, not M_BLR BF_Linear or BF_Polynomial2"},
      {n2_lines({"TYPEMB DM_Blip 2 4 4 * *",
                 values("WEIGHTS", 16 * 17 / 2, 1.0, 0.3)}),
       "the many-body descriptor DM_Blip has L up to 2, not at most 1"},
      {n2_lines({"RCTYPE2B Cut_Tanh"}),
       "the two-body cutoff is Cut_Tanh, not Cut_Cos"},
      {n2_lines({"TYPE2B D2_BP 4 4 * *"}),
       "the two-body descriptor is D2_BP, not D2_Blip"},
  };
  for (const auto &o : other) {
    DYNAMIC_SECTION(o.second) {
      auto lto = load(o.first);
      auto mo = tadah::make_molecular_pair_model(*lto);
      REQUIRE(mo != nullptr);
      CHECK(dynamic_cast<DimerModel *>(mo.get()) != nullptr);
      CHECK(tadah::DimerFusedModel::not_covered(*lto) == o.second);
      CHECK(mo->description() ==
            "general kernel (the descriptors and the gradient of the model; "
            "the fused exact kernel does not take this potential: " +
                o.second + ")");
      CHECK_THROWS_AS(tadah::DimerFusedModel(*lto), std::logic_error);
    }
  }

  auto lt2 = load(n2_lines({"DIMER false 0 false"}));
  CHECK(tadah::make_molecular_pair_model(*lt2) == nullptr);
}

// Pins: the forces of DimerModel are the derivative of its energy: on 30
// random pairs of molecules per variant (centres 2.8 to 10.5 A apart, bonds
// within 0.05 A of 1.1014 A), the force on each atom, summed over the pairs
// of site_pairs(), equals minus the central difference (h = 1e-6 A) of the
// sum of the four atom energies, to 1e-6 of the largest force (plus
// 1e-8 eV/A); the forces sum to zero.
// Before the fix: the forces were computed by fpredict() per pair of atoms
// (no model of this form).
TEST_CASE("DimerModel: the forces are minus the gradient of the energy",
          "[molecular_pair][dimer]") {
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> uR(2.8, 10.5);
  for (const Variant &var : variants()) {
    DYNAMIC_SECTION(var.name) {
      auto lt = load(var.lines, var.elements);
      DimerModel m(*lt);
      const auto &pairs = m.site_pairs();
      for (int t = 0; t < 30; ++t) {
        auto x = random_pair(rng, uR(rng), 1.1014);
        double e[4], fp[18];
        REQUIRE(m.compute(x.data(), var.types.data(), e, fp));
        double f[12] = {};
        for (std::size_t p = 0; p < pairs.size(); ++p)
          for (int k = 0; k < 3; ++k) {
            f[3 * pairs[p].first + k] += fp[3 * p + k];
            f[3 * pairs[p].second + k] -= fp[3 * p + k];
          }
        double scale = 0.0, diff = 0.0, net[3] = {0, 0, 0};
        for (int c = 0; c < 12; ++c) {
          const double h = 1e-6;
          auto xp = x, xm = x;
          xp[c] += h;
          xm[c] -= h;
          double ep[4], em[4], fdum[18];
          REQUIRE(m.compute(xp.data(), var.types.data(), ep, fdum));
          REQUIRE(m.compute(xm.data(), var.types.data(), em, fdum));
          const double fd = -(total(ep) - total(em)) / (2 * h);
          scale = std::max(scale, std::fabs(f[c]));
          diff = std::max(diff, std::fabs(fd - f[c]));
          net[c % 3] += f[c];
        }
        INFO("pair " << t << ": largest |F| " << scale << " eV/A, |F + dE/dx| "
             << diff << ", net force " << net[0] << " " << net[1] << " "
             << net[2]);
        CHECK(diff <= 1e-6 * scale + 1e-8);
        for (double n : net) CHECK(std::fabs(n) <= 1e-12 * scale + 1e-14);
      }
    }
  }
}

// Pins: DimerModel gives a pair of molecules the same energy whatever the
// order of its atoms: swapping the atoms of A, of B, or the molecules A and
// B permutes the four atom energies accordingly (to 1e-12 eV; the atom
// energies are 1e-4 to 1e-1 eV, sums of terms up to 1e2 eV that cancel),
// for the homonuclear published potential; a pair whose centres are 10.9 A
// apart (beyond the centre cutoff, 10.8986 A) is still evaluated by
// compute() (the cutoff is the pair style's), and two atoms at one position
// make compute() return false.
TEST_CASE("DimerModel: atom order, and two atoms at one position",
          "[molecular_pair][dimer]") {
  auto lt = load(n2_lines());
  DimerModel m(*lt);
  std::mt19937 rng(17);
  const int types[4] = {1, 1, 1, 1};
  for (int t = 0; t < 10; ++t) {
    const auto x = random_pair(rng, 3.0 + 0.7 * t, 1.1014);
    double e[4], fp[18];
    REQUIRE(m.compute(x.data(), types, e, fp));
    for (const std::array<int, 4> perm :
         {std::array<int, 4>{1, 0, 2, 3}, std::array<int, 4>{0, 1, 3, 2},
          std::array<int, 4>{2, 3, 0, 1}, std::array<int, 4>{3, 2, 1, 0}}) {
      std::array<double, 12> y{};
      for (int s = 0; s < 4; ++s)
        for (int k = 0; k < 3; ++k) y[3 * s + k] = x[3 * perm[s] + k];
      double ey[4];
      REQUIRE(m.compute(y.data(), types, ey, fp));
      for (int s = 0; s < 4; ++s) {
        INFO("atom " << s << ": " << num(ey[s]) << " eV, before the swap "
             << num(e[perm[s]]) << " eV");
        CHECK(std::fabs(ey[s] - e[perm[s]]) <= 1e-12);
      }
    }
  }
  std::array<double, 12> x = random_pair(rng, 10.9, 1.1014);
  double e[4], fp[18];
  CHECK(m.compute(x.data(), types, e, fp));
  for (int k = 0; k < 3; ++k) x[6 + k] = x[3 + k];
  CHECK_FALSE(m.compute(x.data(), types, e, fp));
}

namespace {

/* The DIMER potentials of the form of DimerFusedModel: the published
 * Tadah!N2 and variants of it (the bond left out of the descriptors, a
 * linear model, two species with BIAS, DM_Blip with L 0, a many-body cutoff
 * of 9 A beside the two-body one of 12 A, no many-body descriptor). */
std::vector<Variant> fused_variants() {
  std::vector<Variant> v;
  v.push_back({"published Tadah!N2", n2_lines(), {"N"}, {1, 1, 1, 1}});
  v.push_back({"DIMER bond false",
               n2_lines({"DIMER true 1.1014 false"}), {"N"}, {1, 1, 1, 1}});
  v.push_back({"M_BLR BF_Linear",
               n2_lines({"MODEL M_BLR BF_Linear", values("WEIGHTS", 12, 3.0, 0.4)}),
               {"N"}, {1, 1, 1, 1}});
  v.push_back({"ATOM N O, BIAS true",
               n2_lines({"ATOM N O", "BIAS true",
                         values("WEIGHTS", 14 * 15 / 2, 2.0, 0.1)}),
               {"N", "O"}, {1, 2, 2, 1}});
  v.push_back({"ATOM N O, BIAS true, BF_Linear",
               n2_lines({"ATOM N O", "BIAS true", "MODEL M_BLR BF_Linear",
                         values("WEIGHTS", 14, 2.0, 0.6)}),
               {"O", "N"}, {2, 1, 1, 1}});
  v.push_back({"DM_Blip L 0",
               n2_lines({"TYPEMB DM_Blip 0 4 4 * *",
                         values("WEIGHTS", 8 * 9 / 2, 2.0, 0.2)}),
               {"N"}, {1, 1, 1, 1}});
  v.push_back({"RCUTMB 9.0", n2_lines({"RCUTMB 9.0"}), {"N"}, {1, 1, 1, 1}});
  v.push_back({"INITMB false",
               n2_lines({"INITMB false", values("WEIGHTS", 10, 2.0, 0.7)}),
               {"N"}, {1, 1, 1, 1}});
  return v;
}

/* Per site of a pair of molecules, the virial (xx yy zz xy xz yz) the pair
 * style tallies from the forces of site_pairs(): half of each pair's to
 * each of its two sites. */
std::array<double, 24> site_virials(const std::array<double, 12> &x,
                                    const std::vector<std::pair<int, int>> &pairs,
                                    const double *fp) {
  std::array<double, 24> v{};
  for (std::size_t p = 0; p < pairs.size(); ++p) {
    const int a = pairs[p].first, b = pairs[p].second;
    double d[3];
    for (int k = 0; k < 3; ++k) d[k] = x[3 * a + k] - x[3 * b + k];
    const double *F = fp + 3 * p;
    const double w[6] = {d[0] * F[0], d[1] * F[1], d[2] * F[2],
                         d[0] * F[1], d[0] * F[2], d[1] * F[2]};
    for (int k = 0; k < 6; ++k) {
      v[6 * a + k] += 0.5 * w[k];
      v[6 * b + k] += 0.5 * w[k];
    }
  }
  return v;
}

}  // namespace

// Pins: for the published Tadah!N2 and every variant of its form (see
// fused_variants()), make_molecular_pair_model selects DimerFusedModel,
// and on 2000 random pairs of molecules (centres 1.5 to 12.5 A apart,
// bonds within 0.1 A of 1.1014 A; the many-body cutoff, a site distance
// of 12 A, crossed) it gives the atom energies, the forces of site_pairs()
// and the per-atom virials of DimerModel: the energies to 1e-11 eV
// (sums of terms up to 1e2 eV that cancel), the forces to 1e-11 eV/A
// plus 1e-13 of the largest, the virials to 1e-10 eV. Measured, over the
// variants: 5.1e-13 eV (of atom energies up to 2e2 eV), 2.3e-13 eV/A (of
// forces up to 2e2 eV/A), 2.0e-13 eV.
// Before the fix: no fused kernel.
TEST_CASE("DimerFusedModel gives the results of DimerModel",
          "[molecular_pair][dimer][fused]") {
  std::mt19937 rng(23);
  std::uniform_real_distribution<double> uR(1.5, 12.5), ub(-0.1, 0.1);
  for (const Variant &var : fused_variants()) {
    DYNAMIC_SECTION(var.name) {
      auto lt = load(var.lines, var.elements);
      auto sel = tadah::make_molecular_pair_model(*lt);
      INFO("not covered: " << DimerFusedModel::not_covered(*lt));
      REQUIRE(dynamic_cast<DimerFusedModel *>(sel.get()) != nullptr);
      DimerFusedModel fused(*lt);
      DimerModel general(*lt);
      REQUIRE(fused.site_pairs() == general.site_pairs());
      CHECK(fused.rcut_centre() == general.rcut_centre());
      CHECK(fused.kind().max_extent() == general.kind().max_extent());
      const auto &pairs = general.site_pairs();
      double de = 0.0, df = 0.0, dv = 0.0, escale = 0.0, fscale = 0.0;
      for (int t = 0; t < 2000; ++t) {
        auto x = random_pair(rng, uR(rng), 1.1014);
        for (int m = 0; m < 2; ++m) {   // bonds within 0.1 A of 1.1014 A
          double *a = &x[6 * m], *b = &x[6 * m + 3], h[3], n = 0.0;
          for (int k = 0; k < 3; ++k) {
            h[k] = 0.5 * (b[k] - a[k]);
            n += h[k] * h[k];
          }
          const double s = 0.5 * (1.1014 + ub(rng)) / std::sqrt(n);
          for (int k = 0; k < 3; ++k) {
            const double c = 0.5 * (a[k] + b[k]);
            a[k] = c - s * h[k];
            b[k] = c + s * h[k];
          }
        }
        double e1[4], e2[4], f1[18], f2[18];
        REQUIRE(general.compute(x.data(), var.types.data(), e1, f1));
        REQUIRE(fused.compute(x.data(), var.types.data(), e2, f2));
        for (int s = 0; s < 4; ++s) {
          de = std::max(de, std::fabs(e1[s] - e2[s]));
          escale = std::max(escale, std::fabs(e1[s]));
        }
        for (int c = 0; c < 18; ++c) {
          df = std::max(df, std::fabs(f1[c] - f2[c]));
          fscale = std::max(fscale, std::fabs(f1[c]));
        }
        const auto v1 = site_virials(x, pairs, f1);
        const auto v2 = site_virials(x, pairs, f2);
        for (int c = 0; c < 24; ++c) dv = std::max(dv, std::fabs(v1[c] - v2[c]));
      }
      INFO("largest |e| " << escale << " eV, |de| " << de << " eV; largest "
           << "|F| " << fscale << " eV/A, |dF| " << df << " eV/A; |d virial| "
           << dv << " eV");
      REQUIRE(escale > 1e-3);
      REQUIRE(fscale > 1e-2);
      CHECK(de <= 1e-11);
      CHECK(df <= 1e-11 + 1e-13 * fscale);
      CHECK(dv <= 1e-10);
      // Two atoms at one position.
      auto x = random_pair(rng, 4.0, 1.1014);
      for (int k = 0; k < 3; ++k) x[6 + k] = x[3 + k];
      double e[4], f[18];
      CHECK_FALSE(fused.compute(x.data(), var.types.data(), e, f));
    }
  }
}
