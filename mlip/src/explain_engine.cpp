// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/engines/explain_engine.h>
#include <tadah/mlip/retired_command.h>
#include <tadah/mlip/engines/engine_factory.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_texts.h>
#include <tadah/mlip/fit/strategy.h>
#include <tadah/mlip/model_name_text.h>
#include <tadah/core/context.h>
#include <tadah/core/blueprint_parser.h>
#include <tadah/core/deprecations.h>
#include <tadah/core/registry.h>
#include <tadah/models/descriptors/d_base.h>
#include <tadah/models/descriptors/descriptor_text.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <boost/algorithm/string.hpp> // boost::split, iequals, join

namespace tadah {
namespace mlip {
namespace engines {

namespace {

bool is_space(char ch) {
  return std::isspace(static_cast<unsigned char>(ch)) != 0;
}

std::string rstrip(const std::string &s) {
  std::size_t end = s.size();
  while (end > 0 && is_space(s[end - 1])) --end;
  return s.substr(0, end);
}

std::string trim(const std::string &s) {
  const std::string r = rstrip(s);
  std::size_t b = 0;
  while (b < r.size() && is_space(r[b])) ++b;
  return r.substr(b);
}

bool ends_with(const std::string &s, const std::string &tail) {
  return s.size() >= tail.size() &&
         s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

// The leading whitespace of a line.
std::string margin_of(const std::string &line) {
  std::size_t n = 0;
  while (n < line.size() && (line[n] == ' ' || line[n] == '\t')) ++n;
  return line.substr(0, n);
}

// The lines of `text` without the whitespace prefix all its non-blank
// lines share, blank lines empty (Python's textwrap.dedent, then rstrip).
std::vector<std::string> dedented_lines(const std::string &text) {
  std::vector<std::string> lines;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) lines.push_back(rstrip(line));
  bool first = true;
  std::string common;
  for (const auto &l : lines) {
    if (l.empty()) continue;
    const std::string m = margin_of(l);
    if (first) {
      common = m;
      first = false;
    } else {
      std::size_t k = 0;
      while (k < common.size() && k < m.size() && common[k] == m[k]) ++k;
      common.resize(k);
    }
  }
  for (auto &l : lines)
    if (!l.empty()) l.erase(0, common.size());
  return lines;
}

// Whether @p ch may be part of the name of an RST role (':ref:',
// ':hpo:key:').
bool role_name_char(char ch) {
  return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_' ||
         ch == '-' || ch == '+' || ch == '.';
}

// @p line with each inline role ':name:`content`' replaced by the text
// the documentation shows: the title of 'Title <target>', else the
// content without a leading '!' or '~' (the no-link and short forms). A
// role starts a word: a ':' at the start of the line or after a character
// that cannot end a name.
std::string render_roles(const std::string &line) {
  std::string out;
  std::size_t i = 0;
  while (i < line.size()) {
    if (line[i] == ':' && (i == 0 || !role_name_char(line[i - 1]))) {
      // ':' name (':' name)* ':' '`' content '`'
      std::size_t j = i + 1;
      bool named = false;
      while (j < line.size() && role_name_char(line[j])) {
        while (j < line.size() && role_name_char(line[j])) ++j;
        if (j < line.size() && line[j] == ':') {
          named = true;
          ++j;
          if (j < line.size() && line[j] == '`') break;
        } else {
          named = false;
          break;
        }
      }
      if (named && j < line.size() && line[j] == '`') {
        const std::size_t close = line.find('`', j + 1);
        if (close != std::string::npos && close > j + 1) {
          std::string content = line.substr(j + 1, close - j - 1);
          const std::size_t lt = content.rfind('<');
          if (!content.empty() && content.back() == '>' &&
              lt != std::string::npos && lt > 0)
            content = rstrip(content.substr(0, lt));
          else if (content[0] == '!' || content[0] == '~')
            content.erase(0, 1);
          out += content;
          i = close + 1;
          continue;
        }
      }
    }
    out += line[i];
    ++i;
  }
  return out;
}

// The key named `name` (lower case, the last part of its blueprint name)
// among a command's options and its groups' options; nullptr if none.
const core::BlueprintKey *find_option(const core::BlueprintTask &task,
                                      const std::string &name) {
  const auto named = [&](const core::BlueprintKey &key) {
    std::vector<std::string> parts;
    boost::split(parts, key.keyName, boost::is_any_of("."));
    return parts.back() == name;
  };
  for (const auto &key : task.blueprintKeys)
    if (named(key)) return &key;
  for (const auto &group : task.groups)
    for (const auto &key : group.blueprintKeys)
      if (named(key)) return &key;
  return nullptr;
}

// The configuration key named `name` (ALLOWED_KEYS, any letter case);
// nullptr if none.
const core::BlueprintKey *find_config_key(const std::string &name) {
  const auto &keys = core::BlueprintParser::getKeysMapRef();
  const auto it = keys.find(boost::to_upper_copy(name));
  return it == keys.end() ? nullptr : &it->second;
}

void print_key(const core::BlueprintKey &key) {
  std::cout << explain_key_text(key);
  std::cout.flush();
}

void print_text(const std::string &text) {
  for (const auto &line : explain_text_lines(text)) std::cout << line << "\n";
  std::cout.flush();
}

// The application's source of further texts, and what its names are
// (set_explain_hook).
struct RegisteredHook {
  ExplainHook hook;
  std::string what;
};
RegisteredHook &explain_hook() {
  static RegisteredHook hook;
  return hook;
}


// ---- the names of FITMODE -------------------------------------------------

// The words that follow the name of what only the optional module reads,
// in the line that names the build that has it (set_explain_not_built);
// empty in a program built with the module.
std::string &not_built_words() {
  static std::string words;
  return words;
}

// "A", "A or B", "A, B or C".
std::string or_list(const std::vector<std::string> &items) {
  std::string out;
  for (std::size_t i = 0; i < items.size(); ++i)
    out += (i == 0 ? "" : i + 1 == items.size() ? " or " : ", ") + items[i];
  return out;
}

std::string article_for(const std::string &word) {
  return !word.empty() && std::string("AEIOU").find(static_cast<char>(
                              std::toupper(static_cast<unsigned char>(
                                  word[0])))) != std::string::npos
             ? "an"
             : "a";
}

// A block of FITMODE as a file writes it, @p name in any letter case:
// STAGE<n> for a numbered one; @p name itself when it names none.
std::string block_word(const std::string &name) {
  if (const fit::BlockEntry *b = fit::every_build_registry().block(name))
    return b->numbered ? b->name + "<n>" : b->name;
  for (const fit::ModuleText &m : fit::module_texts())
    if (m.block && boost::iequals(m.name, name)) return m.name;
  return name;
}

// Where a line stands or a block opens: "directly in FITMODE", "at the top
// level of a configuration", "in a SOLVER, EXPLORE or INNER block", or
// several of these.
std::string where_words(const std::vector<std::string> &blocks) {
  std::vector<std::string> parts, inside;
  for (const std::string &b : blocks) {
    if (b == "ROOT")
      parts.push_back("at the top level of a configuration");
    else if (b == "FITMODE")
      parts.push_back("directly in FITMODE");
    else
      inside.push_back(block_word(b));
  }
  if (!inside.empty())
    parts.push_back("in " + article_for(inside.front()) + " " +
                    or_list(inside) + " block");
  return or_list(parts);
}

std::string kind_words(fit::SettingKind kind) {
  switch (kind) {
  case fit::SettingKind::Run:
    return "a run setting";
  case fit::SettingKind::Data:
    return "a data setting";
  case fit::SettingKind::Objective:
    return "an objective setting";
  case fit::SettingKind::Solver:
    return "a solver setting";
  case fit::SettingKind::None:
    break;
  }
  return "a line";
}

// One value of a line as its synopsis writes it; empty for the rest of a
// line that its key reads by a grammar of its own (FIT, FIX).
std::string value_words(const fit::ValueForm &v) {
  const fit::Registry &reg = fit::every_build_registry();
  std::vector<std::string> names;
  std::string w;
  switch (v.type) {
  case fit::ValueType::Integer:
  case fit::ValueType::Unsigned:
  case fit::ValueType::Digits:
    w = "<integer>";
    break;
  case fit::ValueType::Number:
  case fit::ValueType::Decimal:
    w = "<number>";
    break;
  case fit::ValueType::Word:
    w = boost::algorithm::join(v.words, " | ");
    break;
  case fit::ValueType::Bool:
    w = "true | false";
    break;
  case fit::ValueType::String:
    w = "<file>";
    break;
  case fit::ValueType::Name:
    w = "<name>";
    break;
  case fit::ValueType::Strategy:
    for (const fit::StrategyEntry &e : reg.strategies) names.push_back(e.name);
    w = boost::algorithm::join(names, " | ");
    break;
  case fit::ValueType::Form:
    for (const fit::FormEntry &e : reg.forms) names.push_back(e.name);
    w = boost::algorithm::join(names, " | ");
    break;
  case fit::ValueType::Tokens:
    return "";
  }
  if (v.repeat) w += " ...";
  return v.optional ? "[" + w + "]" : w;
}

// The synopsis of a key of every build from the forms of its values:
// "FSIGMA <number> [<number>]"; empty for FIT and FIX.
std::string synopsis_of(const fit::KeyEntry &e) {
  std::string out = e.name;
  for (const fit::ValueForm &v : e.values) {
    const std::string w = value_words(v);
    if (w.empty()) return "";
    out += " " + w;
  }
  return out;
}

// The default of a key of every build as the completed block writes it,
// the strategy in lower case as <strategy>; empty for none.
std::string default_words(const fit::KeyEntry &e) {
  if (e.default_values.empty()) return "";
  std::string out = boost::algorithm::join(e.default_values, " ");
  boost::replace_all(out, "{strategy}", "<strategy>");
  if (!e.default_per.empty()) out += " for each " + e.default_per + " entry";
  return out;
}

// @p text in lines of at most 79 characters, broken at blanks; each line
// of it, an empty one included, a paragraph of its own.
std::string wrapped(const std::string &text) {
  std::string out;
  std::istringstream lines(text);
  for (std::string line; std::getline(lines, line);) {
    std::istringstream words(line);
    std::string row;
    for (std::string w; words >> w;) {
      if (!row.empty() && row.size() + 1 + w.size() > 79) {
        out += row + "\n";
        row.clear();
      }
      row += (row.empty() ? "" : " ") + w;
    }
    out += row + "\n";
  }
  return out;
}

const fit::EveryBuildText *every_build_text(fit::EveryBuildText::Of of,
                                            const std::string &name) {
  for (const fit::EveryBuildText &t : fit::every_build_texts())
    if (t.of == of && t.name == name) return &t;
  return nullptr;
}

// The text of the module's top-level key @p name, which a key of every
// build takes (TextHome::Module); null for none.
const fit::ModuleText *module_top_level(const std::string &name) {
  for (const fit::ModuleText &t : fit::module_texts())
    if (t.places.empty() && t.name == name) return &t;
  return nullptr;
}

std::string module_body(const std::string &doc, const std::string &long_doc) {
  std::string out = wrapped(doc);
  if (!long_doc.empty()) out += "\n" + wrapped(long_doc);
  return out;
}

std::string module_body(const fit::ModuleText &t) {
  return module_body(t.doc, t.long_doc);
}

// What `tadah explain` prints for one strategy, block or key of FITMODE, or
// for an option or a form of a line.
struct Section {
  std::string head;      // what it is and where it stands
  std::string synopsis;  // the form of its line; empty: none
  std::string body;      // its text, lines that end in '\n'
  std::string after;     // lines after the text (the algorithms of ALGO)
  std::string default_text;
  std::vector<Section> parts;  // the forms and options of a line
  std::string not_built;  // the line that names the build that has it
  bool key = false;
};

std::string rendered(const Section &s) {
  std::string out = s.head + "\n";
  if (!s.synopsis.empty()) out += "  " + s.synopsis + "\n";
  out += s.body;
  if (!s.after.empty()) out += "\n" + s.after;
  if (!s.default_text.empty()) out += "\n" + wrapped("DEFAULT: " + s.default_text);
  for (const Section &part : s.parts) out += "\n" + rendered(part);
  if (!s.not_built.empty()) out += "\n" + wrapped(s.not_built + ".");
  return out;
}

// The closed-form algorithms of every build, a row each with the forms of
// the objective that it minimises.
std::string algorithm_rows() {
  const fit::Registry &reg = fit::every_build_registry();
  std::size_t width = 0;
  for (const fit::AlgorithmEntry &a : reg.algorithms)
    width = std::max(width, a.lib.size() + 1 + a.name.size());
  std::string out = "The closed-form algorithms, in every build, with the "
                    "forms of the objective\nthat each minimises:\n";
  for (const fit::AlgorithmEntry &a : reg.algorithms) {
    std::string id = a.lib + ":" + a.name;
    id.resize(width + 2, ' ');
    out += "  " + id + boost::algorithm::join(a.forms, ", ") + "\n";
  }
  return out;
}

std::string module_not_built(const std::string &name) {
  return not_built_words().empty() ? "" : name + not_built_words();
}

// The line that an entry of ModuleOption::lines names: its first word
// (PC_OBSERVABLE of "PC_OBSERVABLE cohesive_energy", an option of a form).
std::string line_word(const std::string &line) {
  return line.substr(0, line.find(' '));
}

// The line @p line, in any letter case, as @p o names it (PC_LAMMPS, FIT),
// when that line takes the option or form @p o, directly or with a form of
// it; empty otherwise.
std::string line_taking(const fit::ModuleOption &o, const std::string &line) {
  for (const std::string &l : o.lines)
    if (boost::iequals(line_word(l), line)) return line_word(l);
  return "";
}

// The section of the option or form @p o of a line of the module or of
// FIT: "--script: an option of a PC_LAMMPS or PC_FAILPROBE line."
Section option_section(const fit::ModuleOption &o) {
  Section s;
  s.head = o.name + ": " +
           (o.form ? "a form" : o.refused ? "a refused option" : "an option") +
           " of " + article_for(o.lines.front()) + " " + or_list(o.lines) +
           " line.";
  s.synopsis = o.synopsis;
  s.body = module_body(o.doc, o.long_doc);
  s.default_text = o.default_text;
  return s;
}

// The section of the key @p e of every build. @p above is the
// configuration key whose text was printed before it, or null: the text of
// a key whose text is that of the configuration key is not printed twice,
// and its DEFAULT line only where FITMODE gives another default.
Section key_section(const fit::KeyEntry &e, const core::BlueprintKey *above) {
  Section s;
  s.key = true;
  s.head = e.name + ": " + kind_words(e.kind) + " " + where_words(e.blocks) +
           ".";
  s.synopsis = synopsis_of(e);
  std::string deflt = default_words(e);
  const fit::EveryBuildText *t =
      every_build_text(fit::EveryBuildText::Of::Key, e.name);
  if (t && t->home == fit::TextHome::Own) {
    s.body = wrapped(t->doc);
    s.default_text = deflt;
  } else if (t && t->home == fit::TextHome::Module) {
    if (const fit::ModuleText *m = module_top_level(e.name)) {
      if (!m->synopsis.empty()) s.synopsis = m->synopsis;
      s.body = module_body(*m);
      if (deflt.empty()) deflt = m->default_text;
    }
    s.default_text = deflt;
  } else if (t && t->home == fit::TextHome::Blueprint) {
    if (const core::BlueprintKey *bp = find_config_key(e.name)) {
      if (bp == above) {
        if (deflt != boost::algorithm::join(bp->default_value, " "))
          s.default_text = deflt;
      } else {
        core::BlueprintKey copy = *bp;
        copy.default_value.clear();
        if (!deflt.empty()) copy.default_value.push_back(deflt);
        s.body = explain_key_text(copy);
      }
    }
  }
  if (e.name == "ALGO") s.after = algorithm_rows();
  // the forms and options of the line (FIT AUTO, RATIO)
  for (const fit::ModuleOption &o : fit::module_options())
    if (!line_taking(o, e.name).empty()) s.parts.push_back(option_section(o));
  if (e.module == fit::Module::Solvers) s.not_built = module_not_built(e.name);
  return s;
}

Section module_key_section(const fit::ModuleText &m) {
  Section s;
  s.key = true;
  s.head = m.name + ": " +
           (m.places.front() == "OBJECTIVE" ? kind_words(fit::SettingKind::Objective)
                                            : kind_words(fit::SettingKind::Solver)) +
           " " + where_words(m.places) + ".";
  s.synopsis = m.synopsis;
  s.body = module_body(m);
  s.default_text = m.default_text;
  // the forms and options of the line, as its reference entry lists them
  for (const fit::ModuleOption &o : fit::module_options())
    if (!line_taking(o, m.name).empty()) s.parts.push_back(option_section(o));
  s.not_built = module_not_built(m.name);
  return s;
}

// The sections of the options and forms of the name @p name of the line
// @p line, both in any letter case (PC_LAMMPS.--hotvar, FIT.RATIO); none
// when the line has none of the name. One of a line of the module ends
// with the line that names the build that has it; FIT, a key of every
// build, names none.
std::vector<Section> line_option_sections(const std::string &line,
                                          const std::string &name) {
  std::vector<Section> out;
  for (const fit::ModuleOption &o : fit::module_options()) {
    const std::string taking = line_taking(o, line);
    if (taking.empty() || !boost::iequals(o.name, name)) continue;
    Section s = option_section(o);
    const auto &keys = fit::every_build_registry().keys;
    if (std::none_of(keys.begin(), keys.end(), [&](const fit::KeyEntry &e) {
          return e.name == taking;
        }))
      s.not_built = module_not_built(taking + " " + o.name);
    out.push_back(s);
  }
  return out;
}

// The name of the key of FITMODE @p name, in any letter case, as the
// program spells it, of every build or of the module; empty for none.
std::string fitmode_key_name(const std::string &name) {
  for (const fit::KeyEntry &e : fit::every_build_registry().keys)
    if (boost::iequals(e.name, name)) return e.name;
  for (const fit::ModuleText &m : fit::module_texts())
    if (!m.block && !m.places.empty() && boost::iequals(m.name, name))
      return m.name;
  return "";
}

std::string block_head(const std::string &word,
                       const std::vector<std::string> &parents) {
  return word + " ... END" + word + ": a block " + where_words(parents) + ".";
}

// The sections of the name @p name in FITMODE: the strategy, the block and
// the keys of that name, in every build and in the module, those of every
// build first. With @p block a key alone, the one of that block (STAGE for
// a stage of any number). @p above as for key_section().
std::vector<Section> fitmode_sections(const std::string &name,
                                      const std::string &block,
                                      const core::BlueprintKey *above) {
  const fit::Registry &reg = fit::every_build_registry();
  std::vector<Section> out;
  const auto same = [](const std::string &a, const std::string &b) {
    return boost::iequals(a, b);
  };
  if (block.empty()) {
    if (const fit::StrategyEntry *st = reg.strategy(name)) {
      Section s;
      const std::string n = std::to_string(st->stages);
      s.head = "STRATEGY " + st->name + ": a strategy of " +
               (st->stages == 1   ? std::string("one stage, STAGE1")
                : st->stages == 2 ? std::string("two stages, STAGE1 and STAGE2")
                                  : n + " stages, STAGE1 to STAGE" + n) +
               ".";
      if (const fit::EveryBuildText *t =
              every_build_text(fit::EveryBuildText::Of::Strategy, st->name))
        s.body = wrapped(t->doc);
      s.not_built = fit::StrategyRegistry::notBuiltMessage(st->name);
      out.push_back(s);
    }
    if (const fit::BlockEntry *b = reg.block(name)) {
      Section s;
      s.head = block_head(b->numbered ? b->name + "<n>" : b->name, b->parents);
      if (const fit::EveryBuildText *t =
              every_build_text(fit::EveryBuildText::Of::Block, b->name))
        s.body = wrapped(t->doc);
      out.push_back(s);
    }
    for (const fit::ModuleText &m : fit::module_texts())
      if (m.block && same(m.name, name)) {
        Section s;
        s.head = block_head(m.name, m.places);
        s.body = module_body(m);
        s.not_built = module_not_built(m.name);
        out.push_back(s);
      }
  }
  // The blocks a key stands in name a stage by STAGE.
  const fit::BlockEntry *in = block.empty() ? nullptr : reg.block(block);
  const std::string place = in ? in->name : block;
  const auto stands_in = [&](const std::vector<std::string> &blocks) {
    return block.empty() ||
           std::any_of(blocks.begin(), blocks.end(),
                       [&](const std::string &b) { return same(b, place); });
  };
  for (const fit::KeyEntry &e : reg.keys)
    if (same(e.name, name) && stands_in(e.blocks))
      out.push_back(key_section(e, above));
  for (const fit::ModuleText &m : fit::module_texts())
    if (!m.block && !m.places.empty() && same(m.name, name) &&
        stands_in(m.places))
      out.push_back(module_key_section(m));
  return out;
}

// The command, configuration key, key of FITMODE, descriptor, DESCRIPTOR,
// model, function of a model or cutoff function closest to the single name
// @p name that none of them is, as the program spells it ("train",
// "LAMBDA", "D2_ZBL", "Cut_Poly"), when it is a slip of two letters
// at most in any letter case; empty otherwise. Of names equally close, a
// command first, then the other names in alphabetical order.
std::string closest_name(const std::string &name) {
  std::vector<std::string> commands, keys;
  for (const auto &t : core::BlueprintParser::getTasksMapRef())
    if (t.first.find('.') == std::string::npos)
      commands.push_back(boost::to_lower_copy(t.first));
  for (const auto &k : core::BlueprintParser::getKeysMapRef())
    keys.push_back(k.first);
  for (const fit::KeyEntry &e : fit::every_build_registry().keys)
    keys.push_back(e.name);
  for (const fit::ModuleText &m : fit::module_texts())
    if (!m.block && !m.places.empty()) keys.push_back(m.name);
  for (const std::string &d : core::Registry<models::D_Base>::names())
    keys.push_back(d);
  keys.push_back("DESCRIPTOR");
  for (const std::string &n : model_name_help_names()) keys.push_back(n);
  std::sort(commands.begin(), commands.end());
  std::sort(keys.begin(), keys.end());
  commands.insert(commands.end(), keys.begin(), keys.end());
  return core::BlueprintParser::findClosestName(name, commands, 2);
}

// Whether @p name names a block of FITMODE, of every build or of the
// module (STAGE2: a stage).
bool fitmode_block(const std::string &name) {
  if (fit::every_build_registry().block(name)) return true;
  for (const fit::ModuleText &m : fit::module_texts())
    if (m.block && boost::iequals(m.name, name)) return true;
  return false;
}

}  // namespace

void set_explain_not_built(std::string words) {
  not_built_words() = std::move(words);
}

void set_explain_hook(ExplainHook hook, std::string what) {
  explain_hook() = RegisteredHook{std::move(hook), std::move(what)};
}

std::vector<std::string> explain_text_lines(const std::string &text) {
  std::vector<std::string> lines = dedented_lines(text);
  while (!lines.empty() && lines.front().empty()) lines.erase(lines.begin());
  while (!lines.empty() && lines.back().empty()) lines.pop_back();
  std::vector<std::string> out;
  bool in_literal = false;
  std::size_t literal_indent = 0;  // of the paragraph that opened one
  bool skip_blank = false;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    std::string ln = lines[i];
    if (skip_blank && ln.empty()) {
      skip_blank = false;
      continue;
    }
    skip_blank = false;
    const std::size_t indent = margin_of(ln).size();
    if (in_literal) {
      if (ln.empty() || indent > literal_indent) {
        out.push_back(ln);
        continue;
      }
      in_literal = false;
    }
    const bool closes_paragraph = i + 1 == lines.size() || lines[i + 1].empty();
    if (closes_paragraph && ends_with(ln, "::")) {
      in_literal = true;
      literal_indent = indent;
      if (trim(ln) == "::") {
        skip_blank = true;
        continue;
      }
      ln = ends_with(ln, " ::") ? rstrip(ln.substr(0, ln.size() - 3))
                                : ln.substr(0, ln.size() - 1);
    }
    out.push_back(render_roles(ln));
  }
  return out;
}

/* "<head>: <reason>" ("DEPRECATED", "DEPRECATED VALUE ATOM"), then
 * "REPLACED BY: <replacement>" when set, each on a line of its own. The
 * release that drops the item is the message's and tadah info
 * deprecated's alone. */
std::string status_lines(const std::string &head,
                         const core::Deprecation &status) {
  std::string out = head + ": " + status.reason + "\n";
  if (!status.replacement.empty())
    out += "REPLACED BY: " + status.replacement + "\n";
  return out;
}

/* The status of the key or option @p key (core::deprecations()): a key of
 * the configuration by its name ("SIGMA"), an option by its command and
 * its name ("TRAIN.config"), or by the key of its name. Null when it is
 * not deprecated. */
const core::Deprecation *key_status(const core::BlueprintKey &key) {
  const core::Deprecations &marked = core::deprecations();
  const std::size_t dot = key.keyName.find_last_of('.');
  const std::string name = boost::to_upper_copy(
      dot == std::string::npos ? key.keyName : key.keyName.substr(dot + 1));
  if (dot != std::string::npos)
    if (const core::DeprecatedItem *o =
            marked.option(key.keyName.substr(0, dot), name))
      return &o->status;
  return marked.key(name);
}

std::string explain_key_text(const core::BlueprintKey &key) {
  std::string out;
  // What the key does, then what its long description adds (when to change
  // it), then its default: the text of its entry on the keys page.
  for (const auto &line : explain_text_lines(key.description))
    out += line + "\n";
  if (!key.longDescription.empty()) {
    out += "\n";
    for (const auto &line : explain_text_lines(key.longDescription))
      out += line + "\n";
  }
  if (!key.default_value.empty())
    out += "\nDEFAULT: " + boost::algorithm::join(key.default_value, " ") +
           "\n";
  // A retired key: why, what replaces it and how a value of it converts
  // (a fit refuses it, with the same conversion).
  if (key.isRetired()) {
    out += "\nRETIRED: " + key.retired.reason + "\n";
    out += "REPLACED BY: " + key.retired.replacement + "\n";
    out += "CONVERSION: " + key.retired.conversion + "\n";
  }
  // A deprecated key or option: why and what replaces it; then each
  // deprecated value of the key.
  if (const core::Deprecation *status = key_status(key))
    out += "\n" + status_lines("DEPRECATED", *status);
  if (key.keyName.find('.') == std::string::npos)
    for (const core::DeprecatedItem &item : core::deprecations().items())
      if (item.kind == core::DeprecatedKind::Value &&
          item.owner == boost::to_upper_copy(key.keyName))
        out += "\n" + status_lines("DEPRECATED VALUE " + item.name,
                                    item.status);
  if (!key.examples.empty()) {
    out += "\nEXAMPLES: \n";
    for (const auto &example : key.examples) {
      std::istringstream in(example);
      for (std::string line; std::getline(in, line);) {
        line = trim(line);
        if (!line.empty()) out += "  " + line + "\n";
      }
    }
  }
  return out;
}

std::string explain_command_text(const core::BlueprintTask &task) {
  std::string out;
  for (const core::CommandField &field : core::COMMAND_FIELDS) {
    const std::string text = task.helpText(field.name);
    if (trim(text).empty()) continue;
    if (!out.empty()) out += "\n";
    out += std::string(field.title) + ":\n";
    const bool examples = std::string(field.name) == "examples";
    if (examples) {
      std::istringstream in(text);
      for (std::string line; std::getline(in, line);) {
        line = trim(line);
        if (!line.empty()) out += "  " + line + "\n";
      }
    } else {
      for (const auto &line : explain_text_lines(text)) out += line + "\n";
    }
  }
  return out;
}

int ExplainEngine::run(mlip::Task &task) {
  const auto &taskContext = task.getContext();
  const std::string option = taskContext.get<std::string>("OPTION", 0);
  std::vector<std::string> tokens;
  boost::split(tokens, option, boost::is_any_of("."));
  if (tokens.size() > 3)
    throw std::runtime_error("tadah explain: '" + option +
                             "' is not <command>, <command>.<option> or "
                             "<command>.<subcommand>.<option>");
  const auto &taskMap = core::BlueprintParser::getTasksMapRef();
  // The command or subcommand the first n tokens name, in any letter case
  // (as an option's name), or taskMap.end(): the tasks map writes a command
  // in upper case and a subcommand in lower case ("DATA.merge"), and a
  // subcommand matched in one case only let a configuration key of its name
  // (MERGE) answer for data.MERGE.
  const auto command = [&](std::size_t n) {
    std::string name = tokens[0];
    for (std::size_t i = 1; i < n; ++i) name += "." + tokens[i];
    return std::find_if(taskMap.begin(), taskMap.end(), [&](const auto &t) {
      return boost::iequals(t.first, name);
    });
  };
  // A retired command (tadah hpo): its refusal.
  if (tokens.size() == 1)
    if (const core::BlueprintTask *retired = retired_command(tokens[0])) {
      std::cout << retired_command_refusal(*retired, {}).message << "\n";
      std::cout.flush();
      return EXIT_SUCCESS;
    }
  // The command or subcommand all the tokens name, if one.
  bool printed = false;
  const auto named = command(tokens.size());
  if (named != taskMap.end()) {
    std::cout << explain_command_text(named->second);
    // A command this program was built without says so after its text.
    const std::string not_built = EngineFactory::notBuiltMessage(named->first);
    if (!not_built.empty()) std::cout << "\n" << not_built << ".\n";
    std::cout.flush();
    printed = true;
  }
  if (tokens.size() == 1) {
    // a configuration key, which no command need have as an option
    const core::BlueprintKey *config_key = nullptr;
    if (!printed) {
      if ((config_key = find_config_key(tokens[0]))) {
        print_key(*config_key);
        printed = true;
      }
    }
    // the strategy, the block and the keys of FITMODE of the name, each
    // after a blank line
    bool fitmode_key = false;
    for (const Section &s : fitmode_sections(tokens[0], "", config_key)) {
      if (printed) std::cout << "\n";
      std::cout << rendered(s);
      printed = true;
      fitmode_key = fitmode_key || s.key;
    }
    std::cout.flush();
    // a descriptor (D2_ZBL), or DESCRIPTOR, the block of DM_Embed: names
    // that no command, configuration key or name of FITMODE has
    // A deprecated name: its status after its text.
    const auto name_status = [&] {
      if (const core::Deprecation *status =
              core::deprecations().name(tokens[0]))
        std::cout << "\n" << status_lines("DEPRECATED", *status);
    };
    if (!printed) {
      const std::string descriptor = models::descriptor_help(tokens[0]);
      if (!descriptor.empty()) {
        std::cout << descriptor;
        name_status();
        std::cout.flush();
        printed = true;
      }
    }
    // a model of MODEL, a basis function or kernel of a model, or a cutoff
    // function (M_KRR, Kern_RBF, Cut_Poly)
    if (!printed) {
      const std::string text = model_name_help(tokens[0]);
      if (!text.empty()) {
        std::cout << text;
        name_status();
        std::cout.flush();
        printed = true;
      }
    }
    // a name the application explains (an optimiser of tadah hpo), after
    // a command's or key's text of the same name: a name with two meanings
    // prints both (RANDOM, the data key and TADAH:RANDOM); the text of a
    // key of FITMODE (ALGO) goes on, after a blank line
    const RegisteredHook &registered = explain_hook();
    if (registered.hook) {
      std::ostringstream text;
      if (registered.hook(tokens[0], text)) {
        if (fitmode_key)
          std::cout << "\n";
        else if (printed)
          std::cout << "\n" << tokens[0] << " also names " << registered.what
                    << ":\n";
        std::cout << text.str();
        std::cout.flush();
        return EXIT_SUCCESS;
      }
    }
    if (printed) return EXIT_SUCCESS;
    const std::string near = closest_name(tokens[0]);
    throw std::runtime_error(
        "tadah explain: no command or configuration key '" + tokens[0] + "'" +
        (near.empty() ? std::string() : " (closest: " + near + ")"));
  }
  // BLOCK.KEY: the key of that block of FITMODE, after a command's own
  // subcommand or option (data.merge, the command; DATA.ID, the key)
  const auto fitmode_key = [&]() {
    if (tokens.size() != 2 || !fitmode_block(tokens[0])) return false;
    const std::vector<Section> sections =
        fitmode_sections(tokens[1], tokens[0], nullptr);
    for (std::size_t i = 0; i < sections.size(); ++i)
      std::cout << (i ? "\n" : "") << rendered(sections[i]);
    std::cout.flush();
    return !sections.empty();
  };
  // LINE.OPTION: the option or form of that name of a line of the module
  // or of FIT (PC_LAMMPS.--hotvar, FIT.RATIO)
  const auto line_option = [&]() {
    if (tokens.size() != 2) return false;
    const std::vector<Section> sections =
        line_option_sections(tokens[0], tokens[1]);
    for (std::size_t i = 0; i < sections.size(); ++i)
      std::cout << (i ? "\n" : "") << rendered(sections[i]);
    std::cout.flush();
    return !sections.empty();
  };
  // An option of the command the tokens before the last name.
  const auto owner = command(tokens.size() - 1);
  if (owner == taskMap.end()) {
    if (printed) return EXIT_SUCCESS;
    if (fitmode_key()) return EXIT_SUCCESS;
    if (tokens.size() == 2 && fitmode_block(tokens[0]))
      throw std::runtime_error("tadah explain: the " + block_word(tokens[0]) +
                               " block of FITMODE has no key '" + tokens[1] +
                               "'");
    if (line_option()) return EXIT_SUCCESS;
    // KEY.NAME of a key of FITMODE, which is no command and no block: a
    // line with options has none of the name
    const std::string key = fitmode_key_name(tokens[0]);
    if (!key.empty() && command(1) == taskMap.end()) {
      const auto &options = fit::module_options();
      if (tokens.size() == 2 &&
          std::any_of(options.begin(), options.end(),
                      [&](const fit::ModuleOption &o) {
                        return !line_taking(o, key).empty();
                      }))
        throw std::runtime_error("tadah explain: " + key +
                                 ", a key of FITMODE, has no option '" +
                                 tokens[1] + "'; tadah explain " + key +
                                 " lists its options");
      throw std::runtime_error("tadah explain: " + key +
                               " is a key of FITMODE, not a block; tadah "
                               "explain " +
                               key + " explains it");
    }
    if (command(1) == taskMap.end())
      throw std::runtime_error("tadah explain: no command '" + tokens[0] +
                               "'");
    throw std::runtime_error("tadah explain: " + tokens[0] +
                             " has no subcommand '" + tokens[1] + "'");
  }
  if (const core::BlueprintKey *key =
          find_option(owner->second, boost::to_lower_copy(tokens.back()))) {
    print_key(*key);
    return EXIT_SUCCESS;
  }
  if (printed) return EXIT_SUCCESS;
  if (fitmode_key()) return EXIT_SUCCESS;
  // a configuration key that is no option of the command
  if (const core::BlueprintKey *key = find_config_key(tokens.back())) {
    print_key(*key);
    return EXIT_SUCCESS;
  }
  std::string where = tokens[0];
  for (std::size_t i = 1; i + 1 < tokens.size(); ++i) where += " " + tokens[i];
  // <command>.<name> could have named a subcommand of a command that has one
  const std::string sub_prefix = owner->first + ".";
  const bool has_subcommands =
      tokens.size() == 2 &&
      std::any_of(taskMap.begin(), taskMap.end(), [&](const auto &t) {
        return t.first.compare(0, sub_prefix.size(), sub_prefix) == 0;
      });
  throw std::runtime_error("tadah explain: " + where + " has no " +
                           (has_subcommands ? "subcommand or option"
                                            : "option") +
                           " '" + tokens.back() +
                           "', and it is no configuration key");
}

void ExplainEngine::validate(const tadah::mlip::Task &task) {
  const auto &context = task.getContext();
  // OPTION holds one value (the blueprint's value_N: a second replaces it).
  if (!context.contains("OPTION"))
    throw std::runtime_error("tadah explain needs an OPTION");
}

} // namespace engines
} // namespace mlip
} // namespace tadah
