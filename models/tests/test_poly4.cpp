// SPDX-License-Identifier: LGPL-2.1-or-later
// test_poly4.cpp
//
// The Poly4 radial basis (orthonormal Jacobi polynomials P_k^(0,8) times
// (1 - r/r_c)^4, with a C^3 inner switch) and the D2_Poly4 descriptor:
// reference values, the order-4 zero at r_c, C^3 at r_0 and r_in,
// orthonormality by Gauss-Legendre quadrature, analytic derivatives against
// differences, exact reproduction of a polynomial of degree M - 1 times the
// envelope, and a regression fit against a reference.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/key_notice.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/dm/embed_kernel.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/descriptors/dm/radial_policies.h>
#include <tadah/core/core_types.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/registry.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/d2/d2_poly4.h>
#include <tadah/models/descriptors/descriptor_text.h>
#include <tadah/models/descriptors/inner_switch.h>
#include <tadah/models/descriptors/poly4_basis.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

using tadah::core::aed_type;
using tadah::core::Context;
using tadah::core::fd_type;
using tadah::models::D2_Poly4;
using tadah::models::InnerSwitch;
using tadah::models::Poly4Basis;

// All M values (or derivatives of order @p order) of @p b at @p r.
std::vector<double> values(const Poly4Basis &b, double r, int order = 0,
                           bool switched = true) {
  std::vector<double> out(b.size(), 0.0);
  auto f = [&](std::size_t k, double v, double d, double dd) {
    out[k] = order == 0 ? v : order == 1 ? d : dd;
  };
  if (switched)
    b.visit<2>(r, f);
  else
    b.visit_unswitched<2>(r, f);
  return out;
}

// Gauss-Legendre nodes and weights on [a, b], n points.
void gauss_legendre(int n, double a, double b, std::vector<double> &x,
                    std::vector<double> &w) {
  x.assign(n, 0.0);
  w.assign(n, 0.0);
  const double pi = 3.14159265358979323846;
  for (int i = 0; i < n; ++i) {
    double z = std::cos(pi * (i + 0.75) / (n + 0.5)), dp = 0;
    for (int it = 0; it < 100; ++it) {
      double p0 = 1, p1 = z;
      for (int k = 2; k <= n; ++k) {
        const double p2 = ((2 * k - 1) * z * p1 - (k - 1) * p0) / k;
        p0 = p1;
        p1 = p2;
      }
      dp = n * (z * p1 - p0) / (z * z - 1);
      const double dz = p1 / dp;
      z -= dz;
      if (std::abs(dz) < 1e-16) break;
    }
    x[i] = 0.5 * (a + b) + 0.5 * (b - a) * z;
    w[i] = (b - a) / ((1 - z * z) * dp * dp);
  }
}

Context poly4_context(int m, double rcut, double rin,
                      const std::string &cutoff = "Cut_Dummy") {
  tadah::core::PeriodicTable::initialize();
  Context c;
  c.add("VERBOSE", 0);
  c.add("ATOM", "Ta");
  c.add("WATOM", 1);
  c.add("INIT2B", "true");
  c.add("RCTYPE2B", cutoff);
  c.add("RCUT2B", rcut);
  c.add("RIN2B", rin);
  c.add("TYPE2B", "D2_Poly4");
  c.add("TYPE2B", m);
  c.add("TYPE2B", "Ta");
  c.add("TYPE2B", "Ta");
  return c;
}

std::vector<double> aed_of(const D2_Poly4 &d, double r) {
  aed_type aed(d.size());
  aed.set_zero();
  d.calc_aed(73, 73, r, r * r, aed);
  return std::vector<double>(aed.begin(), aed.end());
}

Context parse(const std::string &text) {
  tadah::core::PeriodicTable::initialize();
  std::istringstream in("VERBOSE 0\nATOM Ta\nMODEL M_BLR BF_Linear\n" +
                        text);
  return tadah::core::CoreUserConfigParser().parse(in);
}

// A DM_Embed block of Ta Ta pairs whose density is BASIS Poly4; @p density
// replaces the lines of its density, @p cutoff its CUTOFF TYPE.
std::string poly4_block(const std::string &density =
                            "BASIS Poly4\nFORM SIGNED\nINNER 2.1\n"
                            "AMPLITUDES 0.5 -0.2 0.1 0.05\n",
                        const std::string &cutoff = "NONE",
                        const std::string &embedding = "Gaussian") {
  return "INIT2B false\nINITMB true\nDESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\n"
         "DENSITY\n" + density + "CUTOFF\nTYPE " + cutoff +
         "\nRADIUS 5.5\nENDCUTOFF\nENDDENSITY\nEMBEDDING\nBASIS " +
         embedding + "\nCENTRES 0 0.5 1\nETA 2 2 2\nREFERENCE ZERO\n"
         "ENDEMBEDDING\nENDDESCRIPTOR\n";
}

}  // namespace

