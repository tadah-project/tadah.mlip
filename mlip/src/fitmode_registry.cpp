// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_registry_gen.h>

#include <tadah/core/utils.h>

#include <algorithm>
#include <cctype>

namespace tadah {
namespace mlip {
namespace fit {

namespace {

bool same(const std::string &a, const std::string &b) {
  return core::to_upper(a) == core::to_upper(b);
}

/** @p name without the number at its end: STAGE for STAGE12; @p name
 *  itself when it ends in no digit or is digits alone. */
std::string unnumbered(const std::string &name) {
  std::size_t end = name.size();
  while (end > 0 && std::isdigit(static_cast<unsigned char>(name[end - 1])))
    --end;
  return end == 0 ? name : name.substr(0, end);
}

template <typename Entry>
const Entry *find_name(const std::vector<Entry> &entries,
                       const std::string &name) {
  for (const Entry &e : entries)
    if (same(e.name, name))
      return &e;
  return nullptr;
}

}  // namespace

const StrategyEntry *Registry::strategy(const std::string &name) const {
  return find_name(strategies, name);
}

const BlockEntry *Registry::block(const std::string &name) const {
  if (const BlockEntry *e = find_name(blocks, name))
    return e;
  const std::string base = unnumbered(name);
  if (base.size() == name.size())
    return nullptr;
  const BlockEntry *e = find_name(blocks, base);
  return e && e->numbered ? e : nullptr;
}

const FormEntry *Registry::form(const std::string &name) const {
  return find_name(forms, name);
}

const AlgorithmEntry *Registry::algorithm(const std::string &lib,
                                          const std::string &name) const {
  for (const AlgorithmEntry &e : algorithms)
    if (same(e.lib, lib) && same(e.name, name))
      return &e;
  return nullptr;
}

const KeyEntry *Registry::key(const std::string &name,
                              const std::string &block) const {
  const BlockEntry *b = this->block(block);
  if (!b)
    return nullptr;
  for (const KeyEntry &e : keys)
    if (same(e.name, name) &&
        std::any_of(e.blocks.begin(), e.blocks.end(),
                    [&](const std::string &p) { return same(p, b->name); }))
      return &e;
  return nullptr;
}

bool Registry::algorithm_key(const std::string &name) const {
  for (const AlgorithmEntry &a : algorithms)
    for (const std::string &k : a.keys)
      if (same(k, name))
        return true;
  return false;
}

const RetiredEntry *Registry::retired_name(const std::string &name,
                                           const std::string &block) const {
  const BlockEntry *b = this->block(block);
  const std::string place = b ? b->name : core::to_upper(block);
  for (const RetiredEntry &e : retired)
    if (same(e.name, name) &&
        (e.blocks.empty() ||
         std::any_of(e.blocks.begin(), e.blocks.end(),
                     [&](const std::string &p) { return same(p, place); })))
      return &e;
  return nullptr;
}

int Registry::max_stages() const {
  int n = 0;
  for (const StrategyEntry &s : strategies)
    n = std::max(n, s.stages);
  return n;
}

void Registry::add(const Registry &other) {
  strategies.insert(strategies.end(), other.strategies.begin(),
                    other.strategies.end());
  blocks.insert(blocks.end(), other.blocks.begin(), other.blocks.end());
  forms.insert(forms.end(), other.forms.begin(), other.forms.end());
  algorithms.insert(algorithms.end(), other.algorithms.begin(),
                    other.algorithms.end());
  for (const KeyEntry &k : other.keys) {
    const auto here = std::find_if(keys.begin(), keys.end(),
                                   [&](const KeyEntry &e) {
                                     return same(e.name, k.name) &&
                                            e.blocks == k.blocks;
                                   });
    if (here != keys.end())
      *here = k;
    else
      keys.push_back(k);
  }
  architecture.insert(architecture.end(), other.architecture.begin(),
                      other.architecture.end());
  rank_algorithms.insert(rank_algorithms.end(), other.rank_algorithms.begin(),
                         other.rank_algorithms.end());
  one_rank.insert(one_rank.end(), other.one_rank.begin(), other.one_rank.end());
  if (!other.around.lib.empty() || !other.around.terms.empty())
    around = other.around;
  retired.insert(retired.end(), other.retired.begin(), other.retired.end());
}

const Registry &every_build_registry() {
  static const Registry registry = generated::every_build_entries();
  return registry;
}

namespace {

Registry &added_entries() {
  static Registry registry = every_build_registry();
  return registry;
}

}  // namespace

void add_module_entries(const Registry &module) { added_entries().add(module); }

const Registry &program_registry() { return added_entries(); }

}  // namespace fit
}  // namespace mlip
}  // namespace tadah
