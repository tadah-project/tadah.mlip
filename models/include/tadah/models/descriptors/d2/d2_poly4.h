// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef D2_POLY4_H
#define D2_POLY4_H
#include <tadah/models/descriptors/d2/d2_base.h>
#include <tadah/models/descriptors/poly4_basis.h>

namespace tadah {
namespace models {

/** \brief Orthonormal polynomial two-body descriptor, C^3 under Cut_Dummy.
 *
 * \f[
 * V_i^{k} = \sum_{j \neq i} g_k(r_{ij})\, f_c(r_{ij}),
 * \qquad
 * g_k(r) = N_k\, P_k^{(0,8)}(y)\, \Bigl(1 - \frac{r}{r_c}\Bigr)^4 S(r),
 * \f]
 *
 * for \f$ k = 0, \dots, M-1 \f$, where \f$ P_k^{(0,8)} \f$ is a Jacobi
 * polynomial of \f$ y = 1 - 2 (r - r_0)/(r_c - r_0) \f$ and \f$ N_k \f$
 * makes the functions without the switch \f$ S \f$ orthonormal on
 * \f$ [r_0, r_c] \f$. \f$ r_c \f$ is
 * `RCUT2B`. The switch \f$ S \f$ rises from 0 at \f$ r_0 = r_{in} - 0.3 \f$ Å
 * to 1 at the inner radius \f$ r_{in} \f$, `RIN2B`, so every function is 0
 * at and below \f$ r_0 \f$.
 *
 * Each function is continuous with its first three derivatives at
 * \f$ r_c \f$, at \f$ r_0 \f$ and at \f$ r_{in} \f$: with `RCTYPE2B
 * Cut_Dummy` the pair term is C^3. Below \f$ r_0 \f$ the term adds nothing
 * to the energy.
 *
 * The TYPE2B line gives M, the number of functions:
 * ```
 * INIT2B    true
 * TYPE2B    D2_Poly4 12 Ta Ta
 * RCTYPE2B  Cut_Dummy
 * RCUT2B    6.0
 * RIN2B     2.1
 * ```
 */
class D2_Poly4 : public D2_Base {
private:
  std::string lab = "D2_Poly4";
  Poly4Basis basis;

public:
  D2_Poly4();
  D2_Poly4(const tadah::core::Context &context);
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
   *  and the cutoff function, both at RCUT2B) and WATOM. RIN2B and M are
   *  not owned: false. */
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

  /** D2_Base::depends_on(), and RIN2B, the inner radius of the basis. */
  bool depends_on(const std::string &theta_name, int arg_pos) const override {
    return theta_name == "RIN2B" || D2_Base::depends_on(theta_name, arg_pos);
  }
  std::string label() const override;
  void smoothness_findings(std::vector<SmoothnessFinding> &out) const override;
  void init() override;
  std::optional<DescriptorMeta> meta() const override;
  /** The basis the descriptor evaluates (tests and analysis). */
  const Poly4Basis &poly4_basis() const { return basis; }
};
} // namespace models
} // namespace tadah
#endif
