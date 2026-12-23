// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_DESCRIPTORS_BESSEL_BASIS_H
#define TADAH_MODELS_DESCRIPTORS_BESSEL_BASIS_H

#include <tadah/core/context.h>
#include <tadah/core/finite.h>
#include <tadah/core/number_format.h>
#include <tadah/models/descriptors/inner_switch.h>

#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace models {

/** \brief Spherical Bessel functions of fixed frequencies times the
 *  polynomial envelope of DimeNet, with an optional C^3 inner switch
 *  (Bessel).
 *
 * \f[
 *   g_k(r) = \frac{\sin(n \pi r / r_c)}{r}\; u_p(r / r_c)\; S(r),
 *   \qquad n = k + 1,\quad k = 0, \dots, M-1,
 * \f]
 *
 * \f[
 *   u_p(d) = 1 - \frac{(p+1)(p+2)}{2} d^p + p(p+2) d^{p+1}
 *            - \frac{p(p+1)}{2} d^{p+2},
 * \f]
 *
 * with S the InnerSwitch when the basis has an inner radius, else S = 1.
 * The envelope of Klicpera et al. (DimeNet, ICLR 2020, eq. 8) has a zero
 * of order 3 at d = 1 for every p, and the sine one of order 1: each
 * \f$ g_k \f$ has a zero of order 4 at \f$ r_c \f$ (C^3 there under
 * Cut_Dummy). Without the switch \f$ g_k \f$ is analytic on
 * \f$ 0 < r < r_c \f$ and tends to \f$ n \pi / r_c \f$ as r tends to 0,
 * its slope to \f$ u_p'(0)\, n \pi / r_c^2 \f$ (0 for p > 1); with it,
 * \f$ g_k \f$ is 0 at and below \f$ r_0 = r_{in} - \Delta \f$ and C^3 at
 * \f$ r_0 \f$ and \f$ r_{in} \f$.
 *
 * All M sines come from one sine and one cosine of \f$ x = \pi r / r_c \f$
 * by the recurrence \f$ s_{n+2} = 2 \cos(2x)\, s_n - s_{n-2} \f$, the
 * cosines alike: the odd and the even n are two independent chains, which
 * halves the chain of dependent operations. Inside \f$ (0, r_c) \f$ and
 * at and above \f$ r_d = 0.17\, r_c / (\pi \sqrt{M}) \f$,
 * \f$ g_k = F s_n \f$ and \f$ g_k' = F' s_n + F (\pi / r_c)\, n c_n \f$
 * with \f$ F = u_p S / r \f$ common to every k (Factors). The two terms
 * cancel as n x tends to 0, to
 * \f$ (T' / r)\, s_n - (T / r^2)\, D_n \f$ with \f$ T = u_p S \f$ and
 * \f$ D_n = \sin(n x) - n x \cos(n x) \approx (n x)^3 / 3 \f$. The
 * rounding of \f$ 2 \cos(2x) \f$, near 2, by eps moves the recurrence's
 * s_n by about n eps / (8x), which F' = -T / r^2 carries into
 * \f$ g_k' \f$: relative to the largest \f$ |g_k'| \f$, about
 * \f$ T (M x)^3 / (3 r^2) \f$, an error of \f$ 3\, eps / (8 M^2 x^4) \f$
 * at n = M, which is 1e-13 at \f$ x = 0.17 / \sqrt{M} \f$, the radius
 * r_d. Between \f$ r_s = 0.01\, r_c / (\pi M) \f$ and \f$ r_d \f$,
 * \f$ g_k' \f$ comes from the second form, with \f$ D_n \f$ from its
 * series below n x = 1/2 (dfun()) and the sines stepped by their
 * differences (sines()). Below \f$ r_s \f$ the functions come from the
 * Taylor series of \f$ \sin(a r)/r \f$, exact to rounding there. At
 * \f$ r_d \f$ the two forms differ by the closed form's own error there,
 * some 1e-13 to 3e-13 of the largest value for M from 33 to 100. r_d
 * holds g' only: g'' of the closed form, from the same recurrence, errs
 * above r_d by more than 1e-13 of the largest |g''| for M of 16 and
 * more (1.4 times at M = 16, 4.8 at 33, 20 at 64, at 2 to 4 r_d), as
 * it did with r_d at r_c / (2 pi) or without the near forms.
 */
