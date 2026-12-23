// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_DESCRIPTORS_INNER_SWITCH_H
#define TADAH_MODELS_DESCRIPTORS_INNER_SWITCH_H

namespace tadah {
namespace models {

/** \brief C^3 inner switch of a non-compact radial basis.
 *
 * \f[
 *   S(r) = \begin{cases}
 *     0 & r \le r_0 \\
 *     1 - f_7(t) = t^4 (35 - 84 t + 70 t^2 - 20 t^3) & r_0 < r < r_{in} \\
 *     1 & r \ge r_{in}
 *   \end{cases},
 *   \qquad t = \frac{r - r_0}{\Delta},\quad r_0 = r_{in} - \Delta,
 * \f]
 *
 * with \f$ f_7(x) = (1-x)^4 (1 + 4x + 10x^2 + 20x^3) \f$, the septic cutoff
 * polynomial. S has a zero of order 4 at \f$ r_0 \f$ and 1 - S one at
 * \f$ r_{in} \f$: S is C^3 everywhere, its fourth derivative jumps at both
 * ends. A radial basis multiplied by S is zero at and below \f$ r_0 \f$ and
 * unchanged at and above \f$ r_{in} \f$.
 *
 * The switch reads no key; a basis gives it its inner radius and width.
 */
class InnerSwitch {
public:
  /** The width \f$ \Delta \f$ of the switch of every basis that has one,
   *  in Å (Poly4Basis, BesselBasis). */
  static constexpr double kWidth = 0.3;

  InnerSwitch() = default;
  /** \param rin inner radius \f$ r_{in} \f$, where S reaches 1
   *  \param width \f$ \Delta > 0 \f$, the length over which S rises */
  InnerSwitch(double rin, double width)
      : rin_(rin), r0_(rin - width), inv_width_(1.0 / width) {}

  double rin() const { return rin_; }
  double r0() const { return r0_; }
  double width() const { return 1.0 / inv_width_; }

  /** \brief True where S is strictly between 0 and 1: r0 < r < rin. */
  bool rising(double r) const { return r > r0_ && r < rin_; }

  /** \brief S(r) and its first @p Order derivatives (Order 0, 1 or 2) with
   *  respect to r; the derivatives above @p Order are left unchanged. */
  template <int Order>
  void eval(double r, double &s, double &ds, double &d2s) const {
    static_assert(Order >= 0 && Order <= 2, "InnerSwitch: order 0, 1 or 2");
    if (r <= r0_ || r >= rin_) {
      s = r <= r0_ ? 0 : 1;
      if (Order >= 1) ds = 0;
      if (Order >= 2) d2s = 0;
      return;
    }
    const double t = (r - r0_) * inv_width_, t2 = t * t, t3 = t2 * t;
    const double u = 1 - t, u2 = u * u;
    s = t3 * t * (35 + t * (-84 + t * (70 - 20 * t)));
    if (Order >= 1) ds = 140 * t3 * u2 * u * inv_width_;
    if (Order >= 2)
      d2s = 420 * t2 * u2 * (1 - 2 * t) * inv_width_ * inv_width_;
  }

  /** \brief S(r) / (r - r_0), for r > r_0: finite as r approaches r_0,
   *  where S has its zero of order 4. */
  double ratio(double r) const {
    if (r >= rin_) return 1 / (r - r0_);
    const double t = (r - r0_) * inv_width_;
    return t * t * t * (35 + t * (-84 + t * (70 - 20 * t))) * inv_width_;
  }

private:
  double rin_ = 0, r0_ = 0, inv_width_ = 1;
};

}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_DESCRIPTORS_INNER_SWITCH_H