TEST_CASE("InnerSwitch: 0 below r0, 1 above rin, C^3 septic between",
          "[poly4]") {
  const InnerSwitch s(2.0, 0.3);
  double v = 0, d = 0, dd = 0;
  s.eval<2>(1.7, v, d, dd);
  CHECK(v == 0.0);
  s.eval<2>(2.0, v, d, dd);
  CHECK(v == 1.0);
  CHECK(d == 0.0);
  s.eval<2>(1.85, v, d, dd);
  CHECK(v == Approx(0.5).epsilon(1e-14));  // odd about the midpoint
  // f7(x) = (1-x)^4 (1 + 4x + 10x^2 + 20x^3); S = 1 - f7.
  for (double x : {0.1, 0.37, 0.8}) {
    const double f7 = std::pow(1 - x, 4) * (1 + 4 * x + 10 * x * x +
                                            20 * x * x * x);
    s.eval<2>(1.7 + 0.3 * x, v, d, dd);
    CHECK(v == Approx(1 - f7).epsilon(1e-13));
    const double h = 1e-6;
    double vp, vm, dp, dm, unused = 0;
    s.eval<1>(1.7 + 0.3 * x + h, vp, dp, unused);
    s.eval<1>(1.7 + 0.3 * x - h, vm, dm, unused);
    CHECK(d == Approx((vp - vm) / (2 * h)).epsilon(1e-8));
    CHECK(dd == Approx((dp - dm) / (2 * h)).epsilon(1e-7));
  }
}

TEST_CASE("Poly4Basis: the values of the reference implementation",
          "[poly4]") {
  // P_k^(0,8)(y) (1 - r/r_c)^4 S(r), without the normalisation N_k, from the
  // research code of the family (M 8, r_c 6, r_in 2, width 0.3).
  const std::vector<double> r = {1.75, 1.9, 2.0, 2.5, 3.3, 4.1, 5.0, 5.9};
  const std::vector<std::vector<double>> value = {
      {0.004438815736283176, 0.003922674371599085, 0.0033429155828957917,
       0.002718605057143508, 0.002070016924783287, 0.001417875875469413,
       0.0007825888668753595, 0.0001834968689143185},
      {0.18025199015506893, 0.09641385519922292, 0.021544450959583746,
       -0.036920065650512424, -0.0742704097792562, -0.08903749682113034,
       -0.0829997093400134, -0.060700469328906825},
      {0.19753086419753096, 0.05971863336204417, -0.042198318744199485,
       -0.09802382490741177, -0.10769236508123721, -0.08035381736712159,
       -0.031487612900645646, 0.021180611920283934},
      {0.11578896604938266, -0.09963236613551528, -0.09362060802802977,
       0.006691867370129842, 0.07928381942338032, 0.07015026762345639,
       0.0032561463306779764, -0.058276176938126686},
      {0.04100625000000002, -0.11157514534883725, 0.08003869997295833,
       0.051271866863923994, -0.06672016461143832, -0.04787063729415363,
       0.0489155556815506, 0.05400240270991076},
      {0.010055632716049395, -0.046068828954923965, 0.09332867119530751,
       -0.0953940048420692, 0.022539720023374395, 0.06129120670884792,
       -0.06014592242254286, -0.01930340052745688},
      {0.0007716049382716042, -0.005150014355440707, 0.017737732775140364,
       -0.04115499691229916, 0.07049248103662469, -0.09143511456639315,
       0.08678226985771113, -0.04942795704302256},
      {7.71604938271594e-08, -6.765001435543975e-07, 3.277589153963724e-06,
       -1.158260950545995e-05, 3.330775258780394e-05, -8.255479320035259e-05,
       0.0001826049318064049, -0.0003688310543230817}};
  const std::vector<std::vector<double>> deriv = {
      {0.31056813947106576, 0.2641327378202832, 0.21276611992112862,
       0.15851406690315, 0.1035103510242221, 0.049882457010836226,
       -0.00034179529947878096, -0.04532243873915277},
      {0.9407496485969289, 0.08400099772610403, -0.5524136833518922,
       -0.8883322058005249, -0.9027489937586164, -0.6357457535202949,
       -0.1787405883294937, 0.344933361416554},
      {-0.1975308641975309, -0.5190927361469999, -0.5453732080737672,
       -0.2999844566834476, 0.11144792329385049, 0.534551833802658,
       0.8141554094720764, 0.8424996621680716},
      {-0.1323302469135802, -0.15541110393339072, 0.17587970891840085,
       0.3497371902342008, 0.15322133470617766, -0.2310377462714025,
       -0.44077035756892935, -0.2678502613740906},
      {-0.060750000000000026, 0.0699331395348837, 0.1400141292590591,
       -0.20042067365137656, -0.1546479395846675, 0.22732140010063895,
       0.22345133199916878, -0.19584405404011818},
      {-0.021169753086419774, 0.0736018159632501, -0.07563979111164525,
       -0.06803066714989173, 0.23872421629724433, -0.15836964717117707,
       -0.16439745920436172, 0.2955723052430051},
      {-0.003086419753086418, 0.018805627332759103, -0.05672068318543888,
       0.10720016577467278, -0.1274997072199317, 0.06098399454798492,
       0.10751244163480472, -0.303384999326769},
      {-3.086419753086387e-06, 2.6880562733275627e-05,
       -0.00012918477789128455, 0.0004521666467134534,
       -0.0012858447998740715, 0.0031463888552553227, -0.006858625005349943,
       0.01362624847148458}};
  const double rc = 6.0, rin = 2.0, L = rc - (rin - 0.3);
  const Poly4Basis b(8, rc, rin);
  for (std::size_t i = 0; i < r.size(); ++i) {
    const auto g = values(b, r[i], 0), dg = values(b, r[i], 1);
    for (std::size_t k = 0; k < 8; ++k) {
      const double n = std::sqrt((2.0 * k + 9) / L) * std::pow(rc / L, 4);
      CHECK(g[k] / n == Approx(value[i][k]).epsilon(1e-12).margin(1e-16));
      CHECK(dg[k] / n == Approx(deriv[i][k]).epsilon(1e-12).margin(1e-15));
    }
  }
}