class BesselBasis {
public:
  /** The exponent p of the envelope when none is given. */
  static constexpr int kDefaultExponent = 6;
  /** The exponents p the basis takes. */
  static constexpr int kMinExponent = 1, kMaxExponent = 16;
  /** The width \f$ \Delta \f$ of the inner switch, in Å. */
  static constexpr double kSwitchWidth = InnerSwitch::kWidth;
  /** Order k of C^k of every function (cutoffs.h): 3, at \f$ r_0 \f$ and
   *  \f$ r_{in} \f$, the ends of the inner switch; analytic elsewhere for
   *  r > 0. */
  static constexpr int kOrder = 3;
  /** Order of the zero of every function at \f$ r_c \f$, the end of its
   *  support: 4, 1 of the sine and 3 of the envelope. */
  static constexpr int kEdgeZero = 4;

  BesselBasis() = default;

  /** \param size     the number M of functions, M >= 1
   *  \param rcut     the radius \f$ r_c > 0 \f$ where every function ends
   *  \param exponent the exponent p of the envelope, 1 to 16
   *  \param rin      the inner radius \f$ r_{in} \f$ of the switch, above
   *                  0 and below \f$ r_c \f$; 0: no switch
   *  \param width    the width \f$ \Delta > 0 \f$ of the inner switch
   *  Throws std::invalid_argument for values outside these ranges; the
   *  descriptor that reads them names its keys in its own message. */
  BesselBasis(std::size_t size, double rcut, int exponent = kDefaultExponent,
              double rin = 0, double width = kSwitchWidth)
      : rc_(rcut), p_(exponent), switched_(rin != 0) {
    if (size < 1 || !tadah::core::is_finite(rcut) || !(rcut > 0) ||
        exponent < kMinExponent || exponent > kMaxExponent ||
        !tadah::core::is_finite(rin) ||
        (switched_ && (!(rin > 0) || !(rin < rcut) || !(width > 0))))
      throw std::invalid_argument("BesselBasis: invalid size, radii or "
                                  "exponent");
    if (switched_) sw_ = InnerSwitch(rin, width);
    m_ = size;
    k_ = 3.14159265358979323846 / rc_;
    inv_rc_ = 1 / rc_;
    r_series_ = 0.01 / (k_ * static_cast<double>(m_));
    r_d_ = 0.17 / (k_ * std::sqrt(static_cast<double>(m_)));
    const double p = p_;
    a_ = (p + 1) * (p + 2) / 2;
    b_ = p * (p + 2);
    c_ = p * (p + 1) / 2;
    kenv_ = p * (p + 1) * (p + 2) / 2;
    // u_p = K int_0^u (1 - s)^(p-1) s^2 ds, u = 1 - d: the coefficients of
    // u^(j+3), K C(p-1, j) (-1)^j / (j + 3), j = 0 .. p-1.
    double binom = 1;
    ucoef_.resize(static_cast<std::size_t>(p_));
    for (int j = 0; j < p_; ++j) {
      ucoef_[j] = (j % 2 ? -1 : 1) * kenv_ * binom / (j + 3);
      binom = binom * (p_ - 1 - j) / (j + 1);
    }
  }

  std::size_t size() const { return m_; }
  double rcut() const { return rc_; }
  int exponent() const { return p_; }
  /** True when the basis has an inner switch. */
  bool switched() const { return switched_; }
  /** The inner radius \f$ r_{in} \f$; 0 without a switch. */
  double rin() const { return switched_ ? sw_.rin() : 0.0; }
  /** \f$ r_0 \f$: with a switch, every function is 0 at and below it; 0
   *  without one. */
  double r0() const { return switched_ ? sw_.r0() : 0.0; }

  /** The factors, common to every k, that give g_k and its r-derivative
   *  from q_k and w_k, the values handed out with them:
   *  g_k = g q_k and g_k' = gq q_k + gw w_k. */
  struct Factors {
    double g = 0, gq = 0, gw = 0;
  };

