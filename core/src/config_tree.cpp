// SPDX-License-Identifier: LGPL-2.1-or-later
#include "tadah/core/config_tree.h"

#include "tadah/core/utils.h"

#include <utility>

namespace tadah {
namespace core {

void BlockNames::add(const std::string &name,
                     const std::vector<std::string> &within,
                     ValueReason takes_no_value) {
  Entry &entry = names_[to_upper(name)];
  for (const std::string &place : within) entry.within.insert(to_upper(place));
  entry.takes_no_value = std::move(takes_no_value);
}

bool BlockNames::opens(const std::string &word,
                       const std::string &within) const {
  const auto entry = names_.find(to_upper(word));
  return entry != names_.end() &&
         entry->second.within.count(to_upper(within)) > 0;
}

bool BlockNames::line_with_values(const std::string &word) const {
  const auto entry = names_.find(to_upper(word));
  return entry != names_.end() && !entry->second.takes_no_value;
}

bool BlockNames::closes(const std::string &word) const {
  const std::string upper = to_upper(word);
  return upper.size() > 3 && upper.compare(0, 3, "END") == 0 &&
         names_.count(upper.substr(3)) > 0;
}

void BlockNames::set_end_optional(const std::string &name) {
  names_[to_upper(name)].end_optional = true;
}

bool BlockNames::end_optional(const std::string &name) const {
  const auto entry = names_.find(to_upper(name));
  return entry != names_.end() && entry->second.end_optional;
}

std::string BlockNames::takes_no_value(
    const std::string &name, const std::vector<std::string> &values) const {
  const auto entry = names_.find(to_upper(name));
  if (entry == names_.end() || !entry->second.takes_no_value)
    return std::string();
  return entry->second.takes_no_value(values);
}

void BlockNames::set_key_reason(KeyReason reason) {
  key_reason_ = std::move(reason);
}

std::string BlockNames::key_reason(const std::string &key) const {
  return key_reason_ ? key_reason_(to_upper(key)) : std::string();
}

}  // namespace core
}  // namespace tadah
