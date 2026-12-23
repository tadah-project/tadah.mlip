// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/registered_names.h>

#include <tadah/core/registry.h>
#include <tadah/mlip/design_matrix/functions/basis_functions/dm_bf_base.h>
#include <tadah/mlip/design_matrix/functions/dm_function_base.h>
#include <tadah/mlip/design_matrix/functions/kernels/dm_kern_base.h>
#include <tadah/mlip/memory/imlip_workspace_manager.h>
#include <tadah/mlip/models/m_tadah_base.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/d2/d2_base.h>
#include <tadah/models/descriptors/dm/dm_base.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <stdexcept>

namespace tadah {
namespace mlip {

namespace {

/* "A, B or C". */
std::string or_list(const std::vector<std::string> &names) {
  std::string out;
  for (std::size_t i = 0; i < names.size(); ++i)
    out += (i == 0 ? "" : i + 1 == names.size() ? " or " : ", ") + names[i];
  return out;
}

bool has(const std::vector<std::string> &names, const std::string &name) {
  return std::find(names.begin(), names.end(), name) != names.end();
}

/* Where value @p index of @p key stands, as a refusal names it: "TYPE2B on
 * line 4 of config.train", the line that gave it (core::KeyLine::values
 * counts the values of each line); the key alone for a value of no line. */
std::string where(const core::Context &c, const std::string &key,
                  std::size_t index) {
  std::size_t first = 0;
  for (const core::KeyLine &l : c.key_lines(key)) {
    if (index < first + l.values)
      return key + " on " + l.where;
    first += l.values;
  }
  return key;
}

/* The refusal of @p name, value @p index of @p key: it is no @p kind, and
 * @p taker takes @p names. */
std::string refusal(const core::Context &c, const std::string &key,
                    std::size_t index, const std::string &name,
                    const std::string &kind, const std::string &taker,
                    const std::vector<std::string> &names) {
  return where(c, key, index) + ": " + name + " is no " + kind + "; " +
         taker + " takes " + or_list(names) + ".";
}

/* The descriptors of the TYPE key @p key: its first value and each value
 * that begins with @p prefix start a descriptor (D_mJoin::parse_context);
 * a value \@id names a DESCRIPTOR block. */
void descriptors(const core::Context &c, const std::string &key,
                 const std::string &prefix, const std::string &kind,
                 const std::vector<std::string> &names,
                 std::vector<std::string> &refused) {
  if (!c.has_stored(key))
    return;
  const std::vector<std::string> &values = c(key);
  for (std::size_t i = 0; i < values.size(); ++i) {
    const std::string &v = values[i];
    if (v.empty() || v.front() == '@')
      continue;
    if ((i == 0 || v.compare(0, prefix.size(), prefix) == 0) && !has(names, v))
      refused.push_back(refusal(c, key, i, v, kind, key, names));
  }
}

/* The cutoff functions of the RCTYPE key @p key, one for each descriptor.
 * An inverse envelope is registered: models::require_spatial_cutoffs
 * refuses it as no cutoff where the model is built. */
void cutoffs(const core::Context &c, const std::string &key,
             std::vector<std::string> &refused) {
  if (!c.has_stored(key))
    return;
  const std::vector<std::string> &values = c(key);
  for (std::size_t i = 0; i < values.size(); ++i)
    if (!core::Registry<models::Cut_Base, double &>::view().count(values[i]))
      refused.push_back(refusal(c, key, i, values[i], "cutoff function", key,
                                models::spatial_cutoff_names()));
}

/* The model of MODEL and its function. */
void model(const core::Context &c, std::vector<std::string> &refused) {
  using Models =
      core::Registry<M_Tadah_Base, DM_Function_Base &, core::Context &,
                     memory::IMLIPWorkspaceManager &>;
  if (!c.has_stored("MODEL"))
    return;
  const std::vector<std::string> &values = c("MODEL");
  if (values.empty())
    return;
  const std::string &m = values[0];
  if (!Models::view().count(m)) {
    refused.push_back(
        refusal(c, "MODEL", 0, m, "model", "MODEL", Models::names()));
    return;
  }
  if (values.size() < 2)
    return;
  const ModelFunctions f = model_functions(m);
  if (!has(f.names, values[1]))
    refused.push_back(refusal(c, "MODEL", 1, values[1],
                              f.kind + " of " + m, m, f.names));
}

}  // namespace

ModelFunctions model_functions(const std::string &model) {
  ModelFunctions f;
  bool kernels = false;
  if (model == "M_KRR") {
    f.kind = "kernel";
    kernels = true;
  } else if (model == "M_BLR") {
    f.kind = "basis function";
  } else {
    throw std::logic_error("model_functions: no functions of the model " +
                           model);
  }
  for (const auto &entry : core::Registry<DM_Function_Base>::view()) {
    const std::unique_ptr<DM_Function_Base> fn(entry.second());
    const bool kernel = dynamic_cast<const DM_Kern_Base *>(fn.get()) != nullptr;
    const bool basis = dynamic_cast<const DM_BF_Base *>(fn.get()) != nullptr;
    if (kernels ? kernel : basis)
      f.names.push_back(entry.first);
  }
  return f;
}

void require_registered_names(const core::Context &c) {
  std::vector<std::string> refused;
  descriptors(c, "TYPE2B", "D2_", "two-body descriptor",
              core::Registry<models::D2_Base, const core::Context &>::names(),
              refused);
  cutoffs(c, "RCTYPE2B", refused);
  descriptors(c, "TYPEMB", "DM_", "many-body descriptor",
              core::Registry<models::DM_Base, const core::Context &>::names(),
              refused);
  cutoffs(c, "RCTYPEMB", refused);
  model(c, refused);
  if (refused.empty())
    return;
  std::string text;
  for (const std::string &r : refused)
    text += (text.empty() ? "" : "\n") + r;
  throw std::runtime_error(text);
}

}  // namespace mlip
}  // namespace tadah