  /** \brief Calls make(fac) with the Factors at @p r, and the callable it
   *  returns as q(k, q_k, w_k) for k = 0 .. M-1, in order: q_k = s_n and
   *  w_k = n c_n with g = F, gq = F' and gw = F pi / r_c at and above
   *  \f$ r_d \f$; q_k = s_n and w_k = D_n with g = T / r, gq = T' / r and
   *  gw = -T / r^2 between \f$ r_s \f$ and \f$ r_d \f$; below
   *  \f$ r_s \f$, q_k = g_k and w_k = g_k' with g = 1, gq = 0 and gw = 1.
   *  w_k, gq and gw are 0 for @p Order 0. Calls nothing and returns false
   *  where every function is 0: at and above \f$ r_c \f$, at and below
   *  \f$ r_0 \f$ with a switch, at and below 0 without one. */
  template <int Order, class Make>
  bool visit_factored(double r, Make &&make) const {
    static_assert(Order == 0 || Order == 1, "BesselBasis: order 0 or 1");
    if (!inside(r)) return false;
    if (r < r_near<Order>()) return factored_near<Order>(r, make);
    double t, tr = 0, trr = 0;
    envelope<Order>(r, t, tr, trr);
    const double f = t / r;
    Factors fac;
    fac.g = f;
    if (Order >= 1) {
      fac.gq = (tr - f) / r;
      fac.gw = f * k_;
    }
    sines<Order>(r, make(fac));
    return true;
  }

  /** \brief Calls f(k, g_k, g_k', g_k'') for k = 0 .. M-1 at @p r, in order,
   *  the derivatives with respect to r up to @p Order (0, 1 or 2; the others
   *  0). Calls nothing and returns false where every function is 0 (as
   *  visit_factored()). */
  template <int Order, class F>
  bool visit(double r, F &&f) const {
    static_assert(Order >= 0 && Order <= 2, "BesselBasis: order 0, 1 or 2");
    if (!inside(r)) return false;
    if (r < r_near<Order>()) return near<Order>(r, f);
    double t, tr = 0, trr = 0;
    envelope<Order>(r, t, tr, trr);
    // g = F s_n with F = T / r: g' = F' s_n + F k n c_n and
    // g'' = F'' s_n + 2 F' k n c_n - F (k n)^2 s_n.
    const double F0 = t / r;
    const double F1 = Order >= 1 ? (tr - F0) / r : 0.0;
    const double F2 = Order >= 2 ? (trr - 2 * F1) / r : 0.0;
    const double k = k_, k2 = k_ * k_;
    sines<Order>(r, [&](std::size_t i, double s, double nc) {
      const double n = static_cast<double>(i + 1);
      f(i, F0 * s, Order >= 1 ? F1 * s + F0 * k * nc : 0.0,
        Order >= 2 ? F2 * s + 2 * F1 * k * nc - F0 * k2 * n * n * s : 0.0);
    });
    return true;
  }

  /** \brief Calls f(k, dg_k/dr_c, d(g_k')/dr_c) for k = 0 .. M-1 at @p r:
   *  the derivatives of g_k and of its r-derivative with respect to
   *  \f$ r_c \f$ at fixed \f$ r_{in} \f$ and p. Calls nothing and returns
   *  false where every function is 0. */
  template <class F>
  bool visit_drcut(double r, F &&f) const {
    if (!inside(r)) return false;
    const double d = r * inv_rc_;
    double e, ed, edd;
    envelope_d(d, e, ed, edd);
    // E = u_p(r/r_c): E_r = E_d / r_c, E_c = -(d / r_c) E_d,
    // E_rc = -(d E_dd + E_d) / r_c^2.
    const double er = ed * inv_rc_, ec = -d * ed * inv_rc_;
    const double erc = -(d * edd + ed) * inv_rc_ * inv_rc_;
    double s = 1, ds = 0, unused = 0;
    if (switched_) sw_.eval<1>(r, s, ds, unused);
    // h = sin(a r)/r, a = n k: h_c = -(a / r_c) cos(a r) and
    // h'_c = a^2 sin(a r) / r_c.
    const double x = k_ * r, s1 = std::sin(x), c1 = std::cos(x);
    double sm = 0, sn = s1, cm = 1, cn = c1;
    for (std::size_t i = 0; i < m_; ++i) {
      const double a = k_ * static_cast<double>(i + 1);
      double h, hr;
      if (r < r_series_) {
        sinc_series(a, r, h, hr);
      } else {
        h = sn / r;
        hr = (a * cn - h) / r;
      }
      const double hc = -a * inv_rc_ * cn, hrc = a * a * sn * inv_rc_;
      const double gc = hc * e + h * ec;
      f(i, gc * s,
        (hrc * e + hr * ec + hc * er + h * erc) * s + gc * ds);
      const double sp = 2 * c1 * sn - sm, cp = 2 * c1 * cn - cm;
      sm = sn;
      sn = sp;
      cm = cn;
      cn = cp;
    }
    return true;
  }