TEST_CASE("Poly4Basis: an order-4 zero at r_c", "[poly4]") {
  const double rc = 6.0;
  const Poly4Basis b(16, rc, 2.0);
  CHECK(values(b, rc)[3] == 0.0);
  CHECK(values(b, rc + 0.1)[3] == 0.0);
  // g_k(r_c - h) / h^4 tends to a constant other than 0, and g', g'', g'''
  // to 0 as h^3, h^2, h.
  for (std::size_t k : {0u, 1u, 7u, 15u}) {
    const auto a = values(b, rc - 1e-3), c = values(b, rc - 1e-4);
    const double qa = a[k] / 1e-12, qc = c[k] / 1e-16;
    CHECK(std::abs(qc) > 1e-6);
    CHECK(qa == Approx(qc).epsilon(0.05));
    const auto da = values(b, rc - 1e-4, 1), dda = values(b, rc - 1e-4, 2);
    CHECK(da[k] / 1e-12 == Approx(-4 * qc).epsilon(0.05));
    CHECK(dda[k] / 1e-8 == Approx(12 * qc).epsilon(0.05));
  }
}

TEST_CASE("Poly4Basis: C^3 at r_0 and at r_in", "[poly4]") {
  const double rin = 2.0, r0 = rin - Poly4Basis::kSwitchWidth;
  const Poly4Basis b(12, 6.0, rin);
  CHECK(values(b, r0)[5] == 0.0);
  CHECK(values(b, r0 - 0.2)[5] == 0.0);
  for (std::size_t k : {0u, 4u, 11u}) {
    // At r_0 the function is 0 below and g(r_0 + h) / h^4 tends to a
    // constant: g, g', g'' and g''' are 0 from both sides.
    const double qa = values(b, r0 + 1e-4)[k] / 1e-16;
    const double qc = values(b, r0 + 1e-5)[k] / 1e-20;
    CHECK(std::abs(qc) > 1e-6);
    CHECK(qa == Approx(qc).epsilon(0.05));
    // At either point, a jump J of g''' would make the second difference
    // of g'' over h, divided by h^2, grow as J / h; C^3 keeps it bounded.
    for (double x : {r0, rin}) {
      double prev = 0;
      for (double h : {1e-3, 1e-4}) {
        const double second =
            (values(b, x + h, 2)[k] - 2 * values(b, x, 2)[k] +
             values(b, x - h, 2)[k]) / (h * h);
        if (h < 1e-3) CHECK(std::abs(second) < 2 * std::abs(prev) + 1e3);
        prev = second;
      }
    }
  }
}

TEST_CASE("Poly4Basis: orthonormal on [r_0, r_c] without the switch",
          "[poly4]") {
  for (std::size_t m : {16u, 32u}) {
    const double rc = 6.0, rin = 2.1;
    const Poly4Basis b(m, rc, rin);
    std::vector<double> x, w;
    gauss_legendre(64, b.r0(), rc, x, w);
    std::vector<double> gram(m * m, 0.0);
    for (std::size_t q = 0; q < x.size(); ++q) {
      const auto g = values(b, x[q], 0, false);
      for (std::size_t k = 0; k < m; ++k)
        for (std::size_t l = 0; l < m; ++l) gram[k * m + l] += w[q] * g[k] * g[l];
    }
    double worst = 0;
    for (std::size_t k = 0; k < m; ++k)
      for (std::size_t l = 0; l < m; ++l)
        worst = std::max(worst, std::abs(gram[k * m + l] - (k == l ? 1 : 0)));
    CHECK(worst < 1e-12);
  }
}

