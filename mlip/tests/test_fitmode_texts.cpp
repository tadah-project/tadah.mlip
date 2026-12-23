// SPDX-License-Identifier: LGPL-2.1-or-later
// The texts of FITMODE that `tadah explain` prints (fit::every_build_texts(),
// fit::module_texts(), written by mlip/blueprint/gen_fitmode.py).
#include "catch2/catch.hpp"

#include <tadah/core/blueprint_parser.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_texts.h>
#include <tadah/mlip/nfptarget_optim.h>

#include <algorithm>
#include <cctype>
#include <set>
#include <string>
#include <vector>

using tadah::mlip::fit::EveryBuildText;
using tadah::mlip::fit::ModuleOption;
using tadah::mlip::fit::ModuleText;
using tadah::mlip::fit::TextHome;

namespace {
/* The words of @p text written in capitals, digits and underscores
 * (SGRID2B, FIT), which name keys and options; DM_Embed is not one. */
std::set<std::string> capital_words(const std::string &text) {
  std::set<std::string> out;
  std::string w;
  const auto flush = [&] {
    const auto upper = [](char c) { return std::isupper((unsigned char)c) != 0; };
    const auto lower = [](char c) { return std::islower((unsigned char)c) != 0; };
    if (std::any_of(w.begin(), w.end(), upper) &&
        std::none_of(w.begin(), w.end(), lower))
      out.insert(w);
    w.clear();
  };
  for (const char c : text) {
    if (std::isalnum((unsigned char)c) || c == '_') w += c;
    else flush();
  }
  flush();
  return out;
}

/* Whether AUTO without RATIO or FRAC gives the values of @p key the bounds
 * RATIO 2, as the OPTIM reader decides for a line that names a key: the
 * descriptors declare its values > 0 (optim_key_positive_only), or every
 * fit takes its first value > 0 (optim_fit_value_rule: ESIGMA, WDBFILE and
 * the absolute part a of FSIGMA and SSIGMA). */
bool ratio_2_by_default(const std::string &key) {
  if (tadah::mlip::optim_key_positive_only(key)) return true;
  const auto rule = tadah::mlip::optim_fit_value_rule(key, 1);
  return rule && rule->strict;
}

const EveryBuildText *text_of(EveryBuildText::Of of, const std::string &name) {
  for (const EveryBuildText &t : tadah::mlip::fit::every_build_texts())
    if (t.of == of && t.name == name) return &t;
  return nullptr;
}
}  // namespace

TEST_CASE("fitmode texts: every strategy, block and key of every build has "
          "a text, where its home says",
          "[explain][fitmode]") {
  /* Pins: each strategy and block of every_build_registry() has a doc of
   * its own; each key has one, or the text of the configuration key of its
   * name (TextHome::Blueprint: VERBOSE, ESIGMA, ...), or that of the
   * top-level key of its name in the module's registry (TextHome::Module:
   * WORKERS, DUMP, ...), which module_texts() holds without places. The
   * module's entries with places name blocks of FITMODE: those of every
   * build, or a block of the module.
   * Before the fix: none compiles (fitmode_texts.h does not exist). */
  const auto &reg = tadah::mlip::fit::every_build_registry();
  for (const auto &e : reg.strategies) {
    INFO(e.name);
    const EveryBuildText *t = text_of(EveryBuildText::Of::Strategy, e.name);
    REQUIRE(t);
    CHECK(t->home == TextHome::Own);
    CHECK_FALSE(t->doc.empty());
  }
  for (const auto &e : reg.blocks) {
    INFO(e.name);
    const EveryBuildText *t = text_of(EveryBuildText::Of::Block, e.name);
    REQUIRE(t);
    CHECK(t->home == TextHome::Own);
    CHECK_FALSE(t->doc.empty());
  }
  const auto &config_keys = tadah::core::BlueprintParser::getKeysMapRef();
  const auto &module = tadah::mlip::fit::module_texts();
  for (const auto &e : reg.keys) {
    INFO(e.name);
    const EveryBuildText *t = text_of(EveryBuildText::Of::Key, e.name);
    REQUIRE(t);
    switch (t->home) {
    case TextHome::Own:
      CHECK_FALSE(t->doc.empty());
      break;
    case TextHome::Blueprint:
      CHECK(t->doc.empty());
      CHECK(config_keys.count(e.name) == 1);
      break;
    case TextHome::Module: {
      CHECK(t->doc.empty());
      std::size_t n = 0;
      for (const ModuleText &m : module)
        if (m.name == e.name && m.places.empty() && !m.doc.empty()) ++n;
      CHECK(n == 1);
      break;
    }
    }
  }
  std::vector<std::string> module_blocks;
  for (const ModuleText &m : module)
    if (m.block) module_blocks.push_back(m.name);
  CHECK(module_blocks == std::vector<std::string>{"INIT", "NOISE", "EXPLORE",
                                                  "INNER", "RESTART"});
  for (const ModuleText &m : module) {
    INFO(m.name);
    CHECK_FALSE(m.doc.empty());
    for (const std::string &place : m.places) {
      INFO(place);
      bool known = reg.block(place) != nullptr;
      for (const std::string &b : module_blocks) known = known || b == place;
      CHECK(known);
      // A key of the module is not one of every build in the same block.
      if (!m.block) CHECK(reg.key(m.name, place) == nullptr);
    }
  }
}

/* Pins: the keys that the text of the AUTO form of FIT names as RATIO 2 by
 * default (the list in parentheses after "stay positive") are those the
 * OPTIM reader gives RATIO 2 without RATIO or FRAC, of every key of the
 * configuration and every key the list names; RATIO's default points to
 * that list and names none of those keys, so the two texts cannot
 * disagree.
 * Before the fix: fails, RATIO's default named SGRID2B, SGRIDMB and
 * SEMBFUNC alone, and not RCUTENV, ESIGMA, WDBFILE, FSIGMA or SSIGMA. */
TEST_CASE("fitmode texts: the keys AUTO names as RATIO 2 by default are "
          "those the OPTIM reader gives RATIO 2, and RATIO's default points "
          "to them",
          "[explain][fitmode]") {
  const ModuleOption *autoform = nullptr;
  const ModuleOption *ratio = nullptr;
  for (const ModuleOption &o : tadah::mlip::fit::module_options()) {
    if (o.form && o.name == "AUTO") autoform = &o;
    if (!o.form && o.name == "RATIO") ratio = &o;
  }
  REQUIRE(autoform);
  REQUIRE(ratio);

  const std::string &doc = autoform->long_doc;
  const std::string open = "stay positive (";
  const std::size_t from = doc.find(open);
  REQUIRE(from != std::string::npos);
  const std::size_t to = doc.find(')', from);
  REQUIRE(to != std::string::npos);
  const std::set<std::string> named =
      capital_words(doc.substr(from + open.size(), to - from - open.size()));
  CHECK(named.count("SGRID2B") == 1);

  std::set<std::string> candidates = named;
  for (const auto *keys :
       {&tadah::core::BlueprintParser::getKeysMapRef(),
        &tadah::core::BlueprintParser::getInternalKeysMapRef()})
    for (const auto &kv : *keys) candidates.insert(kv.first);
  std::set<std::string> by_code;
  for (const std::string &k : candidates)
    if (ratio_2_by_default(k)) by_code.insert(k);
  CHECK(named == by_code);

  INFO(ratio->default_text);
  CHECK(ratio->default_text.find("which AUTO names") != std::string::npos);
  for (const std::string &k : capital_words(ratio->default_text)) {
    INFO(k);
    CHECK(by_code.count(k) == 0);
  }
}