  /** \brief g_k(r) and its derivatives up to @p Order into @p g, @p dg and
   *  @p d2g (M values each; a pointer for an order above @p Order may be
   *  null); zeros where every function is 0. */
  template <int Order>
  void eval(double r, double *g, double *dg = nullptr,
            double *d2g = nullptr) const {
    if (!visit<Order>(r, [&](std::size_t k, double v, double d, double dd) {
          g[k] = v;
          if (Order >= 1) dg[k] = d;
          if (Order >= 2) d2g[k] = dd;
        })) {
      for (std::size_t k = 0; k < size(); ++k) {
        g[k] = 0;
        if (Order >= 1) dg[k] = 0;
        if (Order >= 2) d2g[k] = 0;
      }
    }
  }

private:
  double rc_ = 1, k_ = 3.14159265358979323846, inv_rc_ = 1, r_series_ = 0,
         r_d_ = 0;
  int p_ = kDefaultExponent;
  bool switched_ = false;
  std::size_t m_ = 0;
  InnerSwitch sw_;
  double a_ = 0, b_ = 0, c_ = 0, kenv_ = 0;
  std::vector<double> ucoef_;

  bool inside(double r) const {
    return r < rc_ && (switched_ ? r > sw_.r0() : r > 0);
  }

  /** Below this radius visit() and visit_factored() take near() and
   *  factored_near(): \f$ r_d \f$ for a derivative, \f$ r_s \f$ for the
   *  values alone, which do not cancel. Those two stay out of line (few
   *  pairs come so close), so that the code above r_d is laid out as
   *  without them. */
  template <int Order>
  double r_near() const {
    return Order >= 1 ? r_d_ : r_series_;
  }

  /** visit() inside the support below r_near(): the series below
   *  \f$ r_s \f$, else, with g = T h, h = s_n / r, h' = -D_n / r^2 and
   *  h'' = 2 D_n / r^3 - a^2 s_n / r, a = n k: g' = T' h + T h' and
   *  g'' = (T'' / r - (T / r) a^2) s_n + 2 (T / r^3 - T' / r^2) D_n, whose
   *  terms cancel by at most a factor 3 as r tends to 0. */
  template <int Order, class F>
  [[gnu::noinline, gnu::cold]] bool near(double r, F &&f) const {
    if (r < r_series_) {
      series<Order>(r, f);
      return true;
    }
    double t, tr = 0, trr = 0;
    envelope<Order>(r, t, tr, trr);
    const double F0 = t / r, G1 = tr / r, G2 = F0 / r;
    const double Hs = Order >= 2 ? trr / r : 0.0;
    const double Hd = Order >= 2 ? 2 * (G2 - G1) / r : 0.0;
    const double k2 = k_ * k_;
    sines<Order, true>(r, [&](std::size_t i, double s, double d) {
      const double n = static_cast<double>(i + 1);
      f(i, F0 * s, G1 * s - G2 * d,
        Order >= 2 ? (Hs - F0 * k2 * n * n) * s + Hd * d : 0.0);
    });
    return true;
  }

  /** visit_factored() inside the support below r_near(): the series below
   *  \f$ r_s \f$, else q_k = s_n and w_k = D_n with g = T / r,
   *  gq = T' / r and gw = -T / r^2. */
  template <int Order, class Make>
  [[gnu::noinline, gnu::cold]] bool factored_near(double r,
                                                  Make &&make) const {
    if (r < r_series_) {
      auto q = make(Factors{1, 0, Order >= 1 ? 1.0 : 0.0});
      series<Order>(r, [&](std::size_t k, double v, double d, double) {
        q(k, v, d);
      });
      return true;
    }
    double t, tr = 0, trr = 0;
    envelope<Order>(r, t, tr, trr);
    Factors fac;
    fac.g = t / r;
    fac.gq = tr / r;
    fac.gw = -fac.g / r;
    sines<Order, true>(r, make(fac));
    return true;
  }

  static double ipow(double x, int n) {
    double out = 1;
    for (; n > 0; --n) out *= x;
    return out;
  }

  /** u_p(d) and its derivatives with respect to d. u_p' = -K d^(p-1)
   *  (1-d)^2 and u_p'' = -K d^(p-2) (1-d) ((p-1)(1-d) - 2d), K =
   *  p(p+1)(p+2)/2; u_p itself as 1 - d^p (A - B d + C d^2) below d = 1/2
   *  and as its series in 1 - d above, where the first form cancels. */
  void envelope_d(double d, double &e, double &ed, double &edd) const {
    const double u = 1 - d;
    const double dp2 = p_ >= 2 ? ipow(d, p_ - 2) : 0.0;
    const double dp1 = p_ >= 2 ? dp2 * d : 1.0;
    if (d < 0.5) {
      e = 1 - dp1 * d * (a_ - d * (b_ - c_ * d));
    } else {
      double s = 0;
      for (std::size_t j = ucoef_.size(); j-- > 0;) s = s * u + ucoef_[j];
      e = s * u * u * u;
    }
    ed = -kenv_ * dp1 * u * u;
    edd = -kenv_ * u * ((p_ - 1) * dp2 * u - 2 * dp1);
  }

