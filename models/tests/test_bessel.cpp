// SPDX-License-Identifier: LGPL-2.1-or-later
// test_bessel.cpp
//
// The Bessel radial basis (sin(n pi r/r_c)/r times the envelope u_p of
// DimeNet, with an optional C^3 inner switch), the descriptor D2_Bessel,
// the DM_BSPS and DM_BSOW descriptors and the DM_Embed density BASIS
// Bessel: reference values, the order-4 zero at r_c, bounded values and
// slopes as r tends to 0, analytic derivatives against differences and, at
// small r, against a series, the exponent p from its key, 6 by default,
// and a regression fit against a reference.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/registry.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/bessel_basis.h>
#include <tadah/models/descriptors/d2/d2_bessel.h>
#include <tadah/models/descriptors/descriptor_text.h>
#include <tadah/models/descriptors/dm/embed_kernel.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/descriptors/dm/radial_policies.h>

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
using tadah::models::BesselBasis;
using tadah::models::D2_Bessel;

const double kPi = 3.14159265358979323846;

// All M values (or derivatives of order @p order) of @p b at @p r.
std::vector<double> values(const BesselBasis &b, double r, int order = 0) {
  std::vector<double> out(b.size(), 0.0);
  b.visit<2>(r, [&](std::size_t k, double v, double d, double dd) {
    out[k] = order == 0 ? v : order == 1 ? d : dd;
  });
  return out;
}

// A D2_Bessel context of M @p m at RCUT2B @p rcut; @p extra holds further
// keys as pairs (key, value).
Context bessel_context(
    int m, double rcut, const std::string &cutoff = "Cut_Dummy",
    const std::vector<std::pair<std::string, double>> &extra = {}) {
  tadah::core::PeriodicTable::initialize();
  Context c;
  c.add("VERBOSE", 0);
  c.add("ATOM", "Ta");
  c.add("WATOM", 1);
  c.add("INIT2B", "true");
  c.add("RCTYPE2B", cutoff);
  c.add("RCUT2B", rcut);
  for (const auto &[k, v] : extra) c.add(k, v);
  c.add("TYPE2B", "D2_Bessel");
  c.add("TYPE2B", m);
  c.add("TYPE2B", "Ta");
  c.add("TYPE2B", "Ta");
  return c;
}

std::vector<double> aed_of(const D2_Bessel &d, double r) {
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

// A DM_Embed block of Ta Ta pairs whose density is BASIS Bessel; @p density
// replaces the lines of its density, @p cutoff its CUTOFF TYPE.
std::string bessel_block(const std::string &density =
                             "BASIS Bessel\nFORM SIGNED\nPENV 5\nINNER 1.9\n"
                             "AMPLITUDES 0.5 -0.2 0.1 0.05\n",
                         const std::string &cutoff = "NONE",
                         const std::string &embedding = "Gaussian") {
  return "INIT2B false\nINITMB true\nDESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\n"
         "DENSITY\n" + density + "CUTOFF\nTYPE " + cutoff +
         "\nRADIUS 5.5\nENDCUTOFF\nENDDENSITY\nEMBEDDING\nBASIS " +
         embedding + "\nCENTRES 0 0.5 1\nETA 2 2 2\nREFERENCE ZERO\n"
         "ENDEMBEDDING\nENDDESCRIPTOR\n";
}

// The M functions of a basis of radius @p rc and exponent @p p, without a
// switch, and their first two derivatives at @p r from the Taylor series of
// h = sin(a r)/r, a = n pi / r_c, and its derivatives, terms j = 0 .. 20 of
// (-1)^j (a r)^(2j) / (2j+1)!, and from u_p(r/r_c), in long double:
// g = T h, g' = T' h + T h' and g'' = T'' h + 2 T' h' + T h'', T = u_p.
// For a r <= 1 the series converge with no cancellation (h' / a^2 =
// -a r/3 + (a r)^3/30 - ...), and the terms left out are below 1e-50.
void series_reference(std::size_t m, double rc, int p, double r,
                      std::vector<double> &g, std::vector<double> &dg,
                      std::vector<double> &d2g) {
  using L = long double;
  const L d = static_cast<L>(r) / rc, pl = p;
  const L a_ = (pl + 1) * (pl + 2) / 2, b_ = pl * (pl + 2),
          c_ = pl * (pl + 1) / 2, k_ = pl * (pl + 1) * (pl + 2) / 2;
  const L dp2 = std::pow(d, p - 2), u = 1 - d;
  const L t = 1 - dp2 * d * d * (a_ - d * (b_ - c_ * d));
  const L tr = -k_ * dp2 * d * u * u / rc;
  const L trr = -k_ * u * ((pl - 1) * dp2 * u - 2 * dp2 * d) / (rc * rc);
  g.assign(m, 0.0);
  dg.assign(m, 0.0);
  d2g.assign(m, 0.0);
  for (std::size_t i = 0; i < m; ++i) {
    const L a = static_cast<L>(i + 1) * 3.14159265358979323846264338L / rc;
    const L x = a * r;
    // term_j = (-1)^j x^(2j) / (2j+1)!
    L h = 0, hr = 0, hrr = 0, term = 1;
    for (int j = 0; j <= 20; ++j) {
      if (j > 0) term *= -x * x / ((2 * j) * (2 * j + 1));
      h += term;
      if (j >= 1) hr += 2 * j * term / x;
      if (j >= 1) hrr += 2 * j * (2 * j - 1) * term / (x * x);
    }
    h *= a;
    hr *= a * a;
    hrr *= a * a * a;
    g[i] = static_cast<double>(t * h);
    dg[i] = static_cast<double>(tr * h + t * hr);
    d2g[i] = static_cast<double>(trr * h + 2 * tr * hr + t * hrr);
  }
}

}  // namespace

