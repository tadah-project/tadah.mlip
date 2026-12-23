// SPDX-License-Identifier: LGPL-2.1-or-later
#include <algorithm>
#include <cmath>
#include <tadah/core/logger.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/dm/ream_density.h>
#include <tadah/models/eam/embed_edit.h>
#include <tadah/models/linear_regressor.h>

namespace tadah {
namespace models {
EmbedSpec embed_spec_from_ream(const core::Context &c, const std::string &id) {
  auto density = ReamDensity::from_context(c);
  EmbedSpec s;
  s.id = id;
  s.form = density.form;
  s.density.basis = embed_basis_from_name(basis_name(density.basis));
  s.embedding.basis = s.density.basis;
  s.density.centres = density.crho;
  s.density.scales = density.srho;
  s.density.amplitudes = density.arho;
  for (double d : density.rho_deg)
    s.density.degrees.push_back(static_cast<int>(d));
  D_Base::get_grid(c, "CEMBFUNC", s.embedding.centres);
  if (c.has_stored("SEMBFUNC"))
    D_Base::get_grid(c, "SEMBFUNC", s.embedding.scales);
  if (c.has_stored("KDEGEMB"))
    for (const auto &v : c("KDEGEMB"))
      s.embedding.degrees.push_back(std::stoi(v));
  if (density.basis == BasisKind::Knot5) {
    if (s.density.degrees.empty())
      s.density.degrees.assign(s.density.centres.size(), 5);
    if (s.embedding.degrees.empty())
      s.embedding.degrees.assign(s.embedding.centres.size(), 5);
  }
  DM_REAM descriptor(c);
  s.pairs = descriptor.get_init_atoms(c);
  s.reference = embf0_from_context(c);
  s.radius = c.get<double>("RCUTMB");
  s.cutoff = c.get<std::string>("RCTYPEMB");
  if (s.cutoff == "Cut_Dummy")
    s.cutoff = "NONE";
  return s;
}
void replace_ream_with_embed(core::Context &c, const std::string &id) {
  auto s = embed_spec_from_ream(c, id);
  for (const char *key :
       {"TYPEMB", "RCUTMB", "RCTYPEMB", "CGRIDMB", "SGRIDMB", "AMPGRIDMB",
        "CEMBFUNC", "SEMBFUNC", "KDEGMB", "KDEGEMB", "RHOFORM", "EMBF0"})
    c.remove(key);
  c.replace_blocks({embed_block(s)});
  resolve_embed_blocks(c);
}
} // namespace models
} // namespace tadah
