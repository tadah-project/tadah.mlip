// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <tadah/models/descriptors/dm/embed_spec.h>
namespace tadah {
namespace models {
EmbedSpec embed_spec_from_ream(const core::Context &,
                               const std::string &id = "eam");
void replace_ream_with_embed(core::Context &, const std::string &id = "eam");
} // namespace models
} // namespace tadah
