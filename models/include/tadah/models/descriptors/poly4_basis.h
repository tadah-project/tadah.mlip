// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_DESCRIPTORS_POLY4_BASIS_H
#define TADAH_MODELS_DESCRIPTORS_POLY4_BASIS_H

#include <tadah/core/finite.h>
#include <tadah/models/descriptors/inner_switch.h>

#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace models {

/** \brief Orthonormal Jacobi polynomials times a quartic envelope, with a C^3
 *  inner switch (Poly4).
 *
 * \f[
 *   g_k(r) = \sqrt{\frac{2k+9}{L}}\; P_k^{(0,8)}(y)\; u^4\; S(r),
 *   \qquad k = 0, \dots, M-1,
 * \f]
 *
 * with \f$ L = r_c - r_0 \f$, \f$ y = 1 - 2(r - r_0)/L \f$,
 * \f$ u = (r_c - r)/L = (1 + y)/2 \f$, \f$ r_0 = r_{in} - \Delta \f$ and S
 * the InnerSwitch. Up to the switch, \f$ g_k = N_k P_k^{(0,8)}(y)
 * (1 - r/r_c)^4 \f$ with \f$ N_k = \sqrt{(2k+9)/L}\,(r_c/L)^4 \f$: the
 * functions are orthonormal in \f$ L^2(r_0, r_c) \f$, as
 * \f$ \int_{-1}^{1} (1+y)^8 P_k^{(0,8)} P_l^{(0,8)} dy
 * = \delta_{kl}\, 2^9/(2k+9) \f$.
 *
 * Each \f$ g_k \f$ has a zero of order 4 at \f$ r_c \f$ (C^3 there under
 * Cut_Dummy) and is 0 at and below \f$ r_0 \f$ (C^3 there and at
 * \f$ r_{in} \f$). A potential of these functions is C^3 everywhere.
 *
 * The polynomials come from their three-term recurrence, all M of them and
 * their derivatives in one pass: visit() hands each to a callable, which
 * writes it where it belongs, so no evaluation stores the M values. The
 * functions and their r-derivatives are the normalised polynomials
 * \f$ Q_k = \sqrt{(2k+9)/L}\, P_k^{(0,8)} \f$ and their y-derivatives
 * times factors common to every k (Factors); visit_factored() hands out
 * the factors and the polynomials, so that a caller that scales every
 * function alike (a cutoff, a weight) folds its scale into the factors.
 * Up to the first derivative the slope comes from
 * \f$ W_k = (1 - y^2) Q_k' = (\alpha_k + \beta_k y) Q_k + \gamma_k Q_{k-1}
 * \f$, which needs no recurrence of its own; the factor of \f$ W_k \f$
 * takes the \f$ 1/(1 - y^2) \f$, which the envelope and the switch keep
 * finite.
 */
class Poly4Basis {
public:
  /** The width \f$ \Delta \f$ of the inner switch, in Å. */
  static constexpr double kSwitchWidth = InnerSwitch::kWidth;
  /** Order k of C^k of every function (cutoffs.h): 3, at \f$ r_0 \f$ and
   *  \f$ r_{in} \f$, the ends of the inner switch; analytic elsewhere. */
  static constexpr int kOrder = 3;
  /** Order of the zero of every function at \f$ r_c \f$, the end of its
   *  support: 4, of \f$ (1 - r/r_c)^4 \f$. */
  static constexpr int kEdgeZero = 4;

  Poly4Basis() = default;