  /** T = u_p(r/r_c) S(r) and its r-derivatives up to @p Order. */
  template <int Order>
  void envelope(double r, double &t, double &tr, double &trr) const {
    double e, ed, edd;
    envelope_d(r * inv_rc_, e, ed, edd);
    const double er = ed * inv_rc_, err = edd * inv_rc_ * inv_rc_;
    if (!switched_ || !sw_.rising(r)) {
      t = e;
      if (Order >= 1) tr = er;
      if (Order >= 2) trr = err;
      return;
    }
    double s, ds = 0, d2s = 0;
    sw_.eval<Order>(r, s, ds, d2s);
    t = e * s;
    if (Order >= 1) tr = er * s + e * ds;
    if (Order >= 2) trr = err * s + 2 * er * ds + e * d2s;
  }

  /** h = sin(a r)/r and h' by the Taylor series of a sinc(a r), for
   *  a r <= 0.01, where the terms left out are below 1e-16 relative. */
  static void sinc_series(double a, double r, double &h, double &hr) {
    const double x = a * r, x2 = x * x;
    h = a * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42)));
    hr = a * a * x * (-1.0 / 3 + x2 * (1.0 / 30 - x2 / 840));
  }

  /** The functions and their derivatives up to @p Order below
   *  \f$ r_s \f$, from the series of sin(a r)/r, handed to f(k, g, g',
   *  g''). */
  template <int Order, class F>
  void series(double r, F &&f) const {
    double t, tr = 0, trr = 0;
    envelope<Order>(r, t, tr, trr);
    for (std::size_t i = 0; i < m_; ++i) {
      const double a = k_ * static_cast<double>(i + 1);
      double h, hr;
      sinc_series(a, r, h, hr);
      double hrr = 0;
      if (Order >= 2) {
        const double x2 = a * r * a * r;
        hrr = a * a * a * (-1.0 / 3 + x2 * (0.1 - x2 / 168));
      }
      f(i, h * t, Order >= 1 ? hr * t + h * tr : 0.0,
        Order >= 2 ? hrr * t + 2 * hr * tr + h * trr : 0.0);
    }
  }

  /** The value at z of D(z) = sin z - z cos z, from @p s = sin z and
   *  @p zc = z cos z at and above z = 1/2, where the difference loses at
   *  most a factor 6 / z^2 = 24 of its accuracy, and below that from the
   *  series D(z) = sum_j (-1)^(j+1) 2j z^(2j+1) / (2j+1)!, j = 1 .. 7: the
   *  terms left out are below 1e-17 of D there. At z = 1/2, that is at
   *  r = r_c / (2 pi n) for each n with 2n > M, the two branches differ by
   *  the rounding of s and z c, which 6 / z^2 = 24 bounds relative to D:
   *  the error the difference recurrence of sines() leaves in s_n and
   *  c_n, which grows with n, times 24. Above r_d the closed form takes
   *  no D_n. */
  static double dfun(double z, double s, double zc) {
    if (z >= 0.5) return s - zc;
    const double z2 = z * z;
    return z2 * z *
           (1.0 / 3 -
            z2 * (1.0 / 30 -
                  z2 * (1.0 / 840 -
                        z2 * (1.0 / 45360 -
                              z2 * (1.0 / 3991680 -
                                    z2 * (1.0 / 518918400 -
                                          z2 / 93405312000.0))))));
  }

  /** s_n = sin(n x) and, for @p Order 1 or more, n c_n = n cos(n x), or,
   *  with @p Small, D_n = sin(n x) - n x cos(n x) (dfun()), x = pi r / r_c,
   *  n = 1 .. M, handed to emit(n - 1, s_n, n c_n or D_n): the odd and the
   *  even n by two chains of s_{n+2} = 2 cos(2x) s_n - s_{n-2}. */
  template <int Order, bool Small = false, class Emit>
  void sines(double r, Emit &&emit) const {
    const double x = k_ * r, s1 = std::sin(x), c1 = std::cos(x);
    const double c2 = 2 * c1 * c1 - 1, t2 = 2 * c2;
    double so_m = -s1, so = s1;           // s_{n-2}, s_n, n odd
    double se_m = 0, se = 2 * c1 * s1;    // n even
    double co_m = c1, co = c1;            // c_{n-2}, c_n, n odd
    double ce_m = 1, ce = c2;             // n even
    std::size_t i = 0;
    // n c_n, or D_n with Small.
    auto w = [x](double n, double sn, double cn) {
      return Order < 1 ? 0.0 : Small ? dfun(n * x, sn, n * x * cn) : n * cn;
    };
    if constexpr (Small) {
      // Below r_d, where 2 cos(2x) is near 2 and its rounding would come
      // out in s_n as n eps / (8x), the chains step by their differences:
      // d_{n+2} = d_n + u s_n, s_{n+2} = s_n + d_{n+2}, u = -4 sin^2 x
      // (the cosines alike), whose rounding stays of the order of eps.
      const double u = -4 * s1 * s1;
      double dso = 2 * s1, dse = se;      // s_n - s_{n-2}
      double dco = 0, dce = -2 * s1 * s1;  // c_n - c_{n-2}
      for (; i + 1 < m_; i += 2) {
        const double n = static_cast<double>(i + 1);
        emit(i, so, w(n, so, co));
        emit(i + 1, se, w(n + 1, se, ce));
        dso += u * so;
        dse += u * se;
        so += dso;
        se += dse;
        if (Order >= 1) {
          dco += u * co;
          dce += u * ce;
          co += dco;
          ce += dce;
        }
      }
      if (i < m_) emit(i, so, w(static_cast<double>(i + 1), so, co));
      return;
    }
    for (; i + 1 < m_; i += 2) {
      const double n = static_cast<double>(i + 1);
      emit(i, so, w(n, so, co));
      emit(i + 1, se, w(n + 1, se, ce));
      const double so_n = t2 * so - so_m, se_n = t2 * se - se_m;
      so_m = so;
      so = so_n;
      se_m = se;
      se = se_n;
      if (Order >= 1) {
        const double co_n = t2 * co - co_m, ce_n = t2 * ce - ce_m;
        co_m = co;
        co = co_n;
        ce_m = ce;
        ce = ce_n;
      }
    }
    if (i < m_) emit(i, so, w(static_cast<double>(i + 1), so, co));
  }
};