TEST_CASE("BesselBasis: the values of the formula", "[bessel]") {
  // sin(n pi r/r_c)/r u_6(r/r_c) and its slope (M 8, r_c 6, no switch), in
  // 50-digit decimal arithmetic straight from the formula.
  const std::vector<double> r = {0.5, 1.3, 2.0, 2.5, 3.3, 4.1, 5.0, 5.9};
  const std::vector<std::vector<double>> value = {
      {0.5176339043811882, 0.9999919136092714, 1.414202126489656,
       1.7320368015292855, 1.9318360308708442, 1.9999838272185428,
       1.9318360308708442, 1.7320368015292855},
      {0.48316179408255394, 0.7509744740031228, 0.6840717651750456,
       0.3122727453019334, -0.198708759406088, -0.6211241650590658,
       -0.7666995134718838, -0.5705506960323322},
      {0.4244989633547866, 0.4244989633547866, 0.0, -0.4244989633547866,
       -0.4244989633547866, 0.0, 0.4244989633547866, 0.4244989633547866},
      {0.3628248862305006, 0.18781198118721779, -0.265606250971124,
       -0.32529989368643136, 0.0972186352593766, 0.37562396237443557,
       0.0972186352593766, -0.32529989368643136},
      {0.23341461067765665, -0.07302817950786596, -0.21056636228930672,
       0.13890785198825623, 0.16710641125796585, -0.19119025608812162,
       -0.10728892039386576, 0.22475762582123823},
      {0.10030295550013446, -0.10925780978549687, 0.018709180678722338,
       0.08887830956393462, -0.11552237418805875, 0.03695767923692376,
       0.07526518467607263, -0.11894239434133176},
      {0.013484689357567444, -0.023356167091590135, 0.026969378715134888,
       -0.023356167091590135, 0.013484689357567444, 0.0,
       -0.013484689357567444, 0.023356167091590135},
      {2.1598046392627476e-06, -4.313689404135456e-06, 6.455750646192303e-06,
       -8.580117124461662e-06, 1.06809660980895e-05, -1.2752539286067326e-05,
       1.478915865028018e-05, -1.678524195861443e-05}};
  const std::vector<std::vector<double>> deriv = {
      {-0.02380977250467669, -0.1862936829367702, -0.6071144652837472,
       -1.369859207123642, -2.5086923311337737, -4.000156760161251,
       -5.761082073639658, -7.652993706011815},
      {-0.06322639396624716, -0.41668689852306395, -1.0793359666705131,
       -1.7117351478070733, -1.7869949980957176, -0.9348231464916883,
       0.7433419014283738, 2.595465898830805},
      {-0.10609880901678075, -0.49107678394227894, -0.7699559498509965,
       -0.2788791659087175, 0.8760547588677772, 1.539911899701993,
       0.6638571408342157, -1.2610327337932754},
      {-0.1404580233811802, -0.4397092957981174, -0.27712692292804314,
       0.5649225940980357, 0.8985981496372454, -0.19811208745034578,
       -1.381097844605341, -0.6151348866097801},
      {-0.17549752542512162, -0.18651413191400312, 0.30938539977053275,
       0.30750685458572724, -0.5492678000399656, -0.3084969908756806,
       0.8435359253144472, 0.1555502550346493},
      {-0.1441423718408734, 0.0689196762984457, 0.165025762656605,
       -0.2651100289216686, 0.04569506799027588, 0.3167933535252444,
       -0.4232293416525778, 0.0781191551139983},
      {-0.046183342853508544, 0.07293132944870409, -0.06790816472336535,
       0.030567928427029743, 0.027192220097446713, -0.0847268020433487,
       0.11955890580446381, -0.11529473047037844},
      {-8.537624016357397e-05, 0.00017040009955017745,
       -0.0002547204876791963, 0.00033798889023683456,
       -0.00041986064610935713, 0.0004999962111968762,
       -0.0005780624046689681, 0.0006537336333812104}};
  const BesselBasis b(8, 6.0);
  CHECK(b.exponent() == 6);
  CHECK_FALSE(b.switched());
  for (std::size_t i = 0; i < r.size(); ++i) {
    CAPTURE(r[i]);
    const auto g = values(b, r[i], 0), dg = values(b, r[i], 1);
    for (std::size_t k = 0; k < 8; ++k) {
      CHECK(g[k] == Approx(value[i][k]).epsilon(1e-12).margin(1e-14));
      CHECK(dg[k] == Approx(deriv[i][k]).epsilon(1e-12).margin(1e-13));
    }
  }
  // p 5 at r 3.3, functions 1, 4 and 8.
  const auto g5 = values(BesselBasis(8, 6.0, 5), 3.3);
  CHECK(g5[0] == Approx(0.20458914907307993).epsilon(1e-12));
  CHECK(g5[3] == Approx(0.12175347188138579).epsilon(1e-12));
  CHECK(g5[7] == Approx(0.1970012557523868).epsilon(1e-12));
}

