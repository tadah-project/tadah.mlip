// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <tadah/models/descriptors/dm/dm_base.h>
#include <tadah/models/descriptors/dm/embed_kernel.h>

namespace tadah {
namespace models {
class DM_Embed : public DM_Base {
  std::unique_ptr<EmbedEvaluator> evaluator_;
  struct Parameter {
    bool owned = false, density = false;
    char field = ' ';
    std::size_t index = 0;
  };
  Parameter parameter(const std::string &, int) const;
  /** The embedding functions the derivative with respect to a parameter of
   * the embedding or the density can change at density rho. */
  EmbedRange embedding_terms(const Parameter &, double rho) const;
  /** scale f'(r) / r of the density f of the pair at r, false when the
   * pair adds no force. */
  bool force_prefactor(int, int, double r, double scale, double &) const;
  /** Adds pref F_i'(rho) v to the rows of fd, F_i' from rho (calc_aed). */
  void add_force(double pref, const core::Vec3d &v, const core::rho_type &rho,
                 core::fd_type &fd) const;

public:
  DM_Embed();
  explicit DM_Embed(const core::Context &);
  void init() override;
  std::string label() const override { return "DM_Embed"; }
  void smoothness_findings(std::vector<SmoothnessFinding> &out) const override;
  const EmbedEvaluator &evaluator() const { return *evaluator_; }
  void init_rhoi(core::rho_type &) override;
  void calc_rho(int, int, double, double, const core::Vec3d &, core::rho_type &,
                double = 1) const override;
  /** The density of the pair evaluated once, added to both atoms. */
  void calc_rho_pair(int, double, double, const core::Vec3d &,
                     core::rho_type &, core::rho_type &,
                     double = 1) const override;
  void calc_aed(core::rho_type &, core::aed_type &) const override;
  void calc_dXijdri(int, int, double, double, const core::Vec3d &,
                    core::rho_type &, core::fd_type &,
                    double = 1) const override;
  void calc_dXijdri_dXjidri(int, int, double, double, const core::Vec3d &,
                            core::rho_type &, core::rho_type &, core::fd_type &,
                            double = 1) const override;
  bool eam_form() const override { return true; }
  std::size_t component_basis_size(const std::string &) const override;
  bool component_basis_curve(const std::string &, std::size_t, double, bool,
                             double &, double &) const override;
  bool component_cutoff(const std::string &, double, double &,
                        double &) const override;
  void eam_density(int, int, double, double &, double &) const override;
  void eam_embed(const core::t_type &, double, double &,
                 double &) const override;
  /** The largest centre + support / eta of the embedding components, for
   *  a basis of compact support (Blip, Blip5, WendlandC2, WendlandC4). */
  std::optional<double> eam_embed_support() const override;
  std::optional<double> eam_embed_top() const override;
  std::optional<EmbF0Mode> embf0_mode() const override;
  std::optional<double> raw_embedding_f0(const core::t_type &) const override;
  std::optional<DescriptorMeta> meta() const override;
  /** WATOM (D_Base::depends_on: its density is weighted by it), and a
   *  component path of its ID that names a parameter of its block
   *  (<ID>.DENSITY.CENTRES, ...), whether it differentiates it or not.
   *  Not RCUTMB: its cutoff is the block's (<ID>.DENSITY.CUTOFF.RADIUS). */
  bool depends_on(const std::string &, int) const override;
  bool calc_drhoi_dtheta(const std::string &, int, int, int, double, double,
                         const core::Vec3d &, core::rho_type &,
                         double = 1) const override;
  bool calc_daed_dtheta(const std::string &, int, const core::rho_type &,
                        const core::rho_type &, core::aed_type &,
                        double = 1) const override;
  bool calc_dXijdri_dtheta(const std::string &, int, int, int, double, double,
                           const core::Vec3d &, const core::rho_type &,
                           const core::rho_type &, core::fd_type &,
                           double = 1) const override;
};
} // namespace models
} // namespace tadah
