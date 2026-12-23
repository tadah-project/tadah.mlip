// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/core/registry.h>
#include <tadah/md/m_md_base.h>
#include <tadah/md/m_blr_md.h>
#include <tadah/md/m_krr_md.h>

namespace tadah {

// At the scope of tadah: a specialisation of a member of core::Registry may
// be defined only in a namespace that encloses core.
template<>
core::Registry<md::M_MD_Base,models::Function_Base&,core::Context&>::Map&
core::Registry<md::M_MD_Base,models::Function_Base&,core::Context&>::registry =
  core::Registry<md::M_MD_Base,models::Function_Base&,core::Context&>::instance();

namespace md {

tadah::core::Registry<M_MD_Base,tadah::models::Function_Base&,core::Context&>::Register<M_BLR_MD<>> M_BLR_MD_1("M_BLR");
tadah::core::Registry<M_MD_Base,tadah::models::Function_Base&,core::Context&>::Register<M_KRR_MD<>> M_KRR_MD_1("M_KRR");

} // namespace md
} // namespace tadah