  /** \param size  the number M of functions, M >= 1
   *  \param rcut  the radius \f$ r_c \f$ where every function ends
   *  \param rin   the inner radius \f$ r_{in} \f$, below \f$ r_c \f$
   *  \param width the width \f$ \Delta > 0 \f$ of the inner switch
   *  Throws std::invalid_argument for values outside these ranges; the
   *  descriptor that reads them names its keys in its own message. */
  Poly4Basis(std::size_t size, double rcut, double rin,
             double width = kSwitchWidth)
      : rc_(rcut), sw_(rin, width) {
    if (size < 1 || !(width > 0) || !(rin < rcut) ||
        !tadah::core::is_finite(rcut) || !tadah::core::is_finite(rin))
      throw std::invalid_argument("Poly4Basis: invalid size or radii");
    r0_ = sw_.r0();
    const double L = rc_ - r0_;
    inv_len_ = 1.0 / L;
    norm_.resize(size);
    for (std::size_t k = 0; k < size; ++k)
      norm_[k] = std::sqrt((2.0 * static_cast<double>(k) + 9.0) * inv_len_);
    // The normalised polynomials Q_k = norm_k P_k^(0,8) by the recurrence
    // Q_k = (b_k + a_k y) Q_{k-1} - c_k Q_{k-2}, from that of P_n^(0,8)
    // (alpha 0, beta 8): P_1 = 5y - 4 and
    // P_n = ((a2 + a3 y) P_{n-1} - a4 P_{n-2}) / a1.
    a_.assign(size, 0.0);
    b_.assign(size, 0.0);
    c_.assign(size, 0.0);
    // (2n+8)(1-y^2) P_n' = n(-8 - (2n+8) y) P_n + 2n(n+8) P_{n-1}.
    wa_.assign(size, 0.0);
    wb_.assign(size, 0.0);
    wc_.assign(size, 0.0);
    for (std::size_t k = 1; k < size; ++k) {
      const double n = static_cast<double>(k);
      wa_[k] = -8 * n / (2 * n + 8);
      wb_[k] = -n;
      wc_[k] = 2 * n * (n + 8) / (2 * n + 8) * (norm_[k] / norm_[k - 1]);
    }
    if (size > 1) {
      a_[1] = 5 * norm_[1] / norm_[0];
      b_[1] = -4 * norm_[1] / norm_[0];
    }
    for (std::size_t k = 2; k < size; ++k) {
      const double n = static_cast<double>(k), c = 2 * n + 8;
      const double a1 = 2 * n * (n + 8) * (c - 2);
      const double a2 = (c - 1) * (0.0 - 64.0);
      const double a3 = (c - 2) * (c - 1) * c;
      const double a4 = 2 * (n - 1) * (n + 7) * c;
      a_[k] = a3 / a1 * (norm_[k] / norm_[k - 1]);
      b_[k] = a2 / a1 * (norm_[k] / norm_[k - 1]);
      c_[k] = a4 / a1 * (norm_[k] / norm_[k - 2]);
    }
  }

  std::size_t size() const { return norm_.size(); }
  double rcut() const { return rc_; }
  double rin() const { return sw_.rin(); }
  /** \f$ r_0 \f$: every function is 0 at and below it. */
  double r0() const { return r0_; }
  const InnerSwitch &inner_switch() const { return sw_; }

  /** The factors, common to every k, that give g_k and its r-derivatives
   *  from the normalised polynomial Q_k, its y-derivatives Q_k', Q_k'' and
   *  W_k = (1 - y^2) Q_k': g_k = g Q_k, g_k' = gq Q_k + gw W_k
   *  = gq Q_k + gd Q_k', g_k'' = ggq Q_k + ggd Q_k' + ggdd Q_k''. */
  struct Factors {
    double g = 0, gq = 0, gw = 0, gd = 0, ggq = 0, ggd = 0, ggdd = 0;
  };

  /** \brief Calls make(fac) with the Factors at @p r, and the callable it
   *  returns as q(k, Q_k, W_k) for k = 0 .. M-1, in order; W_k, gq and gw
   *  are 0 for @p Order 0. Calls nothing and returns false outside
   *  \f$ r_0 < r < r_c \f$, where every function is 0. */
  template <int Order, class Make>
  bool visit_factored(double r, Make &&make) const {
    static_assert(Order == 0 || Order == 1, "Poly4Basis: order 0 or 1");
    if (!(r > r0_ && r < rc_)) return false;
    recur_w<Order>(1 - 2 * (r - r0_) * inv_len_,
                   make(factors<Order>(r, sw_.rising(r))));
    return true;
  }

  /** \brief Calls f(k, g_k, g_k', g_k'') for k = 0 .. M-1 at @p r, in order,
   *  the derivatives with respect to r up to @p Order (0, 1 or 2; the others
   *  0). Calls nothing and returns false outside \f$ r_0 < r < r_c \f$,
   *  where every function is 0. */
  template <int Order, class F>
  bool visit(double r, F &&f) const {
    static_assert(Order >= 0 && Order <= 2, "Poly4Basis: order 0, 1 or 2");
    if (!(r > r0_ && r < rc_)) return false;
    visit_impl<Order>(r, factors<Order>(r, sw_.rising(r)), f);
    return true;
  }

  /** \brief As visit(), for the functions without the inner switch
   *  (S = 1), which are orthonormal on \f$ [r_0, r_c] \f$. Their slope
   *  comes from the recurrence of Q_k': without the switch, the factor of
   *  W_k grows as 1/(r - r_0) towards r_0. */
  template <int Order, class F>
  bool visit_unswitched(double r, F &&f) const {
    static_assert(Order >= 0 && Order <= 2, "Poly4Basis: order 0, 1 or 2");
    if (!(r > r0_ && r < rc_)) return false;
    visit_impl<Order, false>(r, factors<Order>(r, false), f);
    return true;
  }

