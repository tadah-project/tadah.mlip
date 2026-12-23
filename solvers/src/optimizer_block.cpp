// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/solvers/optimizer_block.h>

#include "nfptarget_reads.h"
#include <tadah/solvers/strict_parse.h>
#include <tadah/core/utils.h>
#include <tadah/core/number_format.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace solvers {

bool parse_bool(const std::string &v, const std::string &ctx) {
  std::string lo;
  lo.reserve(v.size());
  for (char c : v) lo.push_back(static_cast<char>(std::tolower(c)));
  if (lo == "true" || lo == "1" || lo == "yes" || lo == "on") return true;
  if (lo == "false" || lo == "0" || lo == "no" || lo == "off") return false;
  throw std::runtime_error(
      ctx + ": expected boolean (true/false/1/0/yes/no/on/off), got '" + v +
      "'");
}

namespace R = nfptarget_registry;

/* The keys of the optimiser group of the registry, in its order. */
const std::vector<std::string> &opt_attr_keys() {
  static const std::vector<std::string> keys = [] {
    std::vector<std::string> out;
    for (const R::Key &k : R::kKeys)
      if (k.group == "OPTIMIZER") out.emplace_back(k.name);
    return out;
  }();
  return keys;
}

std::string opt_attr_keys_joined(const char *sep) {
  std::string out;
  for (const auto &k : opt_attr_keys()) {
    if (!out.empty()) out += sep;
    out += k;
  }
  return out;
}

namespace {
std::string up(std::string s) {
  for (char &c : s) c = static_cast<char>(std::toupper((unsigned char)c));
  return s;
}
}  // namespace

bool param_takes_another_value(const std::string &key,
                               const std::vector<std::string> &sofar,
                               const std::string &next) {
  /* Value grammar for `PARAM <key> ...`, family-agnostic on purpose: it
   * must not include an optimiser family's key registry. The annealers'
   * registry is the authority on what the tokens MEAN; this decides only
   * how many to read: per token, whether this one is part of the value. */
  if (sofar.empty()) return true;          // every PARAM takes >= 1 value
  if (key != "INIT_MODE") return false;

  // INIT_MODE UNIFORM | JITTER [AUTO <p> | <frac>]. A token shaped like a
  // number is the fraction; the registry judges it (the number grammar).
  if (up(sofar[0]) != "JITTER") return false;
  if (sofar.size() == 1) return up(next) == "AUTO" || is_number_shaped(next);
  if (sofar.size() == 2 && up(sofar[1]) == "AUTO") return true;   // the p value
  return false;
}

/* A key of the optimiser group (its name exact) is read by its handler
 * (nfptarget_handlers.cpp), which reads exactly the values the key takes:
 * the number and integer grammar of its arguments (the registry's), the
 * STEP and PARAM grammars, the words of GRAD_STRATEGY. What follows them
 * is the caller's: the parser of the target file rejects a leftover token
 * on the line. */
bool dispatch_opt_attr(const std::string &key, std::istringstream &iss,
                       OptimizerSpec &a) {
  for (const R::Key &k : R::kKeys) {
    if (k.group != "OPTIMIZER" || k.name != key) continue;
    R::KeyRead read{k, key, iss};
    read.spec = &a;
    R::call(k, read);
    return true;
  }
  return false;
}

}  // namespace solvers
}  // namespace tadah
