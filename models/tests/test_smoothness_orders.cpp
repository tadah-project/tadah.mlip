// SPDX-License-Identifier: LGPL-2.1-or-later
// test_smoothness_orders.cpp
//
// The order of continuity of each form, measured from the code's own
// functions, against the order the code states for it (cutoffs.h): the
// zero of every registered cutoff at r_c (Cut_Base::zero_order) and its
// order at an inner junction (junction_order), the bases at their knots
// and the zeros at the ends of their supports (basis_traits, knot_order,
// smoothness::integrated for an integrated bump), the DM_Embed kernels
// (embed_basis_orders) and envelopes (embed_envelope_order), and the
// splines of a setfl table at their points (EAMSetflIO::spline_order).
//
// Method: on each side of a point x0 the function is sampled at 64 points
// of (x0, x0 +- delta] and a polynomial of degree 10 in (x - x0)/delta is
// fitted by least squares; the derivative of order k from that side is
// k! c_k (+-1/delta)^k. The function is C^k at x0 when the jumps of orders
// 0 to k are below the noise of the fit and the jump of order k + 1 is not;
// orders up to 4 are told apart, so a stated order above 4 is compared as 4.
// The order m of a zero at x0, approached from below, is
// log2(f(x0 - 2h) / f(x0 - h)), rounded; a zero below 1e-300 at x0 - h, or an
// m above 12, is a zero of every order.
#include "catch2/catch.hpp"

#include <tadah/core/registry.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/basis_kind.h>
#include <tadah/models/descriptors/d_basis_functions.h>
#include <tadah/models/descriptors/dm/embed_kernel.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/eam/eam_setfl_io.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace tadah::models;
using Fn = std::function<double(double)>;

namespace {

constexpr int kMax = 4;  // the highest order the fit tells apart

/* One-sided derivatives of orders 0..kMax of @p f at @p x0, from the side
 * @p s (+1 right, -1 left), by a least-squares polynomial (Householder QR in
 * long double). */
std::array<double, kMax + 1> one_sided(const Fn &f, double x0, int s,
                                       double delta) {
  const int N = 64, D = 10;
  std::vector<std::vector<long double>> A(N, std::vector<long double>(D + 1));
  std::vector<long double> b(N);
  for (int i = 0; i < N; ++i) {
    const long double u = (long double)(i + 1) / N;
    long double p = 1;
    for (int j = 0; j <= D; ++j) {
      A[i][j] = p;
      p *= u;
    }
    b[i] = f(x0 + s * delta * (double)u);
  }
  for (int j = 0; j <= D; ++j) {
    long double nrm = 0;
    for (int i = j; i < N; ++i) nrm += A[i][j] * A[i][j];
    nrm = std::sqrt(nrm);
    const long double alpha = A[j][j] > 0 ? -nrm : nrm;
    std::vector<long double> v(N, 0);
    for (int i = j; i < N; ++i) v[i] = A[i][j];
    v[j] -= alpha;
    long double vv = 0;
    for (int i = j; i < N; ++i) vv += v[i] * v[i];
    if (vv == 0) continue;
    for (int k = j; k <= D; ++k) {
      long double d = 0;
      for (int i = j; i < N; ++i) d += v[i] * A[i][k];
      d = 2 * d / vv;
      for (int i = j; i < N; ++i) A[i][k] -= d * v[i];
    }
    long double d = 0;
    for (int i = j; i < N; ++i) d += v[i] * b[i];
    d = 2 * d / vv;
    for (int i = j; i < N; ++i) b[i] -= d * v[i];
  }
  std::vector<long double> c(D + 1);
  for (int j = D; j >= 0; --j) {
    long double t = b[j];
    for (int k = j + 1; k <= D; ++k) t -= A[j][k] * c[k];
    c[j] = t / A[j][j];
  }
  std::array<double, kMax + 1> out{};
  long double fact = 1;
  for (int k = 0; k <= kMax; ++k) {
    if (k > 0) fact *= k;
    out[k] = (double)(fact * c[k] * std::pow((long double)s / delta, k));
  }
  return out;
}

/* The measured k of C^k of @p f at @p x0 (-1: the value jumps; kMax: kMax
 * or more). */
int continuity(const Fn &f, double x0, double delta) {
  const auto L = one_sided(f, x0, -1, delta), R = one_sided(f, x0, +1, delta);
  double maxabs = 0;
  for (int i = -64; i <= 64; ++i)
    if (i) maxabs = std::max(maxabs, std::fabs(f(x0 + delta * i / 64.0)));
  for (int k = 0; k <= kMax; ++k) {
    const double scale = std::max(std::fabs(L[k]), std::fabs(R[k]));
    const double floor_k = 1e-9 * maxabs * std::pow(10.0 / delta, k);
    const double tol = std::max(floor_k, (k <= 2 ? 1e-6 : 1e-4) * scale);
    if (std::fabs(R[k] - L[k]) > tol) return k - 1;
  }
  return kMax;
}

/* The measured order of the zero of @p f at @p x0, from below. */
int zero_order_below(const Fn &f, double x0, double h) {
  const double a = std::fabs(f(x0 - h)), b = std::fabs(f(x0 - 2 * h));
  if (a < 1e-300) return smoothness::infinite;
  const double m = std::log2(b / a);
  if (m > 12) return smoothness::infinite;
  return static_cast<int>(std::lround(m));
}

/* A stated order as the fit can tell it. */
int capped(int order) { return std::min(order, kMax); }

/* A DM_Embed specification with one density function of @p basis (centre
 * 2, eta 1; @p degree for Knot5) in @p form under Cut_PT at 10, and one
 * embedding function of @p embedding (centre 1, eta 1) with @p envelope at
 * the density 1. */
EmbedSpec embed_spec(EmbedBasis basis, RhoForm form, int degree,
                     EmbedBasis embedding, EmbedEnvelope envelope) {
  EmbedSpec s;
  s.id = "t";
  s.pairs = {"Ta", "Ta"};
  s.density.basis = basis;
  s.density.centres = {2.0};
  s.density.scales = {1.0};
  s.density.amplitudes = {1.0};
  if (basis == EmbedBasis::Knot5) s.density.degrees = {degree};
  s.embedding.basis = embedding;
  s.embedding.centres = {1.0};
  s.embedding.scales = {1.0};
  if (embedding == EmbedBasis::Knot5) s.embedding.degrees = {degree};
  s.form = form;
  s.cutoff = "Cut_PT";
  s.radius = 10.0;
  s.envelope = envelope;
  s.envelope_cutoff = 1.0;
  return s;
}

}  // namespace

