// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef D2_ZBL_H
#define D2_ZBL_H

#include <tadah/models/descriptors/d2/d2_base.h>

namespace tadah {
namespace models {

/**
 * \brief ZBL descriptor: the Ziegler-Biersack-Littmark screened nuclear
 * repulsion as one component.
 *
 * The line is `TYPE2B D2_ZBL a0 s0 p0 p1 <EL1> <EL2>`. The descriptor
 * of atom i has one component:
 *
 * \f[
 * D_i = \sum_{j \neq i} w_{ij}\, \frac{Z_i Z_j}{r_{ij}}\,
 * \phi\left(\frac{r_{ij}}{a_{ij}}\right) f_c(r_{ij})
 * \f]
 *
 * where \f$ Z \f$ is the atomic number, \f$ f_c \f$ the cutoff function,
 * \f$ w_{ij} \f$ the pair weight of `WATOM` and \f$ a_{ij} \f$ the
 * screening length:
 *
 * \f[
 * a_{ij} = \frac{s_0 a_0}{Z_i^{p_0} + Z_j^{p_1}}
 * \f]
 *
 * The screening function \f$ \phi \f$ is
 *
 * \f[
 * \phi(x) = 0.1818 e^{-3.2x} + 0.5099 e^{-0.9423x} + 0.2802 e^{-0.4029x} + 0.02817 e^{-0.2016x}
 * \f]
 *
 * A value of -1 takes the default of its parameter:
 *
 * - \f$ a_0 = 0.52917721067 \, \text{Å} \f$
 * - \f$ s_0 = 0.88534 \f$
 * - \f$ p_0 = 0.23 \f$
 * - \f$ p_1 = 0.23 \f$
 *
 * Examples:
 *
 * - TYPE2B D2_ZBL 0.53 0.90 0.23 0.23 Kr Kr  # Custom parameters
 * - TYPE2B D2_ZBL -1 -1 -1 -1 Kr Kr  # Default values
 * - TYPE2B D2_ZBL 0.53 -1 -1 -1 Kr Kr  # Mix of default and custom
 *
 * The component holds no constant \f$ e^2/4\pi\varepsilon_0 \f$: its
 * coefficient takes that place, and a fit sets it from the data like any
 * other linear parameter. The strength of the term, and its sign, follow
 * the data, so the term does not by itself keep atoms apart at distances
 * that the data do not hold.
 *
 * The term acts only on the element pairs of its line, within `RCUT2B`,
 * tapered by the cutoff function. The pairs of one line share one
 * coefficient; a pair that no `D2_ZBL` line names has no such term.
 *
 * Under `M_BLR BF_Linear` the term is a pair term whose strength is the
 * fitted coefficient. Under `BF_Polynomial2` it enters only through
 * products of components, its own square included (and through the
 * intercepts under `BIAS true`); under `M_KRR` it enters through the
 * kernel. Neither model makes it a pair repulsion of a set strength.
 *
 * A fit learns the energy of close contacts only from structures that
 * hold them, so the data need such structures for each element pair that
 * an MD run can reach. A repulsion that only the LAMMPS script
 * adds (`pair_style hybrid/overlay`) is not part of the fit, and
 * `tadah predict` does not see it. A repulsion of a set strength that the
 * fit, `tadah predict` and `pair_style tadah` share is a core of the
 * potential (`CORE ZBL <EL1> <EL2> r1 r2`), with no fitted coefficient.
 */
class D2_ZBL : public D2_Base {
private:
  std::string lab="D2_ZBL";
  double phi(const double x) const; // x = r/a
  // dphi/dx
  double dphi(const double x) const; // x = r/a
  // d^2 phi / dx^2 (needed by calc_dXijdri_dtheta force chain rule)
  double d2phi(const double x) const;
  double screening_length(int, int) const; // a =
  double a0=0.52917721067; // bohr radius
  double s0=0.88534; // bohr radius
  double p0=0.23; // bohr radius
  double p1=0.23; // bohr radius
  double **a = nullptr; // precomputed screening length
  // index in ATOM of each Z, -1 for an element ATOM does not list
  int types[119];
  // the screening length a of the pair Zi-Zj; throws for an element ATOM
  // does not list (the pairs * * are set for every element)
  double screening(int Zi, int Zj) const;
  int ntypes=0; // number of elements for this calc
public:
  D2_ZBL();
  D2_ZBL(const tadah::core::Context &context);
  ~D2_ZBL();
  void calc_aed(
    const int Zi,
    const int Zj,
    const double rij,
    const double ,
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

  /** Closed-form analytical derivatives of D2_ZBL w.r.t. its
   *  hyperparameters. Exposed via meta(): RCUT2B (real-space cutoff)
   *  plus the four TYPE2B-positional screening params (a0, s0, p0, p1).
   *
   *  D2_ZBL contributes one component per pair:
   *    aed(fidx) = +w(Zj) (Zi Zj / r) phi(r / a) fc(r)
   *  with screening length a = s0 a0 / (Zi^p0 + Zj^p1) and Moliere phi.
   *
   *  Closed forms:
   *    dD/d rcut = w(Zj) (Zi Zj / r) phi(r/a) dfc/d rcut
   *    dD/d theta = w(Zj) (Zi Zj / r) dphi(r/a) dx/d theta fc(r)
   *      where x = r/a, dx/d theta = -(x/a) da/d theta, and:
   *        da/da0 = a / a0
   *        da/ds0 = a / s0
   *        da/dp0 = -a Zi^p0 ln(Zi) / (Zi^p0 + Zj^p1)
   *        da/dp1 = -a Zj^p1 ln(Zj) / (Zi^p0 + Zj^p1)
   *
   *  arg_pos convention (ParamMeta::arg_pos): the 1-based position of the
   *  value on the descriptor's TYPE2B line, whose first value is the name
   *  D2_ZBL:
   *    arg_pos == 2 -> a0  (config index 1)
   *    arg_pos == 3 -> s0  (config index 2)
   *    arg_pos == 4 -> p0  (config index 3)
   *    arg_pos == 5 -> p1  (config index 4)
   */
  bool calc_dDdtheta(
      const std::string& theta_name,
      int                arg_pos,
      const int          Zi,
      const int          Zj,
      const double       rij,
      const double       rij_sq,
      tadah::core::aed_type& dD_buf,
      const double       scale = 1) const override;

  /** Closed-form derivative of the D2_ZBL force-descriptor radial
   *  component (column 0 of fd_ij) w.r.t. its hyperparameters.
   *
   *    fd_radial = w(Zj) * [E_ZBL(r) * f_c'(r) + dE_ZBL/dr * f_c(r)]
   *
   *  with E_ZBL = Zi Zj / r * phi(r/a). Only `a(a0, s0, p0, p1)` and
   *  fc, fcp depend on theta. For theta ∈ {a0, s0, p0, p1}:
   *
   *    d/d theta (fd_radial) = -w(Zj) (Zi Zj / a²) * da/d theta
   *                            * [dphi(x) f_c'(r) + d²phi(x) f_c(r) / a]
   *
   *  (Derivation: ∂E/∂θ = -(Zi Zj / a²) dphi · da/dθ;
   *               ∂(dE/dr)/∂θ = -(Zi Zj · x · d²phi / (r · a²)) · da/dθ;
   *               x/r = 1/a → factor simplifies as shown.)
   *
   *  For theta = RCUT2B only fc and fcp depend on theta:
   *    d/d rcut = w(Zj) * [E_ZBL · dfcp/d rcut + dE_ZBL/dr · dfc/d rcut].
   *
   *  Z=1 (H) corner case: ln(1)=0 makes da/dp0 = 0 for Zi=1 (and
   *  da/dp1 = 0 for Zj=1). Closed form returns true and contributes 0,
   *  matching the FD reference. */
  bool calc_dXijdri_dtheta(
      const std::string& theta_name,
      int                arg_pos,
      const int          Zi,
      const int          Zj,
      const double       rij,
      const double       rij_sq,
      tadah::core::fd_type& dfd_ij,
      const double       scale = 1) const override;

  std::string label() const override;
  void smoothness_findings(std::vector<SmoothnessFinding> &out) const override;
  void init() override;
  std::optional<DescriptorMeta> meta() const override;
  /** D2_Base::depends_on(), and the family parameters a0, s0, p0 and p1 of
   *  the TYPE2B line: TYPE2B positions 2 to 5 (the label is 1), as
   *  calc_dDdtheta takes them. */
  bool depends_on(const std::string &theta_name, int arg_pos) const override {
    return (theta_name == "TYPE2B" && arg_pos >= 2 && arg_pos <= 5) ||
           D2_Base::depends_on(theta_name, arg_pos);
  }
};
} // namespace models
} // namespace tadah
#endif
