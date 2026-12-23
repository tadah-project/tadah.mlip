// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/solvers/startup_validation.h>
#include <tadah/solvers/algorithms_asa.h>
#include <tadah/solvers/analytical_gate.h>
#include <tadah/solvers/backend_rules.h>
#include <tadah/solvers/fd_stencil.h>
#include <tadah/solvers/pc_fail_grading.h>
#include <tadah/solvers/phase_specs.h>
#include <tadah/solvers/scale_validation.h>
#include <tadah/solvers/strategy_rules.h>
#include <tadah/solvers/strict_parse.h>

#include <tadah/core/intercept_layout.h>
#include <tadah/core/logger.h>
#include <tadah/core/number_format.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/utils.h>
#include <tadah/solvers/bump_support_gate.h>
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/optimizer_caps.h>
#include <tadah/solvers/rho_gates.h>
#include <tadah/mlip/data_weights.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/intercepts.h>
#include <tadah/mlip/row_weights.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/trainer.h>
#include <tadah/mlip/training_datasets.h>
#include <tadah/mlip/weight_provisioning.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/models/below_c3.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/atom_element_pairs.h>
#include <tadah/models/descriptors/d_base.h>
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/descriptors/dm/ream_density.h>
#include <tadah/models/descriptors/dm/rhoform.h>
#include <tadah/models/inert_keys.h>
#include <tadah/models/lambda_criterion.h>
#include <tadah/models/eam/pot_curve_edit.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace tadah {
namespace solvers {

namespace {

/* The DM_REAM density of a bare DM_REAM block of the -c configuration,
 * validated for its form from the context (ReamDensity::validate_context),
 * as the DM_REAM constructor does, so an invalid density is a startup
 * error with its own message. Inside a DM_mJoin each DM_REAM child
 * validates itself when probe_model() builds the model. Throws
 * models::DensityFormError. */
void validate_ream_density(const core::Context &train_ctx) {
  core::Context c = train_ctx;   // validate_context may materialise defaults
  const auto label = c.stored_value("TYPEMB", 0);
  if (label && *label == "DM_REAM") models::ReamDensity::validate_context(c);
}

/* `reason` as the first sentence of a longer message: trailing white
 * space removed and one full stop at its end ('.' added unless it ends in
 * '.', '!' or '?'), so the next sentence follows after one space. */
std::string as_sentence(std::string reason) {
  while (!reason.empty() &&
         std::isspace(static_cast<unsigned char>(reason.back())))
    reason.pop_back();
  if (reason.empty() || std::string(".!?").find(reason.back()) ==
                            std::string::npos)
    reason += '.';
  return reason;
}

/* What probe_model() learns from building the model of the -c
 * configuration. */
struct ModelProbe {
  std::size_t weights = 0;                  // derive_weight_count
  std::string function;                     // the basis function or kernel
  std::vector<models::MParamSlot> mparams;  // the MPARAMS it reads
  /* For RCUT2B and RCUTMB, per value of the key: what fixes it
   * (D_Base::cutoff_fixed_by of the two-body or many-body descriptor), ""
   * for a free value. */
  std::map<std::string, std::vector<std::string>> cutoff_fixed;
  /* Why the elements of ATOM that no descriptor describes are refused
   * (models::undescribed_atom_elements), "" when there are none. */
  std::string undescribed;
};

/* The model of the -c configuration builds, as every evaluation builds
 * it (the Trainer: the descriptors, the basis function or kernel and the
 * model): a construction error here -- a DIMER potential with element-
 * named TYPE2B pairs, a descriptor that refuses its grids -- would fail
 * every evaluation (the run then ends "no evaluation produced a usable
 * loss"), and so would a missing or too small SBASIS of a fit that draws
 * basis vectors (M_KRR Kern_Linear 2 too; model_weight_count checks it).
 * Returns the model's weight count (derive_weight_count; SBASIS for
 * a non-linear M_KRR kernel, which has no basis before training), its
 * function, the MPARAMS the function reads (Function_Base::mparams()) and
 * what fixes each RCUT2B/RCUTMB value (D_Base::cutoff_fixed_by).
 * models::DensityFormError keeps its type and message. */
ModelProbe probe_model(const core::Context &train_ctx) {
  try {
    core::Context c = train_ctx;
    tadah::mlip::memory::MLIPWorkspaceManager ws;
    tadah::mlip::Trainer probe(c, ws);
    ModelProbe out;
    out.weights = tadah::mlip::model_weight_count(*probe.fb, probe.context);
    out.function = probe.fb->get_label();
    out.mparams = probe.fb->mparams();
    const std::pair<const char *, const models::D_Base *> cutoffs[] = {
        {"RCUT2B", probe.DCS.d2b}, {"RCUTMB", probe.DCS.dmb}};
    for (const auto &[key, d] : cutoffs) {
      if (!d || !train_ctx.contains(key)) continue;
      auto &why = out.cutoff_fixed[key];
      for (std::size_t i = 0; i < train_ctx.size(key); ++i)
        why.push_back(d->cutoff_fixed_by(i));
    }
    out.undescribed = models::undescribed_atom_elements(
        train_ctx, *probe.DCS.d2b, *probe.DCS.dmb);
    return out;
  } catch (const models::DensityFormError &) {
    throw;
  } catch (const std::exception &e) {
    throw std::runtime_error(
        "the training configuration does not build a model: " +
        as_sentence(e.what()) + " Every evaluation would fail until the "
        "training configuration, or the potential it reads, builds one.");
  }
}

/* Why `s`, which asks for no gradient (obtains_gradients), takes none, as
 * a clause that follows "NLOPT:GD_MLSL_LDS takes no gradient": "" for a
 * backend without a local search of its own; for NLopt's MLSL and AUGLAG,
 * whose local search alone would take one, which search that is:
 * ": NLopt's MLSL and AUGLAG take a gradient only for their local search,
 * and the INNER block's NLOPT:LN_BOBYQA takes none". */
std::string no_gradient_reason(const OptimizerSpec &s) {
  if (!optimizer_caps(s).accepts_inner) return "";
  /* validate_run_policy (require_inner_backend) has refused an MLSL or
   * AUGLAG that runs no local search. */
  const std::optional<OptimizerSpec> local = inner_run_spec(s);
  if (!local) return "";
  return std::string(": NLopt's MLSL and AUGLAG take a gradient only for "
                     "their local search, and ") +
         (s.inner ? "the INNER block's " + local->lib + ":" + local->algo
                  : "NLopt's default local algorithm, " + local->lib + ":" +
                        local->algo + ",") +
         " takes none";
}

/* Why the finite-difference PARAMs of `phase`, which takes no
 * finite-difference gradients with its own settings (takes_fd_gradients),
 * never take effect. */
std::string fd_params_unused_why(const PhaseSpec &phase) {
  const OptimizerSpec &s = phase.spec;
  if (phase.inner)
    return "the local search of an INNER block takes the gradient of the "
           "block it runs in, with that block's finite-difference settings";
  if (s.grad_strategy.value_or(GradStrategy::Numerical) ==
      GradStrategy::Analytical)
    return gradient_key(s) + " ANALYTICAL takes no finite differences" +
           (s.grad_strategy_resolved
                ? " (the resolution of an unset " + gradient_key(s) +
                      " with PC_OBSERVABLE)"
                : std::string());
  return s.lib + ":" + s.algo + " takes no gradient" + no_gradient_reason(s);
}

/* Why the NOISE block's AUTO has no effect on `phase`, the STRATEGY-level
 * phase, which takes no finite-difference gradients (takes_fd_gradients):
 * it measures no slopes, or not with fd_step. */
std::string noise_auto_unused_why(const PhaseSpec &phase) {
  const OptimizerSpec &s = phase.spec;
  if (obtains_gradients(s)) return fd_params_unused_why(phase);
  if (s.lib == "ASA")
    return s.lib + ":" + s.algo + " measures its slopes with probes of its "
           "own (PARAM Delta_X), not with fd_step";
  return s.lib + ":" + s.algo + " measures no slopes" + no_gradient_reason(s);
}

/* Whether the FIT line @p l names the key @p key: a key of the
 * architecture by its name (RCUT2B), a setting by its path, which ends in
 * the key (STAGE1.OBJECTIVE.ESIGMA, train.WDBFILE). */
bool fit_line_names(const tadah::mlip::fit::SettingLine &l,
                    const std::string &key) {
  if (l.values.empty()) return false;
  const std::string path = core::to_upper(l.values.front());
  return path == key ||
         (path.size() > key.size() + 1 &&
          path.compare(path.size() - key.size() - 1, key.size() + 1,
                       "." + key) == 0);
}

/* The FIT line of the FITMODE block @p fitmode that fits the value
 * @p index (from 1) of the key @p key (fit_line_names): the first line of
 * the key whose list holds the index, else the first line of the key;
 * null for none. */
const tadah::mlip::fit::SettingLine *
fit_line_of(const tadah::mlip::fit::FitMode &fitmode, const std::string &key,
            std::size_t index) {
  const tadah::mlip::fit::SettingLine *first = nullptr;
  for (const auto &s : fitmode.stages)
    for (const auto &l : s.second.fit) {
      if (!fit_line_names(l, key))
        continue;
      if (!first) first = &l;
      const std::string list = l.values.size() > 1 ? l.values[1] : "";
      if (list.size() < 3 || list.front() != '(' || list.back() != ')')
        continue;
      try {
        for (const std::size_t i :
             core::parse_indices_strict(list.substr(1, list.size() - 2)))
          if (i == index) return &l;
      } catch (const std::exception &) {
      }
    }
  return first;
}

/* The line that selects a fitted value, as a refusal names it: FIT in a
 * FITMODE block, OPTIM in a stage given without one. */
std::string fit_key(const tadah::mlip::fit::FitMode *fitmode) {
  return fitmode ? "FIT" : "OPTIM";
}

/* The line that selects value @p index of @p key (for 0, the first value
 * it selects), as a refusal names it: by its own word, FIT or OPTIM; with
 * no such line, as fit_key gives it. A stage without a FITMODE block may
 * hold both lines. */
std::string fit_key(const tadah::mlip::fit::FitMode *fitmode,
                    const NFPTargets &trg, const std::string &key,
                    std::size_t index = 0) {
  const auto it = trg.optimap.find(key);
  if (!fitmode && it != trg.optimap.end()) {
    const auto &o = it->second;
    for (std::size_t t = 0; t < o.opt.size() && t < o.line_text.size(); ++t) {
      if (!o.opt[t] || (index > 0 && t + 1 != index)) continue;
      std::istringstream words(o.line_text[t]);
      std::string word;
      words >> word;
      return core::to_upper(word) == "FIT" ? "FIT" : "OPTIM";
    }
  }
  return fit_key(fitmode);
}

/* The refusal of the FIT line of the FITMODE block @p fitmode that fits
 * the value @p index of @p key, for the reason @p why: "Key FIT on line 41
 * of nested.train is not accepted here: <why>"; empty without such a
 * line. */
std::string fit_line_refusal(const tadah::mlip::fit::FitMode *fitmode,
                             const std::string &key, std::size_t index,
                             const std::string &why) {
  const tadah::mlip::fit::SettingLine *line =
      fitmode ? fit_line_of(*fitmode, key, index) : nullptr;
  return line ? "Key FIT on " + line->origin.text() +
                    " is not accepted here: " + why
              : std::string();
}

}  // namespace

std::size_t derive_weight_count(const core::Context &train_ctx) {
  core::Context ctx_copy = train_ctx;
  tadah::mlip::memory::MLIPWorkspaceManager ws;
  tadah::mlip::Trainer probe(ctx_copy, ws);
  return tadah::mlip::model_weight_count(*probe.fb, probe.context);
}

RawEmbeddingF0 derive_raw_embedding_f0(const core::Context &train_ctx) {
  RawEmbeddingF0 out;
  if (!models::context_has_ream(train_ctx) && train_ctx.blocks("DESCRIPTOR").empty()) {
    out.reason = "no DM_REAM many-body block";
    return out;
  }
  if (!models::model_is_linear(train_ctx)) {
    out.reason = "the model is not linear in the descriptor";
    return out;
  }
  try {
    core::Context ctx_copy = train_ctx;
    tadah::mlip::memory::MLIPWorkspaceManager ws;
    tadah::mlip::Trainer probe(ctx_copy, ws);
    const core::Context &pc = probe.context;
    const std::size_t K = probe.fb->get_phi_cols(pc);
    core::t_type w;
    if (pc.has_stored("FIXINDEX") && pc.has_stored("FIXWEIGHT") &&
        core::parse_fixindex(pc, K).size() == K) {
      probe.provision_fixed_weights();
      w = probe.model->get_weights();
      out.source = "FIXWEIGHT";
    }
    /* The -c potential's WEIGHTS: train_ctx's (the Trainer, which builds
     * a model to be fitted, reads none). */
    if (w.size() == 0 && train_ctx.has_stored("WEIGHTS") &&
        train_ctx.size("WEIGHTS") == K) {
      w = core::t_type(K);
      for (std::size_t i = 0; i < K; ++i)
        w(i) = train_ctx.get<double>("WEIGHTS", i);
      out.source = "WEIGHTS";
    }
    if (w.size() == 0) {
      out.kind = RawEmbeddingF0::Kind::PerEvaluation;
      return out;
    }
    std::optional<double> v;
    if (w.size() == probe.DCS.dsize) v = probe.DCS.dmb->raw_embedding_f0(w);
    if (!v) {
      out.source.clear();
      out.reason = "the coefficients do not match the descriptor";
      return out;
    }
    out.kind = RawEmbeddingF0::Kind::Value;
    out.value = *v;
  } catch (const models::DensityFormError &) {
    throw;   // an invalid density form is a configuration error
  } catch (const std::exception &e) {
    out = RawEmbeddingF0{};
    out.reason = std::string("not derivable: ") + e.what();
  }
  return out;
}

bool fixindex_pins_every_weight(const core::Context &ctx) {
  if (!ctx.contains("FIXINDEX")) return false;
  if (ctx.contains("NORM") && ctx.get<bool>("NORM")) return false;
  const std::size_t K = derive_weight_count(ctx);
  return K > 0 &&
         tadah::mlip::classify_weight_source(ctx, K) ==
             tadah::mlip::WeightSource::AllFixedData &&
         !tadah::mlip::basis_drawn_from_training_data(ctx);
}

namespace {

/* Whether an OPTIM line of @p trg searches index @p index (1-based; 0:
 * any) of @p key. */
bool optim_searches(const NFPTargets &trg, const std::string &key,
                    std::size_t index = 0) {
  const auto it = trg.optimap.find(key);
  if (it == trg.optimap.end()) return false;
  const auto &opt = it->second.opt;
  if (index == 0) return std::any_of(opt.begin(), opt.end(),
                                     [](bool b) { return b; });
  return index <= opt.size() && opt[index - 1];
}

/* The OPTIM dimensions of the error scales of @p trg ("ESIGMA", "FSIGMA
 * (1)", ...), in the order ESIGMA, FSIGMA, SSIGMA. */
std::vector<std::string> searched_error_scales(const NFPTargets &trg) {
  std::vector<std::string> out;
  if (optim_searches(trg, "ESIGMA")) out.push_back("ESIGMA");
  for (const char *key : {"FSIGMA", "SSIGMA"})
    for (std::size_t i : {1u, 2u})
      if (optim_searches(trg, key, i))
        out.push_back(std::string(key) + " (" + std::to_string(i) + ")");
  return out;
}

/* Why GRAD_STRATEGY ANALYTICAL cannot form the gradient of a search of an
 * error scale or of a dataset priority (the analytical gradient
 * differentiates the fit with respect to the parameters of the descriptors
 * and of FIXWEIGHT, not its row factors), "" without one. */
std::string error_scale_search_blocker(const NFPTargets &trg) {
  for (const char *key : {"ESIGMA", "FSIGMA", "SSIGMA"})
    if (optim_searches(trg, key))
      return std::string("the fitted ") + key + " is an error scale of the "
             "fit, which the analytical gradient does not differentiate";
  if (optim_searches(trg, "WDBFILE"))
    return "the fitted WDBFILE is a priority of the fit, which the "
           "analytical gradient does not differentiate";
  return "";
}

/* The OPTIM dimensions of WDBFILE of @p trg ("WDBFILE (1)", ...), and
 * whether they are the value of every one of the @p n_datasets training
 * datasets. */
std::vector<std::string> searched_wdbfile(const NFPTargets &trg,
                                          std::size_t n_datasets,
                                          bool &every) {
  std::vector<std::string> out;
  every = n_datasets > 0;
  for (std::size_t i = 1; i <= n_datasets; ++i) {
    if (optim_searches(trg, "WDBFILE", i))
      out.push_back("WDBFILE (" + std::to_string(i) + ")");
    else
      every = false;
  }
  return out;
}

/* An OPTIM line of an error scale or of WDBFILE that cannot change the
 * fit is refused, and every error scale of the fit searched with LAMBDA 0
 * or -1, or with OPTIM LAMBDA, gets a WARNING, as does the WDBFILE of
 * every training dataset (row_weights.h: the fit minimises sum p (r /
 * sigma)^2 + LAMBDA |w|^2, so every error scale times c fits as LAMBDA
 * times c^2, and every priority times c as LAMBDA divided by c):
 *  - the error scale of a quantity the fit does not have (ENERGY, FORCE or
 *    STRESS false): it would change nothing;
 *  - the error scale of the only quantity of the fit (its absolute part
 *    alone with no relative part, FSIGMA b 0) with LAMBDA 0 or -1: it
 *    scales every row alike, which changes no coefficient (the evidence
 *    approximation absorbs it into its beta);
 *  - WDBFILE of a run with one training dataset with LAMBDA 0 or -1: its
 *    value multiplies the priority of every row alike, likewise.
 * With a FITMODE block @p fitmode, a refusal is made at the FIT line of the
 * key and a WARNING names the FIT lines, in the terms of the block: the
 * fit is that of stage 1, whose objective holds the quantities, the error
 * scales and LAMBDA, and a line names a setting by its path
 * (STAGE1.OBJECTIVE.ESIGMA, train.WDBFILE).
 * For a run whose evaluations fit the model. */
void require_error_scale_search_changes_the_fit(
    core::Context &ctx, const NFPTargets &trg,
    const tadah::mlip::fit::FitMode *fitmode) {
  struct Quantity {
    const char *key, *sw, *what, *others;
  };
  const Quantity quantities[3] = {
      {"ESIGMA", "ENERGY", "energies", "forces or stresses"},
      {"FSIGMA", "FORCE", "forces", "energies or stresses"},
      {"SSIGMA", "STRESS", "stresses", "energies or forces"}};
  /* The FIT line of @p key, null without a FITMODE block. */
  const auto fit_of = [&](const std::string &key) {
    return fitmode ? fit_line_of(*fitmode, key, 0) : nullptr;
  };
  /* "Key FIT on line 18 of t.train is not accepted here: " */
  const auto at_fit = [](const tadah::mlip::fit::SettingLine &l) {
    return "Key FIT on " + l.origin.text() + " is not accepted here: ";
  };
  /* "FIT STAGE1.OBJECTIVE.LAMBDA (1)": a FIT line as it is written, its
   * path and its list of indices. */
  const auto fit_text = [](const tadah::mlip::fit::SettingLine &l) {
    std::string out = "FIT " + l.values.front();
    if (l.values.size() > 1 && !l.values[1].empty() &&
        l.values[1].front() == '(')
      out += " " + l.values[1];
    return out;
  };
  std::vector<const Quantity *> on;
  for (const Quantity &q : quantities) {
    const bool has = ctx.get<bool>(q.sw);
    if (has) on.push_back(&q);
    if (!has && optim_searches(trg, q.key)) {
      if (const auto *l = fit_of(q.key))
        throw std::runtime_error(
            at_fit(*l) + q.sw + " is false in the objective of stage 1, "
            "which fits no " + q.what + ", so " + l->values.front() +
            " would change nothing and every candidate would give the same "
            "fit. " + q.sw + " true in the OBJECTIVE block of STAGE1 fits "
            "the " + q.what);
      throw std::runtime_error(
          fit_key(fitmode, trg, q.key) + " " + q.key + ": " + q.sw +
          " is false: the fit "
          "has no " + q.what + ", so " + q.key + " would change nothing and "
          "every candidate would give the same fit. " + q.sw + " true fits "
          "the " + q.what + ".");
    }
  }
  /* Whether the search can multiply the error scale of @p q by any factor:
   * ESIGMA, or the absolute part a of FSIGMA or SSIGMA with its relative
   * part searched too or 0. */
  auto scales = [&](const Quantity &q) {
    const std::string key = q.key;
    if (key == "ESIGMA") return optim_searches(trg, key);
    if (!optim_searches(trg, key, 1)) return false;
    return optim_searches(trg, key, 2) ||
           (ctx.size(key) < 2 || ctx.get<double>(key, 1) == 0.0);
  };
  const bool optim_lambda = optim_searches(trg, "LAMBDA");
  const double lambda = ctx.get<double>("LAMBDA", 0);
  const bool lambda_scale_free = !optim_lambda && (lambda == 0.0 || lambda == -1.0);
  const std::string lambda_text = core::format_roundtrip(lambda);
  /* With a FITMODE block, LAMBDA as the lines of stage 1 give it: its
   * value, or, for the LAMBDA -1 of the line FIT LAMBDA, which the block
   * refuses as a value, that line (null without it). */
  const tadah::mlip::fit::SettingLine *evidence =
      fitmode && lambda == -1.0 ? fit_of("LAMBDA") : nullptr;
  /* How the line FIT LAMBDA fits LAMBDA, with its line: "by the evidence
   * approximation (FIT LAMBDA on line 14 of t.train)", or by the
   * cross-validation of LAMBDA_CRITERION, "by generalised cross-validation
   * (FIT LAMBDA on line 14 of t.train with LAMBDA_CRITERION GCV)". */
  const models::LambdaCriterion criterion = models::lambda_criterion(ctx);
  const auto lambda_method = [&]() {
    return models::lambda_method_words(criterion) + " (FIT LAMBDA on " +
           evidence->origin.text() +
           (criterion == models::LambdaCriterion::Evidence
                ? std::string()
                : std::string(" with LAMBDA_CRITERION ") +
                      models::lambda_criterion_name(criterion)) +
           ")";
  };
  /* "its LAMBDA is 0", "it fits its LAMBDA by the evidence approximation
   * (FIT LAMBDA on line 14 of t.train)": stage 1 the subject. */
  const auto stage1_lambda = [&]() {
    return evidence ? "it fits its LAMBDA " + lambda_method()
                    : "its LAMBDA is " + lambda_text;
  };
  if (on.size() == 1 && lambda_scale_free && scales(*on.front()) &&
      !(std::string(on.front()->key) != "ESIGMA" &&
        optim_searches(trg, on.front()->key, 2))) {
    const Quantity &q = *on.front();
    const std::string why =
        "the error scale of the only quantity scales every row of the fit "
        "alike, which changes no coefficient, so every candidate would give "
        "the same fit. With a LAMBDA > 0 the error scale weighs the data "
        "against the penalty, and with " + std::string(q.others) +
        " in the fit, the " + q.what + " against them";
    if (const auto *l = fit_of(q.key))
      throw std::runtime_error(
          at_fit(*l) + "the " + q.what + " are the only quantity that stage "
          "1 fits, and " + stage1_lambda() + ": " + why);
    throw std::runtime_error(
        fit_key(fitmode, trg, q.key) + " " + q.key + ": the " + q.what +
        " are the only "
        "quantity of the fit and LAMBDA is " + lambda_text + ": " + why +
        ".");
  }
  const std::size_t n_datasets =
      ctx.has_stored("DBFILE") ? ctx.size("DBFILE") : 0;
  if (n_datasets == 1 && lambda_scale_free && optim_searches(trg, "WDBFILE")) {
    const std::string why =
        " the priority of every row of the fit alike, which changes no "
        "coefficient, so every candidate would give the same fit. With a "
        "LAMBDA > 0 the priority weighs the data against the penalty, and "
        "with more training datasets, the dataset against the others";
    if (const auto *l = fit_of("WDBFILE"))
      throw std::runtime_error(
          at_fit(*l) + "stage 1 reads one training dataset, and " +
          stage1_lambda() + ": " + l->values.front() + " multiplies" + why);
    throw std::runtime_error(
        fit_key(fitmode, trg, "WDBFILE") + " WDBFILE: the run has one "
        "training dataset and "
        "LAMBDA is " +
        lambda_text + ": its WDBFILE value multiplies" + why + ".");
  }
  if (!(lambda_scale_free || optim_lambda)) return;
  auto warn = [&](const std::string &w) {
    std::cerr << "[stage 2] WARNING: " << w << "\n";
    NFPLog::instance().warning(w);
  };
  const std::string tail =
      ", so one direction among the fitted values changes nothing; with one "
      "of them fixed the stage reaches the same fits.";
  /* With a FITMODE block: "FIT train.WDBFILE (1), FIT other.WDBFILE (1)",
   * the FIT lines of the keys @p keys as they are written (their path and
   * their list of indices). */
  const auto fit_lines = [&](std::initializer_list<const char *> keys) {
    std::string out;
    for (const auto &s : fitmode->stages)
      for (const auto &l : s.second.fit)
        for (const char *key : keys)
          if (fit_line_names(l, key)) {
            out += (out.empty() ? "" : ", ") + fit_text(l);
            break;
          }
    return out;
  };
  /* The tail of a WARNING with a FITMODE block: LAMBDA fitted by stage 2
   * (its FIT line), by the evidence approximation or the cross-validation
   * of stage 1 (FIT LAMBDA), or its value. */
  const auto lambda_words = [&]() -> std::string {
    if (optim_lambda) {
      const auto *l = fit_of("LAMBDA");
      return "so is LAMBDA (" + (l ? fit_text(*l) : std::string("FIT LAMBDA")) +
             ")";
    }
    if (evidence)
      return "stage 1 fits its LAMBDA " + lambda_method();
    return "the LAMBDA of stage 1 is " + lambda_text;
  };
  bool every_wdbfile = false;
  const std::vector<std::string> wdbfile =
      searched_wdbfile(trg, n_datasets, every_wdbfile);
  if (every_wdbfile) {
    if (fitmode) {
      warn("the WDBFILE value of every training dataset is fitted (" +
           fit_lines({"WDBFILE"}) + "), and " + lambda_words() +
           (optim_lambda ? ": the WDBFILE values times c with LAMBDA times c "
                           "give the same fit"
                         : ": the same factor on all of them gives the same "
                           "fit") +
           tail);
    } else {
      std::string dims;
      for (const std::string &d : wdbfile)
        dims += (dims.empty() ? "" : ", ") + d;
      warn("OPTIM: the WDBFILE value of every training dataset is searched "
           "(" + dims + ") " +
           (optim_lambda
                ? std::string("and so is LAMBDA (OPTIM LAMBDA): the WDBFILE "
                              "values times c with LAMBDA times c give the "
                              "same fit")
                : "and LAMBDA is " + lambda_text + ": the same factor on all "
                  "of them gives the same fit") +
           tail);
    }
  }
  if (on.empty()) return;
  for (const Quantity *q : on)
    if (!scales(*q)) return;
  if (fitmode) {
    warn("every error scale of the fit of stage 1 is fitted (" +
         fit_lines({"ESIGMA", "FSIGMA", "SSIGMA"}) + "), and " +
         lambda_words() +
         (optim_lambda ? ": the error scales times c with LAMBDA divided by "
                         "c^2 give the same fit"
                       : ": the same factor on all of them gives the same "
                         "fit") +
         tail);
    return;
  }
  std::string dims;
  for (const std::string &d : searched_error_scales(trg))
    dims += (dims.empty() ? "" : ", ") + d;
  warn("OPTIM: every error scale of the fit is searched (" + dims + ") " +
       (optim_lambda
            ? std::string("and so is LAMBDA (OPTIM LAMBDA): the error scales "
                          "times c with LAMBDA divided by c^2 give the same "
                          "fit")
            : "and LAMBDA is " + lambda_text + ": the same factor on all of "
              "them gives the same fit") +
       tail);
}

/* A block whose optimiser takes GRAD_STRATEGY ANALYTICAL -- written out, or
 * resolved from an unset GRAD_STRATEGY for PC_OBSERVABLE -- and obtains
 * gradients: the STRATEGY-level block ("OPTIMIZER") and EXPLORE. An INNER
 * block has no GRAD_STRATEGY (the parser rejects one): MLSL and AUGLAG
 * hand their local search the gradient of their own objective, which the
 * enclosing block's GRAD_STRATEGY obtains (nlopt_adapter.h). */
struct AnalyticalBlock {
  const OptimizerSpec *sp;
  std::string name;   // the phase, as the other startup checks name it
};

/* The blocks of `trg` that take GRAD_STRATEGY ANALYTICAL, in the order
 * their refusals name them: OPTIMIZER, then EXPLORE. */
std::vector<AnalyticalBlock> analytical_blocks(const NFPTargets &trg) {
  std::vector<AnalyticalBlock> blocks = {{&trg.spec, run_phase_name(trg.spec)}};
  if (trg.spec.prestage)
    blocks.push_back({trg.spec.prestage.get(),
                      trg.spec.solver_block
                          ? "the exploration (EXPLORE block)"
                          : "the PRESTAGE exploration (EXPLORE block)"});
  std::vector<AnalyticalBlock> out;
  for (const AnalyticalBlock &b : blocks)
    if (b.sp->grad_strategy == GradStrategy::Analytical &&
        obtains_gradients(*b.sp))
      out.push_back(b);
  return out;
}

/* "the solver: GRADIENT ANALYTICAL", with the note of a strategy resolved
 * for PC_OBSERVABLE: the head of a refusal of `b`. */
std::string analytical_head(const AnalyticalBlock &b) {
  const std::string key = gradient_key(*b.sp);
  return b.name + ": " + key + " ANALYTICAL" +
         (b.sp->grad_strategy_resolved
              ? " (resolved for PC_OBSERVABLE: the block sets no " + key + ")"
              : std::string());
}

/* "A", "A and B", "A, B and C". */
std::string joined_with_and(const std::vector<std::string> &words) {
  std::string out;
  for (std::size_t i = 0; i < words.size(); ++i) {
    if (i > 0) out += i + 1 == words.size() ? " and " : ", ";
    out += words[i];
  }
  return out;
}

/* Why the descriptors give no derivative with respect to the search
 * parameter `g`: "no descriptor differentiates it"; "DM_Blip
 * differentiates it in the energy rows only, and FORCE true gives the fit
 * force rows" ("... and PC_FRMSE measures the forces of the validation
 * structures"); "DM_REAM depends on it and does not differentiate it". */
std::string parameter_without_derivative_why(
    const ParameterWithoutDerivative &g) {
  using Why = ParameterWithoutDerivative::Why;
  switch (g.why) {
    case Why::NoDerivative:
      return "no descriptor differentiates it";
    case Why::EnergyRowsOnly:
      return (g.descriptors.empty()
                  ? std::string("the descriptors differentiate")
                  : joined_with_and(g.descriptors) +
                        (g.descriptors.size() == 1 ? " differentiates"
                                                   : " differentiate")) +
             " it in the energy rows only, and " +
             (g.force_rows_of_fit
                  ? "FORCE true gives the fit force rows"
                  : "PC_FRMSE measures the forces of the validation "
                    "structures");
    case Why::DependsWithoutDerivative:
      return joined_with_and(g.descriptors) +
             (g.descriptors.size() == 1
                  ? " depends on it and does not differentiate it"
                  : " depend on it and do not differentiate it");
  }
  return {};
}

}  // namespace

void require_analytical_parameters(const core::Context &train_ctx,
                                   const NFPTargets &trg,
                                   const mlip::StructureDB &train,
                                   const mlip::StructureDB &val) {
  const std::vector<AnalyticalBlock> blocks = analytical_blocks(trg);
  if (blocks.empty()) return;
  const std::vector<ParameterWithoutDerivative> gaps =
      parameters_without_analytical_derivative(train_ctx, trg, train, val);
  if (gaps.empty()) return;
  /* "LAMBDA (1) on line 4 (why)", each fitted value by its key and the
   * line that fits it, in the file the frame names, joined "A or B", "A, B
   * or C". No coefficient is among them: the gradient of a fit that holds
   * coefficients is refused before (analytical_gradient_blocker). */
  std::string list;
  for (std::size_t i = 0; i < gaps.size(); ++i) {
    const ParameterWithoutDerivative &g = gaps[i];
    if (i > 0) list += i + 1 == gaps.size() ? " or " : ", ";
    list += g.key + " (" + std::to_string(g.index) + ")";
    if (g.line > 0) list += " on line " + std::to_string(g.line);
    list += " (" + parameter_without_derivative_why(g) + ")";
  }
  throw std::runtime_error(with_block_line(*blocks.front().sp,
      analytical_head(blocks.front()) +
      " needs an analytical derivative with respect to every fitted value, "
      "and the descriptors give none for " + list + ". " +
      gradient_key(*blocks.front().sp) + " HYBRID takes finite differences "
      "for " + (gaps.size() == 1 ? "it" : "them") + "."));
}

std::set<core::Element> declared_element_set(const core::Context &train_ctx) {
  if (!train_ctx.has_stored("ATOM"))
    throw std::runtime_error(
        "No training DBFILE and no ATOM key: without training data the "
        "training configuration declares the element set with the ATOM key, "
        "such as ATOM Ta. " +
        tadah::mlip::potential_has_no_datasets_advice());
  std::set<core::Element> elements;
  for (const auto &sym : train_ctx("ATOM"))
    elements.insert(core::PeriodicTable::find_by_symbol(sym));
  return elements;
}

void validate_nfp_setup(core::Context &train_ctx, const NFPTargets &trg,
                        bool has_train_db, bool has_validation,
                        const tadah::mlip::fit::FitMode *fitmode) {
  /* --- the element set of a run without training data ------------------
   * declared by ATOM, as NfpStrategy::run reads it. */
  if (!has_train_db) (void)declared_element_set(train_ctx);

  /* --- the settings of the fit, as every fit refuses them --------------
   * A retired key (with its conversion), an error scale that is not a
   * number > 0 (a relative part >= 0), one other than its default for a
   * quantity the fit does not have, and ENERGY, FORCE and STRESS all
   * false (mlip::require_fit_settings): every evaluation would refuse
   * them. */
  tadah::mlip::require_fit_settings(train_ctx, "tadah train");

  /* --- the training datasets, as tadah train reads them ----------------
   * A DBFILE listing one file twice would have every evaluation fit its
   * structures twice. */
  if (has_train_db) tadah::mlip::require_distinct_training_datasets(train_ctx);

  /* --- NORM/BIAS rules, as tadah train applies them --------------------
   * NORM true with a linear model needs BIAS true (the NORM weight
   * conversion moves the mean correction into the intercept columns);
   * BIAS true needs ATOM; FIXINDEX/FIXWEIGHT is refused with NORM true
   * (the conversion moves the pinned weights). Refused here, not by every
   * evaluation. */
  tadah::mlip::check_bias_constraints(train_ctx);

  /* --- OPTIM key sanity (parse-time rules, re-checked cheaply) -------- */
  for (const auto &kv : trg.optimap) {
    std::string e = NFPTargets::optim_fitted_key_error(kv.first);
    if (e.empty()) e = NFPTargets::optim_structure_key_error(kv.first);
    if (e.empty()) e = NFPTargets::optim_retired_key_error(kv.first);
    if (e.empty()) e = NFPTargets::optim_switch_key_error(kv.first);
    if (e.empty()) e = NFPTargets::optim_startup_only_key_error(kv.first);
    if (!e.empty()) throw std::runtime_error(e);
  }
  /* An invalid stored EMBF0 value fails here, not at the first evaluation.
   * stored_embf0 never inserts the default. */
  if (models::context_has_ream(train_ctx))
    (void)models::stored_embf0(train_ctx);

  /* --- DM_REAM density form (RHOFORM) ---------------------------------- */
  /* Mandatory (NFPTargets already read it). A bare DM_REAM density is
   * validated for its form here, with its own message; inside a DM_mJoin
   * each DM_REAM child validates itself when probe_model() builds the
   * model below (models::DensityFormError keeps its type). */
  if (models::context_has_ream(train_ctx)) {
    (void)models::require_rhoform(train_ctx, "tadah train");
    validate_ream_density(train_ctx);
  }

  /* --- radial bump widths of the seed ----------------------------------
   * Every width of a radial bump channel -- SGRID2B of a D2_Blip/D2_Blip5
   * pair term, SGRIDMB of a DM_REAM Blip/Blip5 density -- is > 0, in every
   * form: the rule of the OPTIM boxes (models::optim_low_bound_rule(key,
   * ctx)) holds for the seed too. A bump spans [c - w/eta, c + w/eta]: a
   * width <= 0 has no support edge (the bump is even in eta and evaluates
   * as its mirror), and the bump-support gate below cannot keep it inside
   * the cutoff. */
  {
    std::vector<std::string> bad;
    for (const char *key : {"SGRID2B", "SGRIDMB"}) {
      const auto rule = models::optim_low_bound_rule(key, train_ctx);
      if (!rule) continue;   // not the width key of a radial bump channel
      core::v_type eta;
      try {
        models::D_Base::get_grid(train_ctx, key, eta);
      } catch (const std::exception &e) {
        throw std::runtime_error(std::string(key) + " of the -c potential "
                                 "cannot be read (" + e.what() + "): " +
                                 rule->by + " needs its widths");
      }
      /* Each width by the rule of its entry: on a D2_mJoin line, that of
       * the descriptor whose entry it is (a D2_BP's width has none). */
      for (std::size_t i = 0; i < eta.size(); ++i) {
        const auto r = models::optim_low_bound_rule(key, train_ctx, i);
        if (r && !r->admits(eta[i]))
          bad.push_back(std::string(key) + " (" + core::to_string(i + 1) +
                        ") = " + core::to_string(eta[i]) + ": " + r->by +
                        " requires " + r->requirement);
      }
    }
    if (!bad.empty()) {
      std::string msg = "the -c potential has a radial bump width <= 0:";
      for (const auto &b : bad) msg += "\n  - " + b;
      msg += "\n  Every width of a usable potential is > 0.";
      throw std::runtime_error(msg);
    }
  }

  if (trg.optimap.count("FIXWEIGHT") && !train_ctx.contains("FIXINDEX")) {
    throw std::runtime_error(
        fit_key(fitmode) + " FIXWEIGHT requires FIXINDEX in the training "
        "configuration (FIXINDEX names the coefficients that the FIXWEIGHT "
        "values fix).");
  }

  /* --- STRATEGY TYPE vs optimiser --------------------------------------
   * MULTISTART needs an optimiser that can run from each INIT point, and
   * so does the PRESTAGE refinement with a configured TOPK > 1; PRESTAGE
   * needs an EXPLORE block. A property of the configuration alone, so it
   * is reported here, before any data is loaded -- not once the policy
   * runs (under PRESTAGE, after the whole exploration). The policies apply
   * the same rules again when they run (strategy_rules.h). */
  validate_run_policy(trg.spec);

  /* --- each phase's backend settings -----------------------------------
   * The search space NLOPT and DLIB need (one OPTIM line or more),
   * the attribute and PARAM checks of each backend, and its need for a
   * MAXEVAL, on the spec each phase runs with (phase_specs.h: the
   * STRATEGY-level optimiser, each MULTISTART start with its budget, the
   * PRESTAGE exploration and refinement, every INNER block). They used to
   * run only when that optimiser started: after the data were loaded, and
   * for a PRESTAGE refinement after the whole exploration. Each driver
   * applies its own checks again when it starts (backend_rules.h). */
  validate_phase_backends(trg.spec);

  /* --- finite differences and the OPTIM box ---------------------------
   * Each phase that takes finite-difference gradients with its own
   * settings (takes_fd_gradients: GRAD_STRATEGY NUMERICAL or HYBRID on an
   * optimiser that asks for gradients, an MLSL/AUGLAG whose local search
   * does included) has a valid PARAM fd_step, fd_kernel and diff_method
   * (RIDDERS refused), and every OPTIM box gives each of its points a
   * stencil inside it (fd_box_error, fd_stencil.h): no finite-difference
   * point is ever evaluated outside the box, and the step is not shrunk.
   * A phase that takes none refuses those PARAMs, which would never take
   * effect: an INNER block (it takes the gradient of the phase it runs
   * in), GRAD_STRATEGY ANALYTICAL, a derivative-free optimiser -- which
   * refuses a GRAD_STRATEGY too; the
   * STRATEGY-level phase refuses the NOISE block's AUTO likewise, which
   * derives fd_step for that phase's finite differences (NFPTargets) and
   * has no effect without them. ASA's
   * finite-difference probes must fit its boxes too (asa_probe_box_error).
   * Refused here, before any data is loaded, rather than by the first
   * gradient. */
  /* Each refusal names the line the phase's block closes at, as the
   * parser's refusal of a backend does (with_block_line). */
  const auto check_phase = [&](const PhaseSpec &phase) {
    const OptimizerSpec &s = phase.spec;
    if (s.lib == "NOT SET") return;
    const std::string who = phase.name + " " + s.lib + ":" + s.algo;
    if (takes_fd_gradients(phase)) {
      std::string e;
      try {
        const FdSettings fs = fd_settings_of(s);
        /* The NOISE block's AUTO beside a PARAM fd_step written in the
         * block: the written step is the one taken. */
        if (!phase.inner && s.noise.autodetect &&
            fs.source == FdStepSource::Param) {
          std::ostringstream os;
          os << std::setprecision(10) << fs.fd_step;
          e = "NOISE AUTO has no effect: PARAM fd_step " + os.str() +
              " is set, and NOISE AUTO estimates PARAM fd_step only for a "
              "block without one.";
        } else {
          e = fd_box_error(s, fs);
        }
      } catch (const std::exception &ex) {
        e = ex.what();
      }
      if (!e.empty()) throw std::runtime_error(who + ": " + e);
      return;
    }
    /* GRAD_STRATEGY on a phase whose optimiser never asks for a gradient
     * (obtains_gradients: for MLSL and AUGLAG, their local search) never
     * takes effect either. The value is the user's: PC_OBSERVABLE resolves
     * an unset one only where gradients are obtained, and an INNER block
     * has none (the parser refuses it). */
    if (s.grad_strategy && !phase.inner && !obtains_gradients(s))
      throw std::runtime_error(who + ": " + gradient_key(s) +
                               " never takes effect: " + s.lib + ":" +
                               s.algo + " takes no gradient" +
                               no_gradient_reason(s) + ".");
    /* Only the STRATEGY-level phase carries the NOISE block (spec.noise:
     * EXPLORE and INNER blocks have none). */
    if (!phase.inner && s.noise.autodetect)
      throw std::runtime_error(who + ": NOISE AUTO has no effect: " +
                               noise_auto_unused_why(phase) + ".");
    const std::string written = fd_params_written(s);
    if (!written.empty()) {
      const bool several = written.find(" and ") != std::string::npos;
      const std::string enclosing =
          phase.inner ? std::string("; the enclosing block takes ") +
                            (several ? "them" : "it")
                      : std::string();
      throw std::runtime_error(
          who + ": " + written + (several ? " never take" : " never takes") +
          " effect: " + fd_params_unused_why(phase) + enclosing + ".");
    }
    if (s.lib == "ASA") {
      const std::string e = asa_probe_box_error(s);
      if (!e.empty()) throw std::runtime_error(who + ": " + e);
    }
  };
  for (const PhaseSpec &phase : strategy_phase_specs(trg.spec)) {
    try {
      check_phase(phase);
    } catch (const std::exception &e) {
      throw std::runtime_error(with_block_line(phase.spec, e.what()));
    }
  }

  /* --- a MAXEVAL that cannot pay for one step of a gradient search -----
   * A WARNING, not a refusal (a probe of the start can be deliberate),
   * for each phase with a budget of its own (gradient_budget_warnings,
   * backend_rules.h); after the phase checks, which have accepted the
   * finite-difference settings it reads. With the run's permission to
   * answer a point the run has evaluated from the run's record: the host's
   * (NFP_Host::repeat_reuse_blocker() is this repeat_reuse_blocker()), so
   * the warning counts the evaluations the run spends. */
  for (const std::string &w : gradient_budget_warnings(
           trg.spec, trg.repeat_reuse_blocker().empty())) {
    std::cerr << "[stage 2] WARNING: " << w << "\n";
    NFPLog::instance().warning(w);
  }

  /* --- settings a search that ignores its start point does not read -----
   * Refused: an INIT block with a METHOD line of such a search, which never
   * evaluates its points (refuse_unread_init_points, backend_rules.h).
   * A WARNING each (start_point_warnings): an OPTIMIZER-level INIT block
   * whose points a PRESTAGE exploration that is such a search never
   * evaluates (the refinement's fallback reads them), a RESTART block whose
   * rounds repeat round 0 (all of it when the search draws no random
   * numbers either, its first local search for GD_STOGO_RAND below
   * POPULATION 2n + 1), and the METHOD lines of a RESTART block on such a
   * search that draws them, which no round evaluates. */
  refuse_unread_init_points(trg.spec);
  for (const std::string &w :
       start_point_warnings(trg.spec, trg.repeat_reuse_blocker())) {
    std::cerr << "[stage 2] WARNING: " << w << "\n";
    NFPLog::instance().warning(w);
  }

  const bool has_fw = train_ctx.contains("FIXWEIGHT");
  const bool has_fi = train_ctx.contains("FIXINDEX");

  /* --- Loss sources ---------------------------------------------------- */
  const bool has_val_metrics = trg.use_emae || trg.use_ermse ||
                               trg.use_errmse || trg.use_ersq ||
                               trg.use_frmse || trg.use_srmse;
  /* The PC_FAILPROBE line, an entry of LS, gives no loss term: without this
   * refusal a file whose only PC line it is would score 0 for every
   * evaluation. */
  const std::size_t loss_sims =
      trg.LS.size() - (trg.failprobe_idx >= 0 ? 1u : 0u);
  if (!has_val_metrics && trg.observables.empty() && loss_sims == 0) {
    throw std::runtime_error(
        "No loss source: a loss term comes from a PC_EMAE, PC_ERMSE, "
        "PC_ErRMSE, PC_ERSQ, PC_FRMSE or PC_SRMSE_GPA line (with validation "
        "data), a PC_OBSERVABLE line or a PC_LAMMPS line, and the stage has "
        "none (a PC_FAILPROBE line gives no loss term)");
  }

  /* --- PC_OBSERVABLE: the elements of its structures --------------------
   * Each is an element of the potential: the elements of the run (ATOM,
   * which tadah hpo sets from the training data when the configuration
   * does not, or the training data's). One the potential lacks has no
   * descriptor: its cohesive energy was 0 for every candidate. */
  if (!trg.observables.empty()) {
    std::vector<std::string> run_elements;
    if (train_ctx.contains("ATOM")) {
      for (const auto &el : train_ctx("ATOM")) run_elements.push_back(el);
    } else if (has_train_db) {
      for (const auto &el : mlip::StructureDB::find_unique_elements(train_ctx))
        run_elements.push_back(el.symbol);
    }
    if (!run_elements.empty()) {
      std::string listed;
      for (const auto &el : run_elements)
        listed += (listed.empty() ? "" : ", ") + el;
      for (std::size_t k = 0; k < trg.observables.size(); ++k) {
        const auto &obs = trg.observables[k];
        if (!obs) continue;
        for (const auto &el : obs->elements()) {
          if (std::find(run_elements.begin(), run_elements.end(), el) !=
              run_elements.end())
            continue;
          const std::string what =
              "PC_OBSERVABLE " + obs->kind() + " --species " + el +
              ": the potential has no element " + el + " (its elements: " +
              listed + ")";
          if (k < trg.observable_lines.size() &&
              trg.observable_lines[k].number > 0)
            throw std::runtime_error(config_line_error(
                trg.target_file, trg.target_included_by,
                trg.observable_lines[k].number, what,
                trg.observable_lines[k].text));
          throw std::runtime_error(what);
        }
      }
    }
  }
  if (has_val_metrics && !has_validation) {
    /* A FITMODE block: the loss lines are in the OBJECTIVE of the stage
     * around the fit, whose VALIDATION line names its validation data. */
    if (fitmode) {
      std::vector<std::string> terms;
      for (const auto &[used, key] :
           {std::pair<bool, const char *>{trg.use_emae, "PC_EMAE"},
            {trg.use_ermse, "PC_ERMSE"}, {trg.use_errmse, "PC_ErRMSE"},
            {trg.use_ersq, "PC_ERSQ"}, {trg.use_frmse, "PC_FRMSE"},
            {trg.use_srmse, "PC_SRMSE_GPA"}})
        if (used) terms.push_back(key);
      int around = fitmode->stages.empty() ? 0
                                           : fitmode->stages.rbegin()->first;
      for (const auto &s : fitmode->stages)
        if (s.second.inside > 0) {
          around = s.first;
          break;
        }
      const std::string stage = "STAGE" + std::to_string(around);
      throw std::runtime_error(
          "tadah train: " + joined_with_and(terms) + " in the OBJECTIVE of " +
          stage + (terms.size() == 1 ? " scores" : " score") +
          " validation data, and " + stage + " reads none: the line "
          "VALIDATION in " + stage + ", with the ID of a DATA block, names "
          "the validation data that it reads");
    }
    throw std::runtime_error(
        "PC_EMAE/PC_ERMSE/PC_ErRMSE/PC_ERSQ/PC_FRMSE/PC_SRMSE_GPA target "
        "validation-set errors but no --validation file was given.");
  }

  /* --- OPTIM MPARAMS: a value the function reads, continuous ----------
   * The function reads its MPARAMS when it is built (mparams()): an index
   * past those it reads would change nothing, an integer value (the
   * Kern_Polynomial degree) is discrete, and a value that must be positive
   * (the Kern_RBF width) needs a positive box. MPARAMS holds numbers only,
   * so OPTIM index i is token i-1. Checked at the OPTIM line before the
   * model is built, which refuses MPARAMS values its function does not
   * read (models::check_mparams_count); a MODEL line without a function
   * that a factory builds is refused there. */
  const std::optional<std::string> function =
      train_ctx.stored_value("MODEL", 1);
  const std::optional<std::vector<models::MParamSlot>> mparams =
      function ? models::function_mparams(*function) : std::nullopt;
  if (const auto it = trg.optimap.find("MPARAMS");
      mparams && it != trg.optimap.end()) {
    const auto &o = it->second;
    const std::size_t n = mparams->size();
    std::string names;
    for (const auto &slot : *mparams)
      names += (names.empty() ? "" : " ") + slot.name;
    for (std::size_t t = 0; t < o.opt.size(); ++t) {
      if (!o.opt[t]) continue;
      /* At the OPTIM line that selects the value. */
      const auto at_line = [&](const std::string &what) {
        return std::runtime_error(
            o.line[t] > 0 ? config_line_error(trg.target_file,
                                              trg.target_included_by,
                                              o.line[t], what, o.line_text[t])
                          : what);
      };
      const std::string idx = core::to_string(t + 1);
      const std::string head =
          fit_key(fitmode, trg, "MPARAMS", t + 1) + " MPARAMS (" + idx +
          ") cannot be fitted: ";
      /* A FITMODE block: at its FIT line, "MPARAMS (2): <why>". */
      const auto at_fit = [&](const std::string &why) {
        const std::string r = fit_line_refusal(fitmode, "MPARAMS", t + 1,
                                               "MPARAMS (" + idx + "): " + why);
        if (!r.empty()) throw std::runtime_error(r);
      };
      if (n == 0) {
        at_fit(*function + " reads no MPARAMS, so every evaluation would "
               "train the same model");
        throw at_line(
            head + *function + " reads no MPARAMS, so every "
            "evaluation would train the same model.");
      }
      if (t >= n) {
        const std::string reads =
            *function + " reads " + core::to_string(n) + " MPARAMS value" +
            (n == 1 ? "" : "s") + " (" + names + "), so MPARAMS (" + idx +
            ") changes nothing";
        at_fit(reads);
        throw at_line(head + reads + ".");
      }
      const models::MParamSlot &slot = (*mparams)[t];
      if (slot.integer) {
        const std::string discrete =
            "a discrete value rather than a continuous parameter; ";
        at_fit(*function + "'s " + slot.name + " is an integer, " + discrete +
               "the MPARAMS line of the architecture sets it");
        throw at_line(head + "MPARAMS (" + idx + ") of " + *function +
                      " is its " + slot.name + ", an integer, " + discrete +
                      "the training configuration sets it.");
      }
      if (slot.positive && !(o.lowbound[t] > 0.0)) {
        const std::string range = "[" + core::format_roundtrip(o.lowbound[t]) +
                                  ", " +
                                  core::format_roundtrip(o.highbound[t]) + "]";
        at_fit("the bounds " + range + " of " + *function + "'s " +
               slot.name + " must be positive (" + slot.name + " > 0)");
        throw at_line(
            fit_key(fitmode, trg, "MPARAMS", t + 1) + " MPARAMS (" + idx +
            "): the bounds " + range +
            " of " +
            *function + "'s " + slot.name + " must be positive (" +
            slot.name + " > 0).");
      }
    }
  }

  /* --- the forms of the -c configuration below C^3 ---------------------
   * A part of the model below C^3 from a line of the configuration is
   * refused, as tadah train refuses it in a plain fit, before the probe
   * below builds the model and warns of it; a model that does not build is
   * the probe's to refuse, with its own message. The check reads the
   * derived cutoffs (normalize_knot_rcut, on a copy: the normalisation
   * below warns of them), as tadah train reads them in a plain fit. */
  {
    std::string below;
    try {
      core::Context derived = train_ctx;
      std::vector<models::potedit::KnotRcutNote> unused;
      models::potedit::normalize_knot_rcut(derived, "tadah train", unused);
      below = models::below_c3_refusal(derived);
    } catch (const std::exception &) {
      (void)probe_model(train_ctx);
      throw;
    }
    if (!below.empty()) throw std::runtime_error(below);
  }

  /* --- the model of the -c configuration -------------------------------
   * It must build (probe_model): a construction error fails every
   * evaluation. Its weight count K serves the FIXINDEX rules below. */
  const ModelProbe model = probe_model(train_ctx);
  const std::size_t K = model.weights;
  /* An element of the run (ATOM) that no descriptor describes would get
   * zero force and an energy that does not depend on the positions in
   * every evaluation's potential. */
  if (!model.undescribed.empty())
    throw std::runtime_error(model.undescribed);

  /* --- OPTIM on a cutoff a descriptor takes from a file ---------------
   * D2_EAM and DM_EAM (also inside a D2_mJoin/DM_mJoin) evaluate the
   * tables of their setfl file and refuse a cutoff other than the file's
   * (D_Base::cutoff_fixed_by): every candidate but the -c value would fail
   * its evaluation. */
  for (const char *key : {"RCUT2B", "RCUTMB"}) {
    const auto it = trg.optimap.find(key);
    const auto fixed = model.cutoff_fixed.find(key);
    if (it == trg.optimap.end() || fixed == model.cutoff_fixed.end())
      continue;
    const auto &o = it->second;
    for (std::size_t t = 0; t < o.opt.size() && t < fixed->second.size();
         ++t) {
      if (!o.opt[t] || fixed->second[t].empty()) continue;
      const std::string idx = std::string(key) + " (" +
                              core::to_string(t + 1) + ")";
      /* A FITMODE block: at its FIT line. */
      const std::string at_fit = fit_line_refusal(
          fitmode, key, t + 1,
          idx + ": " + fixed->second[t] + " and refuses another value, so "
          "every candidate but the value of the configuration would fail");
      if (!at_fit.empty()) throw std::runtime_error(at_fit);
      const std::string what =
          fit_key(fitmode, trg, key, t + 1) + " " + idx + " cannot be fitted: " +
          fixed->second[t] + " and refuses another value, so every "
          "candidate but the value of the training configuration would "
          "fail.";
      throw std::runtime_error(
          o.line[t] > 0 ? config_line_error(trg.target_file,
                                            trg.target_included_by, o.line[t],
                                            what, o.line_text[t])
                        : what);
    }
  }

  /* --- OPTIM WATOM when no descriptor reads WATOM -----------------------
   * D2_EAM and DM_EAM take their pair and density functions from the setfl
   * file unweighted, and the dummies read nothing
   * (models::context_reads_watom): every fit refuses a WATOM other than 1
   * that no descriptor reads (mlip::require_no_unused_keys), so every
   * candidate but 1 would fail its evaluation. The training configuration's
   * own WATOM is 1 here (require_fit_settings above refuses another).
   * Named by its line of the target file: the line of the first value it
   * searches (a pair-triple WATOM numbers its values among the tokens). */
  if (const auto it = trg.optimap.find("WATOM");
      it != trg.optimap.end() && !models::context_reads_watom(train_ctx)) {
    const auto &o = it->second;
    for (std::size_t t = 0; t < o.opt.size(); ++t) {
      if (!o.opt[t]) continue;
      /* A FITMODE block: at its FIT line. */
      const std::string at_fit = fit_line_refusal(
          fitmode, "WATOM", t + 1,
          "no descriptor of the architecture reads WATOM (D2_EAM, DM_EAM, "
          "D2_Dummy and DM_Dummy read none), and a fit refuses a WATOM other "
          "than 1 that no descriptor reads, so every candidate other than 1 "
          "would fail its evaluation");
      if (!at_fit.empty()) throw std::runtime_error(at_fit);
      const std::string what =
          fit_key(fitmode, trg, "WATOM", t + 1) + " WATOM cannot be fitted: no "
          "descriptor of the training configuration reads WATOM (D2_EAM, "
          "DM_EAM, D2_Dummy and DM_Dummy read none), and a fit refuses a "
          "WATOM other than 1 that no descriptor reads, so every candidate "
          "other than 1 would fail its evaluation.";
      throw std::runtime_error(
          o.line[t] > 0 ? config_line_error(trg.target_file,
                                            trg.target_included_by, o.line[t],
                                            what, o.line_text[t])
                        : what);
    }
  }

  /* --- FIXINDEX with BIAS true and two or more species ------------------
   * Which weights are the intercepts is the model function's (for a
   * linear model weights 1..N, and the descriptor weights start at index
   * N + 1): built as an evaluation builds it, after probe_model() above
   * checked that it builds. Under the terms of the run (a FITMODE block)
   * the WARNING names the FIX lines of STAGE1 as written. */
  if (train_ctx.has_stored("FIXINDEX") &&
      core::n_intercept_columns(train_ctx) >= 2) {
    core::Context c = train_ctx;
    tadah::mlip::memory::MLIPWorkspaceManager ws;
    tadah::mlip::Trainer probe(c, ws);
    const std::string w =
        tadah::mlip::fixindex_intercept_warning(probe.context, *probe.fb);
    if (!w.empty()) {
      std::cerr << "[stage 2] WARNING: " << w << "\n";
      NFPLog::instance().warning(w);
    }
  }

  /* --- FIXINDEX/FIXWEIGHT pairing + weight-source classification ------
   * classify_weight_source enforces what core::parse_fixindex refuses (a
   * lone FIXINDEX/FIXWEIGHT, a malformed or descending entry, an index
   * outside 1..K, a count other than FIXWEIGHT's, a weight named twice),
   * no-DB-without-pins and no-DB-with-partial-coverage, with actionable
   * messages. K >= 1: probe_model() above refuses a model without weights
   * ("The descriptor size is 0"). */
  /* A FITMODE block: FIX LINEAR, and FIX WEIGHTS with a list and no
   * values, hold values of WEIGHTS, which give one for each of the K
   * linear parameters, refused at their line. */
  if (fitmode) {
    const std::string held =
        tadah::mlip::fit::fix_linear_refusal(*fitmode, K);
    if (!held.empty()) throw std::runtime_error(held);
  }
  /* A FITMODE block whose stage 1 reads no training data (TRAINING NONE):
   * its FIX lines hold every linear parameter, refused at that line. */
  if (fitmode && !has_train_db) {
    const std::string refused = tadah::mlip::fit::unheld_refusal(*fitmode, K);
    if (!refused.empty()) throw std::runtime_error(refused);
  }
  if (has_fw || has_fi || !has_train_db)
    (void)tadah::mlip::classify_weight_source(train_ctx, K);

  /* --- the settings of the fit every evaluation makes ------------------
   * The implementation of M_KRR is part of the MODEL line of the potential,
   * which every best_pot.tadah carries: one other than 1 and 2 is refused,
   * with the fit's message, whether or not the evaluations fit.
   * An evaluation fits the model when the run has training data and
   * FIXINDEX does not pin every weight (fixindex_pins_every_weight; the
   * host provisions the pinned weights otherwise). Such a fit refuses a
   * LAMBDA that requests nothing (a negative value other than -1, a second
   * value), LAMBDA -1 under an OALGO other than 3 or under M_KRR
   * implementation 2, and OALGO 3 with a LAMBDA other than 0 when it has
   * an intercept column it fits (BIAS true): each evaluation would refuse
   * it and score FAILSCORE, so it is refused here, with the fit's message
   * (and OPTIM LAMBDA under OALGO 3 with such a column).
   * So is OPTIM of a key that M_KRR implementation 2 ignores (FSIGMA,
   * SSIGMA, WDBFILE, and OALGO, which its Cholesky solve does not read:
   * every candidate other than the default would be refused; its solve
   * applies ESIGMA); its other refusals depend on the training data, and
   * NFP_Host makes them once it has read them. A run whose evaluations
   * fit nothing reads none of these. */
  tadah::mlip::require_krr_implementation(train_ctx);
  if (has_train_db && !fixindex_pins_every_weight(train_ctx)) {
    tadah::mlip::require_fit_lambda(train_ctx);
    /* OALGO 3 refuses a LAMBDA other than 0 when the fit has an intercept
     * column FIXINDEX does not pin: the configuration's LAMBDA, with the
     * fit's message, and OPTIM LAMBDA, whose every candidate but 0 would
     * be refused. The intercept columns are the model function's, so the
     * function is built as an evaluation builds it (probe_model() above
     * checked that it builds); only for a setup the rule can refuse. */
    const auto lambda_it = trg.optimap.find("LAMBDA");
    const bool optim_lambda =
        lambda_it != trg.optimap.end() &&
        std::any_of(lambda_it->second.opt.begin(),
                    lambda_it->second.opt.end(), [](bool b) { return b; });
    if (core::n_intercept_columns(train_ctx) > 0 &&
        !tadah::mlip::is_krr_implementation_2(train_ctx) &&
        train_ctx.get<int>("OALGO", 0) == 3 &&
        (train_ctx.get<double>("LAMBDA", 0) != 0.0 || optim_lambda)) {
      core::Context c = train_ctx;
      tadah::mlip::memory::MLIPWorkspaceManager ws;
      tadah::mlip::Trainer probe(c, ws);
      /* A FITMODE block: the LAMBDA of stage 1 (FIT LAMBDA, or a LAMBDA
       * line beside ALGO SVD_EVIDENCE) refused at its line, with the text
       * of the plain fit, which names the FIX line that holds an
       * intercept, not OALGO and FIXINDEX. */
      if (fitmode && train_ctx.get<double>("LAMBDA", 0) != 0.0) {
        std::vector<std::size_t> intercepts;
        for (std::size_t col :
             tadah::mlip::fitted_intercept_columns(probe.context, *probe.fb))
          intercepts.push_back(col + 1);
        const std::string evidence =
            tadah::mlip::fit::evidence_intercepts_refusal(*fitmode,
                                                          intercepts);
        if (!evidence.empty()) throw std::runtime_error(evidence);
      }
      tadah::mlip::require_oalgo3_intercepts(probe.context, *probe.fb);
      const std::size_t n =
          tadah::mlip::fitted_intercept_columns(probe.context, *probe.fb)
              .size();
      /* A FITMODE block: at the FIT line of LAMBDA, in the names of the
       * algorithms of stage 1 (OALGO 3 is TADAH:SVD_EVIDENCE). */
      if (optim_lambda && n > 0) {
        if (fitmode) {
          const std::string why =
              "the algorithm of STAGE1, TADAH:SVD_EVIDENCE, penalises every "
              "linear parameter alike, also " +
              (n == 1 ? std::string("the intercept")
                      : "the " + std::to_string(n) + " intercepts") +
              " of BIAS true, which the penalty of every other algorithm "
              "leaves out, so every fit refuses a LAMBDA other than 0: each "
              "candidate between the bounds but 0 would fail its "
              "evaluation. TADAH:SVD, TADAH:QR or TADAH:CHOLESKY in STAGE1 "
              "fits a positive LAMBDA with the intercepts unpenalised";
          const std::string at_fit =
              fit_line_refusal(fitmode, "LAMBDA", 1, why);
          throw std::runtime_error(at_fit.empty() ? "FIT LAMBDA: " + why
                                                  : at_fit);
        }
        throw std::runtime_error(
            "OPTIM LAMBDA: OALGO 3 penalises every coefficient alike, and the fit "
            "has " + std::to_string(n) + " intercept column(s) (BIAS true "
            "with ATOM), which the ridge of OALGO 1, 2 and 4 leaves "
            "unpenalised and OALGO 3 cannot, so every fit "
            "refuses a LAMBDA other than 0: each candidate between the "
            "bounds but 0 would fail its evaluation. OALGO 1, 2 or 4 fits a "
            "positive "
            "LAMBDA with the intercepts unpenalised.");
      }
    }
    if (tadah::mlip::is_krr_implementation_2(train_ctx)) {
      const std::string kernel = train_ctx.get<std::string>("MODEL", 1);
      struct Ignored { const char *key, *instead; };
      for (const Ignored &k :
           {Ignored{"FSIGMA", "with FSIGMA 0.1 0, the default"},
            Ignored{"SSIGMA", "with SSIGMA 0.5 0, the default"},
            Ignored{"WDBFILE", "without WDBFILE"}}) {
        if (!optim_searches(trg, k.key)) continue;
        /* A FITMODE block: at the FIT line of the key. */
        if (fitmode) {
          const auto &o = trg.optimap.at(k.key);
          std::size_t index = 1;
          while (index <= o.opt.size() && !o.opt[index - 1]) ++index;
          const std::string why =
              "the kernel form of STAGE1 (FORM KERNEL) fits the energies per "
              "atom of whole structures over ESIGMA, without forces, "
              "stresses or priorities, so " + std::string(k.key) +
              " would change nothing and every candidate would give the "
              "same fit. FORM SUM, the default, applies it";
          const std::string at_fit =
              fit_line_refusal(fitmode, k.key, index, why);
          throw std::runtime_error(at_fit.empty() ? "FIT " + std::string(k.key) +
                                                        ": " + why
                                                  : at_fit);
        }
        throw std::runtime_error(tadah::mlip::krr_implementation2_ignores(
            kernel, std::string("OPTIM ") + k.key, "applies it", k.instead));
      }
      // Its Cholesky solve reads no OALGO: every candidate of OPTIM OALGO
      // but the default would be refused.
      if (optim_searches(trg, "OALGO"))
        throw std::runtime_error(tadah::mlip::krr_implementation2_reads_no_oalgo(
            kernel, fitmode ? "FIT RANK_TOL" : "OPTIM OALGO",
            fitmode ? "without FIT RANK_TOL" : "without OPTIM OALGO"));
    }
    require_error_scale_search_changes_the_fit(train_ctx, trg, fitmode);
  } else {
    /* The evaluations fit no coefficient: an error scale or a priority of
     * the fit changes nothing. */
    for (const char *key : {"ESIGMA", "FSIGMA", "SSIGMA", "WDBFILE"})
      if (optim_searches(trg, key)) {
        /* A FITMODE block: its FIT line of the path that ends in the key
         * (STAGE1.OBJECTIVE.ESIGMA, train.WDBFILE). Its FIX lines hold
         * every linear parameter, which TRAINING NONE needs too. */
        if (fitmode) {
          const std::string end = std::string(".") + key;
          const tadah::mlip::fit::SettingLine *fit = nullptr;
          for (const auto &s : fitmode->stages)
            for (const auto &l : s.second.fit) {
              const std::string path =
                  l.values.empty() ? std::string()
                                   : core::to_upper(l.values.front());
              if (!fit && path.size() > end.size() &&
                  path.compare(path.size() - end.size(), end.size(), end) ==
                      0)
                fit = &l;
            }
          throw std::runtime_error(
              (fit ? "Key FIT on " + fit->origin.text() +
                         " is not accepted here: "
                   : "FIT " + std::string(key) + ": ") +
              "the FIX lines of STAGE1 hold every linear parameter, so "
              "stage 1 fits none, and " +
              (fit ? fit->values.front() : std::string(key)) +
              " would change nothing: every candidate would give the same "
              "potential");
        }
        throw std::runtime_error(
            fit_key(fitmode, trg, key) + " " + key + ": the evaluations of this run "
            "fit no coefficient (" +
            (has_train_db ? "FIXINDEX fixes every coefficient"
                          : "there is no training DBFILE") +
            "), so " + key + " would change nothing and every candidate "
            "would give the same potential.");
      }
  }

  /* --- GRAD_STRATEGY ANALYTICAL needs the analytical gradient ----------
   * ANALYTICAL -- written out, or resolved from an unset GRAD_STRATEGY for
   * PC_OBSERVABLE -- stops the run when the analytical gradient cannot be
   * formed. On a setup whose fit settings the analytical gradient does not
   * cover that is every gradient, and with a loss term that has no
   * analytical derivative it is every gradient or every one taken at such
   * a value (analytical_gate.h), so refuse it here, not after the first
   * evaluation with "no registered analytical derivative". The blocks
   * that run an optimiser and obtain gradients: the STRATEGY-level block
   * and EXPLORE. An INNER block has no GRAD_STRATEGY (the parser rejects
   * one): MLSL and AUGLAG hand their local search the gradient of their
   * own objective, which the enclosing block's GRAD_STRATEGY obtains
   * (nlopt_adapter.h). */
  if (const std::vector<AnalyticalBlock> blocks = analytical_blocks(trg);
      !blocks.empty()) {
    std::string why = analytical_gradient_blocker(train_ctx, trg, has_train_db);
    if (why.empty()) why = analytical_loss_term_blocker(trg);
    if (why.empty()) why = error_scale_search_blocker(trg);
    /* At the line the block closes at, as the parser's refusals of a
     * block (with_block_line). */
    if (!why.empty())
      throw std::runtime_error(with_block_line(*blocks.front().sp,
          analytical_head(blocks.front()) +
          " needs the analytical gradient of the loss, which this setup "
          "cannot form: " + why + "; " + gradient_key(*blocks.front().sp) +
          " HYBRID takes finite differences where no analytical gradient "
          "exists."));
  }

  /* --- FAILSCORE_GRADING ON bands the failures below FAILSCORE ---------- */
  if (trg.FAILSCORE_GRADING) {
    /* FAILSCORE is a positive finite number (the parser reads no other,
     * and the default is the largest double), and the four bands are
     * ordered for each one (graded_failscore_is_ordered): the default
     * too, whose graded failures every optimiser takes, except ASA:ASA,
     * which refuses a FAILSCORE whose largest graded failure reaches its
     * largest valid cost (validate_asa_spec). */
    if (!graded_failscore_is_ordered(trg.FAIL_SCORE)) {
      /* Reachable only in a process that flushes subnormal band widths
       * to zero (one whose flush-to-zero bits are set, as an executable
       * linked with -ffast-math sets them at start-up): the parser
       * refuses a subnormal FAILSCORE, and IEEE arithmetic orders the
       * bands of every normal one. The default (the largest double) has
       * them, so a FAILSCORE line set this one. */
      const std::string what = graded_failscore_refusal(trg.FAIL_SCORE);
      throw std::runtime_error(
          trg.FAIL_SCORE_line.number > 0
              ? config_line_error(trg.target_file, trg.target_included_by,
                                  trg.FAIL_SCORE_line.number, what,
                                  trg.FAIL_SCORE_line.text)
              : what);
    }
  } else {
    /* Under OFF a failure signal (a --failvar above 0, a PC_FAILPROBE S
     * above --gate) fails its evaluation, which scores FAILSCORE; the
     * settings that only grade a failure would have no effect. Refused at
     * their line. */
    auto at = [&trg](const LammpsSim &sim, const std::string &what) {
      return sim.line > 0 ? config_line_error(trg.target_file,
                                              trg.target_included_by,
                                              sim.line, what, sim.line_text)
                          : what;
    };
    if (trg.failprobe_s0_given && trg.failprobe_idx >= 0)
      throw std::runtime_error(at(
          trg.LS[static_cast<std::size_t>(trg.failprobe_idx)],
          "PC_FAILPROBE --s0 grades failed evaluations, which "
          "FAILSCORE_GRADING ON does; under FAILSCORE_GRADING OFF every "
          "failed evaluation scores FAILSCORE, so --s0 would have no "
          "effect"));
    for (const auto &sim : trg.LS)
      for (const auto &fv : sim.failvars)
        if (fv.scale_given) {
          throw std::runtime_error(at(sim,
              "--failvar " + fv.name + " " +
              core::format_roundtrip(fv.scale) +
              ": the scale grades the failure, which FAILSCORE_GRADING ON "
              "does; under FAILSCORE_GRADING OFF a failed evaluation scores "
              "FAILSCORE, so the scale would have no effect (--failvar " +
              fv.name + " alone fails the evaluation when " + fv.name +
              " > 0)"));
        }
  }

  /* --- RCUT contract for knot and bump channels -------------------------- */
  /* WARNINGs and INFO lines of the run, as every startup check writes
   * them: a WARNING on stderr and in the journal (which tadah hpo --check
   * lists and counts), an INFO line in the journal. */
  auto warn = [](const std::string &m) {
    std::cerr << "[stage 2] WARNING: " << m << "\n";
    NFPLog::instance().warning(m);
  };
  auto info = [](const std::string &m) {
    std::cout << "[stage 2] " << m << "\n";
    NFPLog::instance().info(m);
  };

  /* Knot channels: the basis vanishes at its largest knot, so RCUT2B/RCUTMB
   * are DERIVED; so is RCUT2B of a D2_Blip5 channel under Cut_Dummy, the end
   * of its last support, and the RADIUS of a DM_Embed density under CUTOFF
   * TYPE NONE. Correct a stale stated value (warns) BEFORE the host sizes
   * the one-time neighbour list from RCUTMAX, and flag a user's OPTIM RCUT
   * line — that dimension is overridden on every evaluation. */
  {
    std::vector<models::potedit::KnotRcutNote> notes;
    /* a knot descriptor of a joined line (D2_mJoin, DM_mJoin) too: its
     * own RCUT value, the note naming the descriptor */
    models::potedit::normalize_knot_rcut(train_ctx, "tadah train", notes);
    for (const auto &n : notes) {
      if (n.level == core::LogLevel::WARNING) warn(n.text);
      else NFPLog::instance().info(n.text);
    }
  }
  for (const char *sfx : {"2B", "MB"}) {
    const std::string rkey = std::string("RCUT") + sfx;
    const auto itr = trg.optimap.find(rkey);
    if (itr == trg.optimap.end()) continue;
    for (const auto &ch : detail::knot_channels(train_ctx, sfx)) {
      /* a descriptor of a joined line: its own RCUT entry */
      const std::size_t e = ch.rcut_index();
      if (ch.joined && !(e < itr->second.opt.size() && itr->second.opt[e]))
        continue;
      const std::string rn = ch.rcut_name();
      warn(ch.prefix() + "FIT " + rn + " has no effect for the knot basis "
           "family: the effective cutoff is the largest CGRID" +
           std::string(sfx) + " knot and " + rn + " is re-derived on every "
           "evaluation, so the FIT " + rn + " line adds a fitted value "
           "without effect; CGRID" + std::string(sfx) + " sets the effective "
           "cutoff.");
    }
    /* Support channels (D2_Blip5 under Cut_Dummy): the cutoff is the end
     * of the last support, derived as a knot channel's is. */
    for (const auto &ch : detail::support_channels(train_ctx, sfx)) {
      const std::size_t e = ch.rcut_index();
      if (ch.joined && !(e < itr->second.opt.size() && itr->second.opt[e]))
        continue;
      const std::string rn = ch.rcut_name();
      warn(ch.prefix() + "FIT " + rn + " has no effect for D2_Blip5 under "
           "Cut_Dummy: the cutoff is the end of the last bump support, the "
           "largest c + 3/eta of the CGRID" + std::string(sfx) +
           " centres c and SGRID" + std::string(sfx) + " widths eta, and " +
           rn + " is re-derived on every evaluation, so the FIT " + rn +
           " line adds a fitted value without effect; CGRID" +
           std::string(sfx) + " and SGRID" + std::string(sfx) +
           " set the cutoff.");
    }
  }

  /* Bump (blip) channels other than the support channels above: RCUT is
   * authoritative — never auto-extended.
   * Under a cutoff whose zero at RCUT has an order m below 4 (cutoffs.h:
   * Cut_Dummy, m = 0, a step; Cut_Cos, Cut_Poly, Cut_Tanh, ...) a bump
   * support crossing RCUT leaves the potential C^(m-1) there, below C^3
   * (Cut_Dummy: phi(RCUT) != 0, an energy/force step whenever a neighbour
   * crosses the cutoff). Authoring a search that permits it is a hard ERROR
   * (the bump-support gate): every violation is collected and reported with
   * the exact bound that fixes it. A cutoff of order 4 or more (Cut_Poly7,
   * Cut_PT) is C^3 there whatever the bumps: no gate. To search longer
   * range, raise RCUT2B/RCUTMB in the config. */
  std::vector<std::string> gate_errors;
  /* Each bump channel: a line of one bump descriptor, or a bump descriptor
   * of a joined line with its own centres, widths and cutoff (its own
   * RCUT entry; cutoff_channels.h). Its value i of a key is entry
   * first(key) + i of the whole key, as the messages number it. */
  for (const char *sfx : {"2B", "MB"}) {
    for (const auto &bc : detail::bump_channels(train_ctx, sfx)) {
      const core::Context &own = bc.context;
      const auto wopt = models::potedit::bump_channel_halfwidth(own, sfx);
      if (!wopt) continue;
      const double w = *wopt;
      const std::string ckey = std::string("CGRID") + sfx;
      const std::string skey = std::string("SGRID") + sfx;
      const std::string rkey = std::string("RCUT") + sfx;
      /* The channel's entries of the keys, and its cutoff as a message names
       * it ("RCUT2B", or "RCUT2B (2)" for a descriptor of a joined line). */
      const std::size_t c0 = bc.first(ckey), s0 = bc.first(skey);
      const std::string rn = bc.rcut_name();
      const std::string p = bc.prefix();
      auto cn = [&](std::size_t i) { return core::to_string(c0 + i + 1); };
      auto sn = [&](std::size_t i) { return core::to_string(s0 + i + 1); };
      /* " on line N" of the OPTIM line that selected entry k of a key ("" for
       * an entry without a line). */
      auto on_line = [](const auto &o, std::size_t k) {
        return k < o.line.size() && o.line[k] != 0
                   ? " on line " + std::to_string(o.line[k])
                   : std::string();
      };
      /* The descriptor of this channel was built by probe_model() above, so
       * its grids are readable and pair up (read_bump_grids throws
       * otherwise). */
      const auto [mu, eta] = detail::read_bump_grids(own, ckey, skey);

      /* The order of the cutoff's zero at RCUT: below 4 a bump past RCUT
       * leaves the potential below C^3 there, the gate's; 0 is a step. */
      const int zero = models::potedit::channel_cutoff_zero_order(own, sfx);
      const bool gated = zero <= models::smoothness::required;
      const bool step = zero == 0;

      /* The stated cutoff (the seed pot's own truncation): RCUT{sfx}MAX, the
       * max over a per-pair RCUT list. */
      const std::string rmax = rkey + "MAX";
      const double rcut0 =
          (own.contains(rmax) && own.size(rmax) > 0)
              ? own.get<double>(rmax)
              : own.get<double>(rkey);
      /* Cutoff range candidates can reach when RCUT itself is OPTIM'd
       * (shared with the per-candidate gate table so the two cannot drift). */
      const auto brc =
          detail::derive_binding_rcut(own, trg, sfx, bc.rcut_index());
      const bool rcut_is_optim = !brc.flat_idx.empty();
      /* STRICT (legacy) binding: every trial satisfies rcut >= its OPTIM low
       * bound, so the corner gate binds against min(stated, low bounds) --
       * the channel's own RCUT entries. */
      double rcut_strict = rcut0;
      {
        const auto itr = trg.optimap.find(rkey);
        if (itr != trg.optimap.end())
          for (std::size_t i = 0; i < itr->second.opt.size(); ++i)
            if (itr->second.opt[i] && (!bc.joined || i == bc.rcut_index()))
              rcut_strict = std::min(rcut_strict, itr->second.lowbound[i]);
      }
      /* Seed binding: STRICT keeps the legacy min'd value; CANDIDATE binds
       * the seed against its OWN stated cutoff (a sampled RCUT below the
       * seed's reach is a per-candidate rejection, not a startup error). */
      const double rcut = trg.BUMPGATE_STRICT ? rcut_strict : rcut0;
      const double tol = models::bump_rcut_tol(rcut);
      const std::string rname =
          (trg.BUMPGATE_STRICT && rcut_is_optim)
              ? ("the FIT " + rn + " low bound")
              : rn;
      if (step && rcut_is_optim) {
        if (trg.BUMPGATE_STRICT) {
          warn(p + "FIT " + rn + " on a bump channel adds a fitted value "
               "without effect: BUMPGATE STRICT keeps every support inside "
               "its low bound (" + core::to_string(rcut_strict) +
               "), so the cutoff value cannot change the model; without the "
               "FIT " + rn + " line, " + rkey + " keeps the value of the "
               "configuration.");
        } else {
          warn(p + "FIT " + rn + " on a bump channel usually adds a fitted "
               "value without effect: the bumps of every feasible candidate "
               "vanish at the edge of their own support, inside the cutoff, "
               "so the sampled " + rn + " cannot change the energies of the "
               "model; it only widens or narrows the feasible (c, eta) "
               "region. Without the FIT " + rn + " line, " + rkey +
               " keeps the value of the configuration.");
        }
      }

      /* (a) the seed pot's own bumps must fit (every width > 0: checked
       * above) */
      for (std::size_t i = 0; i < mu.size(); ++i) {
        const double reach = mu[i] + w / eta[i];
        if (mu[i] > rcut + tol) {
          const std::string m =
              p + ckey + " bump " + cn(i) + " has its centre " +
              core::to_string(mu[i]) + " beyond " + rname + " = " +
              core::to_string(rcut) + ": only its inner shoulder reaches "
              "the neighbours; a centre below the cutoff gives the whole "
              "bump.";
          if (gated) gate_errors.push_back(m);
          else warn(m);
          continue;
        }
        /* A search over the cutoff tries cutoffs down to the OPTIM low
         * bound: below the centre a candidate keeps the inner shoulder only.
         * A gated cutoff rejects such a candidate per candidate (the bump
         * gate); one C^3 at RCUT evaluates it, so say so. */
        if (!gated && rcut_strict < rcut &&
            mu[i] > rcut_strict + models::bump_rcut_tol(rcut_strict))
          warn(p + ckey + " bump " + cn(i) + " centre " +
               core::to_string(mu[i]) + " lies beyond the FIT " + rn +
               " low bound " + core::to_string(rcut_strict) + ": a candidate "
               "whose " + rn + " is below the centre keeps only the bump's "
               "inner shoulder (pathological); with the FIT " + rn +
               " low bound above " + core::to_string(mu[i]) + ", or the "
               "centre below " + core::to_string(rcut_strict) + ", no "
               "candidate does.");
        /* An OPTIM box of the centre reaching past the cutoff (one C^3 at
         * RCUT: under a gated cutoff the bump-support gate below owns the
         * box): a candidate whose centre lies there keeps the inner shoulder
         * only, as a seed centre beyond the cutoff does. The cutoff is the
         * fixed RCUT, or with an OPTIM RCUT the low bound of its box. */
        if (!gated) {
          const auto itc_box = trg.optimap.find(ckey);
          if (itc_box != trg.optimap.end() &&
              c0 + i < itc_box->second.opt.size() &&
              itc_box->second.opt[c0 + i]) {
            const double hi = itc_box->second.highbound[c0 + i];
            const double edge = rcut_strict;
            if (hi > edge + models::bump_rcut_tol(edge)) {
              const std::string bound =
                  rcut_strict < rcut
                      ? "the FIT " + rn + " low bound " +
                            core::to_string(edge)
                      : rn + " = " + core::to_string(edge);
              warn(p + ckey + " bump " + cn(i) + ": the FIT " + ckey + " (" +
                   cn(i) + ") high bound " + core::to_string(hi) +
                   " lies beyond " + bound +
                   ": a candidate whose centre is beyond the cutoff keeps "
                   "only the bump's inner shoulder (pathological); with the "
                   "high bound at or below " + core::to_string(edge) +
                   ", no candidate does.");
            }
          }
        }
        if (reach <= rcut + tol) continue;
        if (!gated) continue;
        /* A centre at the cutoff, or within the tolerance of it, has no
         * width that brings the bump inside: no bound to name. */
        const std::string fix =
            mu[i] < rcut - tol
                ? skey + " (" + sn(i) + ") >= " +
                      core::to_string(w / (rcut - mu[i])) +
                      ", a centre further in or a larger " + rn +
                      " keeps it inside."
                : "no width keeps a bump centred at " + rname +
                      " inside it; a centre further in or a larger " + rn +
                      " does.";
        gate_errors.push_back(
            p + ckey + " bump " + cn(i) + " (centre " +
            core::to_string(mu[i]) + ", eta " + core::to_string(eta[i]) +
            ") reaches " + core::to_string(reach) + ", past " + rname + " = " +
            core::to_string(rcut) + "; " + fix);
      }
      /* a cutoff C^3 at RCUT: the boxes are not gated */
      if (!gated) continue;

      /* (b) the OPTIM boxes. STRICT: the worst corner (CGRID high bound,
       * SGRID low bound) must fit — the legacy gate. CANDIDATE (default):
       * only a box with NO feasible point is an error; a partially feasible
       * box arms the per-candidate gate (NFP_Host rejects violating trials
       * before training as graded band-D failures) and is announced with an
       * INFO line per bump. */
      const auto itc = trg.optimap.find(ckey);
      const auto its = trg.optimap.find(skey);
      auto c_opt_at = [&](std::size_t i) {
        return itc != trg.optimap.end() && c0 + i < itc->second.opt.size() &&
               itc->second.opt[c0 + i];
      };
      auto s_opt_at = [&](std::size_t i) {
        return its != trg.optimap.end() && s0 + i < its->second.opt.size() &&
               its->second.opt[s0 + i];
      };
      if (trg.BUMPGATE_STRICT) {
        for (std::size_t i = 0; i < mu.size(); ++i) {
          double hi_mu = mu[i];
          if (c_opt_at(i)) hi_mu = itc->second.highbound[c0 + i];
          /* the OPTIM low bound of a width is > 0
           * (models::optim_low_bound_rule, at parse) */
          double eta_i = eta[i];
          if (s_opt_at(i)) eta_i = std::min(eta_i, its->second.lowbound[s0 + i]);
          if (hi_mu + w / eta_i <= rcut + tol) continue;
          if (hi_mu >= rcut - tol) {
            gate_errors.push_back(
                p + "FIT " + ckey + " (" + cn(i) + ")" +
                on_line(itc->second, c0 + i) + ": its high bound " +
                core::to_string(hi_mu) + " is at or above " + rname + " = " +
                core::to_string(rcut) + ", so bump " + cn(i) + " reaches " +
                core::to_string(hi_mu + w / eta_i) + ", past the cutoff, "
                "whatever its width; it stays inside with a " + ckey +
                " high bound below " + rn + ".");
          } else {
            gate_errors.push_back(
                p + "bump " + cn(i) + " of " + ckey + " reaches " +
                core::to_string(hi_mu + w / eta_i) + ", past " + rname +
                " = " + core::to_string(rcut) + "; it stays inside with a "
                "FIT " + skey + " (" + sn(i) + ") low bound >= w/(" + rn +
                " - c_hi) = " + core::to_string(w / (rcut - hi_mu)) +
                " (the smallest eta it can take, its widest bump, is " +
                core::to_string(eta_i) + ").");
          }
        }
      } else {
        const double tol_best = models::bump_rcut_tol(brc.max_reachable);
        const double tol_min = models::bump_rcut_tol(brc.min_reachable);
        for (std::size_t i = 0; i < mu.size(); ++i) {
          const bool c_opt = c_opt_at(i);
          const bool s_opt = s_opt_at(i);
          if (!c_opt && !s_opt && !rcut_is_optim)
            continue;  /* fully static bump: the seed check (a) owns it */
          const double lo_mu = c_opt ? itc->second.lowbound[c0 + i] : mu[i];
          const double hi_mu = c_opt ? itc->second.highbound[c0 + i] : mu[i];
          /* every width, seed and box, is > 0 (checked above; the OPTIM
           * low bound at parse) */
          const double eta_hi = s_opt ? its->second.highbound[s0 + i] : eta[i];
          const double eta_lo = s_opt ? its->second.lowbound[s0 + i] : eta[i];
          /* best corner: is there ANY feasible point in the box? */
          if (lo_mu + w / eta_hi > brc.max_reachable + tol_best) {
            if (lo_mu >= brc.max_reachable - tol_best) {
              gate_errors.push_back(
                  p + "no point between the bounds keeps bump " + cn(i) +
                  " of " + ckey + " inside: even its most favourable corner "
                  "(centre " + core::to_string(lo_mu) + ", eta " +
                  core::to_string(eta_hi) + ") reaches " +
                  core::to_string(lo_mu + w / eta_hi) + ", past " + rn +
                  " = " + core::to_string(brc.max_reachable) + ", as the " +
                  ckey + " low bound is at or above " + rn + "; a " + ckey +
                  " low bound below " + rn + " or a larger " + rn +
                  " is needed.");
            } else {
              gate_errors.push_back(
                  p + "no point between the bounds keeps bump " + cn(i) +
                  " of " + ckey + " inside: even its most favourable corner "
                  "(centre " + core::to_string(lo_mu) + ", eta " +
                  core::to_string(eta_hi) + ") reaches " +
                  core::to_string(lo_mu + w / eta_hi) + ", past " + rn +
                  " = " + core::to_string(brc.max_reachable) + "; a point "
                  "inside needs a FIT " + skey + " (" + sn(i) +
                  ") high bound >= w/(" + rn + " - c_lo) = " +
                  core::to_string(w / (brc.max_reachable - lo_mu)) +
                  ", a lower " + ckey + " low bound, or a larger " + rn + ".");
            }
            continue;
          }
          /* worst corner: partially infeasible box -> per-candidate gate */
          if (hi_mu + w / eta_lo > brc.min_reachable + tol_min) {
            const std::string rdesc =
                rcut_is_optim ? ("the sampled " + rn)
                              : (rn + " = " + core::to_string(brc.min_reachable));
            info("BUMPGATE CANDIDATE: bump " + cn(i) + " of " + ckey +
                 (bc.joined ? " of " + bc.where() : std::string()) +
                 " is checked in every candidate: a candidate with c + " +
                 core::to_string(w) + "/eta > " + rdesc + " is refused "
                 "before training and fails (band D under FAILSCORE_GRADING "
                 "ON; the worst corner of the bounds reaches " +
                 core::to_string(hi_mu + w / eta_lo) + "); BUMPGATE STRICT "
                 "refuses such bounds at startup.");
          }
        }
      }
    }
  }
  /* The compact density of each DM_Embed block under a cutoff below C^3
   * at its RADIUS (detail::embed_bump_channels): the same checks, function
   * i of the density in place of bump i and its RADIUS in place of RCUT. */
  for (const auto &ec : detail::embed_bump_channels(train_ctx)) {
    const auto brc = detail::embed_binding_rcut(ec, trg);
    const bool rcut_is_optim = !brc.flat_idx.empty();
    const std::string p = "DESCRIPTOR " + ec.id + ": ";
    const std::string rn = ec.rname;
    const double rcut_strict =
        rcut_is_optim ? std::min(ec.radius, brc.min_reachable) : ec.radius;
    const double rcut = trg.BUMPGATE_STRICT ? rcut_strict : ec.radius;
    const double tol = models::bump_rcut_tol(rcut);
    const std::string rname = (trg.BUMPGATE_STRICT && rcut_is_optim)
                                  ? "the FIT " + rn + " low bound"
                                  : "RADIUS";
    const auto itc = trg.optimap.find(ec.ckey);
    const auto its = trg.optimap.find(ec.skey);
    auto opt_at = [](const auto &it, const auto &end, std::size_t i) {
      return it != end && i < it->second.opt.size() && it->second.opt[i];
    };
    /* The eta of a scale x: x itself, or 1/x for a width. */
    auto eta_of = [&ec](double x) { return ec.widths ? 1.0 / x : x; };
    const std::string sword = ec.widths ? "width " : "eta ";
    for (std::size_t i = 0; i < ec.mu.size() && i < ec.scales.size(); ++i) {
      const std::string fn = "density function " + std::to_string(i + 1);
      const std::string at = " (" + std::to_string(i + 1) + ")";
      const double reach = ec.mu[i] + ec.w / eta_of(ec.scales[i]);
      /* (a) the functions of the training configuration */
      if (reach > rcut + tol) {
        gate_errors.push_back(
            p + fn + " (centre " + core::to_string(ec.mu[i]) + ", " + sword +
            core::to_string(ec.scales[i]) + ") reaches " +
            core::to_string(reach) + ", past " + rname + " = " +
            core::to_string(rcut) + "; a centre further in, a narrower "
            "function or a larger RADIUS keeps it inside.");
        continue;
      }
      const bool c_opt = opt_at(itc, trg.optimap.end(), i);
      const bool s_opt = opt_at(its, trg.optimap.end(), i);
      if (!c_opt && !s_opt && !rcut_is_optim) continue;
      const double lo_mu = c_opt ? itc->second.lowbound[i] : ec.mu[i];
      const double hi_mu = c_opt ? itc->second.highbound[i] : ec.mu[i];
      /* the narrowest and the widest function between the bounds (every
       * scale and its low bound are > 0: the parse, the rules of the
       * bounds) */
      const double x_lo = s_opt ? its->second.lowbound[i] : ec.scales[i];
      const double x_hi = s_opt ? its->second.highbound[i] : ec.scales[i];
      const double eta_best = ec.widths ? 1.0 / x_lo : x_hi;
      const double eta_worst = ec.widths ? 1.0 / x_hi : x_lo;
      const double worst = hi_mu + ec.w / eta_worst;
      if (trg.BUMPGATE_STRICT) {
        /* (b) STRICT: the worst corner of the bounds */
        if (worst > rcut + tol)
          gate_errors.push_back(
              p + "the bounds of " + fn + " reach " + core::to_string(worst) +
              " at their worst corner (centre " + core::to_string(hi_mu) +
              ", " + sword + core::to_string(ec.widths ? x_hi : x_lo) +
              "), past " + rname + " = " + core::to_string(rcut) +
              "; bounds of " + ec.cname + at + " and " + ec.sname + at +
              " whose worst corner ends at or inside " + rname +
              " keep it inside.");
        continue;
      }
      /* (b) CANDIDATE: bounds with no point that keeps the function inside
       * are refused; others arm the per-candidate check */
      const double best = lo_mu + ec.w / eta_best;
      const double tol_best = models::bump_rcut_tol(brc.max_reachable);
      if (best > brc.max_reachable + tol_best) {
        gate_errors.push_back(
            p + "no point between the bounds keeps " + fn + " inside: even "
            "its most favourable corner (centre " + core::to_string(lo_mu) +
            ", " + sword + core::to_string(ec.widths ? x_lo : x_hi) +
            ") reaches " + core::to_string(best) + ", past " + rn + " = " +
            core::to_string(brc.max_reachable) + "; a lower bound of " +
            ec.cname + at + ", a narrower function or a larger RADIUS is "
            "needed.");
        continue;
      }
      if (worst > brc.min_reachable + models::bump_rcut_tol(brc.min_reachable))
        info("BUMPGATE CANDIDATE: " + fn + " of DESCRIPTOR " + ec.id +
             " is checked in every candidate: a candidate with c + " +
             core::to_string(ec.w) + "/eta > " +
             (rcut_is_optim ? "the sampled " + rn
                            : "RADIUS = " + core::to_string(ec.radius)) +
             " is refused before training and fails (band D under "
             "FAILSCORE_GRADING ON; the worst corner of the bounds reaches " +
             core::to_string(worst) + "); BUMPGATE STRICT refuses such "
             "bounds at startup.");
    }
  }
  if (!gate_errors.empty()) {
    std::string msg =
        "BUMPGATE: a compact bump reaches past its cutoff: under a cutoff "
        "below C^3 at RCUT each bump vanishes at or before RCUT (c + w/eta "
        "<= RCUT), as a bump that reaches past RCUT leaves the energy below "
        "C^3 there (under Cut_Dummy, a step in the energy and the forces). "
        "The bumps past the cutoff:";
    for (const auto &e : gate_errors) msg += "\n  - " + e;
    msg += "\n  A larger RCUT2B or RCUTMB in the configuration gives a "
           "longer range; under the cutoff Cut_Poly7 or Cut_PT, C^3 at RCUT, "
           "the bumps may reach past it.";
    throw std::runtime_error(msg);
  }

  if(!train_ctx.blocks("DESCRIPTOR").empty())
    (void)detail::build_bump_gate_table(train_ctx,trg);
  /* DM_REAM density gates (RHOGATE, RHOBARGATE; rho_gates.h): the
   * semantic checks, then every CONFIG/WARM seed evaluated as a candidate
   * by the per-candidate functions (SEED ERROR | WARN), before any data is
   * loaded. After the knot-RCUT normalisation above, so each seed sees the
   * cutoff the host will. */
  detail::validate_density_gates(train_ctx, trg);

  /* Search-space / initial-step rules (scale_validation.h): STEP policy
   * from the caps registry (already applied at parse time), every
   * resolved seed inside its OPTIM box, and the width audit. Runs last so
   * the physics gates above (knot RCUT, bump support, density) report
   * first. */
  run_scale_validation(trg.spec, /*check_start_points=*/true);
}

std::string validation_config_file(const std::vector<std::string> &values) {
  if (values.empty()) return "";
  const std::size_t n = values.size();
  if (n == 1) return values.front();
  std::string names;
  for (std::size_t i = 0; i < n; ++i)
    names += (i ? " " : "") + values[i];
  throw std::runtime_error(
      "--validation (VALIDATION) takes one validation configuration file, "
      "whose DBFILE lines list the validation datasets; it has " +
      std::to_string(n) + " values: " + names +
      "; one file lists every validation dataset as a DBFILE line.");
}

void require_distinct_validation_datasets(const core::Context &val_ctx,
                                          const std::string &val_cfg) {
  if (!val_ctx.has_stored("DBFILE")) return;
  const std::vector<std::string> &files = val_ctx("DBFILE");
  const auto twice = tadah::mlip::repeated_dataset(files);
  if (!twice) return;
  const auto [i, j] = *twice;
  throw std::runtime_error(
      "the --validation file " + val_cfg + ": DBFILE lists one dataset "
      "twice: entry " + std::to_string(i + 1) + " (" + files[i] +
      ") and entry " + std::to_string(j + 1) + " (" + files[j] +
      ") are one file, so it would count twice in the average over the "
      "validation datasets of every validation metric. Each dataset is "
      "listed once, and indexed PC_ERMSE (i) and PC_FRMSE (i) lines weight "
      "the datasets.");
}

} // namespace solvers
} // namespace tadah