/* Pins: for every registered cutoff (the registry, so that a cutoff added
 * later is checked too) at r_c = 5, the order of its zero at r_c measured
 * from calc() (of 1 - calc() for an inverse envelope) equals zero_order();
 * its measured order of continuity at r_c is zero_order() - 1; at an inner
 * junction (Cut_CosS, Cut_PolyS: r_c - 1) its measured order equals
 * junction_order(). Expected: Cut_Dummy 0, Cut_Cos and Cut_CosS 2, Cut_Poly,
 * Cut_PolyS and Cut_Tanh 3, Cut_Poly7 4, Cut_PT a zero of every order, the
 * envelope Cut_SinInv 2; junctions Cut_CosS C^1, Cut_PolyS C^2.
 * Before the fix: does not compile (no zero_order). */
TEST_CASE("each cutoff has the stated order of its zero at r_c and at its "
          "inner junction",
          "[smoothness][cutoff]") {
  const double rc = 5.0;
  const auto names = tadah::core::Registry<Cut_Base, double &>::names();
  REQUIRE(names.size() >= 8);
  for (const std::string &name : names) {
    INFO(name);
    double r = rc;
    std::unique_ptr<Cut_Base> c(
        tadah::core::factory<Cut_Base, double &>(name, r));
    const bool inverse = c->kind() == Cut_Base::Kind::Inverse;
    Fn f = [&](double x) {
      const double v = c->calc(x);
      return inverse ? 1.0 - v : v;
    };
    CHECK(zero_order_below(f, rc, 1e-3) == c->zero_order());
    const int at_rc = c->zero_order() >= smoothness::infinite
                          ? kMax
                          : capped(c->zero_order() - 1);
    CHECK(continuity(f, rc, name == "Cut_PT" ? 0.05 : 0.2) == at_rc);
    const double rj = c->inner_junction();
    if (rj > 0.0) {
      CHECK(rj == Approx(rc - 1.0));
      CHECK(continuity(f, rj, 0.2) == capped(c->junction_order()));
    } else {
      CHECK(c->junction_order() >= smoothness::infinite);
    }
  }
}