TEST_CASE("Poly4Basis: analytic derivatives against differences",
          "[poly4]") {
  const double rc = 6.0, rin = 2.0, h = 1e-6;
  const Poly4Basis b(16, rc, rin);
  const Poly4Basis bp(16, rc + h, rin), bm(16, rc - h, rin);
  for (double r : {1.72, 1.85, 1.99, 2.0, 2.4, 3.7, 5.2, 5.97}) {
    const auto g1 = values(b, r, 1), g2 = values(b, r, 2);
    std::vector<double> gc(16), dgc(16);
    b.visit_drcut(r, [&](std::size_t k, double v, double d) {
      gc[k] = v;
      dgc[k] = d;
    });
    for (std::size_t k = 0; k < 16; ++k) {
      const double fd1 = (values(b, r + h)[k] - values(b, r - h)[k]) / (2 * h);
      const double fd2 =
          (values(b, r + h, 1)[k] - values(b, r - h, 1)[k]) / (2 * h);
      const double fdc = (values(bp, r)[k] - values(bm, r)[k]) / (2 * h);
      const double fddc =
          (values(bp, r, 1)[k] - values(bm, r, 1)[k]) / (2 * h);
      CHECK(g1[k] == Approx(fd1).epsilon(1e-6).margin(1e-8));
      CHECK(g2[k] == Approx(fd2).epsilon(1e-6).margin(1e-7));
      CHECK(gc[k] == Approx(fdc).epsilon(1e-6).margin(1e-8));
      CHECK(dgc[k] == Approx(fddc).epsilon(1e-6).margin(1e-7));
    }
  }
}

TEST_CASE("Poly4Basis: the first-order evaluation, by (1 - y^2) Q_k', "
          "agrees with the second-order one, by the recurrence of Q_k'",
          "[poly4]") {
  // visit<0> and visit<1> take the slope from W_k = (1 - y^2) Q_k',
  // visit<2> from the recurrence of Q_k': the same values and slopes, from
  // just above r_0 (inside the switch) to just below r_c, for odd and even
  // M, with and without the switch.
  const double rc = 6.0, rin = 2.0;
  for (std::size_t m : {1, 2, 3, 8, 16, 33}) {
    const Poly4Basis b(m, rc, rin);
    for (double r : {1.7 + 1e-9, 1.70001, 1.75, 1.9, 1.999999, 2.0, 2.000001,
                     2.6, 3.3, 4.1, 5.0, 5.9, 5.99999, 6.0 - 1e-9}) {
      for (bool switched : {true, false}) {
        CAPTURE(m, r, switched);
        const auto g = values(b, r, 0, switched);
        const auto dg = values(b, r, 1, switched);
        std::vector<double> g1(m, 0.0), dg1(m, 0.0), g0(m, 0.0);
        auto f1 = [&](std::size_t k, double v, double d, double dd) {
          g1[k] = v;
          dg1[k] = d;
          CHECK(dd == 0.0);
        };
        auto f0 = [&](std::size_t k, double v, double d, double) {
          g0[k] = v;
          CHECK(d == 0.0);
        };
        if (switched) {
          REQUIRE(b.visit<1>(r, f1));
          REQUIRE(b.visit<0>(r, f0));
        } else {
          REQUIRE(b.visit_unswitched<1>(r, f1));
          REQUIRE(b.visit_unswitched<0>(r, f0));
        }
        double scale = 0, dscale = 0;
        for (std::size_t k = 0; k < m; ++k) {
          scale = std::max(scale, std::abs(g[k]));
          dscale = std::max(dscale, std::abs(dg[k]));
        }
        for (std::size_t k = 0; k < m; ++k) {
          CHECK(g1[k] == Approx(g[k]).epsilon(1e-12).margin(1e-14 * scale));
          CHECK(g0[k] == Approx(g[k]).epsilon(1e-12).margin(1e-14 * scale));
          CHECK(dg1[k] ==
                Approx(dg[k]).epsilon(1e-12).margin(1e-13 * dscale));
        }
      }
    }
  }
}

TEST_CASE("Poly4Basis: reproduces a polynomial of degree M - 1 times the "
          "envelope exactly",
          "[poly4]") {
  const std::size_t m = 10;
  const double rc = 6.0, rin = 2.2;
  const Poly4Basis b(m, rc, rin);
  // t(r) = p(r) (1 - r/r_c)^4 with p of degree M - 1; its coefficients in
  // the orthonormal basis are its projections, by quadrature on [r_0, r_c].
  auto target = [&](double r) {
    double p = 0;
    for (std::size_t j = 0; j < m; ++j)
      p = p * (r - 3.0) + std::cos(1.0 + j);
    return p * std::pow(1 - r / rc, 4);
  };
  std::vector<double> x, w, c(m, 0.0);
  gauss_legendre(40, b.r0(), rc, x, w);
  for (std::size_t q = 0; q < x.size(); ++q) {
    const auto g = values(b, x[q], 0, false);
    for (std::size_t k = 0; k < m; ++k) c[k] += w[q] * target(x[q]) * g[k];
  }
  // Above r_in the switch is 1: the switched functions give t itself.
  double scale = 0, worst = 0;
  for (double r = rin; r < rc; r += 0.0371) {
    const auto g = values(b, r);
    double fit = 0;
    for (std::size_t k = 0; k < m; ++k) fit += c[k] * g[k];
    scale = std::max(scale, std::abs(target(r)));
    worst = std::max(worst, std::abs(fit - target(r)));
  }
  CHECK(worst < 1e-12 * scale);
}

