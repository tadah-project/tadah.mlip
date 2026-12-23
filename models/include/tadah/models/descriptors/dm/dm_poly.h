// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef DM_POLY_H
#define DM_POLY_H
#include <tadah/models/descriptors/dm/dm_base.h>
#include <tadah/models/descriptors/dm/radial_policies.h>
#include <tadah/models/descriptors/dm/dm_registered_names.h>

namespace tadah {
namespace models {

/* =========================================================================
 * Aggregation mode tags — select how the channel function F is applied.
 * ========================================================================= */

/**
 * \brief PowerSpectrum aggregation: \f$V_{L,c} = \mathcal{F}(\varrho_{L,c})\f$
 *
 * The orbital densities are first squared and summed to give the invariant
 * power-spectrum scalar
 * \f$ \varrho_{L,c} = \sum_o \frac{L!}{l_x!\,l_y!\,l_z!}\,\rho_{L,o,c}^2 \f$,
 * then \f$\mathcal{F}\f$ is applied.  **Rotationally invariant for any F.**
 */
struct PowerSpectrum {};

/**
 * \brief OrbitalWise aggregation: \f$V_{L,c} = \sum_o \frac{L!}{l_x!\,l_y!\,l_z!}\,\mathcal{F}(\rho_{L,o,c})\f$
 *
 * \f$\mathcal{F}\f$ is applied to each individual orbital density before
 * the weighted sum.  Equivalent to DM_mEAD for BlipRadial.
 *
 * \warning Rotationally invariant **only** when \f$\mathcal{F}=\rho^2\f$ (F_SQ)
 * and \f$L>0\f$.  For any other F and L>0 the descriptor is NOT invariant.
 * See \ref DM_mEAD for the proof.  Prefer PowerSpectrum for invariance.
 */
struct OrbitalWise {};

/* =========================================================================
 * DM_Poly
 * ========================================================================= */

/** \brief Generalised many-body descriptor: a radial basis, an
 *  aggregation and an embedding function, which its label names.
 *
 * \f[
 *   \rho_{i}^{L,c,l_x,l_y,l_z}
 *   = \sum_{j \neq i} x_{ij}^{l_x}\,y_{ij}^{l_y}\,z_{ij}^{l_z}\,
 *     \phi_c(r_{ij})\,f_c(r_{ij})
 * \f]
 *
 * where \f$ \phi_c \f$ is the radial basis function c, a blip or a
 * Gaussian of centre `CGRIDMB` and width `SGRIDMB`, and \f$ f_c \f$ the
 * cutoff function. The embedding function \f$ \mathcal{F} \f$ reads its
 * own keys (Embedding functions).
 *
 * The `DM_P4PS_*` and `DM_P4OW_*` labels take for \f$ \phi_c \f$ the M
 * orthonormal polynomial functions of `D2_Poly4`, with \f$ r_c \f$
 * `RCUTMB` and the inner radius `RINMB`: their TYPEMB line gives L and M,
 * and they read no grid. With `RCTYPEMB Cut_Dummy` their densities are
 * continuous to the third derivative.
 *
 * The `DM_BSPS_*` and `DM_BSOW_*` labels take for \f$ \phi_c \f$ the M
 * spherical Bessel functions of `D2_Bessel`, with \f$ r_c \f$ `RCUTMB`,
 * the exponent of the envelope `PENVMB` (6 without it) and, with `RINMB`,
 * an inner switch; their TYPEMB line gives L and M, and they read no grid.
 * With `RCTYPEMB Cut_Dummy` their densities are continuous to the third
 * derivative.
 *
 * **Spherical aggregation** (`DM_PS_*`, `DM_GPS_*`), rotationally
 * invariant for every embedding function:
 * \f[
 *   V_{i}^{L,c} = \mathcal{F}\!\left(
 *     \sum_{\substack{l_x+l_y+l_z=L}} \frac{L!}{l_x!\,l_y!\,l_z!}\,
 *     (\rho_{i}^{L,c,l_x,l_y,l_z})^2
 *   \right)
 * \f]
 *
 * **Orbital-wise aggregation** (`DM_OW_*`, `DM_GOW_*`), the form of
 * DM_mEAD: rotationally invariant for L = 0, and for L > 0 only with the
 * \f$ \rho^2 \f$ embedding (`SQ`):
 * \f[
 *   V_{i}^{L,c} = \sum_{\substack{l_x+l_y+l_z=L}} \frac{L!}{l_x!\,l_y!\,l_z!}\,
 *   \mathcal{F}(\rho_{i}^{L,c,l_x,l_y,l_z})
 * \f]
 *
 * The multinomial prefactor is normalised by \f$(4r_c)^L\f$.
 */
template <typename ChannelFn,
          typename RadialBasis = BlipRadial,
          typename AggMode     = PowerSpectrum>
class DM_Poly : public DM_Base {
private:
  int Lmax = 0;
  // the registered name
  std::string lab = DM_Poly_name<ChannelFn, RadialBasis, AggMode>::value;
  tadah::core::v_type sgrid;
  tadah::core::v_type cgrid;
  /** The number of radial functions: the size of CGRIDMB, or M of the
   *  TYPEMB line for a policy that reads no grids. */
  std::size_t ng_ = 0;
  RadialBasis radial;
  std::vector<std::vector<std::vector<int>>> orbitals;
  std::vector<std::vector<double>> fac;
  size_t gen_atomic_orbitals(int L);
  double rc;
  ChannelFn emb;
  /** Output dimension per L channel.
   *  For standard functions: odim == cgrid.size().
   *  For dimension-expanding functions (F_Blip): odim == emb.output_dim(). */
  size_t odim = 0;

public:
  DM_Poly();
  DM_Poly(const tadah::core::Context&);
  void calc_aed(
    tadah::core::rho_type& rho,
    tadah::core::aed_type& aed) const override;
  void calc_dXijdri_dXjidri(
    const int Zi,
    const int Zj,
    const double rij,
    const double rij_sq,
    const tadah::core::Vec3d& vec_ij,
    tadah::core::rho_type& rhoi,
    tadah::core::rho_type& rhoj,
    tadah::core::fd_type& fd_ij,
    const double scale = 1) const override;
  void calc_dXijdri(
    const int Zi,
    const int Zj,
    const double rij,
    const double rij_sq,
    const tadah::core::Vec3d& vec_ij,
    tadah::core::rho_type& rhoi,
    tadah::core::fd_type& fd_ij,
    const double scale = 1) const override;
  std::string label() const override;
  void smoothness_findings(std::vector<SmoothnessFinding> &out) const override;
  /** DM_Base::depends_on(), the scalar keys of the embedding function
   *  (ChannelFn::scalar_keys()), and RINMB for a policy without grids
   *  (BesselRadial: when its basis has an inner switch). */
  bool depends_on(const std::string &theta_name, int arg_pos) const override {
    for (const std::string &k : ChannelFn::scalar_keys())
      if (theta_name == k) return true;
    if constexpr (is_bessel_radial<RadialBasis>) {
      if (theta_name == "RINMB") return radial.basis.switched();
    } else if constexpr (!RadialBasis::reads_grids) {
      if (theta_name == "RINMB") return true;
    }
    return DM_Base::depends_on(theta_name, arg_pos);
  }
  void init_rhoi(tadah::core::rho_type& rhoi) override;
  /** The ng radial functions of the basis times the cutoff function
   *  (DM_Base::radial_size()). */
  std::size_t radial_size() const override { return ng_; }
  void radial_functions(double r, double *g, double *dg) const override {
    radial.eval(r, fcut->calc(r), fcut->calc_prime(r), sgrid, cgrid, g, dg,
                ng_);
  }
  void calc_rho(
    const int Zi,
    const int Zj,
    const double rij,
    const double rij_sq,
    const tadah::core::Vec3d& vec_ij,
    tadah::core::rho_type& rho,
    const double scale = 1) const override;
  /** One evaluation of the density of the pair, added to both atoms
   *  (DM_Base::calc_rho_pair). */
  void calc_rho_pair(
    const int Z,
    const double rij,
    const double rij_sq,
    const tadah::core::Vec3d &vec_ij,
    tadah::core::rho_type& rhoi,
    tadah::core::rho_type& rhoj,
    const double scale=1) const override;
  void init() override;
  std::optional<DescriptorMeta> meta() const override;
  // Radial family comes from the compile-time policy (BlipRadial/GaussianRadial;
  // none for a policy of functions of r alone, PolyRadial); the
  // ChannelFn/AggMode axes are orthogonal to the radial basis.
  std::optional<BasisKind> basis_kind() const override {
    if constexpr (RadialBasis::reads_grids) return RadialBasis::kind;
    else return std::nullopt;
  }
};

} // namespace models
} // namespace tadah

#include "dm_poly.hpp"

#endif