/* Pins: each basis of x_c = eta (r - c) has, at every knot and edge of its
 * support, the measured order basis_traits().order (Blip 2, Blip5 4, the
 * Gaussian no knot), a knot function of degree d knot_order(d) = d - 1, an
 * integrated bump (MONOTONE density) one more (SB 3, SB5 5); and at the
 * end of its support a zero of order edge_zero (Blip 3, Blip5 5, knots d,
 * SB 4, SB5 6).
 * Before the fix: does not compile (no order or edge_zero in BasisTraits). */
TEST_CASE("each basis has the stated order at its knots and at the end of "
          "its support",
          "[smoothness][basis]") {
  struct Case {
    const char *name;
    Fn f;
    std::vector<double> knots;
    int order;
    double end;  // the end of the support, from below
    int edge_zero;
  };
  const BasisTraits blip = basis_traits(BasisKind::Blip);
  const BasisTraits blip5 = basis_traits(BasisKind::Blip5);
  const BasisTraits knot = basis_traits(BasisKind::Knot5);
  const std::vector<Case> cases = {
      {"B", [](double x) { return B(x); }, {-2, -1, 0, 1, 2}, blip.order, 2.0,
       blip.edge_zero},
      {"B5", [](double x) { return B5(x); }, {-3, -2, -1, 0, 1, 2, 3},
       blip5.order, 3.0, blip5.edge_zero},
      {"K5L", [](double x) { return K5L(x); }, {0}, knot.order, 0.0,
       knot.edge_zero},
      {"K5L of degree 5", [](double x) { return K5L(x); }, {0}, knot_order(5),
       0.0, 5},
      {"K3L of degree 3", [](double x) { return K3L(x); }, {0}, knot_order(3),
       0.0, 3},
      {"SB", [](double x) { return SB(x); }, {-2, -1, 0, 1, 2},
       smoothness::integrated(blip.order), 2.0,
       smoothness::integrated(blip.edge_zero)},
      {"SB5", [](double x) { return SB5(x); }, {-3, -2, -1, 0, 1, 2, 3},
       smoothness::integrated(blip5.order), 3.0,
       smoothness::integrated(blip5.edge_zero)},
  };
  for (const Case &k : cases) {
    INFO(k.name);
    int lowest = kMax;
    for (double x : k.knots) lowest = std::min(lowest, continuity(k.f, x, 0.2));
    CHECK(lowest == capped(k.order));
    CHECK(zero_order_below(k.f, k.end, 1e-3) == k.edge_zero);
  }
  /* The Gaussian has no knot: C^inf (as far as the fit tells) anywhere. */
  CHECK(basis_traits(BasisKind::Gaussian).order == smoothness::infinite);
  for (double x : {-1.0, 0.0, 1.0})
    CHECK(continuity([](double y) { return G(y, 1.0, 0.0); }, x, 0.2) == kMax);
}

/* Pins: each DM_Embed density kernel (EmbedEvaluator::density_atom, centre
 * 2, eta 1), plain and integrated (MONOTONE), has at its knots and edges
 * the measured order embed_basis_orders().order (integrated: one more), and
 * at the end of its support a zero of order edge_zero (integrated: one
 * more): Blip 2 and 3, Blip5 4 and 5, Knot5 of degree 3 2 and 3, of degree
 * 5 4 and 5, WendlandC2 2 (at its centre) and 4, WendlandC4 4 and 6, the
 * Gaussian no knot. Each envelope, on a Gaussian embedding function
 * (EmbedEvaluator::embedding), has at its CUTOFF the measured order
 * embed_envelope_order(): SinInv 1, Smoothstep2 2, Smoothstep4 4, OFF none.
 * Before the fix: does not compile (no embed_basis_orders). */