  /** \brief Calls f(k, dg_k/dr_c, d(g_k')/dr_c) for k = 0 .. M-1 at @p r:
   *  the derivatives of g_k and of its r-derivative with respect to
   *  \f$ r_c \f$ at fixed \f$ r_{in} \f$. Calls nothing and returns false
   *  outside \f$ r_0 < r < r_c \f$. */
  template <class F>
  bool visit_drcut(double r, F &&f) const {
    if (!(r > r0_ && r < rc_)) return false;
    const double L = 1.0 / inv_len_;
    const double y = 1 - 2 * (r - r0_) * inv_len_, u = (rc_ - r) * inv_len_;
    const double yr = -2 * inv_len_, ur = -inv_len_;
    const double yc = (1 - y) * inv_len_, uc = (1 - u) * inv_len_;
    const double yrc = 2 * inv_len_ * inv_len_, urc = inv_len_ * inv_len_;
    const double u2 = u * u, E = u2 * u2, Eu = 4 * u2 * u, Euu = 12 * u2;
    double s = 1, ds = 0, d2s = 0;
    sw_.eval<1>(r, s, ds, d2s);
    // q = norm_k P_k; d norm_k / d r_c = -norm_k / (2L).
    const double nc = -0.5 / L;
    auto emit = [&](std::size_t k, double q, double qy, double qyy) {
      const double h = q * E;
      const double hc = qy * yc * E + q * Eu * uc;
      const double hr = qy * yr * E + q * Eu * ur;
      const double hrc = qyy * yc * yr * E + qy * yrc * E +
                         qy * yr * Eu * uc + qy * yc * Eu * ur +
                         q * Euu * uc * ur + q * Eu * urc;
      f(k, (nc * h + hc) * s, nc * (hr * s + h * ds) + (hrc * s + hc * ds));
    };
    recur<2>(y, emit);
    return true;
  }

  /** \brief g_k(r) and its derivatives up to @p Order into @p g, @p dg and
   *  @p d2g (M values each; a pointer for an order above @p Order may be
   *  null); zeros outside \f$ r_0 < r < r_c \f$. */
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
  double rc_ = 1, r0_ = 0, inv_len_ = 1;
  InnerSwitch sw_;
  std::vector<double> norm_, a_, b_, c_, wa_, wb_, wc_;

  /** The normalised polynomials Q_k(y) and their y-derivatives up to
   *  @p Order, for every k, handed to emit(k, Q, Q', Q''). The recurrence
   *  Q_k = c_k Q_{k-1} - e_k Q_{k-2}, c_k = b_k + a_k y, e_k = c_[k], is
   *  taken two steps at a time, Q_k and Q_{k+1} both from Q_{k-1} and
   *  Q_{k-2}: Q_{k+1} = (c_{k+1} c_k - e_{k+1}) Q_{k-1} - c_{k+1} e_k Q_{k-2},
   *  which halves the chain of dependent operations. The derivatives follow
   *  Q_k' = a_k Q_{k-1} + c_k Q_{k-1}' - e_k Q_{k-2}' and
   *  Q_k'' = 2 a_k Q_{k-1}' + c_k Q_{k-1}'' - e_k Q_{k-2}''. */
  template <int Order, class Emit>
  void recur(double y, Emit &&emit) const {
    const std::size_t m = norm_.size();
    double p2 = 0, p1 = norm_[0];  // Q_{k-2}, Q_{k-1}
    double d2 = 0, d1 = 0;         // their first derivatives
    double dd2 = 0, dd1 = 0;       // their second derivatives
    emit(0, p1, d1, dd1);
    std::size_t k = 1;
    for (; k + 1 < m; k += 2) {
      const double ak = a_[k], ek = c_[k], ak1 = a_[k + 1], ek1 = c_[k + 1];
      const double ck = b_[k] + ak * y, ck1 = b_[k + 1] + ak1 * y;
      const double cc = ck1 * ck - ek1, ce = ck1 * ek;
      const double pk = ck * p1 - ek * p2;
      const double pk1 = cc * p1 - ce * p2;
      double dk = 0, dk1 = 0, ddk = 0, ddk1 = 0;
      if (Order >= 1) {
        // Grouped so that the chain from d1 to the next d1 is short.
        const double x = (ak1 * ck + ck1 * ak) * p1 - (ak1 * ek) * p2;
        dk = ck * d1 + (ak * p1 - ek * d2);
        dk1 = cc * d1 - (ce * d2 - x);
      }
      if (Order >= 2) {
        ddk = 2 * ak * d1 + ck * dd1 - ek * dd2;
        ddk1 = 2 * ak1 * dk + ck1 * ddk - ek1 * dd1;
      }
      emit(k, pk, dk, ddk);
      emit(k + 1, pk1, dk1, ddk1);
      p2 = pk;
      p1 = pk1;
      if (Order >= 1) {
        d2 = dk;
        d1 = dk1;
      }
      if (Order >= 2) {
        dd2 = ddk;
        dd1 = ddk1;
      }
    }
    if (k < m) {
      const double ak = a_[k], ek = c_[k], ck = b_[k] + ak * y;
      double dk = 0, ddk = 0;
      if (Order >= 1) dk = ak * p1 + ck * d1 - ek * d2;
      if (Order >= 2) ddk = 2 * ak * d1 + ck * dd1 - ek * dd2;
      emit(k, ck * p1 - ek * p2, dk, ddk);
    }
  }

