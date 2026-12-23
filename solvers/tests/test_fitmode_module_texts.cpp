// SPDX-License-Identifier: LGPL-2.1-or-later
// The keys and blocks of the module that every build explains
// (fit::module_texts(), which mlip/blueprint/gen_fitmode.py writes
// from the module's registry) are those that the module adds to FITMODE,
// and the forms and options of its lines and of FIT
// (fit::module_options()) those that its parser reads.
#include "catch2/catch.hpp"
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/nfptarget_registry_gen.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_texts.h>

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace {
namespace fit = tadah::mlip::fit;
using Place = std::pair<std::string, std::string>;  // name, block
}  // namespace

/* Pins: the places of the module's keys in module_texts() (each key with
 * the blocks of FITMODE it stands in) are the keys that fitmode_entries()
 * adds to the registry for the parser of a stage, but those that every
 * build has in the block (PC_ISOLATION and PC_WORKER_TIMEOUT with the
 * module's default); its blocks are the module's blocks, each with the
 * blocks it opens in. So `tadah explain` explains every key and block that
 * a stage of the module reads, in every build.
 * Before the fix: none compiles (fitmode_texts.h does not exist). */
TEST_CASE("module texts: the places of the module's keys and blocks are "
          "those of its entries of FITMODE",
          "[fitmode][explain]") {
  const fit::Registry entries = tadah::solvers::fitmode_entries();
  const fit::Registry &every_build = fit::every_build_registry();
  std::set<Place> added, explained, blocks, explained_blocks;
  for (const fit::KeyEntry &k : entries.keys)
    for (const std::string &b : k.blocks)
      if (!every_build.key(k.name, b)) added.insert({k.name, b});
  for (const fit::BlockEntry &b : entries.blocks)
    for (const std::string &p : b.parents) blocks.insert({b.name, p});
  for (const fit::ModuleText &m : fit::module_texts())
    for (const std::string &p : m.places)
      (m.block ? explained_blocks : explained).insert({m.name, p});
  CHECK_FALSE(added.empty());
  CHECK(explained == added);
  CHECK(explained_blocks == blocks);
  CHECK(explained.count({"SEED", "SOLVER"}) == 1);
  CHECK(explained.count({"SEED", "INIT"}) == 1);
  CHECK(explained.count({"MAXEVAL", "SOLVER"}) == 1);
}

/* Pins: the forms and options that every build explains for the module's
 * lines and for FIT (module_options()) are those that the parser of the
 * module reads on the lines of module_texts() and on the line OPTIM, whose
 * grammar a FIT line with bounds reads, named FIT: each form of such a line
 * with a word (PC_OBSERVABLE cohesive_energy, FIT AUTO), and each option of
 * the parser's table (kLineOptions) on such a line or on a form of one, the
 * latter named with the form's word; an option is refused where the table
 * refuses it, and one with a default value in the table has that default.
 * So `tadah explain PC_LAMMPS` and `tadah explain FIT` list each option
 * that the line takes, in every build.
 * Before the fix: none compiles (module_options() does not exist), and
 * tadah explain printed no option of a line. */
TEST_CASE("module texts: the forms and options of the module's lines and of "
          "FIT are those its parser reads",
          "[fitmode][explain]") {
  namespace R = tadah::solvers::nfptarget_registry;
  std::map<std::string, std::string> lines;  // registry's line: its name
  for (const fit::ModuleText &m : fit::module_texts())
    if (!m.block && !m.places.empty()) lines[m.name] = m.name;
  lines["OPTIM"] = "FIT";
  std::map<std::string, std::string> forms;  // form id: line and word
  std::set<Place> parsed, explained;         // name, line
  for (const R::Form &f : R::kForms) {
    const std::string line(f.line), word(f.word);
    if (lines.count(line) && !word.empty()) {
      forms[std::string(f.id_text)] = lines.at(line) + " " + word;
      parsed.insert({word, lines.at(line)});
    }
  }
  std::map<Place, const R::LineOption *> options;
  for (const R::LineOption &o : R::kLineOptions)
    for (std::string_view l : o.lines) {
      const std::string line(l);
      const std::string name = lines.count(line)   ? lines.at(line)
                               : forms.count(line) ? forms.at(line)
                                                   : "";
      if (name.empty()) continue;
      parsed.insert({std::string(o.option), name});
      options[{std::string(o.option), name}] = &o;
    }
  for (const fit::ModuleOption &o : fit::module_options()) {
    INFO(o.name);
    CHECK_FALSE(o.synopsis.empty());
    CHECK_FALSE(o.doc.empty());
    for (const std::string &l : o.lines) {
      explained.insert({o.name, l});
      const auto it = options.find({o.name, l});
      if (it == options.end()) continue;
      INFO(l);
      CHECK(o.refused == it->second->refused);
      if (it->second->has_default_literal)
        CHECK(o.default_text == std::string(it->second->default_literal));
    }
  }
  CHECK(explained == parsed);
  CHECK(explained.count({"--hotvar", "PC_LAMMPS"}) == 1);
  CHECK(explained.count({"--script", "PC_FAILPROBE"}) == 1);
  CHECK(explained.count({"R_LO", "RHOGATE"}) == 1);
  CHECK(explained.count({"cohesive_energy", "PC_OBSERVABLE"}) == 1);
  CHECK(explained.count({"--species", "PC_OBSERVABLE cohesive_energy"}) == 1);
  CHECK(explained.count({"AUTO", "FIT"}) == 1);
  CHECK(explained.count({"RATIO", "FIT AUTO"}) == 1);
  CHECK(explained.count({"ASINH", "FIT"}) == 1);
}