TEST_CASE("BesselBasis: an order-4 zero at r_c", "[bessel]") {
  const double rc = 6.0;
  for (int p : {1, 5, 6, 9}) {
    CAPTURE(p);
    const BesselBasis b(16, rc, p);
    CHECK(values(b, rc)[3] == 0.0);
    CHECK(values(b, rc + 0.1)[3] == 0.0);
    // g_k(r_c - h) / h^4 tends to a constant other than 0, and g', g''
    // to 0 as h^3, h^2.
    for (std::size_t k : {0u, 1u, 7u, 15u}) {
      CAPTURE(k);
      const auto a = values(b, rc - 1e-3), c = values(b, rc - 1e-4);
      const double qa = a[k] / 1e-12, qc = c[k] / 1e-16;
      CHECK(std::abs(qc) > 1e-6);
      CHECK(qa == Approx(qc).epsilon(0.05));
      const auto da = values(b, rc - 1e-4, 1), dda = values(b, rc - 1e-4, 2);
      CHECK(da[k] / 1e-12 == Approx(-4 * qc).epsilon(0.05));
      CHECK(dda[k] / 1e-8 == Approx(12 * qc).epsilon(0.05));
    }
  }
}

TEST_CASE("BesselBasis: value and slope bounded as r tends to 0",
          "[bessel]") {
  // g_k(r) -> n pi / r_c; g_k'(r) -> 0 for p > 1 and -3 n pi / r_c^2 for
  // p 1 (u_1'(0) = -3 / r_c); g_k'' stays finite. Below and above the radius
  // where the series of sin(a r)/r takes over, the functions agree.
  const double rc = 6.0;
  for (int p : {1, 6}) {
    for (std::size_t m : {1u, 8u, 16u}) {
      CAPTURE(p, m);
      const BesselBasis b(m, rc, p);
      for (double r : {1e-3, 1e-6, 1e-9, 1e-15, 1e-300}) {
        CAPTURE(r);
        const auto g = values(b, r), dg = values(b, r, 1),
                   ddg = values(b, r, 2);
        for (std::size_t k = 0; k < m; ++k) {
          const double a = (k + 1) * kPi / rc;
          // sin(a r)/(a r) = 1 - (a r)^2/6 + ...; u_1(d) = (1 - d)^3, whose
          // distance from 1 is below 3 d: the bound 4 d leaves room for the
          // rounding of a deviation that is 3 d itself.
          CHECK(g[k] == Approx(a).epsilon(std::max(1e-12, a * a * r * r +
                                                         (p == 1 ? 4 * r / rc
                                                                 : 0.0))));
          // h' = -a^3 r/3 + ...; u_1' = -3 (1 - r/r_c)^2 / r_c.
          const double slope = p == 1 ? -3 * a / rc : 0.0;
          CHECK(dg[k] == Approx(slope).epsilon(1e-12).margin(
                             a * a * a * r + 10 * a * r + 1e-12));
          CHECK(std::isfinite(ddg[k]));
          CHECK(std::abs(ddg[k]) < 10 * a * a * a + 100);
        }
      }
      // The series below r_s = 0.01 r_c / (pi M), the recurrence above.
      const double rs = 0.01 * rc / (kPi * m);
      for (int order : {0, 1, 2}) {
        const auto lo = values(b, rs * (1 - 1e-9), order);
        const auto hi = values(b, rs * (1 + 1e-9), order);
        for (std::size_t k = 0; k < m; ++k) {
          const double a = (k + 1) * kPi / rc;
          CHECK(lo[k] == Approx(hi[k]).epsilon(1e-8).margin(1e-8 * a * a * a));
        }
      }
    }
  }
  CHECK(values(BesselBasis(4, rc), 0.0) == std::vector<double>(4, 0.0));
}

TEST_CASE("BesselBasis: analytic derivatives against differences",
          "[bessel]") {
  const double rc = 6.0, h = 1e-6;
  for (int p : {5, 6}) {
    for (double rin : {0.0, 2.0}) {
      CAPTURE(p, rin);
      const BesselBasis b(16, rc, p, rin);
      const BesselBasis bp(16, rc + h, p, rin), bm(16, rc - h, p, rin);
      for (double r : {0.3, 1.72, 1.85, 1.99, 2.0, 2.4, 3.7, 5.2, 5.97}) {
        if (rin > 0 && r <= rin - 0.3) continue;
        CAPTURE(r);
        const auto g1 = values(b, r, 1), g2 = values(b, r, 2);
        std::vector<double> gc(16), dgc(16);
        REQUIRE(b.visit_drcut(r, [&](std::size_t k, double v, double d) {
          gc[k] = v;
          dgc[k] = d;
        }));
        for (std::size_t k = 0; k < 16; ++k) {
          const double fd1 = (values(b, r + h)[k] - values(b, r - h)[k]) / (2 * h);
          const double fd2 =
              (values(b, r + h, 1)[k] - values(b, r - h, 1)[k]) / (2 * h);
          const double fdc = (values(bp, r)[k] - values(bm, r)[k]) / (2 * h);
          const double fddc =
              (values(bp, r, 1)[k] - values(bm, r, 1)[k]) / (2 * h);
          CHECK(g1[k] == Approx(fd1).epsilon(1e-6).margin(1e-7));
          CHECK(g2[k] == Approx(fd2).epsilon(1e-6).margin(1e-6));
          CHECK(gc[k] == Approx(fdc).epsilon(1e-6).margin(1e-7));
          CHECK(dgc[k] == Approx(fddc).epsilon(1e-6).margin(1e-6));
        }
      }
    }
  }
}