/** \brief The basis of descriptor @p who from its keys: M functions ending
 *  at @p rcut, the exponent of the envelope from @p exponent_key
 *  (`PENV2B`, `PENVMB`; BesselBasis::kDefaultExponent without it) and an
 *  inner switch from @p inner_key (`RIN2B`, `RINMB`; none without it).
 *  Throws std::runtime_error, naming @p who, the keys and their values, for
 *  a value outside the ranges of BesselBasis. */
inline BesselBasis bessel_basis_from_keys(const tadah::core::Context &c,
                                          const std::string &who,
                                          std::size_t m, double rcut,
                                          const std::string &exponent_key,
                                          const std::string &inner_key,
                                          const std::string &cutoff_key) {
  int p = BesselBasis::kDefaultExponent;
  if (c.contains(exponent_key)) {
    const double v = c.size(exponent_key) == 1
                         ? c.get<double>(exponent_key)
                         : 0.0;
    if (!(v >= BesselBasis::kMinExponent &&
          v <= BesselBasis::kMaxExponent) ||
        std::floor(v) != v)
      throw std::runtime_error(
          who + " takes one " + exponent_key + " value, the exponent p of " +
          "its envelope, a whole number from " +
          std::to_string(BesselBasis::kMinExponent) + " to " +
          std::to_string(BesselBasis::kMaxExponent) + "; " + exponent_key +
          " is " + c.get<std::string>(exponent_key));
    p = static_cast<int>(v);
  }
  double rin = 0;
  if (c.contains(inner_key)) {
    if (c.size(inner_key) != 1)
      throw std::runtime_error(who + " takes one " + inner_key +
                               " value, its inner radius in Å");
    rin = c.get<double>(inner_key);
    if (!(rin > 0) || !(rin < rcut))
      throw std::runtime_error(
          who + " takes an " + inner_key + " above 0 and below its " +
          cutoff_key + "; " + inner_key + " is " +
          c.get<std::string>(inner_key) + " and " + cutoff_key + " " +
          tadah::core::format_roundtrip(rcut));
  }
  return BesselBasis(m, rcut, p, rin);
}

}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_DESCRIPTORS_BESSEL_BASIS_H