TEST_CASE("D2_Poly4: the basis times the cutoff, forces and refusals",
          "[poly4]") {
  Context c = poly4_context(8, 6.0, 2.0);
  std::unique_ptr<tadah::models::D2_Base> made(
      tadah::core::factory<tadah::models::D2_Base, const Context &>("D2_Poly4",
                                                                    c));
  REQUIRE(made);
  CHECK(made->label() == "D2_Poly4");
  CHECK(made->size() == 8);

  for (const std::string cut : {"Cut_Dummy", "Cut_Cos"}) {
    Context cc = poly4_context(8, 6.0, 2.0, cut);
    D2_Poly4 d(cc);
    double radius = 6.0;
    std::unique_ptr<tadah::models::Cut_Base> fc(
        tadah::core::factory<tadah::models::Cut_Base, double &>(cut, radius));
    for (double r : {1.6, 1.8, 2.5, 4.4, 5.99, 6.0, 6.3}) {
      const auto a = aed_of(d, r);
      const auto g = values(d.poly4_basis(), r);
      for (std::size_t k = 0; k < 8; ++k)
        CHECK(a[k] == Approx(g[k] * (r < 6.0 ? fc->calc(r) : 0.0))
                          .epsilon(1e-14).margin(1e-300));
      fd_type fd(d.size()), both_fd(d.size());
      aed_type both(d.size());
      fd.set_zero();
      both_fd.set_zero();
      both.set_zero();
      d.calc_dXijdri(73, 73, r, r * r, fd);
      d.calc_all(73, 73, r, r * r, both, both_fd);
      const double h = 1e-6;
      const auto ap = aed_of(d, r + h), am = aed_of(d, r - h);
      for (std::size_t k = 0; k < 8; ++k) {
        if (r > 5.9 && r < 6.1 && r != 5.99) continue;  // the cutoff's edge
        CHECK(fd(k, 0) == Approx((ap[k] - am[k]) / (2 * h)).margin(1e-7));
        // The same values, up to the rounding of multiply-adds that the
        // compiler fuses differently in the two paths.
        CHECK(both(k) == Approx(a[k]).epsilon(1e-15).margin(1e-300));
        CHECK(both_fd(k, 0) == Approx(fd(k, 0)).epsilon(1e-15).margin(1e-300));
      }
    }
  }

  CHECK_THROWS_WITH(D2_Poly4(poly4_context(0, 6.0, 2.0)),
                    Catch::Contains("whole number M of functions"));
  Context no_rin = poly4_context(8, 6.0, 2.0);
  no_rin.remove("RIN2B");
  CHECK_THROWS_WITH(D2_Poly4(no_rin), Catch::Contains("takes one RIN2B"));
  CHECK_THROWS_WITH(D2_Poly4(poly4_context(8, 6.0, 6.5)),
                    Catch::Contains("below its RCUT2B"));
}

TEST_CASE("D2_Poly4: derivatives with respect to RCUT2B against "
          "differences",
          "[poly4]") {
  const double rc = 5.5, h = 1e-6;
  for (const std::string cut : {"Cut_Dummy", "Cut_Cos"}) {
    D2_Poly4 d(poly4_context(12, rc, 2.1, cut));
    D2_Poly4 dp(poly4_context(12, rc + h, 2.1, cut));
    D2_Poly4 dm(poly4_context(12, rc - h, 2.1, cut));
    for (double r : {1.9, 2.05, 3.0, 4.7, 5.45}) {
      aed_type dd(d.size());
      fd_type dfd(d.size()), fp(d.size()), fm(d.size());
      dd.set_zero();
      dfd.set_zero();
      fp.set_zero();
      fm.set_zero();
      REQUIRE(d.calc_dDdtheta("RCUT2B", -1, 73, 73, r, r * r, dd));
      REQUIRE(d.calc_dXijdri_dtheta("RCUT2B", -1, 73, 73, r, r * r, dfd));
      CHECK_FALSE(d.calc_dDdtheta("RIN2B", -1, 73, 73, r, r * r, dd));
      const auto ap = aed_of(dp, r), am = aed_of(dm, r);
      dp.calc_dXijdri(73, 73, r, r * r, fp);
      dm.calc_dXijdri(73, 73, r, r * r, fm);
      for (std::size_t k = 0; k < 12; ++k) {
        CHECK(dd(k) == Approx((ap[k] - am[k]) / (2 * h)).margin(1e-7));
        CHECK(dfd(k, 0) == Approx((fp(k, 0) - fm(k, 0)) / (2 * h))
                               .margin(1e-6));
      }
    }
  }
}

