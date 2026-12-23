// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/core/deprecations.h>

#include <tadah/core/key_notice.h>
#include <tadah/core/utils.h>

#include <atomic>
#include <set>
#include <tuple>

namespace tadah {
namespace core {

namespace {

/* The override deprecations() returns; null: the blueprint's. */
std::atomic<const Deprecations *> current_override{nullptr};

/* The innermost DeprecationCollector of this thread. */
thread_local DeprecationCollector *innermost_collector = nullptr;

/* The text with its whitespace runs (the line breaks of the blueprint's
 * multi-line strings included) made single blanks, without blanks around
 * it. */
std::string one_line(const std::string &text) {
  std::string out;
  bool blank = false;
  for (char ch : text) {
    if (ch == ' ' || ch == '\n' || ch == '\t' || ch == '\r') {
      blank = !out.empty();
      continue;
    }
    if (blank) out += ' ';
    blank = false;
    out += ch;
  }
  return out;
}

/* The last part of a dotted key name ("TASKS.train.keys.outfile":
 * "outfile"). */
std::string last_part(const std::string &name) {
  const std::size_t dot = name.find_last_of('.');
  return dot == std::string::npos ? name : name.substr(dot + 1);
}

/* "key OLD", "value OLD of ENORM", "name D2_Old", "option --old of tadah
 * predict". */
std::string item_text(const DeprecatedItem &item) {
  switch (item.kind) {
  case DeprecatedKind::Key:
    return "key " + item.name;
  case DeprecatedKind::Value:
    return "value " + item.name + " of " + item.owner;
  case DeprecatedKind::Name:
    return "name " + item.name;
  case DeprecatedKind::Option:
    return "option " + item.name + " of " + task_command_words(item.owner);
  }
  return item.name;
}

using OptionMap =
    std::map<std::pair<std::string, std::string>, DeprecatedItem>;

/* The deprecated options of the commands of the blueprint, by command and
 * key, built on the first call: a read of a configuration or a potential
 * alone does not build the commands of the blueprint for them. */
const OptionMap &blueprint_options() {
  static const OptionMap options = [] {
    OptionMap out;
    for (const auto &task : BlueprintParser::getTasksMapRef()) {
      auto option = [&](const BlueprintKey &k) {
        if (!k.isDeprecated()) return;
        const std::string key = to_upper(last_part(k.keyName));
        out[{task.first, key}] =
            DeprecatedItem{DeprecatedKind::Option,
                           k.cli_long_flag.empty() ? key : k.cli_long_flag,
                           task.first, k.deprecated, key};
      };
      for (const BlueprintKey &k : task.second.blueprintKeys) option(k);
      for (const BlueprintKeyGroup &g : task.second.groups)
        for (const BlueprintKey &k : g.blueprintKeys) option(k);
    }
    return out;
  }();
  return options;
}

/* The key of the item's notice (take_notice_key()): a key's own name, so
 * that ignored_key_reported("MBLOCK") tells a deprecated key reported. */
std::string notice_key(const DeprecatedItem &item) {
  switch (item.kind) {
  case DeprecatedKind::Key:
    return item.name;
  case DeprecatedKind::Value:
    return "value " + item.owner + " " + to_upper(item.name);
  case DeprecatedKind::Name:
    return "name " + item.name;
  case DeprecatedKind::Option:
    return "option " + item.owner + " " + item.key;
  }
  return item.name;
}

}  // namespace

Deprecations Deprecations::from_blueprint() {
  Deprecations d;
  const auto &keys = BlueprintParser::getKeysMapRef();
  for (const auto &kv : keys) {
    const std::string key = to_upper(kv.first);
    if (kv.second.isDeprecated())
      d.add(DeprecatedItem{DeprecatedKind::Key, key, "", kv.second.deprecated});
    for (const auto &v : kv.second.deprecated_values)
      d.add(DeprecatedItem{DeprecatedKind::Value, v.first, key, v.second});
  }
  for (const auto &kv : BlueprintParser::getDeprecatedNamesRef())
    d.add(DeprecatedItem{DeprecatedKind::Name, kv.first, "", kv.second});
  d.blueprint_options_ = true;
  return d;
}

void Deprecations::add(const DeprecatedItem &item) {
  switch (item.kind) {
  case DeprecatedKind::Key:
    keys_[to_upper(item.name)] = item;
    break;
  case DeprecatedKind::Value:
    values_[to_upper(item.owner)][to_upper(item.name)] = item;
    break;
  case DeprecatedKind::Name:
    names_[item.name] = item;
    break;
  case DeprecatedKind::Option:
    options_[{item.owner, to_upper(item.key)}] = item;
    break;
  }
}

const Deprecation *Deprecations::key(const std::string &key) const {
  const auto it = keys_.find(key);
  return it == keys_.end() ? nullptr : &it->second.status;
}

const Deprecation *Deprecations::value(const std::string &key,
                                       const std::string &value) const {
  const auto of = values_.find(key);
  if (of == values_.end()) return nullptr;
  const auto it = of->second.find(to_upper(value));
  return it == of->second.end() ? nullptr : &it->second.status;
}

bool Deprecations::has_values(const std::string &key) const {
  return values_.count(key) > 0;
}

const Deprecation *Deprecations::name(const std::string &name) const {
  const auto it = names_.find(name);
  return it == names_.end() ? nullptr : &it->second.status;
}

const DeprecatedItem *Deprecations::option(const std::string &command,
                                           const std::string &key) const {
  const std::pair<std::string, std::string> at{command, to_upper(key)};
  const auto it = options_.find(at);
  if (it != options_.end()) return &it->second;
  if (!blueprint_options_) return nullptr;
  const auto of = blueprint_options().find(at);
  return of == blueprint_options().end() ? nullptr : &of->second;
}

std::vector<DeprecatedItem> Deprecations::items() const {
  std::vector<DeprecatedItem> out;
  for (const auto &kv : keys_) out.push_back(kv.second);
  for (const auto &of : values_)
    for (const auto &kv : of.second) out.push_back(kv.second);
  for (const auto &kv : names_) out.push_back(kv.second);
  OptionMap options = options_;
  if (blueprint_options_)
    options.insert(blueprint_options().begin(), blueprint_options().end());
  for (const auto &kv : options)
    if (!keys_.count(kv.first.second)) out.push_back(kv.second);
  return out;
}

const Deprecations &deprecations() {
  if (const Deprecations *o = current_override.load()) return *o;
  static const Deprecations blueprint = Deprecations::from_blueprint();
  return blueprint;
}

DeprecationsOverride::DeprecationsOverride(Deprecations items)
    : items_(std::move(items)), outer_(current_override.load()) {
  current_override.store(&items_);
}

DeprecationsOverride::~DeprecationsOverride() {
  current_override.store(outer_);
}

std::string deprecated_use_text(const DeprecatedUse &use) {
  const Deprecation &s = use.item.status;
  std::string out = item_text(use.item) + " (" + use.where + "): ";
  if (s.ignored) out += "its value is ignored; ";
  out += s.replacement.empty() ? std::string("no replacement")
                               : "replaced by " + one_line(s.replacement);
  if (!s.removed_in.empty()) out += "; removed in " + s.removed_in;
  return out;
}

std::string deprecation_message(const std::vector<DeprecatedUse> &uses) {
  if (uses.empty()) return "";
  std::string out = std::to_string(uses.size()) + " deprecated item" +
                    (uses.size() == 1 ? "" : "s") + ":";
  for (const DeprecatedUse &u : uses) out += "\n  " + deprecated_use_text(u);
  return out;
}

void report_deprecations(const std::vector<DeprecatedUse> &uses) {
  std::vector<DeprecatedUse> due;
  std::set<std::string> seen;
  for (const DeprecatedUse &u : uses) {
    const std::string key = notice_key(u.item);
    if (seen.insert(key).second && take_notice_key(key)) due.push_back(u);
  }
  if (!due.empty()) report_key_notice(deprecation_message(due));
}

DeprecationCollector::DeprecationCollector() : outer_(innermost_collector) {
  innermost_collector = this;
}

DeprecationCollector::~DeprecationCollector() {
  innermost_collector = outer_;
  try {
    report();  // what a command that failed before its report() received
  } catch (...) {
  }
}

DeprecationCollector *DeprecationCollector::active() {
  return innermost_collector;
}

void DeprecationCollector::report() {
  report_deprecations(uses_);
  uses_.clear();
}

} // namespace core
} // namespace tadah
