// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef D2_BESSEL_H
#define D2_BESSEL_H
#include <tadah/models/descriptors/d2/d2_base.h>
#include <tadah/models/descriptors/bessel_basis.h>

namespace tadah {
namespace models {

/** \brief Spherical Bessel two-body descriptor with the envelope of
 *  DimeNet, C^3 under Cut_Dummy.
 *
 * \f[
 * V_i^{k} = \sum_{j \neq i} g_k(r_{ij})\, f_c(r_{ij}),
 * \qquad
 * g_k(r) = \frac{\sin(n \pi r / r_c)}{r}\, u_p(r / r_c)\, S(r),
 * \quad n = k + 1,
 * \f]
 *
 * for \f$ k = 0, \dots, M-1 \f$, with \f$ u_p \f$ the polynomial envelope
 * of DimeNet (BesselBasis). \f$ r_c \f$ is `RCUT2B` and p is `PENV2B`, 6
 * without the key. With `RIN2B` the switch \f$ S \f$ rises from 0 at
 * \f$ r_{in} - 0.3 \f$ Å to 1 at \f$ r_{in} \f$, `RIN2B`, so every
 * function is 0 at and below \f$ r_{in} - 0.3 \f$ Å; without it S = 1 and
 * each function tends to \f$ n \pi / r_c \f$ as r tends to 0.
 *
 * Each function has a zero of order 4 at \f$ r_c \f$: with `RCTYPE2B
 * Cut_Dummy` the pair term is C^3.
 *
 * The TYPE2B line gives M, the number of functions:
 * ```
 * INIT2B    true
 * TYPE2B    D2_Bessel 16 Ta Ta
 * RCTYPE2B  Cut_Dummy
 * RCUT2B    6.0
 * ```
 */
class D2_Bessel : public D2_Base {
private:
  std::string lab = "D2_Bessel";
  BesselBasis basis;

public:
  D2_Bessel();
  D2_Bessel(const tadah::core::Context &context);
  void calc_aed(
    const int Zi,
    const int Zj,
    const double rij,
    const double,
    tadah::core::aed_type &aed,
    const double scale=1) const override;
  void calc_dXijdri(
    const int Zi,
    const int Zj,
    const double rij,
    const double rij_sq,
    tadah::core::fd_type &fd_ij,
    const double scale=1) const override;
  void calc_all(
    const int Zi,
    const int Zj,
    const double rij,
    const double rij_sq,
    tadah::core::aed_type &aed,
    tadah::core::fd_type &fd_ij,
    const double scale=1) const override;

  /** Closed-form derivatives with respect to RCUT2B (arg_pos -1: the basis
   *  and the cutoff function, both at RCUT2B) and WATOM. RIN2B, PENV2B and
   *  M are not owned: false. */
  bool calc_dDdtheta(
      const std::string& theta_name,
      int                arg_pos,
      const int          Zi,
      const int          Zj,
      const double       rij,
      const double       rij_sq,
      tadah::core::aed_type& dD_buf,
      const double       scale = 1) const override;

  /** The force-descriptor counterpart of calc_dDdtheta(). */
  bool calc_dXijdri_dtheta(
      const std::string& theta_name,
      int                arg_pos,
      const int          Zi,
      const int          Zj,
      const double       rij,
      const double       rij_sq,
      tadah::core::fd_type& dfd_ij,
      const double       scale = 1) const override;

  /** D2_Base::depends_on(), and RIN2B, the inner radius of the basis, when
   *  the descriptor has an inner switch. */
  bool depends_on(const std::string &theta_name, int arg_pos) const override {
    return (basis.switched() && theta_name == "RIN2B") ||
           D2_Base::depends_on(theta_name, arg_pos);
  }
  std::string label() const override;
  void smoothness_findings(std::vector<SmoothnessFinding> &out) const override;
  void init() override;
  std::optional<DescriptorMeta> meta() const override;
  /** The basis the descriptor evaluates (tests and analysis). */
  const BesselBasis &bessel_basis() const { return basis; }
};
} // namespace models
} // namespace tadah
#endif