TEST_CASE("D2_Poly4: a regression fit against the reference", "[poly4]") {
  // The least-squares fit of a Morse curve on 40 distances in [2.05, 5.95]
  // by M 8 functions (r_c 6, r_in 2), and its values at five distances, as
  // the research code of the family gives them (RMS error 0.0077425).
  D2_Poly4 d(poly4_context(8, 6.0, 2.0));
  auto morse = [](double r) {
    const double e = 1 - std::exp(-1.3 * (r - 2.9));
    return 0.5 * (e * e - 1);
  };
  const std::size_t m = 8, n = 40;
  std::vector<double> ata(m * m, 0.0), atb(m, 0.0);
  std::vector<std::vector<double>> rows;
  for (std::size_t i = 0; i < n; ++i) {
    const double r = 2.05 + (5.95 - 2.05) * i / (n - 1);
    rows.push_back(aed_of(d, r));
    for (std::size_t k = 0; k < m; ++k) {
      atb[k] += rows.back()[k] * morse(r);
      for (std::size_t l = 0; l < m; ++l)
        ata[k * m + l] += rows.back()[k] * rows.back()[l];
    }
  }
  // The functions are nearly orthonormal on the grid: Gaussian elimination
  // without pivoting is stable here.
  for (std::size_t k = 0; k < m; ++k)
    for (std::size_t i = k + 1; i < m; ++i) {
      const double f = ata[i * m + k] / ata[k * m + k];
      for (std::size_t l = k; l < m; ++l) ata[i * m + l] -= f * ata[k * m + l];
      atb[i] -= f * atb[k];
    }
  std::vector<double> wts(m, 0.0);
  for (std::size_t k = m; k-- > 0;) {
    double s = atb[k];
    for (std::size_t l = k + 1; l < m; ++l) s -= ata[k * m + l] * wts[l];
    wts[k] = s / ata[k * m + k];
  }
  double sq = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const double r = 2.05 + (5.95 - 2.05) * i / (n - 1);
    double v = 0;
    for (std::size_t k = 0; k < m; ++k) v += wts[k] * rows[i][k];
    sq += (v - morse(r)) * (v - morse(r));
  }
  CHECK(std::sqrt(sq / n) == Approx(0.0077425006072448675).epsilon(1e-9));
  const std::vector<double> at = {2.2, 3.0, 3.7, 4.4, 5.2};
  const std::vector<double> ref = {0.5989983846103657, -0.49282147610414573,
                                   -0.29360383888955865, -0.12802857416002536,
                                   -0.05142655152266212};
  for (std::size_t i = 0; i < at.size(); ++i) {
    const auto g = aed_of(d, at[i]);
    double v = 0;
    for (std::size_t k = 0; k < m; ++k) v += wts[k] * g[k];
    CHECK(v == Approx(ref[i]).epsilon(1e-10));
  }
}

TEST_CASE("D2_Poly4: its text gives M", "[poly4]") {
  const auto *t = tadah::models::descriptor_text("D2_Poly4");
  REQUIRE(t);
  CHECK(t->params.at(0).names.at(0) == "M");
  CHECK(tadah::models::descriptor_help("D2_Poly4").find("TYPE2B D2_Poly4 M "
                                                         "<EL1> <EL2>") !=
        std::string::npos);
}

TEST_CASE("DM_P4PS and DM_P4OW: the densities of the Poly4 functions",
          "[poly4]") {
  for (const std::string name : {"DM_P4PS_SQ", "DM_P4OW_SQ"}) {
    Context c = parse("INIT2B false\nINITMB true\nTYPEMB " + name +
                      " 0 5 Ta Ta\nRCTYPEMB Cut_Dummy\nRCUTMB 5.0\n"
                      "RINMB 2.2\n");
    tadah::models::DC_Selector sel(c);
    REQUIRE(sel.dmb->label() == name);
    CHECK(sel.dmb->size() == 5);
    CHECK_FALSE(sel.dmb->basis_kind().has_value());
    const Poly4Basis b(5, 5.0, 2.2);
    for (double r : {1.8, 2.0, 3.3, 4.9}) {
      tadah::core::rho_type rho;
      sel.dmb->init_rhoi(rho);
      sel.dmb->calc_rho(73, 73, r, r * r, tadah::core::Vec3d(r, 0, 0), rho);
      const auto g = values(b, r);
      for (std::size_t k = 0; k < 5; ++k)
        CHECK(rho(k) == Approx(g[k]).epsilon(1e-13).margin(1e-300));
    }
  }
  CHECK_THROWS_WITH(tadah::models::DC_Selector(parse(
                        "INIT2B false\nINITMB true\nTYPEMB DM_P4PS_SQ 0 5 "
                        "Ta Ta\nRCTYPEMB Cut_Dummy\nRCUTMB 5.0\n")),
                    Catch::Contains("takes one RINMB"));
  CHECK_THROWS_WITH(tadah::models::DC_Selector(parse(
                        "INIT2B false\nINITMB true\nTYPEMB DM_P4PS_SQ 0 5 "
                        "Ta Ta\nRCTYPEMB Cut_Dummy\nRCUTMB 5.0\n"
                        "RINMB 5.2\n")),
                    Catch::Contains("below its RCUTMB"));
}

