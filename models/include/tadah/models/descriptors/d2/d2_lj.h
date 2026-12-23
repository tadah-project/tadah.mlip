// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef D2_LJ_H
#define D2_LJ_H

#include <tadah/models/descriptors/d2/d2_base.h>

namespace tadah {
namespace models {

/** \brief Lennard-Jones descriptor: the two pair terms of the 12-6
 *  potential.
 *
 * The line is `TYPE2B D2_LJ <EL1> <EL2> ...`, with no parameter. The
 * descriptor of atom i has two components:
 *
 * \f[
 * D_{i,1} = -\frac{1}{2} \sum_{j \neq i} w_{ij}\, r_{ij}^{-6} f_c(r_{ij}),
 * \qquad
 * D_{i,2} = \frac{1}{2} \sum_{j \neq i} w_{ij}\, r_{ij}^{-12} f_c(r_{ij})
 * \f]
 *
 * where \f$ f_c \f$ is the cutoff function and \f$ w_{ij} \f$ the pair
 * weight of `WATOM`: each atom of a pair holds half of its terms.
 *
 * With a linear model (`BF_Linear` or `Kern_Linear`), \f$ C_6 \f$ and
 * \f$ C_{12} \f$ are the linear parameters of the two components. The
 * energy of a pair of atoms is then the Lennard-Jones potential times
 * \f$ f_c \f$:
 *
 * \f[
 * w_{ij} \Big( \frac{C_{12}}{r_{ij}^{12}} - \frac{C_6}{r_{ij}^6} \Big)
 * = 4 \epsilon \Big( \Big(\frac{\sigma}{r_{ij}}\Big)^{12}
 * - \Big(\frac{\sigma}{r_{ij}}\Big)^6 \Big),
 * \qquad
 * \sigma = \Big(\frac{C_{12}}{C_6}\Big)^{1/6}, \quad
 * \epsilon = \frac{w_{ij} C_6^2}{4 C_{12}}.
 * \f]
 *
 * These \f$ \sigma \f$ and \f$ \epsilon \f$ compare with literature values
 * when the potential has no other descriptor; `BIAS true` then adds only a
 * constant energy per atom, one for each species.
 *
 * With `DIMER` on, each atom holds the whole pair terms, without the factor
 * 1/2, and \f$ \epsilon = w_{ij} C_6^2 / (2 C_{12}) \f$.
 */
class D2_LJ : public D2_Base {
private:
  std::string lab="D2_LJ";
public:
  D2_LJ();
  D2_LJ(const tadah::core::Context &context);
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

  /** Closed-form analytical derivatives of D2_LJ w.r.t. its
   *  hyperparameters. Only RCUT2B is exposed (sigma / epsilon are
   *  recovered post-fit from the C_6 / C_12 linear regression
   *  coefficients — they are not descriptor params, see d2_lj.h docs).
   *
   *  D2_LJ contributes two components per pair:
   *    aed(fidx)   = -w(Zj) r^-6  fc(r)
   *    aed(fidx+1) = +w(Zj) r^-12 fc(r)
   *
   *  Only fc depends on rcut. So:
   *    dD/d rcut (fidx)   = -w(Zj) r^-6  * dfc/d rcut
   *    dD/d rcut (fidx+1) = +w(Zj) r^-12 * dfc/d rcut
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

  /** Closed-form ∂(fd_radial)/∂ rcut for D2_LJ.
   *
   *  Per-pair force descriptor radial component (column 0):
   *    fd(fidx,  0) = w(Zj) * ( 6 r^-7 fc - r^-6  fcp)
   *    fd(fidx+1,0) = w(Zj) * (-12 r^-13 fc + r^-12 fcp)
   *
   *  Only fc and fcp depend on rcut, so:
   *    d/d rcut (fidx,0)   = w(Zj) * ( 6 r^-7 * dfc/d rcut - r^-6  * dfcp/d rcut)
   *    d/d rcut (fidx+1,0) = w(Zj) * (-12 r^-13 * dfc/d rcut + r^-12 * dfcp/d rcut)
   *
   *  Non-RCUT2B theta returns false (sigma/epsilon are post-fit, not
   *  HPO params). */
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
};
} // namespace models
} // namespace tadah
#endif
