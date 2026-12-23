// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/eam/eam_form.h>

#include <tadah/core/intercept_layout.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/registry.h>
#include <tadah/models/descriptors/dm/dm_mjoin.h>
#include <tadah/models/functions/function_base.h>
#include <tadah/models/functions/weights_fit.h>

#include <memory>
#include <stdexcept>

namespace tadah {
namespace models {

namespace {

const core::Context &checked(const core::Context &c) {
  if (c.get<bool>("DIMER", 0))
    throw std::runtime_error(
        "DIMER true: the energy of a molecule pair has no EAM form");
  const std::string model = c.get<std::string>("MODEL", 1);
  if (model != "BF_Linear" && model != "Kern_Linear")
    throw std::runtime_error(
        "the model " + c.get<std::string>("MODEL", 0) + " " + model +
        " is not linear: only a linear model (BF_Linear or Kern_Linear) "
        "has the EAM form");
  if (!c.has_stored("ATOM") || c.size("ATOM") == 0)
    throw std::runtime_error("the potential names no element (ATOM)");
  return c;
}

}  // namespace

EamForm::EamForm(const core::Context &potential)
    : c_(checked(potential)), S_(c_), core_(c_) {
  p2b_ = c_.get<bool>("INIT2B");
  mb_ = c_.get<bool>("INITMB");
  if (mb_) {
    if (dynamic_cast<const DM_mJoin *>(S_.dmb))
      throw std::runtime_error(
          "TYPEMB joins several many-body blocks: the EAM form has one "
          "density and one embedding function");
    if (!S_.dmb->eam_form())
      throw std::runtime_error(
          "the many-body term " + S_.dmb->label() +
          " is not of the EAM form, a function of a sum of pair densities "
          "(DM_Embed and DM_REAM are)");
  }
  std::unique_ptr<Function_Base> fb(
      core::factory<Function_Base, core::Context &>(
          c_.get<std::string>("MODEL", 1), c_));
  if (!fb)
    throw std::runtime_error("cannot build the model function " +
                             c_.get<std::string>("MODEL", 1));
  const std::size_t dsize = S_.descriptor_size();
  require_weights_fit(c_, dsize, *fb);
  w_.resize(dsize);
  c_.get<core::t_type>("WEIGHTS", w_);
  aed_ = core::aed_type(dsize);
  fd_ = core::fd_type(dsize);

  const auto col = core::intercept_columns_by_Z(c_);
  for (std::size_t i = 0; i < c_.size("ATOM"); ++i) {
    const std::string s = c_.get<std::string>("ATOM", i);
    const int Z = core::PeriodicTable::find_by_symbol(s).Z;
    symbols_.push_back(s);
    Z_.push_back(Z);
    // The energy of a linear model's intercept column is its weight.
    bias_.push_back(S_.bias > 0 && col[Z] >= 0 ? w_(col[Z]) : 0.0);
  }
  rc2b_ = p2b_ ? S_.d2b->get_rcut() : 0.0;
  rcmb_ = mb_ ? S_.dmb->get_rcut() : 0.0;
}

EamForm::~EamForm() = default;

std::string EamForm::density_label() const {
  return mb_ ? S_.dmb->label() : std::string();
}

std::optional<double> EamForm::embedding_support() const {
  return mb_ ? S_.dmb->eam_embed_support() : std::nullopt;
}

void EamForm::phi(std::size_t i, std::size_t j, double r, double &v,
                  double &d) const {
  v = d = 0.0;
  if (p2b_ && r < rc2b_) {
    const std::size_t n = w_.size();
    const int zz[2][2] = {{Z_[i], Z_[j]}, {Z_[j], Z_[i]}};
    for (const auto &z : zz) {
      aed_.set_zero();
      fd_.set_zero();
      S_.d2b->calc_all(z[0], z[1], r, r * r, aed_, fd_, 1.0);
      for (std::size_t k = 0; k < n; ++k) {
        v += 0.5 * w_(k) * aed_(k);
        d += 0.5 * w_(k) * fd_(k, 0);
      }
    }
  }
  if (const BaselineTerm *t = core_.term(Z_[i], Z_[j])) {
    double cv = 0.0, cd = 0.0;
    t->eval(r, cv, cd);
    v += cv;
    d += cd;
  }
}

void EamForm::rho(std::size_t i, std::size_t j, double r, double &v,
                  double &d) const {
  v = d = 0.0;
  if (!mb_ || !(r < rcmb_)) return;
  S_.dmb->eam_density(Z_[i], Z_[j], r, v, d);
}

void EamForm::embed(std::size_t i, double x, double &v, double &d) const {
  v = d = 0.0;
  if (mb_) S_.dmb->eam_embed(w_, x, v, d);
  v += bias_[i];
}

}  // namespace models
}  // namespace tadah