TEST_CASE("DM_Embed BASIS Poly4: the density, its derivatives and "
          "refusals",
          "[poly4]") {
  const auto specs = tadah::models::embed_specs(parse(poly4_block()));
  REQUIRE(specs.size() == 1);
  const tadah::models::EmbedEvaluator ev(specs[0]);
  const Poly4Basis b(4, 5.5, 2.1);
  const std::vector<double> a = {0.5, -0.2, 0.1, 0.05};
  const double h = 1e-6;
  for (double q : {1.85, 2.0, 2.6, 4.0, 5.45}) {
    const auto g = values(b, q);
    double rho = 0;
    for (std::size_t k = 0; k < 4; ++k) rho += a[k] * g[k];
    const auto j = ev.density(q);
    CHECK(j.value == Approx(rho).epsilon(1e-13).margin(1e-14));
    double v = 0, d = 0;  // the value path of the pair loop
    ev.density_value(q, v, d);
    CHECK(v == Approx(j.value).epsilon(1e-13).margin(1e-14));
    CHECK(d == Approx(j.deriv).epsilon(1e-12).margin(1e-13));
    CHECK(j.deriv == Approx((ev.density(q + h).value -
                             ev.density(q - h).value) / (2 * h))
                         .epsilon(1e-6).margin(1e-9));
    CHECK(j.second == Approx((ev.density(q + h).deriv -
                              ev.density(q - h).deriv) / (2 * h))
                          .epsilon(1e-6).margin(1e-8));
    CHECK(ev.density(q, 'a', 2).value ==
          Approx(g[2]).epsilon(1e-13).margin(1e-14));
    CHECK(ev.density_atom(1, q).value ==
          Approx(g[1]).epsilon(1e-13).margin(1e-14));
  }
  CHECK(ev.density(5.5).value == 0.0);
  CHECK(ev.density(1.7).value == 0.0);

  // The block as it is written back reads the same.
  const auto again = tadah::models::embed_specs(
      parse("INIT2B false\nINITMB true\n" +
            [&] {
              std::string t;
              for (const auto &l : tadah::models::embed_block(specs[0]).lines)
                t += l + "\n";
              return t;
            }()));
  REQUIRE(again.size() == 1);
  CHECK(again[0].density.inner == 2.1);
  CHECK(again[0].density.amplitudes == a);

  // Its amplitudes are its parameters; it has no centres or widths.
  tadah::models::DC_Selector sel(parse(poly4_block()));
  CHECK(sel.dmb->depends_on("TA.DENSITY.AMPLITUDES", 4));
  CHECK_FALSE(sel.dmb->depends_on("TA.DENSITY.CENTRES", 1));
  CHECK_FALSE(sel.dmb->depends_on("TA.DENSITY.ETA", 1));

  auto refused = [](const std::string &text, const std::string &why) {
    CHECK_THROWS_WITH(tadah::models::embed_specs(parse(text)),
                      Catch::Contains(why));
  };
  refused(poly4_block("BASIS Poly4\nFORM NONNEG\nINNER 2.1\n"
                      "AMPLITUDES 0.5 0.2\n"),
          "requires FORM SIGNED");
  refused(poly4_block("BASIS Poly4\nFORM SIGNED\nINNER 2.1\n"
                      "AMPLITUDES 0.5 0.2\n",
                      "Cut_Poly"),
          "requires CUTOFF TYPE NONE");
  refused(poly4_block("BASIS Poly4\nFORM SIGNED\nINNER 5.6\n"
                      "AMPLITUDES 0.5 0.2\n"),
          "INNER below RADIUS");
  refused(poly4_block("BASIS Poly4\nFORM SIGNED\nINNER 2.1\n"
                      "CENTRES 1 2\nAMPLITUDES 0.5 0.2\n"),
          "CENTRES is not read by BASIS Poly4");
  refused(poly4_block("BASIS Poly4\nFORM SIGNED\nAMPLITUDES 0.5 0.2\n"),
          "missing DENSITY.INNER");
  refused(poly4_block(
              "BASIS Poly4\nFORM SIGNED\nINNER 2.1\nAMPLITUDES 0.5\n",
              "NONE", "Poly4"),
          "is a density basis");
  refused(poly4_block("BASIS Blip5\nFORM SIGNED\nCENTRES 2 3\nETA 2 2\n"
                      "INNER 2.1\nAMPLITUDES 0.5 0.2\n"),
          "unknown or inactive field DENSITY.INNER");
}

TEST_CASE("D2_Poly4, DM_P4PS and DM_Embed BASIS Poly4: a potential file "
          "reads back the same descriptors",
          "[poly4][persistence]") {
  // The keys of the architecture (RIN2B, RINMB, the block's INNER) are
  // written into the potential and read back; at full precision the
  // descriptors of the copy give the same values.
  const std::vector<std::string> texts = {
      "INIT2B true\nINITMB false\nTYPE2B D2_Poly4 6 Ta Ta\n"
      "RCTYPE2B Cut_Dummy\nRCUT2B 5.3\nRIN2B 2.1\n",
      "INIT2B false\nINITMB true\nTYPEMB DM_P4PS_SQ 1 5 Ta Ta\n"
      "RCTYPEMB Cut_Dummy\nRCUTMB 5.0\nRINMB 2.2\n",
      poly4_block()};
  for (const auto &text : texts) {
    CAPTURE(text);
    Context c = parse(text);
    tadah::models::DC_Selector original(c);
    std::ostringstream pot;
    c.write_potential(pot, 18);
    std::istringstream in(pot.str());
    Context copy = tadah::core::CoreUserConfigParser().parse(in);
    tadah::models::DC_Selector loaded(copy);
    for (double r : {1.95, 2.3, 3.1, 4.6}) {
      CAPTURE(r);
      if (original.d2b->size() > 0) {
        aed_type a(original.d2b->size()), b(loaded.d2b->size());
        a.set_zero();
        b.set_zero();
        original.d2b->calc_aed(73, 73, r, r * r, a);
        loaded.d2b->calc_aed(73, 73, r, r * r, b);
        REQUIRE(a.size() == b.size());
        for (std::size_t k = 0; k < a.size(); ++k) CHECK(a(k) == b(k));
      }
      if (original.dmb->size() > 0) {
        tadah::core::rho_type ra, rb;
        original.dmb->init_rhoi(ra);
        loaded.dmb->init_rhoi(rb);
        const tadah::core::Vec3d v(r, 0, 0);
        original.dmb->calc_rho(73, 73, r, r * r, v, ra);
        loaded.dmb->calc_rho(73, 73, r, r * r, v, rb);
        REQUIRE(ra.size() == rb.size());
        for (std::size_t k = 0; k < ra.size(); ++k) CHECK(ra(k) == rb(k));
      }
    }
  }
}

