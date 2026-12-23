// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/descriptors/d2/d2_poly4.h>
#include <tadah/models/descriptors/closed_form_meta.h>
#include <tadah/models/descriptors/descriptor_text.h>
#include <tadah/core/number_format.h>

#include <cmath>
#include <stdexcept>
#include <string>

namespace tadah {
namespace models {

D2_Poly4::D2_Poly4() { init(); }

D2_Poly4::D2_Poly4(const tadah::core::Context &c) : D2_Base(c) {
  if (!c.get<bool>("INIT2B")) return;
  init();
  const double m = c.get<double>("TYPE2B", 1);
  const std::string &m_name = descriptor_text(lab)->params.at(0).names.at(0);
  if (!(m >= 1) || std::floor(m) != m || m > 1000)
    throw std::runtime_error(lab + " takes a whole number " + m_name +
                             " of functions from 1 to 1000; the TYPE2B "
                             "line gives " + m_name + " = " +
                             c.get<std::string>("TYPE2B", 1));
  if (!c.contains("RIN2B") || c.size("RIN2B") != 1)
    throw std::runtime_error(lab + " takes one RIN2B value, its inner "
                             "radius in Å");
  const double rin = c.get<double>("RIN2B");
  const double rcut = get_rcut();
  if (!(rin > 0) || !(rin < rcut))
    throw std::runtime_error(lab + " takes an RIN2B above 0 and below its "
                             "RCUT2B; RIN2B is " +
                             c.get<std::string>("RIN2B") + " and RCUT2B " +
                             tadah::core::format_roundtrip(rcut));
  basis = Poly4Basis(static_cast<std::size_t>(m), rcut, rin);
  s = basis.size();
  init_for_atoms(get_init_atoms(c));
}

void D2_Poly4::calc_aed(const int Zi, const int Zj, const double rij,
                        const double, tadah::core::aed_type &aed,
                        const double scale) const {
  if (!is_init_for_atoms(Zi, Zj) || rij > get_rcut()) return;
  // g_k = fac.g Q_k: the common factor is folded into the scale.
  const double f = scale * weights[Zi][Zj] * fcut->calc(rij);
  basis.visit_factored<0>(rij, [&](const Poly4Basis::Factors &fac) {
    const double a = f * fac.g;
    return [&aed, a, this](std::size_t k, double q, double) {
      aed(fidx + k) += a * q;
    };
  });
}

void D2_Poly4::calc_dXijdri(const int Zi, const int Zj, const double rij,
                            const double, tadah::core::fd_type &fd_ij,
                            const double scale) const {
  if (!is_init_for_atoms(Zi, Zj) || rij > get_rcut()) return;
  const double w = scale * weights[Zi][Zj];
  const double fc = fcut->calc(rij), fcp = fcut->calc_prime(rij);
  // w (fc g_k' + fcp g_k) = A Q_k + B W_k.
  if (!basis.visit_factored<1>(rij, [&](const Poly4Basis::Factors &fac) {
        const double A = w * (fc * fac.gq + fcp * fac.g), B = w * fc * fac.gw;
        return [&fd_ij, A, B, this](std::size_t k, double q, double wq) {
          fd_ij(fidx + k, 0) = A * q + B * wq;
        };
      }))
    for (std::size_t k = 0; k < s; ++k) fd_ij(fidx + k, 0) = 0;
}

void D2_Poly4::calc_all(const int Zi, const int Zj, const double rij,
                        const double, tadah::core::aed_type &aed,
                        tadah::core::fd_type &fd_ij,
                        const double scale) const {
  if (!is_init_for_atoms(Zi, Zj) || rij > get_rcut()) return;
  const double w = scale * weights[Zi][Zj];
  const double fc = fcut->calc(rij), fcp = fcut->calc_prime(rij);
  if (!basis.visit_factored<1>(rij, [&](const Poly4Basis::Factors &fac) {
        const double G = w * fc * fac.g;
        const double A = w * (fc * fac.gq + fcp * fac.g), B = w * fc * fac.gw;
        return [&aed, &fd_ij, G, A, B, this](std::size_t k, double q,
                                             double wq) {
          aed(fidx + k) += G * q;
          fd_ij(fidx + k, 0) = A * q + B * wq;
        };
      }))
    for (std::size_t k = 0; k < s; ++k) fd_ij(fidx + k, 0) = 0;
}

// d/d rcut of w g_k(r) f_c(r): the basis ends at RCUT2B (Poly4Basis::
// visit_drcut) and the cutoff function has its radius there (calc_drcut).
bool D2_Poly4::calc_dDdtheta(const std::string &theta_name, int arg_pos,
                             const int Zi, const int Zj, const double rij,
                             const double, tadah::core::aed_type &dD_buf,
                             const double scale) const {
  if (!is_init_for_atoms(Zi, Zj) || rij > get_rcut()) return false;
  if (theta_name == "RCUT2B") {
    const double w = scale * weights[Zi][Zj];
    const double fc = fcut->calc(rij), dfc = fcut->calc_drcut(rij);
    basis.visit_drcut(rij, [&](std::size_t k, double gc, double) {
      dD_buf(fidx + k) += w * gc * fc;
    });
    if (dfc != 0.0)
      basis.visit<0>(rij, [&](std::size_t k, double g, double, double) {
        dD_buf(fidx + k) += w * g * dfc;
      });
    return true;
  }
  if (theta_name == "WATOM") {
    if (!has_watom_arg_pos(arg_pos)) return false;
    const double chain = dweight_dw_n(Zi, Zj, arg_pos);
    if (chain != 0.0) {
      const double f = scale * chain * fcut->calc(rij);
      basis.visit<0>(rij, [&](std::size_t k, double g, double, double) {
        dD_buf(fidx + k) += f * g;
      });
    }
    return true;
  }
  return false;
}

// d/d rcut of w (g_k' f_c + g_k f_c').
bool D2_Poly4::calc_dXijdri_dtheta(const std::string &theta_name,
                                   int arg_pos, const int Zi, const int Zj,
                                   const double rij, const double,
                                   tadah::core::fd_type &dfd_ij,
                                   const double scale) const {
  if (!is_init_for_atoms(Zi, Zj) || rij > get_rcut()) return false;
  const double fc = fcut->calc(rij), fcp = fcut->calc_prime(rij);
  if (theta_name == "RCUT2B") {
    const double w = scale * weights[Zi][Zj];
    const double dfc = fcut->calc_drcut(rij);
    const double dfcp = fcut->calc_prime_drcut(rij);
    basis.visit_drcut(rij, [&](std::size_t k, double gc, double dgc) {
      dfd_ij(fidx + k, 0) += w * (dgc * fc + gc * fcp);
    });
    if (dfc != 0.0 || dfcp != 0.0)
      basis.visit<1>(rij, [&](std::size_t k, double g, double dg, double) {
        dfd_ij(fidx + k, 0) += w * (dg * dfc + g * dfcp);
      });
    return true;
  }
  if (theta_name == "WATOM") {
    if (!has_watom_arg_pos(arg_pos)) return false;
    const double chain = dweight_dw_n(Zi, Zj, arg_pos);
    if (chain != 0.0)
      basis.visit<1>(rij, [&](std::size_t k, double g, double dg, double) {
        dfd_ij(fidx + k, 0) += scale * chain * (fc * dg + fcp * g);
      });
    return true;
  }
  return false;
}

std::string D2_Poly4::label() const { return lab; }

void D2_Poly4::init() { nparams = 1; }

std::optional<DescriptorMeta> D2_Poly4::meta() const {
  DescriptorMeta dm = make_closed_form_meta(
      lab, "RCUT2B", [](const SeedView &v) -> std::size_t {
        if (!v.contains("TYPE2B") || v.size("TYPE2B") < 2) return 0;
        const double m = v.get<double>("TYPE2B", 1);
        return m >= 1 ? static_cast<std::size_t>(m) : 0;
      });
  dm.params.front().role =
      "Outer cutoff for the 2-body neighbour sum and the radius where "
      "every polynomial function ends.";
  return dm;
}

} // namespace models
} // namespace tadah