TEST_CASE("each DM_Embed kernel and envelope has the stated order",
          "[smoothness][dm_embed]") {
  struct Kernel {
    EmbedBasis basis;
    int degree;
    std::vector<double> knots;  // in units of 1/eta from the centre
    double end;                 // the end of the support, from the centre
  };
  const std::vector<Kernel> kernels = {
      {EmbedBasis::Blip, 5, {-2, -1, 0, 1, 2}, 2},
      {EmbedBasis::Blip5, 5, {-3, -2, -1, 0, 1, 2, 3}, 3},
      {EmbedBasis::Knot5, 3, {0}, 0},
      {EmbedBasis::Knot5, 5, {0}, 0},
      {EmbedBasis::WendlandC2, 5, {-1, 0, 1}, 1},
      {EmbedBasis::WendlandC4, 5, {-1, 0, 1}, 1},
      {EmbedBasis::Gaussian, 5, {-1, 0, 1}, 0},
  };
  for (const Kernel &k : kernels) {
    for (RhoForm form : {RhoForm::Signed, RhoForm::Monotone}) {
      const bool monotone = form == RhoForm::Monotone;
      if (monotone && k.basis == EmbedBasis::Knot5) continue;  // refused
      INFO(embed_basis_name(k.basis) << " degree " << k.degree
                                     << (monotone ? " MONOTONE" : ""));
      const EmbedEvaluator e(embed_spec(k.basis, form, k.degree,
                                        EmbedBasis::Gaussian,
                                        EmbedEnvelope::Off));
      Fn f = [&](double q) { return e.density_atom(0, q).value; };
      const EmbedBasisOrders o = embed_basis_orders(k.basis, k.degree);
      const int order = monotone ? smoothness::integrated(o.order) : o.order;
      int lowest = kMax;
      for (double x : k.knots)
        lowest = std::min(lowest, continuity(f, 2.0 + x, 0.2));
      CHECK(lowest == capped(order));
      if (k.basis != EmbedBasis::Gaussian)
        CHECK(zero_order_below(f, 2.0 + k.end, 1e-3) ==
              (monotone ? smoothness::integrated(o.edge_zero) : o.edge_zero));
    }
  }
  for (EmbedEnvelope env : {EmbedEnvelope::SinInv, EmbedEnvelope::Smoothstep2,
                            EmbedEnvelope::Smoothstep4, EmbedEnvelope::Off}) {
    // With an envelope, the embedding G = exp(-1e-12 q^2), 1 to 1e-10 near
    // the CUTOFF: the embedding function is the envelope there. Without
    // one, G = exp(-(q - 1)^2), smooth.
    EmbedSpec spec = embed_spec(EmbedBasis::Blip5, RhoForm::Signed, 5,
                                EmbedBasis::Gaussian, env);
    if (env != EmbedEnvelope::Off) {
      spec.embedding.centres = {0.0};
      spec.embedding.scales = {1e-12};
    }
    const EmbedEvaluator e(spec);
    Fn f = [&](double q) { return e.embedding(0, q).value; };
    INFO("envelope " << static_cast<int>(env));
    CHECK(continuity(f, 1.0, 0.2) == capped(embed_envelope_order(env)));
  }
}

/* Pins: a spline of a setfl table (EAMSetflIO::gen_spline, the tables of
 * D2_EAM and DM_EAM), of a smooth function on points 0.25 apart, has at
 * its points the measured order EAMSetflIO::spline_order, C^1: its second
 * derivative jumps there.
 * Before the fix: does not compile (no spline_order). */
TEST_CASE("a spline of a setfl table has the stated order at its points",
          "[smoothness][eam]") {
  const int n = 40;
  const double dx = 0.25;
  std::vector<double> f(n);
  for (int i = 0; i < n; ++i) {
    const double x = i * dx;
    f[i] = std::sin(1.3 * x) + 0.3 * x * x;
  }
  std::vector<std::vector<double>> spline(n + 1, std::vector<double>(7));
  EAMSetflIO::gen_spline(n, dx, f, spline);
  Fn s = [&](double x) {
    double v = 0.0, d = 0.0;
    EAMSetflIO::eval_spline(spline, x, 1.0 / dx, n, v, d);
    return v;
  };
  for (int i : {10, 20, 30}) {
    INFO("point " << i);
    CHECK(continuity(s, i * dx, 0.2) == EAMSetflIO::spline_order);
  }
}