TEST_CASE("BesselBasis: the factored evaluation agrees with the plain one",
          "[bessel]") {
  // visit_factored hands out s_n and n c_n with factors common to every k
  // (and the functions themselves below r_s); visit gives g_k, g_k', g_k''.
  const double rc = 6.0;
  for (std::size_t m : {1, 2, 3, 8, 16, 33}) {
    for (double rin : {0.0, 2.0}) {
      const BesselBasis b(m, rc, 6, rin);
      const double rs = 0.01 * rc / (kPi * m);
      for (double r : {0.5 * rs, 2 * rs, 0.5, 1.7 + 1e-9, 1.75, 1.9,
                       1.999999, 2.0, 2.6, 3.3, 5.0, 5.99999, 6.0 - 1e-9}) {
        if (rin > 0 && r <= rin - 0.3) continue;
        CAPTURE(m, rin, r);
        const auto g = values(b, r), dg = values(b, r, 1);
        std::vector<double> g1(m, 0.0), dg1(m, 0.0), g0(m, 0.0);
        REQUIRE(b.visit_factored<1>(r, [&](const BesselBasis::Factors &f) {
          return [&g1, &dg1, f](std::size_t k, double q, double w) {
            g1[k] = f.g * q;
            dg1[k] = f.gq * q + f.gw * w;
          };
        }));
        REQUIRE(b.visit_factored<0>(r, [&](const BesselBasis::Factors &f) {
          CHECK(f.gq == 0.0);
          CHECK(f.gw == 0.0);
          return [&g0, f](std::size_t k, double q, double w) {
            g0[k] = f.g * q;
            CHECK(w == 0.0);
          };
        }));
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

TEST_CASE("BesselBasis: the derivatives at small r against the series of "
          "sin(a r)/r",
          "[bessel]") {
  // From r_s / 2 to 150 r_s, across r_d = 0.17 r_c / (pi sqrt(M)) (17 to
  // 98 r_s for M = 1 to 33, 170 r_s for M = 100), where the closed form
  // takes over. Above r_s, the form F' s_n + F (pi/r_c) n c_n, F = u_p / r,
  // of g' cancels to -(n pi/r_c)^3 r / 3, a loss of log10(3/(n x)^2)
  // digits, x = pi r/r_c: at 2 r_s it erred by 2.5 (M = 3) to 200 (M = 33)
  // times the bound in every build, g'' alike. Below r_d the near forms
  // step the sines by their differences, as 2 cos(2x) - 2 = -4 sin^2 x:
  // with the recurrence through 2 cos(2x), whose rounding comes out in s_n
  // as n eps / (8x), M = 100, all of whose radii here lie below its r_d,
  // erred by up to 8.1 times the bound. The bounds are those of the
  // factored evaluation above: 1e-12 relative, and 1e-13 (some 450 ulp)
  // of the largest |g'| or |g''| of the basis, which hold the rounding of
  // s_n and c_n, times at most 24 in D_n (BesselBasis::dfun) below r_d;
  // the reference errs by a few ulp of long double.
  const double rc = 6.0;
  for (std::size_t m : {1, 2, 3, 8, 16, 33, 100}) {
    const BesselBasis b(m, rc, 6);
    const double rs = 0.01 * rc / (kPi * m);
    for (double f : {0.5, 2.0, 4.0, 10.0, 30.0, 45.0, 54.6, 60.0, 80.0, 99.0,
                     100.0, 101.0, 150.0}) {
      const double r = f * rs;
      CAPTURE(m, r);
      std::vector<double> g, dg, d2g;
      series_reference(m, rc, 6, r, g, dg, d2g);
      const auto v = values(b, r), d1 = values(b, r, 1), d2 = values(b, r, 2);
      std::vector<double> f1(m, 0.0);
      REQUIRE(b.visit_factored<1>(r, [&](const BesselBasis::Factors &fac) {
        return [&f1, fac](std::size_t k, double q, double w) {
          f1[k] = fac.gq * q + fac.gw * w;
        };
      }));
      double scale = 0, dscale = 0, d2scale = 0;
      for (std::size_t k = 0; k < m; ++k) {
        scale = std::max(scale, std::abs(g[k]));
        dscale = std::max(dscale, std::abs(dg[k]));
        d2scale = std::max(d2scale, std::abs(d2g[k]));
      }
      for (std::size_t k = 0; k < m; ++k) {
        CHECK(v[k] == Approx(g[k]).epsilon(1e-12).margin(1e-14 * scale));
        CHECK(d1[k] == Approx(dg[k]).epsilon(1e-12).margin(1e-13 * dscale));
        CHECK(f1[k] == Approx(dg[k]).epsilon(1e-12).margin(1e-13 * dscale));
        CHECK(d2[k] == Approx(d2g[k]).epsilon(1e-12).margin(1e-13 * d2scale));
      }
    }
  }
}

TEST_CASE("BesselBasis: the inner switch, 0 at and below r_0, C^3 at r_0 "
          "and r_in",
          "[bessel]") {
  const double rin = 2.0, r0 = rin - BesselBasis::kSwitchWidth;
  const BesselBasis b(12, 6.0, 6, rin), plain(12, 6.0);
  CHECK(b.switched());
  CHECK(b.r0() == Approx(r0));
  CHECK(values(b, r0)[5] == 0.0);
  CHECK(values(b, r0 - 0.2)[5] == 0.0);
  CHECK_FALSE(b.visit<0>(r0, [](std::size_t, double, double, double) {}));
  // At and above r_in the switched functions are the plain ones.
  for (double r : {2.0, 2.7, 4.4})
    for (int order : {0, 1, 2}) {
      const auto s = values(b, r, order), u = values(plain, r, order);
      for (std::size_t k = 0; k < 12; ++k) CHECK(s[k] == u[k]);
    }
  for (std::size_t k : {0u, 4u, 11u}) {
    const double qa = values(b, r0 + 1e-4)[k] / 1e-16;
    const double qc = values(b, r0 + 1e-5)[k] / 1e-20;
    CHECK(std::abs(qc) > 1e-6);
    CHECK(qa == Approx(qc).epsilon(0.05));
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

TEST_CASE("D2_Bessel: the basis times the cutoff, forces, the exponent from "
          "PENV2B and refusals",
          "[bessel]") {
  Context c = bessel_context(8, 6.0);
  std::unique_ptr<tadah::models::D2_Base> made(
      tadah::core::factory<tadah::models::D2_Base, const Context &>(
          "D2_Bessel", c));
  REQUIRE(made);
  CHECK(made->label() == "D2_Bessel");
  CHECK(made->size() == 8);

  for (const std::string cut : {"Cut_Dummy", "Cut_Cos"}) {
    for (double rin : {0.0, 2.0}) {
      CAPTURE(cut, rin);
      std::vector<std::pair<std::string, double>> extra;
      if (rin > 0) extra.push_back({"RIN2B", rin});
      D2_Bessel d(bessel_context(8, 6.0, cut, extra));
      CHECK(d.bessel_basis().rin() == rin);
      double radius = 6.0;
      std::unique_ptr<tadah::models::Cut_Base> fc(
          tadah::core::factory<tadah::models::Cut_Base, double &>(cut,
                                                                  radius));
      for (double r : {1e-4, 0.8, 1.6, 1.8, 2.5, 4.4, 5.99, 6.0, 6.3}) {
        CAPTURE(r);
        const auto a = aed_of(d, r);
        const auto g = values(d.bessel_basis(), r);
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
          if (r < 1e-3) continue;  // r - h below 0
          CHECK(fd(k, 0) == Approx((ap[k] - am[k]) / (2 * h)).margin(1e-7));
          CHECK(both(k) == Approx(a[k]).epsilon(1e-15).margin(1e-300));
          CHECK(both_fd(k, 0) ==
                Approx(fd(k, 0)).epsilon(1e-15).margin(1e-300));
        }
      }
    }
  }

  // The exponent: 6 without PENV2B, else its value.
  CHECK(D2_Bessel(bessel_context(8, 6.0)).bessel_basis().exponent() == 6);
  D2_Bessel d5(bessel_context(8, 6.0, "Cut_Dummy", {{"PENV2B", 5}}));
  CHECK(d5.bessel_basis().exponent() == 5);
  const auto a5 = aed_of(d5, 3.3), g5 = values(BesselBasis(8, 6.0, 5), 3.3);
  for (std::size_t k = 0; k < 8; ++k) CHECK(a5[k] == g5[k]);

  CHECK_THROWS_WITH(D2_Bessel(bessel_context(0, 6.0)),
                    Catch::Contains("whole number M of functions"));
  for (double p : {0.0, 17.0})
    CHECK_THROWS_WITH(
        D2_Bessel(bessel_context(8, 6.0, "Cut_Dummy", {{"PENV2B", p}})),
        Catch::Contains("takes one PENV2B value") &&
            Catch::Contains("from 1 to 16"));
  CHECK_THROWS_WITH(
      D2_Bessel(bessel_context(8, 6.0, "Cut_Dummy", {{"RIN2B", 6.5}})),
      Catch::Contains("below its RCUT2B"));
}

TEST_CASE("D2_Bessel: derivatives with respect to RCUT2B against "
          "differences",
          "[bessel]") {
  const double rc = 5.5, h = 1e-6;
  for (const std::string cut : {"Cut_Dummy", "Cut_Cos"}) {
    for (double rin : {0.0, 2.1}) {
      std::vector<std::pair<std::string, double>> extra;
      if (rin > 0) extra.push_back({"RIN2B", rin});
      D2_Bessel d(bessel_context(12, rc, cut, extra));
      D2_Bessel dp(bessel_context(12, rc + h, cut, extra));
      D2_Bessel dm(bessel_context(12, rc - h, cut, extra));
      CHECK(d.depends_on("RIN2B", -1) == (rin > 0));
      for (double r : {0.9, 1.9, 2.05, 3.0, 4.7, 5.45}) {
        CAPTURE(cut, rin, r);
        aed_type dd(d.size());
        fd_type dfd(d.size()), fp(d.size()), fm(d.size());
        dd.set_zero();
        dfd.set_zero();
        fp.set_zero();
        fm.set_zero();
        REQUIRE(d.calc_dDdtheta("RCUT2B", -1, 73, 73, r, r * r, dd));
        REQUIRE(d.calc_dXijdri_dtheta("RCUT2B", -1, 73, 73, r, r * r, dfd));
        CHECK_FALSE(d.calc_dDdtheta("RIN2B", -1, 73, 73, r, r * r, dd));
        CHECK_FALSE(d.calc_dDdtheta("PENV2B", -1, 73, 73, r, r * r, dd));
        const auto ap = aed_of(dp, r), am = aed_of(dm, r);
        dp.calc_dXijdri(73, 73, r, r * r, fp);
        dm.calc_dXijdri(73, 73, r, r * r, fm);
        for (std::size_t k = 0; k < 12; ++k) {
          CHECK(dd(k) == Approx((ap[k] - am[k]) / (2 * h)).margin(1e-7));
          CHECK(dfd(k, 0) ==
                Approx((fp(k, 0) - fm(k, 0)) / (2 * h)).margin(1e-6));
        }
      }
    }
  }
}

TEST_CASE("D2_Bessel: a regression fit against the reference", "[bessel]") {
  // The least-squares fit of a Morse curve on 40 distances in [2.05, 5.95]
  // by M 8 functions (r_c 6, p 6, no switch), and its values at five
  // distances, from the normal equations in 50-digit decimal arithmetic
  // (RMS error 0.009033793664681357).
  D2_Bessel d(bessel_context(8, 6.0));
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
  // The normal matrix is symmetric positive definite (condition number
  // about 3e5): Gaussian elimination without pivoting is stable here.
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
  CHECK(std::sqrt(sq / n) == Approx(0.009033793664681357).epsilon(1e-9));
  const std::vector<double> at = {2.2, 3.0, 3.7, 4.4, 5.2};
  const std::vector<double> ref = {0.5993988419880693, -0.49453266972011967,
                                   -0.2932023665741358, -0.12734352032566393,
                                   -0.04613847671531857};
  for (std::size_t i = 0; i < at.size(); ++i) {
    const auto g = aed_of(d, at[i]);
    double v = 0;
    for (std::size_t k = 0; k < m; ++k) v += wts[k] * g[k];
    CHECK(v == Approx(ref[i]).epsilon(1e-10));
  }
}

TEST_CASE("D2_Bessel: its text gives M", "[bessel]") {
  const auto *t = tadah::models::descriptor_text("D2_Bessel");
  REQUIRE(t);
  CHECK(t->params.at(0).names.at(0) == "M");
  CHECK(tadah::models::descriptor_help("D2_Bessel")
            .find("TYPE2B D2_Bessel M <EL1> <EL2>") != std::string::npos);
  for (const char *name : {"DM_BSPS_SQ", "DM_BSOW_Blip"}) {
    const auto *mt = tadah::models::descriptor_text(name);
    REQUIRE(mt);
    CHECK(mt->params.at(1).names.at(0) == "M");
  }
}

TEST_CASE("DM_BSPS and DM_BSOW: the densities of the Bessel functions",
          "[bessel]") {
  for (const std::string name : {"DM_BSPS_SQ", "DM_BSOW_SQ"}) {
    for (const std::string extra : {"", "PENVMB 5\nRINMB 2.2\n"}) {
      CAPTURE(name, extra);
      Context c = parse("INIT2B false\nINITMB true\nTYPEMB " + name +
                        " 0 5 Ta Ta\nRCTYPEMB Cut_Dummy\nRCUTMB 5.0\n" +
                        extra);
      tadah::models::DC_Selector sel(c);
      REQUIRE(sel.dmb->label() == name);
      CHECK(sel.dmb->size() == 5);
      CHECK_FALSE(sel.dmb->basis_kind().has_value());
      CHECK(sel.dmb->depends_on("RINMB", -1) == !extra.empty());
      const BesselBasis b = extra.empty() ? BesselBasis(5, 5.0)
                                          : BesselBasis(5, 5.0, 5, 2.2);
      for (double r : {0.9, 1.8, 2.0, 3.3, 4.9}) {
        tadah::core::rho_type rho;
        sel.dmb->init_rhoi(rho);
        sel.dmb->calc_rho(73, 73, r, r * r, tadah::core::Vec3d(r, 0, 0),
                          rho);
        const auto g = values(b, r);
        for (std::size_t k = 0; k < 5; ++k)
          CHECK(rho(k) == Approx(g[k]).epsilon(1e-13).margin(1e-300));
      }
    }
  }
  CHECK_THROWS_WITH(tadah::models::DC_Selector(parse(
                        "INIT2B false\nINITMB true\nTYPEMB DM_BSPS_SQ 0 5 "
                        "Ta Ta\nRCTYPEMB Cut_Dummy\nRCUTMB 5.0\n"
                        "RINMB 5.2\n")),
                    Catch::Contains("below its RCUTMB"));
  CHECK_THROWS_WITH(tadah::models::DC_Selector(parse(
                        "INIT2B false\nINITMB true\nTYPEMB DM_BSPS_SQ 0 5 "
                        "Ta Ta\nRCTYPEMB Cut_Dummy\nRCUTMB 5.0\n"
                        "PENVMB 0\n")),
                    Catch::Contains("takes one PENVMB value"));
}

TEST_CASE("DM_Embed BASIS Bessel and Poly4: the derivative of the density "
          "with respect to RADIUS",
          "[bessel]") {
  // Field 'r' of the density: the derivative of the value and of the slope
  // with respect to RADIUS, the radius of the functions, against central
  // differences of densities of RADIUS 5.5 -+ h.
  for (const std::string density :
       {"BASIS Bessel\nFORM SIGNED\nAMPLITUDES 0.5 -0.2 0.1 0.05\n",
        "BASIS Bessel\nFORM SIGNED\nPENV 5\nINNER 1.9\n"
        "AMPLITUDES 0.5 -0.2 0.1 0.05\n",
        "BASIS Poly4\nFORM SIGNED\nINNER 1.9\n"
        "AMPLITUDES 0.5 -0.2 0.1 0.05\n"}) {
    CAPTURE(density);
    const double h = 1e-6;
    auto evaluator = [&](const std::string &radius) {
      std::string text = bessel_block(density);
      const std::string key = "RADIUS 5.5";
      text.replace(text.find(key), key.size(), "RADIUS " + radius);
      const auto specs = tadah::models::embed_specs(parse(text));
      REQUIRE(specs.size() == 1);
      return tadah::models::EmbedEvaluator(specs[0]);
    };
    const auto ev = evaluator("5.5");
    const auto up = evaluator("5.500001");
    const auto down = evaluator("5.499999");
    for (double q : {2.0, 2.6, 4.0, 5.3}) {
      CAPTURE(q);
      const auto j = ev.density(q, 'r', 0);
      CHECK(j.value == Approx((up.density(q).value - down.density(q).value) /
                              (2 * h))
                           .epsilon(1e-6).margin(1e-8));
      CHECK(j.deriv == Approx((up.density(q).deriv - down.density(q).deriv) /
                              (2 * h))
                           .epsilon(1e-6).margin(1e-8));
    }
    CHECK(ev.density(5.5, 'r', 0).value == 0.0);
  }
}

TEST_CASE("DM_Embed BASIS Bessel: the density, its derivatives and "
          "refusals",
          "[bessel]") {
  for (const bool switched : {true, false}) {
    CAPTURE(switched);
    const std::string density =
        switched ? "BASIS Bessel\nFORM SIGNED\nPENV 5\nINNER 1.9\n"
                   "AMPLITUDES 0.5 -0.2 0.1 0.05\n"
                 : "BASIS Bessel\nFORM SIGNED\nAMPLITUDES 0.5 -0.2 0.1 "
                   "0.05\n";
    const auto specs = tadah::models::embed_specs(parse(bessel_block(density)));
    REQUIRE(specs.size() == 1);
    CHECK(specs[0].density.exponent == (switched ? 5 : 6));
    const tadah::models::EmbedEvaluator ev(specs[0]);
    const BesselBasis b = switched ? BesselBasis(4, 5.5, 5, 1.9)
                                   : BesselBasis(4, 5.5);
    const std::vector<double> a = {0.5, -0.2, 0.1, 0.05};
    const double h = 1e-6;
    for (double q : {0.8, 1.65, 2.0, 2.6, 4.0, 5.45}) {
      CAPTURE(q);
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
    if (switched) CHECK(ev.density(1.55).value == 0.0);

    // The block as it is written back reads the same.
    const auto again = tadah::models::embed_specs(
        parse("INIT2B false\nINITMB true\n" + [&] {
          std::string t;
          for (const auto &l : tadah::models::embed_block(specs[0]).lines)
            t += l + "\n";
          return t;
        }()));
    REQUIRE(again.size() == 1);
    CHECK(again[0].density.basis == tadah::models::EmbedBasis::Bessel);
    CHECK(again[0].density.inner == (switched ? 1.9 : 0.0));
    CHECK(again[0].density.exponent == (switched ? 5 : 6));
    CHECK(again[0].density.amplitudes == a);
  }

  // Its amplitudes are its parameters; it has no centres or widths.
  tadah::models::DC_Selector sel(parse(bessel_block()));
  CHECK(sel.dmb->depends_on("TA.DENSITY.AMPLITUDES", 4));
  CHECK_FALSE(sel.dmb->depends_on("TA.DENSITY.CENTRES", 1));
  CHECK_FALSE(sel.dmb->depends_on("TA.DENSITY.ETA", 1));

  auto refused = [](const std::string &text, const std::string &why) {
    CHECK_THROWS_WITH(tadah::models::embed_specs(parse(text)),
                      Catch::Contains(why));
  };
  refused(bessel_block("BASIS Bessel\nFORM NONNEG\nAMPLITUDES 0.5 0.2\n"),
          "BASIS Bessel requires FORM SIGNED");
  refused(bessel_block("BASIS Bessel\nFORM SIGNED\nAMPLITUDES 0.5 0.2\n",
                       "Cut_Poly"),
          "BASIS Bessel requires CUTOFF TYPE NONE");
  refused(bessel_block("BASIS Bessel\nFORM SIGNED\nINNER 5.6\n"
                       "AMPLITUDES 0.5 0.2\n"),
          "INNER below RADIUS");
  refused(bessel_block("BASIS Bessel\nFORM SIGNED\nPENV 17\n"
                       "AMPLITUDES 0.5 0.2\n"),
          "PENV requires one whole number from 1 to 16");
  refused(bessel_block("BASIS Bessel\nFORM SIGNED\nCENTRES 1 2\n"
                       "AMPLITUDES 0.5 0.2\n"),
          "CENTRES is not read by BASIS Bessel");
  refused(bessel_block("BASIS Bessel\nFORM SIGNED\nAMPLITUDES 0.5\n",
                       "NONE", "Bessel"),
          "is a density basis");
  refused(bessel_block("BASIS Blip5\nFORM SIGNED\nCENTRES 2 3\nETA 2 2\n"
                       "PENV 6\nAMPLITUDES 0.5 0.2\n"),
          "unknown or inactive field DENSITY.PENV");
}

TEST_CASE("D2_Bessel, DM_BSPS and DM_Embed BASIS Bessel: a potential file "
          "reads back the same descriptors",
          "[bessel][persistence]") {
  // The keys of the architecture (PENV2B, RIN2B, PENVMB, RINMB, the block's
  // PENV and INNER) are written into the potential and read back; at full
  // precision the descriptors of the copy give the same values.
  const std::vector<std::string> texts = {
      "INIT2B true\nINITMB false\nTYPE2B D2_Bessel 6 Ta Ta\n"
      "RCTYPE2B Cut_Dummy\nRCUT2B 5.3\nPENV2B 5\nRIN2B 2.1\n",
      "INIT2B false\nINITMB true\nTYPEMB DM_BSPS_SQ 1 5 Ta Ta\n"
      "RCTYPEMB Cut_Dummy\nRCUTMB 5.0\nPENVMB 7\nRINMB 2.2\n",
      bessel_block()};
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

// Pins the smoothness order of each Bessel form (cutoffs.h): every function
// ends at its radius with a zero of order 4, so that under Cut_Dummy (a
// step, a zero of order 0) it is C^3 there, and the check of each model
// built (warn_below_c3) gives no warning, with an inner switch or without;
// across the inner junction of Cut_CosS (C^1 at RCUT - 1) it warns.
// Before the change: no such descriptor or density.
TEST_CASE("D2_Bessel, DM_BSPS, DM_BSOW and DM_Embed BASIS Bessel: C^3 under "
          "Cut_Dummy, no smoothness warning",
          "[bessel][smoothness]") {
  using tadah::models::SmoothnessFinding;
  CHECK(BesselBasis::kOrder == 3);
  CHECK(BesselBasis::kEdgeZero == 4);
  CHECK(tadah::models::BesselRadial::order == BesselBasis::kOrder);
  CHECK(tadah::models::BesselRadial::edge_zero == BesselBasis::kEdgeZero);
  const auto o = tadah::models::embed_basis_orders(
      tadah::models::EmbedBasis::Bessel);
  CHECK(o.order == BesselBasis::kOrder);
  CHECK(o.edge_zero == BesselBasis::kEdgeZero);

  auto two_body = [](const std::string &cut, const std::string &extra) {
    return "INIT2B true\nINITMB false\nTYPE2B D2_Bessel 6 Ta Ta\nRCTYPE2B " +
           cut + "\nRCUT2B 5.3\n" + extra;
  };
  auto many_body = [](const std::string &name, const std::string &cut,
                      const std::string &extra) {
    return "INIT2B false\nINITMB true\nTYPEMB " + name +
           " 0 5 Ta Ta\nRCTYPEMB " + cut + "\nRCUTMB 5.0\n" + extra;
  };
  auto findings = [](const tadah::models::DC_Selector &s) {
    std::vector<SmoothnessFinding> out;
    s.d2b->smoothness_findings(out);
    s.dmb->smoothness_findings(out);
    return out;
  };
  for (const std::string &text :
       {two_body("Cut_Dummy", ""), two_body("Cut_Dummy", "RIN2B 2.1\n"),
        many_body("DM_BSPS_SQ", "Cut_Dummy", ""),
        many_body("DM_BSOW_SQ", "Cut_Dummy", "RINMB 2.2\n"), bessel_block(),
        bessel_block("BASIS Bessel\nFORM SIGNED\nAMPLITUDES 0.5 0.2\n")}) {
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
       {two_body("Cut_CosS", ""), many_body("DM_BSPS_SQ", "Cut_CosS", "")}) {
    CAPTURE(text);
    tadah::models::DC_Selector sel(parse(text));
    const auto f = findings(sel);
    REQUIRE(f.size() == 1u);
    CHECK_THAT(f[0].text, Catch::Contains("C^1 at its inner radius") &&
                              Catch::Contains("functions do not vanish"));
  }
}

// Pins: under CUTOFF TYPE NONE the radius a fit derives for a DM_Embed
// density, the end of its last support, is RADIUS for a Bessel density,
// whose functions end there and which has no centres.
// Before the change: no such density.
TEST_CASE("DM_Embed BASIS Bessel: the radius a fit derives under TYPE NONE "
          "is its RADIUS",
          "[bessel]") {
  Context c = parse(bessel_block());
  const auto specs = tadah::models::embed_specs(c);
  REQUIRE(specs.size() == 1u);
  CHECK(tadah::models::embed_basis_of_radius(specs[0].density.basis));
  CHECK(tadah::models::embed_density_end(specs[0]) == 5.5);
  CHECK(tadah::models::derive_embed_radii(c).empty());
  CHECK(tadah::models::embed_specs(c)[0].radius == 5.5);
}