// Pins the smoothness order of each Poly4 form (cutoffs.h): every function
// is C^3 at the ends of the inner switch and ends at its radius with a zero
// of order 4, so that under Cut_Dummy (a step, a zero of order 0) it is C^3
// there, and the check of each model built (warn_below_c3) gives no
// warning; across the inner junction of Cut_CosS (C^1 at RCUT - 1) it
// warns. Before the change: D2_Poly4 and DM_P4PS stated no supports, and
// the check of a DM_Embed Poly4 density failed on its unknown basis.
TEST_CASE("D2_Poly4, DM_P4PS, DM_P4OW and DM_Embed BASIS Poly4: C^3 under "
          "Cut_Dummy, no smoothness warning",
          "[poly4][smoothness]") {
  using tadah::models::SmoothnessFinding;
  CHECK(Poly4Basis::kOrder == 3);
  CHECK(Poly4Basis::kEdgeZero == 4);
  CHECK(tadah::models::PolyRadial::order == Poly4Basis::kOrder);
  CHECK(tadah::models::PolyRadial::edge_zero == Poly4Basis::kEdgeZero);
  const auto o = tadah::models::embed_basis_orders(
      tadah::models::EmbedBasis::Poly4);
  CHECK(o.order == Poly4Basis::kOrder);
  CHECK(o.edge_zero == Poly4Basis::kEdgeZero);

  auto two_body = [](const std::string &cut) {
    return "INIT2B true\nINITMB false\nTYPE2B D2_Poly4 6 Ta Ta\nRCTYPE2B " +
           cut + "\nRCUT2B 5.3\nRIN2B 2.1\n";
  };
  auto many_body = [](const std::string &name, const std::string &cut) {
    return "INIT2B false\nINITMB true\nTYPEMB " + name +
           " 0 5 Ta Ta\nRCTYPEMB " + cut + "\nRCUTMB 5.0\nRINMB 2.2\n";
  };
  auto findings = [](const tadah::models::DC_Selector &s) {
    std::vector<SmoothnessFinding> out;
    s.d2b->smoothness_findings(out);
    s.dmb->smoothness_findings(out);
    return out;
  };
  for (const std::string &text :
       {two_body("Cut_Dummy"), many_body("DM_P4PS_SQ", "Cut_Dummy"),
        many_body("DM_P4OW_SQ", "Cut_Dummy"), poly4_block()}) {
    CAPTURE(text);
    tadah::core::IgnoredKeyNoticeCapture cap;
    tadah::models::DC_Selector sel(parse(text));
    for (const std::string &n : cap.notices()) {
      CHECK(n.find(" C^") == std::string::npos);
      CHECK(n.find("discontinuous at") == std::string::npos);
    }
    CHECK(findings(sel).empty());
  }
  // The functions reach across the inner junction of Cut_CosS at RCUT - 1.
  for (const std::string &text :
       {two_body("Cut_CosS"), many_body("DM_P4PS_SQ", "Cut_CosS")}) {
    CAPTURE(text);
    tadah::models::DC_Selector sel(parse(text));
    const auto f = findings(sel);
    REQUIRE(f.size() == 1u);
    CHECK_THAT(f[0].text, Catch::Contains("C^1 at its inner radius") &&
                              Catch::Contains("functions do not vanish"));
  }
}

// Pins: under CUTOFF TYPE NONE the radius a fit derives for a DM_Embed
// density, the end of its last support, is RADIUS for a Poly4 density,
// whose functions end there and which has no centres.
// Before the fix: -infinity, which replaced RADIUS.
TEST_CASE("DM_Embed BASIS Poly4: the radius a fit derives under TYPE NONE "
          "is its RADIUS",
          "[poly4]") {
  Context c = parse(poly4_block());
  const auto specs = tadah::models::embed_specs(c);
  REQUIRE(specs.size() == 1u);
  CHECK(tadah::models::embed_density_end(specs[0]) == 5.5);
  CHECK(tadah::models::derive_embed_radii(c).empty());
  CHECK(tadah::models::embed_specs(c)[0].radius == 5.5);
}