  /** The Factors at @p r, inside \f$ (r_0, r_c) \f$, with the inner
   *  switch when @p with_switch. */
  template <int Order>
  Factors factors(double r, bool with_switch) const {
    const double u = (rc_ - r) * inv_len_, yr = -2 * inv_len_;
    const double u2 = u * u, E = u2 * u2;
    const double Er = -4 * u2 * u * inv_len_;
    const double Err = 12 * u2 * inv_len_ * inv_len_;
    double s = 1, ds = 0, d2s = 0;
    if (with_switch) sw_.eval<Order>(r, s, ds, d2s);
    Factors f;
    // g = Q E S; g' = Q' yr E S + Q (E S)'; g'' = Q'' yr^2 E S
    // + 2 Q' yr (E S)' + Q (E S)''.
    f.g = E * s;
    if (Order >= 1) {
      f.gq = Er * s + E * ds;
      f.gd = yr * E * s;
      // gd / (1 - y^2), with 1 + y = 2u and 1 - y = 2 (r - r_0) / L.
      f.gw = -0.5 * u2 * u * (with_switch ? sw_.ratio(r) : 1 / (r - r0_));
    }
    if (Order >= 2) {
      f.ggq = Err * s + 2 * Er * ds + E * d2s;
      f.ggd = 2 * yr * f.gq;
      f.ggdd = yr * yr * E * s;
    }
    return f;
  }

  template <int Order, bool SlopeW = true, class F>
  void visit_impl(double r, const Factors &fac, F &f) const {
    const double y = 1 - 2 * (r - r0_) * inv_len_;
    if (Order == 0 || (Order == 1 && SlopeW)) {
      recur_w<Order>(y, [&](std::size_t k, double q, double w) {
        f(k, fac.g * q, Order >= 1 ? fac.gq * q + fac.gw * w : 0.0, 0.0);
      });
    } else {
      recur<Order>(y, [&](std::size_t k, double q, double qy, double qyy) {
        f(k, fac.g * q, fac.gq * q + fac.gd * qy,
          fac.ggq * q + fac.ggd * qy + fac.ggdd * qyy);
      });
    }
  }

  /** The normalised polynomials Q_k(y), two steps at a time as in recur(),
   *  and for @p Order 1 W_k = (1 - y^2) Q_k', handed to emit(k, Q, W). */
  template <int Order, class Emit>
  void recur_w(double y, Emit &&emit) const {
    const std::size_t m = norm_.size();
    double p2 = 0, p1 = norm_[0];  // Q_{k-2}, Q_{k-1}
    emit(0, p1, 0.0);
    std::size_t k = 1;
    for (; k + 1 < m; k += 2) {
      const double ak = a_[k], ek = c_[k], ak1 = a_[k + 1], ek1 = c_[k + 1];
      const double ck = b_[k] + ak * y, ck1 = b_[k + 1] + ak1 * y;
      const double pk = ck * p1 - ek * p2;
      const double pk1 = (ck1 * ck - ek1) * p1 - (ck1 * ek) * p2;
      double wk = 0, wk1 = 0;
      if (Order >= 1) {
        wk = (wa_[k] + wb_[k] * y) * pk + wc_[k] * p1;
        wk1 = (wa_[k + 1] + wb_[k + 1] * y) * pk1 + wc_[k + 1] * pk;
      }
      emit(k, pk, wk);
      emit(k + 1, pk1, wk1);
      p2 = pk;
      p1 = pk1;
    }
    if (k < m) {
      const double pk = (b_[k] + a_[k] * y) * p1 - c_[k] * p2;
      emit(k, pk,
           Order >= 1 ? (wa_[k] + wb_[k] * y) * pk + wc_[k] * p1 : 0.0);
    }
  }
};

}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_DESCRIPTORS_POLY4_BASIS_H
