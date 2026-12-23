// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fit/fitmode_run.h>

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/number_format.h>
#include <tadah/core/retired_keys.h>
#include <tadah/core/utils.h>
#include <tadah/mlip/fit/resolve.h>
#include <tadah/mlip/fit/run_output.h>
#include <tadah/mlip/load_transforms.h>
#include <tadah/mlip/retired_options.h>
#include <tadah/mlip/training_datasets.h>
#include <tadah/mlip/weight_provisioning.h>
#include <tadah/models/lambda_criterion.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

namespace {

using core::ConfigNode;
using core::LineOrigin;
using core::LogicalLine;

std::string upper(const std::string &s) { return core::to_upper(s); }

std::string join(const std::vector<std::string> &items,
                 const std::string &separator) {
  std::string out;
  for (std::size_t k = 0; k < items.size(); ++k)
    out += (k == 0 ? "" : separator) + items[k];
  return out;
}

/* "a", "a and b", "a, b and c"; @p last joins the last two. */
std::string listing(const std::vector<std::string> &items,
                    const std::string &last = " and ") {
  std::string out;
  for (std::size_t k = 0; k < items.size(); ++k)
    out += (k == 0 ? "" : k + 1 == items.size() ? last : ", ") + items[k];
  return out;
}

/* The article of @p word: "an" before a vowel, else "a". */
std::string article(const std::string &word) {
  return !word.empty() && std::string("AEIOUaeiou").find(word[0]) !=
                              std::string::npos
             ? "an"
             : "a";
}

std::string number_text(double v) {
  std::ostringstream os;
  os << v;
  return os.str();
}

/* The numbers @p numbers, ascending, as the list of a FIX line: "2",
 * "2,4-5". */
std::string index_list(std::vector<std::size_t> numbers) {
  std::sort(numbers.begin(), numbers.end());
  std::string out;
  for (std::size_t k = 0; k < numbers.size();) {
    std::size_t last = k;
    while (last + 1 < numbers.size() && numbers[last + 1] == numbers[last] + 1)
      ++last;
    out += (out.empty() ? "" : ",") + std::to_string(numbers[k]) +
           (last > k ? "-" + std::to_string(numbers[last]) : "");
    k = last + 1;
  }
  return out;
}

bool same_origin(const LineOrigin &a, const LineOrigin &b) {
  return a.file == b.file && a.first == b.first && a.last == b.last &&
         a.text() == b.text();
}

/* The edit distance of @p a and @p b, in any letter case. */
std::size_t distance(const std::string &a, const std::string &b) {
  const std::string x = upper(a), y = upper(b);
  std::vector<std::size_t> row(y.size() + 1);
  for (std::size_t j = 0; j <= y.size(); ++j)
    row[j] = j;
  for (std::size_t i = 1; i <= x.size(); ++i) {
    std::size_t diagonal = row[0];
    row[0] = i;
    for (std::size_t j = 1; j <= y.size(); ++j) {
      const std::size_t above = row[j];
      row[j] = std::min({row[j] + 1, row[j - 1] + 1,
                         diagonal + (x[i - 1] == y[j - 1] ? 0 : 1)});
      diagonal = above;
    }
  }
  return row[y.size()];
}

/* The first of @p names closest to @p name; empty for none. */
std::string closest(const std::string &name,
                    const std::vector<std::string> &names) {
  std::string best;
  std::size_t least = 0;
  for (const std::string &n : names) {
    const std::size_t d = distance(name, n);
    if (best.empty() || d < least) {
      best = n;
      least = d;
    }
  }
  return best;
}

/* The words of the form of a stage's objective. */
std::string form_words(const std::string &form) {
  const std::string f = upper(form);
  if (f == "SUM")
    return "the sum";
  if (f == "KERNEL")
    return "the kernel system";
  if (f == "LOSS")
    return "the loss";
  return form;
}

/* "stage 1" for STAGE1. */
std::string stage_words(const std::string &stage) {
  std::size_t at = stage.size();
  while (at > 0 && std::isdigit(static_cast<unsigned char>(stage[at - 1])))
    --at;
  return "stage " + stage.substr(at);
}

/* "the objective of stage 1 is the sum": the objective of the stage
 * @p stage, of the form @p form. */
std::string objective_words(const std::string &stage, const std::string &form) {
  return "the objective of " + stage_words(stage) + " is " + form_words(form);
}

}  // namespace

std::string wrong_form_text(const Registry &registry, const std::string &key,
                            const std::string &stage,
                            const std::string &form) {
  std::vector<std::string> forms;
  if (const KeyEntry *e = registry.key(key, "OBJECTIVE"))
    for (const std::string &f : e->forms)
      forms.push_back(form_words(f));
  return key + " is a setting of " + listing(forms, " and of ") + ", and " +
         objective_words(stage, form) + "; the line is left out";
}

namespace {

/* What a value of @p form is, in words: "a number above 0", "one of off,
 * warn or error". */
std::string form_text(const ValueForm &form, const Registry &reg) {
  std::string base;
  switch (form.type) {
  case ValueType::Integer:
  case ValueType::Unsigned:
  case ValueType::Digits:
    base = "a whole number";
    break;
  case ValueType::Number:
  case ValueType::Decimal:
    base = "a number";
    break;
  case ValueType::Word:
    return (form.words.size() == 1 ? "the word " : "one of ") +
           listing(form.words, " or ");
  case ValueType::Bool:
    return "true or false";
  case ValueType::String:
    return "a file name";
  case ValueType::Strategy: {
    std::vector<std::string> names;
    for (const StrategyEntry &s : reg.strategies)
      names.push_back(s.name);
    return "the name of a strategy: " + listing(names, " or ");
  }
  case ValueType::Form: {
    std::vector<std::string> names;
    for (const FormEntry &f : reg.forms)
      names.push_back(f.name);
    return "the name of a form: " + listing(names, " or ");
  }
  case ValueType::Name:
  case ValueType::Tokens:
    return "a word";
  }
  // Bounds: a whole number without a sign has 0 for its lower one; the
  // largest of a whole number of the type is not named.
  const bool unsigned_type =
      form.type == ValueType::Unsigned || form.type == ValueType::Digits;
  const bool has_min = form.has_min || unsigned_type;
  const double min = form.has_min ? form.min : 0.0;
  const bool has_max = form.has_max && form.max < 2147483647.0;
  std::vector<std::string> parts;
  if (has_min && has_max && !form.min_open && !form.max_open) {
    parts.push_back("from " + number_text(min) + " to " +
                    number_text(form.max));
  } else {
    if (has_min)
      parts.push_back(form.min_open ? "above " + number_text(min)
                                    : "of " + number_text(min) + " or more");
    if (has_max)
      parts.push_back(form.max_open ? "below " + number_text(form.max)
                                    : "of " + number_text(form.max) +
                                          " or less");
  }
  for (double x : form.excluded)
    parts.push_back("other than " + number_text(x));
  return parts.empty() ? base : base + " " + listing(parts);
}

/* How many values the line of @p entry takes: "one value", "2 values",
 * "1 or 2 values", "one value or more". */
std::string count_text(const KeyEntry &entry) {
  std::size_t required = 0;
  for (const ValueForm &f : entry.values)
    if (!f.optional)
      ++required;
  const std::size_t most = entry.values.size();
  const bool open =
      !entry.values.empty() && (entry.values.back().repeat ||
                                entry.values.back().type == ValueType::Tokens);
  const auto values = [](std::size_t n) {
    return n == 1 ? std::string("one value") : std::to_string(n) + " values";
  };
  if (open)
    return values(required) + " or more";
  if (required == most)
    return values(most);
  return std::to_string(required) + " or " + std::to_string(most) + " values";
}

/* What a run without evaluations does not do, of the run setting @p key
 * that only the evaluations read (KeyEntry::evaluations_only()): "no
 * potential of an evaluation is written" for DUMP. */
std::string unevaluated_words(const std::string &key) {
  if (key == "DUMP")
    return "no potential of an evaluation is written";
  if (key == "BDUMP")
    return "no potential of a best evaluation is written";
  if (key == "OUTPUT" || key == "QFLUSH" || key == "DIGITS")
    return "no row of an evaluation is written";
  if (key == "BOUTPUT")
    return "no row of a best evaluation is written";
  if (key == "WORKERS")
    return "no evaluation runs on a worker";
  if (key == "PC_ISOLATION" || key == "PC_WORKER_TIMEOUT")
    return "no script of an evaluation runs";
  if (key == "HEALTH_LOG")
    return "no coefficients of an evaluation are checked";
  return "no stage reads " + key;
}

/* The kind of a setting in words: "an objective setting". */
std::string kind_words(SettingKind kind) {
  switch (kind) {
  case SettingKind::Run:
    return "a run setting";
  case SettingKind::Data:
    return "a data setting";
  case SettingKind::Objective:
    return "an objective setting";
  case SettingKind::Solver:
    return "a solver setting";
  case SettingKind::None:
    break;
  }
  return std::string();
}

/* The first key entry of the name @p name, in any block; null for none. */
const KeyEntry *any_key(const Registry &reg, const std::string &name) {
  for (const KeyEntry &e : reg.keys)
    if (upper(e.name) == upper(name))
      return &e;
  return nullptr;
}

/* The names under which the blocks of @p reg open: STAGE1 to STAGE<n> for
 * a numbered one. */
std::vector<std::string> opened_names(const Registry &reg,
                                      const BlockEntry &entry) {
  std::vector<std::string> out;
  if (entry.numbered)
    for (int n = 1; n <= reg.max_stages(); ++n)
      out.push_back(entry.name + std::to_string(n));
  else
    out.push_back(entry.name);
  return out;
}

/* The words of the place @p parents of a block: "directly in FITMODE",
 * "in a stage", "at the top level of a file, outside every block". */
std::string parents_words(const Registry &reg,
                          const std::vector<std::string> &parents) {
  std::vector<std::string> out;
  for (const std::string &p : parents) {
    const BlockEntry *b = reg.block(p);
    if (p == "ROOT")
      out.push_back("at the top level of a file, outside every block");
    else if (b && b->numbered)
      out.push_back("in a stage");
    else if (b && b->parents == std::vector<std::string>{"ROOT"})
      out.push_back("directly in " + p);
    else
      out.push_back("in " + article(p) + " " + p + " block");
  }
  return listing(out, " or ");
}

/* Whether tadah train runs the strategy @p name of @p reg: one that this
 * program registers; @p not_built gets the message of a strategy this
 * program was built without. */
bool runs_strategy(const Registry &reg, const std::string &name,
                   std::string &not_built) {
  if (!reg.strategy(name))
    return false;
  try {
    return StrategyRegistry::create(name) != nullptr;
  } catch (const std::runtime_error &e) {
    not_built = e.what();
    return false;
  }
}

/**
 * The words of a refusal of a configuration with a FITMODE block: the
 * places of lines in its tree @p root, and the texts of the issues of its
 * resolution @p fm (null before it is resolved).
 */
class Wording {
public:
  Wording(const ConfigNode &root, const FitMode *fm, const Registry &reg)
      : root_(root), fm_(fm), reg_(reg) {}

  /* The words of the block of @p path under FITMODE: "FITMODE", "the
   * DATA block", "STAGE1", "the OBJECTIVE block of STAGE1". */
  std::string block_words(const std::vector<std::string> &path) const {
    if (path.empty())
      return "FITMODE";
    const std::string &name = path.back();
    if (path.size() == 1)
      return numbered(name) ? name : "the " + name + " block";
    return "the " + name + " block of " + path[path.size() - 2];
  }

  /* Where the lines @p lines are written, in the blocks @p path under
   * FITMODE: "the line FORCE true in the OBJECTIVE block of STAGE1, which
   * opens on line 12 of config.train" when the file has the blocks, else
   * with the blocks it lacks: "the lines STAGE1, OBJECTIVE, FORCE true,
   * ENDOBJECTIVE, ENDSTAGE1 inside FITMODE, which opens on line 8 of
   * config.train". */
  std::string place(const std::vector<std::string> &path,
                    const std::vector<std::string> &lines) const {
    const ConfigNode *at = &root_;
    std::size_t depth = 0;
    for (; depth < path.size(); ++depth) {
      const ConfigNode *next = child(*at, path[depth]);
      if (!next)
        break;
      at = next;
    }
    const std::string opens = ", which opens on " + at->origin.text();
    if (depth == path.size())
      return (lines.size() == 1 ? "the line " : "the lines ") +
             join(lines, ", ") + " " + within(path, *at);
    std::vector<std::string> all(path.begin() + depth, path.end());
    all.insert(all.end(), lines.begin(), lines.end());
    for (std::size_t k = path.size(); k-- > depth;)
      all.push_back("END" + path[k]);
    return "the lines " + join(all, ", ") + " inside " +
           block_words(std::vector<std::string>(path.begin(),
                                                path.begin() + depth)) +
           opens;
  }

  /* Where a line in the blocks @p path under FITMODE stands: "directly in
   * FITMODE, which opens on line 8 of config.train", "in the DATA block,
   * which opens on line 9 of config.train", "in the DATA block of its
   * datasets" when FITMODE holds several. Each block of @p path is one that
   * the file holds. */
  std::string line_place(const std::vector<std::string> &path) const {
    const ConfigNode *at = &root_;
    for (const std::string &name : path)
      if (const ConfigNode *next = child(*at, name))
        at = next;
    return within(path, *at);
  }

  /* The blocks under FITMODE where the line of @p entry stands, in the
   * stage @p stage. */
  std::vector<std::string> home(const KeyEntry &entry,
                                const std::string &stage) const {
    const std::string block = entry.blocks.empty() ? "" : entry.blocks.front();
    if (block == "FITMODE" || block.empty())
      return {};
    const BlockEntry *b = reg_.block(block);
    if (b && b->numbered)
      return {stage};
    if (b && b->parents == std::vector<std::string>{"FITMODE"})
      return {block};
    return {stage, block};
  }

  /* What the key of @p entry is, and where its line @p line is written,
   * in the stage @p stage: "FORCE is an objective setting, written as the
   * line FORCE true in the OBJECTIVE block of STAGE1, which opens on ...". */
  std::string setting_text(const KeyEntry &entry, const std::string &line,
                           const std::string &stage) const {
    const std::vector<std::string> path = home(entry, stage);
    if (entry.kind != SettingKind::None)
      return entry.name + " is " + kind_words(entry.kind) + ", written as " +
             place(path, {line});
    if (upper(entry.name) == "STRATEGY")
      return "STRATEGY names the arrangement of the stages, written as " +
             place(path, {line});
    return article(entry.name) + " " + entry.name +
           " line stands in the block of its stage, written as " +
           place(path, {line});
  }

  /* The replacement of a retired key @p key of the values @p values, in
   * the stage @p stage; false for a key that is not retired. */
  bool retired(const std::string &key, const std::vector<std::string> &values,
               const std::string &stage, std::string &text) const {
    const std::string k = upper(key);
    if (k == "OALGO") {
      std::vector<std::string> lines;
      const AlgorithmEntry *algorithm = nullptr;
      for (const AlgorithmEntry &a : reg_.algorithms)
        if (!values.empty() && std::to_string(a.oalgo) == values.front())
          algorithm = &a;
      if (algorithm) {
        lines = {"LIB " + algorithm->lib, "ALGO " + algorithm->name};
      } else {
        std::vector<std::string> names;
        for (const AlgorithmEntry &a : reg_.algorithms)
          if (a.closed_form())
            names.push_back(a.lib + ":" + a.name);
        text = "OALGO is retired. Replaced by: the lines LIB and ALGO of " +
               listing(names, " or ") + " in the SOLVER block of " + stage;
        return true;
      }
      if (values.size() > 1)
        lines.push_back("RANK_TOL " + values[1]);
      text = "OALGO is retired. Replaced by: " + place({stage, "SOLVER"}, lines);
      return true;
    }
    if (k == "FIXINDEX" || k == "FIXWEIGHT") {
      text = "FIXINDEX and FIXWEIGHT are retired. Replaced by: " +
             place({stage}, {fix_line});
      return true;
    }
    if (k == "LAMBDA" && values.size() == 1) {
      double v = 0.0;
      if (core::parse_decimal_finite(values.front(), v) && v == -1.0) {
        text = "LAMBDA -1 is retired: the line FIT LAMBDA asks for the "
               "evidence approximation, and LAMBDA takes a value of 0 or "
               "more. Replaced by: " +
               place({stage}, {"FIT LAMBDA"});
        return true;
      }
    }
    if (k == "MODEL" && values.size() > 2) {
      const std::string model = "MODEL " + values[0] + " " + values[1];
      text = "the third value of MODEL is retired. Replaced by: the line " +
             model;
      const FormEntry *kernel = nullptr;
      for (const FormEntry &f : reg_.forms)
        if (f.model > 0 && std::to_string(f.model) == values[2])
          kernel = &f;
      if (kernel)
        text += ", and " +
                place({stage, "OBJECTIVE"}, {"FORM " + kernel->name});
      else
        text += "; the value " + values[2] + " needs no line";
      return true;
    }
    return false;
  }

  /* The text of a line outside FITMODE of the key @p key, of the values
   * @p values, that named a file of a nested fit of the retired command:
   * HPOTARGET, whose lines stand in STAGE2, and VALIDATION, whose datasets
   * stand in a DATA block; a VALIDATION line of the IDs of DATA blocks of
   * FITMODE stands in the stage that scores their data. False for another
   * key. */
  bool retired_file(const std::string &key,
                    const std::vector<std::string> &values,
                    std::string &text) const {
    const std::string k = upper(key);
    const std::string files = listing(values);
    if (k == "HPOTARGET") {
      text = retired_target_text(file_place(key, values));
      return true;
    }
    if (k == "VALIDATION" && data_ids(values)) {
      const std::string line = "VALIDATION " + join(values, " ");
      text = "the configuration has a FITMODE block, and a VALIDATION line "
             "stands in the stage that scores its data, written as " +
             second_stage_place("the line " + line, line);
      return true;
    }
    if (k == "VALIDATION") {
      text = "VALIDATION with a file is retired. Replaced by: a DATA block "
             "with the datasets of " + files + " and an ID, named by the "
             "VALIDATION line of the stage that scores them";
      return true;
    }
    return false;
  }

  /* Where the lines of the file of the key @p key, of the values
   * @p values, stand in the block: for HPOTARGET, which named a file of
   * lines of STAGE2, "the lines of config.hpo in STAGE2, which opens on
   * line 16 of nested.train" (second_stage_place()); empty for another
   * key. */
  std::string file_place(const std::string &key,
                         const std::vector<std::string> &values) const {
    if (upper(key) != "HPOTARGET")
      return std::string();
    const std::string lines = "the lines of " + listing(values);
    return second_stage_place(lines, lines);
  }

  /* Where the words @p named, of the line or the lines @p item, stand in
   * STAGE2: "the lines of config.hpo in STAGE2, which opens on line 16 of
   * nested.train"; without STAGE2, with its lines: "the lines STAGE2, the
   * lines of config.hpo, ENDSTAGE2 inside FITMODE, which opens on ...".
   * Under a strategy of one stage (SINGLE without a STRATEGY line), with
   * the strategy of two: "the lines of config.hpo in STAGE2 of a nested
   * fit, whose FITMODE block holds the line STRATEGY NFP". */
  std::string second_stage_place(const std::string &named,
                                 const std::string &item) const {
    const StrategyEntry *nested = nullptr;
    for (const StrategyEntry &s : reg_.strategies)
      if (!nested && s.stages >= 2)
        nested = &s;
    const LogicalLine *line = line_in({}, "STRATEGY");
    const StrategyEntry *strategy =
        line && line->words.size() > 1 ? reg_.strategy(upper(line->words[1]))
                                       : nullptr;
    if (nested && !(strategy && strategy->stages >= 2))
      return named + " in STAGE2 of a nested fit, whose FITMODE block holds "
                     "the line STRATEGY " + nested->name;
    if (const ConfigNode *stage = child(root_, "STAGE2"))
      return named + " " + within({"STAGE2"}, *stage);
    return place({"STAGE2"}, {item});
  }

  /* Whether each of the values @p values is the ID of a DATA block of
   * FITMODE, in any letter case, as the resolver reads an ID. */
  bool data_ids(const std::vector<std::string> &values) const {
    for (const std::string &v : values) {
      bool found = false;
      for (const ConfigNode &b : root_.blocks)
        for (const LogicalLine &l : b.lines)
          found = found || (b.name == "DATA" && l.words.size() == 2 &&
                            upper(l.words.front()) == "ID" &&
                            upper(l.words[1]) == upper(v));
      if (!found)
        return false;
    }
    return !values.empty();
  }

  /* The text of the issue @p issue. */
  std::string issue_text(const Issue &issue) const;

  /* The text of the DATA blocks of FITMODE that do not say which a stage
   * reads: several blocks, some without an ID or a stage without a
   * TRAINING line; with the layout to write. */
  std::string layout_text() const;

  /* The layout_text() of a nested fit, whose stage @p around reads
   * validation data: the DATA blocks by role, as validation data of its
   * default loss the blocks that no stage reads or else a block of its own,
   * and the TRAINING and VALIDATION lines; @p head is the first sentence of
   * the text of a fit of one stage. */
  std::string nested_layout_text(const StageView &around,
                                 const std::string &head) const;

  /* The text of Issue::Code::ScaleOfAnotherUnit: the default terms of a
   * stage under ENORM SQRT, with the loss lines to write. */
  std::string unit_text(const Issue &issue) const;

  /* The text of the misplaced block @p node, in the blocks @p path (names,
   * under FITMODE); empty when it stands in its place. */
  std::string misplaced(const ConfigNode &node,
                        const std::vector<std::string> &path,
                        const std::string &parent) const {
    const BlockEntry *entry = reg_.block(node.name);
    if (!entry)
      return std::string();
    for (const std::string &p : entry->parents)
      if (p != "ROOT" && reg_.block(p) == reg_.block(parent))
        return std::string();
    std::string here = "directly in FITMODE";
    if (!path.empty())
      here = "in " + block_words(path);
    // Where it belongs: under FITMODE, a numbered parent is the stage that
    // holds the block, or else the first stage.
    const std::string stage =
        !path.empty() && numbered(path.front()) ? path.front() : "STAGE1";
    std::vector<std::string> to;
    const std::string &home = entry->parents.front();
    const BlockEntry *he = reg_.block(home);
    if (he && he->numbered)
      to = {stage};
    else if (he && he->parents == std::vector<std::string>{"FITMODE"})
      to = {home};
    else if (he && home != "FITMODE")
      to = {stage, home};
    return node.name + " on " + node.origin.text() + " stands " + here +
           ", and " + article(node.name) + " " + node.name + " block stands " +
           parents_words(reg_, entry->parents) + ": " +
           place(to, {node.name, "its lines", "END" + node.name});
  }

  bool numbered(const std::string &name) const {
    const BlockEntry *b = reg_.block(name);
    return b && b->numbered && upper(name) != b->name;
  }

  /* The line that replaces the FIXINDEX and FIXWEIGHT lines of the
   * configuration: FIX WEIGHTS with their indices and values. */
  std::string fix_line = "FIX WEIGHTS (indices) values";

private:
  const ConfigNode &root_;
  const FitMode *fm_;
  const Registry &reg_;

  static const ConfigNode *child(const ConfigNode &node,
                                 const std::string &name) {
    for (const ConfigNode &b : node.blocks)
      if (b.name == upper(name))
        return &b;
    return nullptr;
  }

  /* Where a line in the blocks @p path under FITMODE stands, @p at being
   * the last of them as the file holds it (place(), line_place()). */
  std::string within(const std::vector<std::string> &path,
                     const ConfigNode &at) const {
    const std::string opens = ", which opens on " + at.origin.text();
    if (path.empty())
      return "directly in FITMODE" + opens;
    if (path.front() == "DATA" && blocks_named("DATA") > 1)
      return "in the DATA block of its datasets";
    return "in " + block_words(path) + opens;
  }

  /* The line of @p key in the block of @p path under FITMODE, as written;
   * null for none. */
  const LogicalLine *line_in(const std::vector<std::string> &path,
                             const std::string &key) const {
    const ConfigNode *at = &root_;
    for (const std::string &name : path)
      if (!(at = child(*at, name)))
        return nullptr;
    for (const LogicalLine &l : at->lines)
      if (upper(l.words.front()) == key)
        return &l;
    return nullptr;
  }

  /* The numbers of the linear parameters, from 1, that the FIX line of the
   * words @p words holds: every one of the WEIGHTS of the configuration for
   * FIX LINEAR, those of its list for FIX WEIGHTS. */
  std::vector<std::size_t>
  held_by(const std::vector<std::string> &words) const {
    std::vector<std::size_t> out;
    const std::string what = words.size() > 1 ? upper(words[1]) : "";
    if (what == "LINEAR" && fm_ && fm_->architecture.has_stored("WEIGHTS"))
      for (std::size_t i = 1; i <= fm_->architecture.size("WEIGHTS"); ++i)
        out.push_back(i);
    if (what == "WEIGHTS" && words.size() > 2 && words[2].size() > 2) {
      try {
        out = core::parse_indices_strict(
            words[2].substr(1, words[2].size() - 2));
      } catch (const std::exception &) {
      }
    }
    return out;
  }

  /* The values of @p key in the block of @p path of the completed FITMODE
   * block; empty for none. */
  std::vector<std::string> completed_values(
      const std::vector<std::string> &path, const std::string &key) const {
    const CompletedBlock *at = fm_ ? &fm_->completed : nullptr;
    for (const std::string &name : path)
      if (at)
        at = at->block(name);
    const SettingLine *line = at ? at->line(key) : nullptr;
    return line ? line->values : std::vector<std::string>();
  }

  /* Where the first line of the architecture key @p key is: "line 7 of
   * config.train"; empty for none. */
  std::string first_where(const std::string &key) const {
    if (!fm_)
      return std::string();
    const std::vector<core::KeyLine> lines = fm_->architecture.key_lines(key);
    return lines.empty() ? std::string() : lines.front().where;
  }

  /* The model and its function, the first two values of MODEL of the
   * architecture: "M_KRR Kern_RBF". */
  std::string model_values() const {
    if (!fm_ || !fm_->architecture.has_stored("MODEL"))
      return std::string();
    std::vector<std::string> values = fm_->architecture("MODEL");
    values.resize(std::min<std::size_t>(values.size(), 2));
    return join(values, " ");
  }

  std::size_t blocks_named(const std::string &name) const {
    std::size_t n = 0;
    for (const ConfigNode &b : root_.blocks)
      if (b.name == name)
        ++n;
    return n;
  }

  /* Where the line or the block of @p origin stands: the nodes from FITMODE
   * to the block that holds it (the block itself, for a block), and the
   * line. */
  struct Where {
    std::vector<const ConfigNode *> path;
    const LogicalLine *line = nullptr;
    std::vector<std::string> words;
    /* The names of the blocks under FITMODE that hold it. */
    std::vector<std::string> names() const {
      std::vector<std::string> out;
      for (std::size_t k = 1; k < path.size(); ++k)
        out.push_back(path[k]->name);
      return out;
    }
  };

  static bool find(const ConfigNode &node, const LineOrigin &at,
                   std::vector<const ConfigNode *> &path,
                   const LogicalLine *&line) {
    path.push_back(&node);
    if (same_origin(node.origin, at))
      return true;
    for (const LogicalLine &l : node.lines)
      if (same_origin(l.origin, at)) {
        line = &l;
        return true;
      }
    for (const ConfigNode &b : node.blocks)
      if (find(b, at, path, line))
        return true;
    path.pop_back();
    return false;
  }

  Where where(const LineOrigin &at) const {
    Where w;
    find(root_, at, w.path, w.line);
    if (w.line)
      w.words = w.line->words;
    return w;
  }

  /* The stage that holds @p w, or the first stage. */
  std::string stage_of(const Where &w) const {
    for (const ConfigNode *n : w.path)
      if (numbered(n->name))
        return n->name;
    return "STAGE1";
  }

  /* The words of the block that holds the line of @p w. */
  std::string holder(const Where &w) const {
    std::vector<std::string> names = w.names();
    if (!w.line && !names.empty())
      names.pop_back();
    return block_words(names);
  }

  const StageView *stage_view(const std::string &stage) const {
    if (!fm_)
      return nullptr;
    for (const auto &s : fm_->stages)
      if ("STAGE" + std::to_string(s.first) == stage)
        return &s.second;
    return nullptr;
  }

  /* "TRAINING NONE on line 13 of t.train" of the stage @p stage, which
   * reads no training data; empty for a stage that reads them. */
  std::string no_training_text(const std::string &stage) const {
    const StageView *view = stage_view(stage);
    if (!view || !view->no_training)
      return std::string();
    const SettingLine *line =
        fm_->completed.blocks[view->block].line("TRAINING");
    return "TRAINING NONE" +
           (line ? " on " + line->origin.text() : std::string());
  }

  std::string strategy_stages() const {
    const StrategyEntry *s =
        fm_ ? reg_.strategy(fm_->strategy) : nullptr;
    if (!s)
      return "the strategy has no stage of that number";
    std::vector<std::string> names;
    for (int n = 1; n <= s->stages; ++n)
      names.push_back("STAGE" + std::to_string(n));
    return "STRATEGY " + s->name + " has " +
           (s->stages == 1 ? std::string("one stage, ")
                           : std::to_string(s->stages) + " stages, ") +
           listing(names);
  }

  /* Why the objective of validation data @p form of the stage @p stage,
   * which no stage of training data is inside, has no fit to score; and
   * the stage of a strategy that this program runs where the form stands,
   * around such a stage. */
  std::string nothing_inside_text(const std::string &stage,
                                  const std::string &form) const {
    std::vector<std::string> training;
    for (const FormEntry &f : reg_.forms)
      if (f.training)
        training.push_back(form_words(f.name));
    const StrategyEntry *own = fm_ ? reg_.strategy(fm_->strategy) : nullptr;
    const std::string text =
        form_words(form) +
        " scores on validation data the fit of a stage inside its own, and " +
        (own && own->stages == 1 ? strategy_stages()
                                 : "no stage is inside " + stage) +
        ", which minimises " + listing(training, " or ") +
        " over its training data";
    // The first stage of the form after a stage of training data, in a
    // strategy that this program runs.
    for (const StrategyEntry &s : reg_.strategies) {
      std::string not_built;
      if (!runs_strategy(reg_, s.name, not_built))
        continue;
      bool fit = false;
      for (std::size_t k = 0; k < s.forms.size(); ++k) {
        const FormEntry *f = reg_.form(s.forms[k]);
        if (fit && s.forms[k] == form) {
          const std::string around = "STAGE" + std::to_string(k + 1);
          if (own && own->name == s.name)
            return text + "; " + form_words(form) + " stands in " + around +
                   ", around it";
          return text + ". STRATEGY " + s.name + " has " + form_words(form) +
                 " in " + around + ", around that fit: the line STRATEGY " +
                 s.name + " directly in FITMODE, and this stage as " + around;
        }
        fit = fit || (f && f->training);
      }
    }
    return text;
  }

  std::string unknown_key(const Issue &issue, const Where &w) const;

  /* The retired line or block of @p w, whose first @p holders nodes of
   * Where::path hold it, as RetiredEntry::text reads it. */
  RetiredLine retired_line(const Where &w, std::size_t holders) const {
    RetiredLine r;
    const ConfigNode *self = w.line ? nullptr : w.path.back();
    const ConfigNode *holder = w.path[holders - 1];
    if (self) {
      r.words = {self->name};
      r.block = true;
      r.end = self->end.text();
    } else {
      r.words = w.words;
    }
    for (const LogicalLine &l : (self ? self : holder)->lines)
      r.lines.push_back(l.words);
    for (std::size_t k = 1; k < holders; ++k)
      r.path.push_back(w.path[k]->name);
    r.stage = stage_of(w);
    if (std::none_of(r.path.begin(), r.path.end(),
                     [&](const std::string &n) { return numbered(n); }))
      if (const StrategyEntry *s = fm_ ? reg_.strategy(fm_->strategy)
                                       : nullptr)
        r.stage = "STAGE" + std::to_string(s->stages);
    for (const LogicalLine &l : (self ? self : holder)->lines) {
      const std::string key = upper(l.words.front());
      if (l.words.size() > 1 && key == "LIB")
        r.lib = l.words[1];
      if (l.words.size() > 1 && key == "ALGO")
        r.algo = l.words[1];
    }
    if (const LogicalLine *t = line_in({"STAGE1"}, "TRAINING"))
      if (t->words.size() > 1 && upper(t->words[1]) != "NONE")
        r.training = t->words[1];
    // As the resolver judges a line of a run setting that only the
    // evaluations read: none where every stage has a closed-form algorithm.
    if (fm_)
      r.evaluations = std::any_of(
          fm_->stages.begin(), fm_->stages.end(), [&](const auto &s) {
            const AlgorithmEntry *a =
                reg_.algorithm(s.second.lib, s.second.algo);
            return !a || !a->closed_form();
          });
    r.place = [this](const std::vector<std::string> &path,
                     const std::vector<std::string> &lines) {
      return place(path, lines);
    };
    return r;
  }

  std::string value_text(const Issue &issue, const Where &w) const;
  std::string count_issue(const Issue &issue, const Where &w) const;

  /* The stages inside the stage @p stage (STAGE2) whose objective reads
   * training data, in order: STAGE1 of a nested fit. */
  std::vector<std::string> stages_of_training(const std::string &stage) const;
  /* The kind of the setting that the path or the key of the FIT line of
   * @p w names. */
  SettingKind path_kind(const Where &w) const;
  /* The settings that a fit can determine, by their blocks. */
  std::string fittable_text() const;
  /* Why the path of the FIT line of @p w, in the stage @p stage, names
   * nothing. */
  std::string unknown_path(const Where &w, const std::string &stage) const;
  /* The path of the setting that the key of the FIT line of @p w names,
   * and the line to write. */
  std::string path_needed(const Where &w, const std::string &stage) const;
};

std::string Wording::unknown_key(const Issue &issue, const Where &w) const {
  const std::string name = issue.key;
  const std::string head =
      "Key " + name + " on " + issue.origin.text() + " is not accepted here: ";
  const std::string stage = stage_of(w);
  const std::vector<std::string> values(
      w.words.empty() ? w.words.begin() : w.words.begin() + 1, w.words.end());
  std::string text;
  if (retired(name, values, stage, text))
    return head + text;
  // A name of a target file that FITMODE retires, in the block that holds
  // it.
  const std::size_t holders =
      w.path.empty() ? 0 : w.path.size() - (w.line ? 0 : 1);
  if (holders > 0) {
    const std::string block =
        holders > 1 ? w.path[holders - 1]->name : std::string("FITMODE");
    if (const RetiredEntry *r = reg_.retired_name(name, block))
      return head + r->text(retired_line(w, holders));
  }
  if (name == "STAGE") {
    std::string n = values.empty() ? "1" : values.front();
    if (n.empty() || !std::all_of(n.begin(), n.end(), [](char c) {
          return std::isdigit(static_cast<unsigned char>(c));
        }))
      n = "1";
    return head + "a stage block carries its number in its name: STAGE" + n +
           ", closed by ENDSTAGE" + n;
  }
  if (const BlockEntry *b = reg_.block(name)) {
    if (b->numbered)
      return head + strategy_stages();
    return head + name + " opens a block " + parents_words(reg_, b->parents);
  }
  if (name == "CONFIG")
    return head + "CONFIG includes a file at the top level of a "
                  "configuration, outside every block";
  if (const KeyEntry *e = any_key(reg_, name))
    return head + setting_text(*e, join(w.words, " "), stage);
  if (std::find(reg_.architecture.begin(), reg_.architecture.end(), name) !=
      reg_.architecture.end())
    return head + name + " is a key of the architecture; its line goes "
                         "before FITMODE or after ENDFITMODE";
  const auto &blueprint = core::BlueprintParser::getKeysMapRef();
  const auto key = blueprint.find(name);
  if (key != blueprint.end()) {
    if (key->second.isRetired())
      return head + core::retired_key_text(name, key->second);
    // A key that only commands read: an option (--dry-run), a key of the
    // file of another command.
    if (key->second.command_only)
      return head + core::command_key_text(name) +
             ", not a key of a configuration file of tadah train";
    return head + name + " is a key of the configuration outside FITMODE; "
                         "its line goes before FITMODE or after ENDFITMODE";
  }
  // A word of no key: the closest key of its block.
  std::vector<std::string> names;
  const std::string block = w.path.empty() ? "FITMODE" : w.path.back()->name;
  for (const KeyEntry &e : reg_.keys)
    if (reg_.key(e.name, block) == &e)
      names.push_back(e.name);
  const std::string near = closest(name, names);
  return "Invalid key " + name + " on " + issue.origin.text() + ", in " +
         holder(w) + (near.empty() ? "" : " (closest key: " + near + ")");
}

std::string Wording::count_issue(const Issue &issue, const Where &w) const {
  const std::string head = "Key " + issue.key + " on " + issue.origin.text() +
                           " is not accepted here: ";
  const std::size_t given = w.words.empty() ? 0 : w.words.size() - 1;
  const std::string gives =
      ", and the line gives " + std::to_string(given);
  if (issue.key == "FIT" || issue.key == "FIX") {
    if (given == 0)
      return head + "a " + issue.key + " line names what its stage " +
             (issue.key == "FIT" ? "fits, such as FIT LINEAR"
                                 : "holds: FIX LINEAR, or FIX WEIGHTS with "
                                   "the list of its coefficients");
    const std::string what = upper(w.words[1]);
    if (what != "WEIGHTS" || w.words.size() < 3)
      return head + issue.key + " " + what + " takes no value after " +
             what + ", and the line gives " + std::to_string(given - 1);
    std::size_t indices = 0;
    try {
      const std::string &list = w.words[2];
      indices =
          core::parse_indices_strict(list.substr(1, list.size() - 2)).size();
    } catch (const std::exception &) {
    }
    return head + "FIX WEIGHTS " + w.words[2] +
           " takes one value for each coefficient it names, " +
           std::to_string(indices) + ", or none, and the line gives " +
           std::to_string(given - 2);
  }
  const KeyEntry *entry =
      reg_.key(issue.key, w.path.empty() ? "FITMODE" : w.path.back()->name);
  if (entry && !entry->default_per.empty()) {
    std::size_t per = 0;
    if (!w.path.empty())
      for (const LogicalLine &l : w.path.back()->lines)
        if (upper(l.words.front()) == entry->default_per)
          per += l.words.size() - 1;
    return head + issue.key + " takes one value for each " +
           entry->default_per + " entry of its block, " + std::to_string(per) +
           gives;
  }
  if (!entry)
    return head + "the line gives " + std::to_string(given) +
           " values, which its key does not take";
  return head + issue.key + " takes " + count_text(*entry) + gives;
}

std::string Wording::value_text(const Issue &issue, const Where &w) const {
  const std::string value =
      issue.value + 1 < w.words.size() ? w.words[issue.value + 1] : "";
  const std::string head = "Key " + issue.key + " on " + issue.origin.text() +
                           " is not accepted here: ";
  const std::string stage = stage_of(w);
  std::string text;
  if (issue.key == "LAMBDA" &&
      retired(issue.key, {value}, stage, text))
    return head + text;
  if (issue.key == "FIX") {
    if (issue.value == 0)
      return head + "a FIX line holds LINEAR or WEIGHTS, and '" + value +
             "' is neither";
    if (issue.value == 1) {
      std::string held = ", such as (1-3)";
      if (fm_ && fm_->architecture.has_stored("WEIGHTS"))
        held = ", up to " +
               std::to_string(fm_->architecture.size("WEIGHTS")) +
               ", the number of WEIGHTS of the configuration";
      return head +
             (value.empty() ? std::string("FIX WEIGHTS takes the list of the "
                                          "numbers of its coefficients")
                            : "'" + value +
                                  "' names no coefficients: FIX WEIGHTS "
                                  "takes the list of their numbers") +
             " in brackets, from 1" + held;
    }
    return head + "'" + value +
           "' is not a number, and FIX WEIGHTS takes a value for each "
           "coefficient it names";
  }
  if (issue.key == "STRATEGY") {
    std::vector<std::string> names;
    for (const StrategyEntry &s : reg_.strategies)
      names.push_back(s.name);
    return head + value + " is no strategy; the strategies are " +
           listing(names);
  }
  const std::string block = w.path.empty() ? "FITMODE" : w.path.back()->name;
  const KeyEntry *entry = reg_.key(issue.key, block);
  if (!entry || entry->values.empty())
    return "Invalid value for key " + issue.key + " on " +
           issue.origin.text() + ": '" + value + "'";
  std::vector<ValueForm> forms = entry->values;
  // A solver key that the algorithm of its stage narrows.
  if (const StageView *view = stage_view(stage))
    if (const AlgorithmEntry *a = reg_.algorithm(view->lib, view->algo)) {
      const auto narrowed = a->values.find(issue.key);
      if (narrowed != a->values.end() && !narrowed->second.empty())
        forms = narrowed->second;
    }
  const ValueForm &form = forms[std::min(issue.value, forms.size() - 1)];
  return "Invalid value for key " + issue.key + " on " + issue.origin.text() +
         ": '" + value + "'; " + issue.key + " takes " +
         form_text(form, reg_);
}

std::string Wording::issue_text(const Issue &issue) const {
  const Where w = where(issue.origin);
  const std::string at = issue.origin.text();
  const std::string head =
      "Key " + issue.key + " on " + at + " is not accepted here: ";
  // The stage of a block that the file does not write is the block of the
  // issue.
  const std::string stage =
      w.path.empty() && numbered(issue.block) ? issue.block : stage_of(w);
  const StageView *view = stage_view(stage);
  const std::string objective =
      objective_words(stage, view ? view->form : std::string());
  switch (issue.code) {
  case Issue::Code::NoFitMode:
    return "tadah train: the configuration has no FITMODE block";
  case Issue::Code::RepeatedBlock: {
    const BlockEntry *b = reg_.block(issue.block);
    std::string holds = "a configuration";
    if (b && !b->parents.empty() && b->parents.front() != "ROOT") {
      const BlockEntry *p = reg_.block(b->parents.front());
      holds = p && p->numbered ? "a stage" : b->parents.front();
    }
    return issue.block + " on " + at + " is a second " + issue.block +
           " block, after the one on " + issue.other.text() + "; " + holds +
           " holds one";
  }
  case Issue::Code::StageNotInStrategy:
    return "Key " + issue.block + " on " + at +
           " is not accepted here: " + strategy_stages();
  case Issue::Code::UnknownKey:
    return unknown_key(issue, w);
  case Issue::Code::RepeatedKey:
    return head + holder(w) + " has " + article(issue.key) + " " + issue.key +
           " line already, on " + issue.other.text() +
           "; the key is given once in its block";
  case Issue::Code::ValueCount:
    return count_issue(issue, w);
  case Issue::Code::InvalidValue:
    return value_text(issue, w);
  case Issue::Code::MissingKey:
    if (issue.key == "LIB" || issue.key == "ALGO") {
      const std::string given = issue.key == "LIB" ? "ALGO" : "LIB";
      return "Key " + given + " on " + at +
             " is not accepted here: LIB and ALGO name the algorithm "
             "together, and " +
             holder(w) + " has no " + issue.key + " line";
    }
    return issue.block + " on " + at + " has no " + issue.key + " line" +
           (issue.key == "DBFILE"
                ? ": a DATA block lists its datasets on DBFILE lines"
                : std::string());
  case Issue::Code::NoData: {
    // A strategy of a stage after stage 1 has a form without training
    // data for stage 1: TRAINING NONE.
    const StrategyEntry *s = fm_ ? reg_.strategy(fm_->strategy) : nullptr;
    return "FITMODE on " + at +
           " has no DATA block, so the fit has no data: the lines DATA, "
           "DBFILE with the datasets, ENDDATA inside FITMODE" +
           (s && s->stages > 1
                ? std::string(". When the FIX lines of STAGE1 hold every "
                              "linear parameter, the line TRAINING NONE in "
                              "STAGE1 says that stage 1 reads no training "
                              "data")
                : std::string());
  }
  case Issue::Code::MissingId:
  case Issue::Code::TrainingNotNamed:
  case Issue::Code::NoValidationData:
    return layout_text();
  case Issue::Code::ScaleOfAnotherUnit:
    return unit_text(issue);
  case Issue::Code::NoStageInside:
    // The form of the line: the stage may be resolved under another.
    return head + nothing_inside_text(
                      stage, w.words.size() > 1 ? upper(w.words[1]) : "");
  case Issue::Code::NothingFitted:
    return "tadah train: " + stage_words(issue.block) + " of " +
           (fm_ ? fm_->strategy : std::string()) +
           " fits nothing. What it fits is named by " +
           place({issue.block}, {"FIT KEY (indices) low high"});
  case Issue::Code::RepeatedId:
    return head + "the ID " + (w.words.size() > 1 ? w.words[1] : "") +
           " is given already, on " + issue.other.text() +
           " (letter case does not count); each DATA block has an ID of its "
           "own";
  case Issue::Code::ReservedId: {
    const std::string id = w.words.size() > 1 ? w.words[1] : "";
    if (upper(id) == "NONE")
      return head + id +
             " is the word of the line TRAINING NONE, which says that a "
             "stage reads no training data (letter case does not count); "
             "the block takes another ID";
    const std::string names =
        issue.other.first == 0
            ? id + " names a stage"
            : id + " names the DESCRIPTOR block on " + issue.other.text();
    return head + names +
           " (letter case does not count), and the ID of a DATA block heads "
           "a path as that name does; the block takes another ID";
  }
  case Issue::Code::UnknownId: {
    const std::string id =
        issue.value + 1 < w.words.size() ? w.words[issue.value + 1] : "";
    std::vector<std::string> ids;
    if (fm_)
      for (const DataView &d : fm_->data)
        if (!d.id.empty())
          ids.push_back(d.id);
    if (ids.empty())
      return head + "no DATA block has the ID " + id +
             ", and no DATA block has an ID: the line ID in a DATA block "
             "names it";
    const std::string near = closest(id, ids);
    return head + "no DATA block has the ID " + id +
           (near.empty() ? "" : " (closest: " + near + ")") +
           (ids.size() == 1 ? "; the block is " : "; the blocks are ") +
           listing(ids);
  }
  case Issue::Code::NotRead:
    return head + objective + ", which reads its " +
           (issue.key == "VALIDATION" ? "training" : "validation") +
           " data only; the line is left out";
  case Issue::Code::WrongForm: {
    if (issue.key == "ALGO") {
      std::vector<std::string> fitting;
      for (const AlgorithmEntry &a : reg_.algorithms)
        if (view && std::find(a.forms.begin(), a.forms.end(), view->form) !=
                        a.forms.end())
          fitting.push_back(a.lib + ":" + a.name);
      const std::string algo =
          (view ? view->lib : std::string()) + ":" +
          (w.words.size() > 1 ? w.words[1] : "");
      // Without the two lines the stage takes the algorithm of its form.
      const FormEntry *form = view ? reg_.form(view->form) : nullptr;
      return head + algo + " does not minimise " +
             form_words(view ? view->form : std::string()) +
             ", the objective of " + stage_words(stage) +
             (fitting.empty() ? std::string()
                              : ", which " + listing(fitting, " or ") +
                                    " minimises") +
             (form && !form->lib.empty()
                  ? "; without the lines LIB and ALGO the stage runs " +
                        form->lib + ":" + form->algo
                  : std::string());
    }
    return head + wrong_form_text(reg_, issue.key, stage,
                                  view ? view->form : std::string());
  }
  case Issue::Code::UnknownAlgorithm: {
    const std::string lib = view ? view->lib : std::string();
    const std::string algo =
        lib + ":" + (w.words.size() > 1 ? w.words[1] : "");
    // The algorithms of the form of the stage are listed when they are
    // the few closed-form ones; those of the loss are many.
    std::vector<std::string> names, of_form;
    bool closed = true;
    for (const AlgorithmEntry &a : reg_.algorithms) {
      names.push_back(a.lib + ":" + a.name);
      if (view && std::find(a.forms.begin(), a.forms.end(), view->form) !=
                      a.forms.end()) {
        of_form.push_back(a.lib + ":" + a.name);
        closed = closed && a.closed_form();
      }
    }
    const std::string near = closest(upper(algo), names);
    return head + algo + " is no algorithm" +
           (near.empty() ? "" : " (closest: " + near + ")") +
           (closed && !of_form.empty()
                ? "; the algorithms are " + listing(of_form)
                : std::string("; `tadah explain ALGO` lists the algorithms"));
  }
  case Issue::Code::NoAlgorithm:
    return stage + (issue.origin.first ? " on " + at : std::string()) +
           " names no algorithm, and " + objective +
           ", which has no default one: the lines LIB and ALGO in the SOLVER "
           "block of " +
           stage + " name it";
  case Issue::Code::KeyOfAlgorithm:
    if (reg_.block(issue.key))
      return head + (view ? view->lib + ":" + view->algo : std::string()) +
             " takes no " + issue.key + " block; the lines " + issue.key +
             " to END" + issue.key + " are left out";
    return head + (view ? view->lib + ":" + view->algo : std::string()) +
           " takes no " + issue.key + "; the line is left out";
  case Issue::Code::Conflict: {
    if (issue.key == "FIX") {
      // The numbers that both lines hold, as a list of a FIX line.
      const std::vector<std::size_t> other = held_by(where(issue.other).words);
      std::vector<std::size_t> both;
      for (std::size_t i : held_by(w.words))
        if (std::find(other.begin(), other.end(), i) != other.end())
          both.push_back(i);
      return head + "the FIX line on " + issue.other.text() +
             " holds WEIGHTS (" + index_list(both) +
             ") already; each linear parameter is held by one FIX line";
    }
    std::string implied;
    for (const AlgorithmEntry &a : reg_.algorithms)
      if (upper(a.implied_by) == "LAMBDA" && view &&
          std::find(a.forms.begin(), a.forms.end(), view->form) !=
              a.forms.end())
        implied = a.lib + ":" + a.name;
    // FIT LAMBDA fits LAMBDA by the evidence approximation or by the
    // cross-validation of LAMBDA_CRITERION: the text names no method.
    const std::string evidence = "FIT LAMBDA on " + issue.other.text() +
                                 " fits LAMBDA from the training data";
    if (issue.key == "LAMBDA") {
      return head + evidence +
             ", and the LAMBDA line gives it a value: for a LAMBDA fitted "
             "from the data the LAMBDA line is left out, for a fit at " +
             join(w.words, " ") + " the FIT line";
    }
    // Without the lines LIB and ALGO the stage takes the algorithm that
    // FIT LAMBDA implies.
    return head + evidence + ", which " + implied +
           " runs; without the lines LIB and ALGO the stage runs it";
  }
  case Issue::Code::NotServed: {
    const std::string what = w.words.size() > 1 ? upper(w.words[1]) : "";
    const FormEntry *form = view ? reg_.form(view->form) : nullptr;
    const std::vector<std::string> inside = stages_of_training(stage);
    if (issue.key == "FIX")
      return head + "a FIX line holds linear parameters of a stage that "
                    "fits them to training data, and " +
             objective +
             (inside.empty() ? std::string()
                             : "; the FIX line stands in " + inside.front());
    if (what == "LAMBDA") {
      if (form && !form->training && !inside.empty())
        return head + "FIT LAMBDA fits LAMBDA for a fit that minimises the "
                      "sum, and " +
               objective + "; " + stage_words(stage) +
               " fits the LAMBDA of " + stage_words(inside.front()) +
               " between bounds, by its path: FIT " + inside.front() +
               ".OBJECTIVE.LAMBDA (1) low high";
      return head + "FIT LAMBDA fits LAMBDA for a fit that minimises the "
                    "sum, and " +
             objective + "; without the FIT line the stage fits at the "
                         "LAMBDA of its objective";
    }
    if (what == "LINEAR")
      return head + "FIT LINEAR fits the linear parameters to training "
                    "data, and " +
             objective + ", which reads validation data" +
             (inside.empty() ? std::string()
                             : "; " + stage_words(inside.front()) +
                                   " fits them; the line is left out");
    std::string fitted;
    for (std::size_t k = 1; k < w.words.size() && k < 3; ++k)
      fitted += (k == 1 ? "" : " ") + w.words[k];
    return head + stage_words(stage) + " fits by " +
           (view ? view->lib + ":" + view->algo : std::string()) +
           ", a closed-form solver, which fits the linear parameters (FIT "
           "LINEAR); " +
           fitted + " is fitted between bounds by an iterative solver";
  }
  case Issue::Code::NoValuesToHold: {
    if (w.words.size() > 1 && upper(w.words[1]) == "LINEAR")
      return head + "the configuration includes no potential, so the linear "
                    "parameters have no values to hold; without the FIX line "
                    "the stage fits every one";
    const std::string list = w.words.size() > 2 ? w.words[2] : "";
    std::string line = "FIX WEIGHTS " + list;
    try {
      for (std::size_t i :
           core::parse_indices_strict(list.substr(1, list.size() - 2)))
        line += " v" + std::to_string(i);
    } catch (const std::exception &) {
    }
    return head + "the configuration includes no potential, so WEIGHTS " +
           list + " have no values to hold; the line gives them: " + line;
  }
  case Issue::Code::FixNotLinear: {
    const std::string name = w.words.size() > 1 ? upper(w.words[1]) : "";
    std::string sets;
    const KeyEntry *entry = any_key(reg_, name);
    if (entry) {
      const std::vector<std::string> path = home(*entry, stage);
      if (const LogicalLine *l = line_in(path, name)) {
        sets = name + " on " + l->origin.text() + " sets its value";
      } else {
        // The line of the values the FIX line gives, after an index list,
        // or else of the value the setting has; LIB and ALGO, which name
        // the algorithm together, as the stage has them.
        std::vector<std::string> values(
            w.words.begin() + std::min<std::size_t>(2, w.words.size()),
            w.words.end());
        if (!values.empty() && values.front().front() == '(')
          values.erase(values.begin());
        std::vector<std::string> lines;
        if (name == "LIB" || name == "ALGO") {
          for (const std::string key : {"LIB", "ALGO"}) {
            const std::vector<std::string> v = completed_values(path, key);
            if (!v.empty())
              lines.push_back(key + " " + join(v, " "));
          }
        } else {
          if (values.empty())
            values = completed_values(path, name);
          if (!values.empty())
            lines.push_back(name + " " + join(values, " "));
        }
        sets = "its value is set by " +
               (lines.empty() ? "its line " + (path.empty()
                                                   ? std::string(
                                                         "directly in FITMODE")
                                                   : "in " + block_words(path))
                              : place(path, lines));
      }
    } else {
      const std::string where = first_where(name);
      sets = where.empty() ? "its line, before FITMODE or after ENDFITMODE, "
                             "sets its value"
                           : name + " on " + where + " sets its value";
    }
    return head + name + " is fixed unless a FIT line names it, and " + sets +
           "; the FIX line is left out";
  }
  case Issue::Code::FixUnderNorm: {
    const std::string where = first_where("NORM");
    return head + "FIX is not supported with NORM true" +
           (where.empty() ? std::string() : ", on " + where) +
           ": the fit holds the linear parameters of the normalised "
           "descriptors, and their conversion to those of the raw descriptors "
           "moves the values held; NORM false is accepted";
  }
  case Issue::Code::FixUnderKernel: {
    const LogicalLine *form = line_in({stage, "OBJECTIVE"}, "FORM");
    const std::string on =
        form ? " (FORM KERNEL on " + form->origin.text() + ")" : "";
    return head + objective + on +
           ", which determines the linear parameters of all its basis vectors "
           "at once and holds none; without the FIX line the stage fits every "
           "one";
  }
  case Issue::Code::BasisNotKept: {
    std::string potential = "the potential";
    if (fm_) {
      const std::vector<core::KeyLine> lines =
          fm_->architecture.key_lines("WEIGHTS");
      if (!lines.empty() && !lines.front().source.empty())
        potential = lines.front().source;
    }
    return head + "the linear parameters of " + potential +
           " belong to its basis vectors, and a fit of MODEL " +
           model_values() +
           " draws the basis anew from the data. The basis cannot be kept, so "
           "the linear parameters cannot be either: without the FIX line the "
           "stage fits every one";
  }
  case Issue::Code::FormOfModel: {
    const std::string where = first_where("MODEL");
    const std::string form =
        form_words(w.words.size() > 1 ? w.words[1] : std::string());
    return head + form + " needs MODEL M_KRR, and " +
           (where.empty() ? std::string("MODEL") : "MODEL on " + where) +
           " is " + model_values() +
           "; without the FORM line the stage minimises " +
           form_words(view ? view->form : std::string("SUM"));
  }
  case Issue::Code::NoEvaluations: {
    // The algorithms of the stage of the line, or of every stage for a
    // line directly in FITMODE.
    const bool in_stage = numbered(issue.block);
    std::vector<std::string> algorithms;
    if (fm_)
      for (const auto &s : fm_->stages) {
        const std::string a = s.second.lib + ":" + s.second.algo;
        if ((!in_stage || "STAGE" + std::to_string(s.first) == issue.block) &&
            std::find(algorithms.begin(), algorithms.end(), a) ==
                algorithms.end())
          algorithms.push_back(a);
      }
    const std::string none =
        in_stage ? stage_words(issue.block) + " makes no evaluations (" +
                       listing(algorithms) + ")"
                 : "no stage of this run makes evaluations (STRATEGY " +
                       (fm_ ? fm_->strategy : std::string()) + ", " +
                       listing(algorithms) + ")";
    return head + none + ", so " + unevaluated_words(issue.key) +
           "; the line is left out";
  }
  case Issue::Code::UnknownPath:
    return head + unknown_path(w, stage);
  case Issue::Code::NotFittable:
    return head + (w.words.size() > 1 ? w.words[1] : std::string()) +
           " is " + kind_words(path_kind(w)) +
           " that no stage fits; a stage fits " + fittable_text();
  case Issue::Code::PathNeeded:
    return head + path_needed(w, stage);
  case Issue::Code::NotTrainingData: {
    const std::string path = w.words.size() > 1 ? w.words[1] : "";
    const std::string id = path.substr(0, path.find('.'));
    const std::vector<std::string> inside = stages_of_training(stage);
    const std::string none =
        inside.empty() ? std::string() : no_training_text(inside.front());
    return head + path + " is the priority of an entry of the DATA block " +
           id + ", which acts on its training data, and " +
           (inside.empty()
                ? std::string("no stage inside ") + stage_words(stage) +
                      " reads training data"
            : !none.empty()
                ? stage_words(inside.front()) + " reads none (" + none + ")"
                : stage_words(inside.front()) + " does not read " + id +
                      " as training data: the TRAINING line of " +
                      inside.front() + " names the blocks it reads");
  }
  case Issue::Code::NoneBesideId: {
    const std::string id =
        issue.value + 1 < w.words.size() ? w.words[issue.value + 1] : "";
    return head + "NONE says that " + stage_words(stage) +
           " reads no training data, and the line names the block " + id +
           " beside it; a TRAINING line gives NONE alone or the IDs of the "
           "blocks that its stage reads";
  }
  case Issue::Code::NoneInLastStage:
    return head + "TRAINING NONE leaves " + stage_words(stage) +
           " with nothing to fit, for a stage after it that fits other "
           "parameters, and " +
           strategy_stages() + "; the line is left out";
  case Issue::Code::NoneFitsLinear:
    if (fm_ && basis_drawn_from_training_data(fm_->architecture))
      return head + stage_words(stage) +
             " reads no training data, and a fit of MODEL " + model_values() +
             " draws from the training data the basis that its linear "
             "parameters belong to; the line is left out";
    return head + stage_words(stage) +
           " reads no training data, and no FIX line of " + stage +
           " holds its linear parameters, so it would fit them to none; FIX "
           "LINEAR holds those of an included potential, and FIX WEIGHTS "
           "(indices) values holds them at the values given";
  case Issue::Code::NeedsTrainingData: {
    const std::string line = join(w.words, " ");
    const std::string none = "the run reads none (TRAINING NONE on " +
                             issue.other.text() + ")";
    if (issue.key == "AUDIT")
      return head + line + " judges the training data of the run, and " +
             none + "; the line is left out";
    return head + line +
           " derives the energy shift from the training data of the run, "
           "and " +
           none +
           "; the line is left out, and an ESHIFT line of the architecture "
           "gives a shift";
  }
  case Issue::Code::ValidationDataOnly: {
    const DataView *d = nullptr;
    if (fm_)
      for (const DataView &v : fm_->data)
        if (!w.path.empty() && same_origin(v.origin, w.path.back()->origin))
          d = &v;
    const std::string block =
        d && !d->id.empty() ? "the block " + d->id : std::string("the block");
    return head + block + " is read as validation data only, and " +
           (issue.key == "WDBFILE"
                ? std::string("priorities act")
                : issue.key + " acts") +
           " on training data; the line is left out";
  }
  case Issue::Code::DataNotRead: {
    std::string id;
    if (fm_)
      for (const DataView &d : fm_->data)
        if (same_origin(d.origin, issue.origin) && !d.id.empty())
          id = " (ID " + d.id + ")";
    return "DATA on " + at + id +
           " is read by no stage; a TRAINING or VALIDATION line of a stage "
           "names it, or the block is left out";
  }
  case Issue::Code::TrainingAsValidation: {
    const std::string id =
        issue.value + 1 < w.words.size() ? w.words[issue.value + 1] : "";
    std::string inside = "a stage";
    if (fm_)
      for (const DataView &d : fm_->data)
        if (!d.id.empty() && upper(d.id) == upper(id) &&
            !d.training_of.empty())
          inside = "stage " + std::to_string(d.training_of.front());
    return head + "the block " + id + " is training data of " + inside +
           (issue.other.first == 0
                ? std::string(", as the one DATA block")
                : " (TRAINING on " + issue.other.text() + ")") +
           ", and in a nest a file has one role; the line names a DATA block "
           "of other data";
  }
  }
  return head + "the line is not read";
}

std::vector<std::string> Wording::stages_of_training(
    const std::string &stage) const {
  std::vector<std::string> out;
  if (!fm_)
    return out;
  const int n = std::atoi(stage.c_str() + 5);
  for (const auto &s : fm_->stages) {
    const FormEntry *f = reg_.form(s.second.form);
    if (s.first < n && f && f->training)
      out.push_back("STAGE" + std::to_string(s.first));
  }
  return out;
}

SettingKind Wording::path_kind(const Where &w) const {
  const std::string path = w.words.size() > 1 ? upper(w.words[1]) : "";
  std::vector<std::string> parts;
  std::size_t from = 0;
  for (std::size_t dot; (dot = path.find('.', from)) != std::string::npos;
       from = dot + 1)
    parts.push_back(path.substr(from, dot - from));
  parts.push_back(path.substr(from));
  const std::string key = parts.back();
  const std::string block = parts.size() == 3   ? parts[1]
                            : parts.size() == 2 ? std::string("DATA")
                                                : std::string();
  for (const KeyEntry &e : reg_.keys)
    if (upper(e.name) == key &&
        (block.empty() ||
         std::find(e.blocks.begin(), e.blocks.end(), block) != e.blocks.end()))
      return e.kind;
  return SettingKind::None;
}

std::string Wording::fittable_text() const {
  // The keys that a fit can determine, by the block they stand in.
  std::vector<std::string> parts;
  for (const char *block : {"OBJECTIVE", "SOLVER", "DATA"}) {
    std::vector<std::string> names;
    for (const KeyEntry &e : reg_.keys)
      if (e.fit && std::find(e.blocks.begin(), e.blocks.end(), block) !=
                       e.blocks.end())
        names.push_back(e.name);
    if (!names.empty())
      parts.push_back(listing(names) + " of " + article(block) + " " + block +
                      " block");
  }
  return listing(parts);
}

std::string Wording::unknown_path(const Where &w,
                                  const std::string &stage) const {
  const std::string path = w.words.size() > 1 ? w.words[1] : "";
  std::vector<std::string> parts;
  std::size_t from = 0;
  for (std::size_t dot; (dot = path.find('.', from)) != std::string::npos;
       from = dot + 1)
    parts.push_back(upper(path.substr(from, dot - from)));
  parts.push_back(upper(path.substr(from)));
  const std::string &head = parts.front();
  const std::vector<std::string> inside = stages_of_training(stage);
  // A setting of a DATA block: ID.KEY.
  if (fm_)
    for (const DataView &d : fm_->data)
      if (!d.id.empty() && upper(d.id) == head) {
        std::vector<std::string> names;
        for (const KeyEntry &e : reg_.keys)
          if (e.kind == SettingKind::Data &&
              std::find(e.blocks.begin(), e.blocks.end(), "DATA") !=
                  e.blocks.end())
            names.push_back(e.name);
        std::string near =
            parts.size() == 2 ? closest(parts[1], names) : std::string();
        if (!near.empty() && distance(parts[1], near) > 2)
          near.clear();
        return path + " names no data setting of the DATA block " + d.id +
               (near.empty() ? std::string()
                             : " (closest: " + d.id + "." + near + ")") +
               "; a path to a setting of a DATA block is its ID, a point "
               "and the key";
      }
  const int m = std::atoi(head.c_str() + 5);
  const int n = std::atoi(stage.c_str() + 5);
  if (m == n)
    return path + " names a setting of " + stage_words(stage) +
           " itself, and a stage fits between bounds the settings of a "
           "stage inside it" +
           (inside.empty() ? std::string() : ": " + listing(inside));
  if (!stage_view(head) || m > n)
    return path + " names no stage inside " + stage_words(stage) +
           (inside.empty() ? std::string() : ", which holds " +
                                                 listing(inside));
  const std::string shape = "; a path to a setting of a stage is " + head +
                            ".OBJECTIVE.KEY or " + head + ".SOLVER.KEY";
  if (parts.size() != 3 || (parts[1] != "OBJECTIVE" && parts[1] != "SOLVER"))
    return path + " names no setting of " + stage_words(head) + shape;
  // The keys of that block of the stage: of its form, for an objective.
  const StageView *view = stage_view(head);
  std::vector<std::string> names;
  for (const KeyEntry &e : reg_.keys) {
    if (e.kind == SettingKind::None ||
        std::find(e.blocks.begin(), e.blocks.end(), parts[1]) ==
            e.blocks.end())
      continue;
    if (parts[1] == "OBJECTIVE" && !e.forms.empty() && view &&
        std::find(e.forms.begin(), e.forms.end(), view->form) == e.forms.end())
      continue;
    names.push_back(e.name);
  }
  // The closest key, when it is a slip of two letters at most.
  std::string near = closest(parts[2], names);
  if (!near.empty() && distance(parts[2], near) > 2)
    near.clear();
  return path + " names no " +
         (parts[1] == "OBJECTIVE" ? "objective" : "solver") +
         " setting of " + stage_words(head) +
         (near.empty() ? std::string() : " (closest: " + near + ")");
}

std::string Wording::path_needed(const Where &w,
                                 const std::string &stage) const {
  const std::string key = w.words.size() > 1 ? upper(w.words[1]) : "";
  const std::string indices = w.words.size() > 2 ? w.words[2] : "(1)";
  std::vector<std::string> rest(
      w.words.begin() + std::min<std::size_t>(3, w.words.size()),
      w.words.end());
  const std::string tail = rest.empty() ? " low high" : " " + join(rest, " ");
  const std::vector<std::string> inside = stages_of_training(stage);
  const std::string first = inside.empty() ? "STAGE1" : inside.front();
  if (key == "FIXWEIGHT")
    return "FIXWEIGHT is retired; a stage fits the coefficients of a stage "
           "inside it as WEIGHTS: FIT WEIGHTS " +
           indices + tail;
  if (key == "OALGO")
    return "OALGO is retired; the rank tolerance of " + stage_words(first) +
           " is named by its path: FIT " + first + ".SOLVER.RANK_TOL (1)" +
           tail;
  const KeyEntry *entry = any_key(reg_, key);
  if (entry && std::find(entry->blocks.begin(), entry->blocks.end(),
                         "DATA") != entry->blocks.end()) {
    // The DATA block of the entry of the index, among the training data
    // of the stage inside, and its index in that block.
    std::string id = "ID", local = indices;
    const StageView *view = stage_view(first);
    std::vector<std::size_t> numbers;
    try {
      numbers = core::parse_indices_strict(
          indices.substr(1, indices.size() > 2 ? indices.size() - 2 : 0));
    } catch (const std::exception &) {
    }
    if (view && fm_ && numbers.size() == 1) {
      std::size_t base = 0;
      for (std::size_t d : view->training) {
        const DataView &data = fm_->data[d];
        if (numbers.front() > base &&
            numbers.front() <= base + data.files.size()) {
          if (!data.id.empty())
            id = data.id;
          local = "(" + std::to_string(numbers.front() - base) + ")";
          break;
        }
        base += data.files.size();
      }
    }
    return key + " is the priority of an entry of a DATA block, named by its "
                 "path: FIT " +
           id + "." + key + " " + local + tail;
  }
  const std::string block =
      entry && !entry->blocks.empty() ? entry->blocks.front() : "OBJECTIVE";
  return key + " is " + kind_words(entry ? entry->kind
                                         : SettingKind::Objective) +
         " of " + stage_words(first) + ", named by its path: FIT " + first +
         "." + block + "." + key + " " + indices + tail;
}

std::string Wording::layout_text() const {
  std::vector<const ConfigNode *> data;
  for (const ConfigNode &b : root_.blocks)
    if (b.name == "DATA")
      data.push_back(&b);
  std::set<std::string> taken;
  std::size_t missing = 0;
  for (const ConfigNode *d : data) {
    bool has = false;
    for (const LogicalLine &l : d->lines)
      if (upper(l.words.front()) == "ID" && l.words.size() > 1) {
        taken.insert(upper(l.words[1]));
        has = true;
      }
    if (!has)
      ++missing;
  }
  const ConfigNode *stage = nullptr;
  bool named = false;
  for (const ConfigNode &b : root_.blocks)
    if (b.name == "STAGE1") {
      stage = &b;
      for (const LogicalLine &l : b.lines)
        named = named || upper(l.words.front()) == "TRAINING";
    }
  const std::string file = root_.origin.file;
  std::string text = "tadah train: " + file + " has " +
                     std::to_string(data.size()) + " DATA blocks";
  if (missing > 0)
    text += missing == data.size()
                ? std::string(", none with an ID")
                : ", " + std::to_string(missing) + " of them without an ID";
  if (!named)
    text += std::string(missing > 0 ? "," : "") +
            " and STAGE1 names none on a TRAINING line";
  // A stage that reads validation data: the layout of a nested fit.
  if (fm_)
    for (const auto &s : fm_->stages) {
      const FormEntry *f = reg_.form(s.second.form);
      if (f && f->validation)
        return nested_layout_text(s.second, text + ".");
    }
  text += ". A fit of several DATA blocks gives each block an ID, and its "
          "stage names the blocks it reads on its TRAINING line. Inside "
          "FITMODE, which opens on " +
          root_.origin.text() + ":";
  std::vector<std::string> ids;
  std::size_t next = 1;
  for (const ConfigNode *d : data) {
    text += "\n    DATA";
    std::string id;
    for (const LogicalLine &l : d->lines)
      if (upper(l.words.front()) == "ID" && l.words.size() > 1)
        id = l.words[1];
    if (id.empty()) {
      do
        id = "data" + std::to_string(next++);
      while (taken.count(upper(id)));
      taken.insert(upper(id));
      text += "\n        ID  " + id;
    }
    for (const LogicalLine &l : d->lines)
      text += "\n        " + join(l.words, "  ");
    text += "\n    ENDDATA";
    ids.push_back(id);
  }
  if (stage)
    text += "\nIn STAGE1, which opens on " + stage->origin.text() +
            ":\n        TRAINING  " + join(ids, " ");
  else
    text += "\n    STAGE1\n        TRAINING  " + join(ids, " ") +
            "\n    ENDSTAGE1";
  return text;
}

std::string Wording::nested_layout_text(const StageView &around,
                                        const std::string &head) const {
  const std::string inner =
      "STAGE" + std::to_string(around.inside > 0 ? around.inside : 1);
  const std::string outer = "STAGE" + std::to_string(around.number);
  // The IDs that the TRAINING line of the stage inside and the VALIDATION
  // line of the stage around name, as written (upper case).
  const ConfigNode *inner_node = child(root_, inner);
  const ConfigNode *outer_node = child(root_, outer);
  const auto named_on = [](const ConfigNode *node, const std::string &key,
                           bool &written) {
    std::set<std::string> out;
    written = false;
    if (node)
      for (const LogicalLine &l : node->lines)
        if (upper(l.words.front()) == key) {
          written = true;
          for (std::size_t k = 1; k < l.words.size(); ++k)
            out.insert(upper(l.words[k]));
        }
    return out;
  };
  bool named = false, validation_named = false;
  const std::set<std::string> training =
      named_on(inner_node, "TRAINING", named);
  const std::set<std::string> validation =
      named_on(outer_node, "VALIDATION", validation_named);
  const bool default_loss =
      std::any_of(fm_->issues.begin(), fm_->issues.end(), [](const Issue &i) {
        return i.code == Issue::Code::NoValidationData;
      });
  std::string text =
      default_loss ? "tadah train: " + stage_words(outer) + " of " +
                         fm_->strategy +
                         " scores each candidate on validation data (its "
                         "default loss), and " +
                         root_.origin.file + " names none."
                   : head;
  text += " A nested fit declares its training data and its validation data "
          "in DATA blocks, each with an ID, and each stage names what it "
          "reads. Inside FITMODE, which opens on " +
          root_.origin.text() + ":";
  // The role of each DATA block: validation data when the VALIDATION line
  // names it, training data when the TRAINING line names it or the stage
  // inside has no such line; a block of neither role is read by no stage.
  enum class Role { Training, Validation, None };
  struct Block {
    const ConfigNode *node;
    std::string id;  // its ID; empty for none
    Role role;
  };
  std::vector<Block> blocks;
  std::set<std::string> taken;
  for (const ConfigNode &b : root_.blocks) {
    if (b.name != "DATA")
      continue;
    std::string id;
    for (const LogicalLine &l : b.lines)
      if (upper(l.words.front()) == "ID" && l.words.size() > 1)
        id = l.words[1];
    if (!id.empty())
      taken.insert(upper(id));
    const Role role = validation.count(upper(id)) ? Role::Validation
                      : !named || training.count(upper(id)) ? Role::Training
                                                            : Role::None;
    blocks.push_back(Block{&b, id, role});
  }
  // The validation data of the default loss: the blocks that no stage
  // reads, or a block of its own when every block is read.
  const bool none_named = std::none_of(
      blocks.begin(), blocks.end(),
      [](const Block &b) { return b.role == Role::Validation; });
  const bool new_validation = default_loss && none_named &&
                              std::none_of(blocks.begin(), blocks.end(),
                                           [](const Block &b) {
                                             return b.role == Role::None;
                                           });
  if (default_loss && none_named)
    for (Block &b : blocks)
      if (b.role == Role::None)
        b.role = Role::Validation;
  // A new ID: @p base, then base2, base3, ...; data1, data2, ... for
  // @p numbered.
  const auto fresh = [&taken](const std::string &base, bool numbered) {
    std::string id;
    for (std::size_t n = numbered ? 1 : 0;; ++n) {
      id = n == 0 ? base : base + std::to_string(numbered ? n : n + 1);
      if (!taken.count(upper(id)))
        break;
    }
    taken.insert(upper(id));
    return id;
  };
  // The DATA blocks with the user's own lines, each with an ID: a block
  // without one gets train or val by its role, else data1, data2, ...
  std::vector<std::string> training_ids, validation_ids;
  for (Block &b : blocks) {
    text += "\n    DATA";
    if (b.id.empty()) {
      b.id = b.role == Role::Training     ? fresh("train", false)
             : b.role == Role::Validation ? fresh("val", false)
                                          : fresh("data", true);
      text += "\n        ID  " + b.id;
    }
    for (const LogicalLine &l : b.node->lines)
      text += "\n        " + join(l.words, "  ");
    text += "\n    ENDDATA";
    if (b.role == Role::Training)
      training_ids.push_back(b.id);
    else if (b.role == Role::Validation)
      validation_ids.push_back(b.id);
  }
  if (new_validation) {
    validation_ids.push_back(fresh("val", false));
    text += "\n    DATA\n        ID  " + validation_ids.back() +
            "\n        DBFILE with the validation datasets\n    ENDDATA";
  }
  const bool training_line = !named && !training_ids.empty();
  const bool validation_line = default_loss && none_named;
  if (training_line && !inner_node)
    text += "\n    " + inner + "\n        TRAINING  " +
            join(training_ids, " ") + "\n    END" + inner;
  if (validation_line && !outer_node)
    text += "\n    " + outer + "\n        VALIDATION  " +
            join(validation_ids, " ") + "\n    END" + outer;
  if (training_line && inner_node)
    text += "\nIn " + inner + ", which opens on " +
            inner_node->origin.text() + ":\n        TRAINING  " +
            join(training_ids, " ");
  if (validation_line && outer_node)
    text += "\nIn " + outer + ", which opens on " +
            outer_node->origin.text() + ":\n        VALIDATION  " +
            join(validation_ids, " ");
  return text;
}

std::string Wording::unit_text(const Issue &issue) const {
  // The stage around, with its default terms, and the stage inside.
  const StageView *view = stage_view(issue.block);
  const std::string inner =
      "STAGE" + std::to_string(view && view->inside > 0 ? view->inside : 1);
  const AroundDefaults &around = reg_.around;
  std::string scale;
  for (const AroundDefaults::Term &t : around.terms)
    if (t.key == around.term_key)
      scale = t.scale;
  // The loss lines to write: the term of the issue with a weight to give,
  // and the other default terms as the run would take them.
  std::vector<std::string> lines{around.term_key + " 0 weight"};
  const std::vector<std::string> path{issue.block, "OBJECTIVE"};
  if (const CompletedBlock *stage = fm_->completed.block(issue.block))
    if (const CompletedBlock *objective = stage->block("OBJECTIVE"))
      for (const SettingLine &l : objective->lines) {
        const KeyEntry *e = reg_.key(l.key, "OBJECTIVE");
        if (l.source == Source::Default && e && e->loss_term)
          lines.push_back(l.key + " " + join(l.values, " "));
      }
  return "tadah train: " + stage_words(issue.block) +
         " has no loss term of its own, and its default loss weights " +
         around.term_key + " by one over the square of " + scale + " of " +
         stage_words(inner) + ". Under " + issue.key + " " + around.word +
         " on " + issue.origin.text() + ", " + scale +
         " is in meV per square root of an atom, not in the meV/atom of " +
         around.term_key + ". The loss terms are written with a weight for " +
         around.term_key + ": " + place(path, lines);
}

/* The command line options of the blueprint task @p task (TRAIN), by key
 * (upper case): their flags as a user writes them, "--force (-F)". A key
 * that is retired itself (UNCERTAINTY), whose option TaskFactory refuses,
 * is none; an option that the task retires is one. */
std::map<std::string, std::string> command_options(const std::string &task) {
  std::map<std::string, std::string> out;
  const auto &tasks = core::BlueprintParser::getTasksMapRef();
  const auto t = tasks.find(task);
  if (t == tasks.end())
    return out;
  const auto take = [&](const core::BlueprintKey &k) {
    if (k.cli_long_flag.empty())
      return;
    const std::size_t dot = k.keyName.rfind('.');
    const std::string key = upper(
        dot == std::string::npos ? k.keyName : k.keyName.substr(dot + 1));
    if (k.isRetired() && !retired_task_option(task, key))
      return;
    out[key] = k.cli_long_flag +
               (k.cli_short_flag.empty() ? "" : " (" + k.cli_short_flag + ")");
  };
  for (const core::BlueprintKey &k : t->second.blueprintKeys)
    take(k);
  for (const core::BlueprintKeyGroup &g : t->second.groups)
    for (const core::BlueprintKey &k : g.blueprintKeys)
      take(k);
  return out;
}

/* The options of tadah train that a configuration with a FITMODE block
 * keeps: the file, the output, the verbosity and the dry run. */
bool kept_option(const std::string &key) {
  return key == "CONFIG" || key == "OUTFILE" || key == "VERBOSE" ||
         key == "DRY_RUN";
}

}  // namespace

std::vector<std::string> fixindex_entries(
    const std::vector<std::string> &indices) {
  const std::string joined = join(indices, " ");
  std::vector<std::string> out(1);
  for (std::size_t i = 0; i < joined.size(); ++i) {
    const char c = joined[i];
    if (std::isspace(static_cast<unsigned char>(c)) || c == ',') {
      const std::size_t next = joined.find_first_not_of(" \t", i);
      const bool joins =
          c != ',' &&
          ((!out.back().empty() &&
            (out.back().back() == '-' || out.back().back() == ':')) ||
           (next != std::string::npos &&
            (joined[next] == '-' || joined[next] == ':')));
      if (!joins && !out.back().empty())
        out.emplace_back();
      continue;
    }
    out.back() += c;
  }
  if (out.back().empty())
    out.pop_back();
  return out;
}

namespace {

/* The line FIX WEIGHTS of the values @p indices of a FIXINDEX line and
 * @p values of a FIXWEIGHT line, which holds the same linear parameters at
 * the same values: "FIX WEIGHTS (1-4) 0.5 1.5 -2 3", the entries of the
 * list as fixindex_entries() reads them; without values, those of the
 * potential. */
std::string fix_weights_line(const std::vector<std::string> &indices,
                             const std::vector<std::string> &values) {
  return "FIX WEIGHTS (" + join(fixindex_entries(indices), ",") + ")" +
         (values.empty() ? "" : " " + join(values, " "));
}

/* The FIXINDEX and FIXWEIGHT lines of each potential that the
 * configuration of @p fm includes (core::KeyLine::potential), which reach
 * no stage, with the linear parameters that they held and that no FIX line
 * of a stage holds (@p held: the numbers that those hold), and the place
 * of the line FIX WEIGHTS of their values in STAGE1 (@p words): one for
 * each potential with a FIXINDEX line that holds such a parameter. A list
 * of indices that does not pair with its values, which every fit refuses,
 * is named whole. */
std::vector<BlockFixLines> potential_fix_lines(const FitMode &fm,
                                               const Wording &words,
                                               const std::set<std::size_t> &held) {
  // Per potential, in the order of the lines, the values of each key.
  std::vector<std::string> sources;
  std::map<std::string, std::map<std::string, std::vector<std::string>>> of;
  for (const char *key : {"FIXINDEX", "FIXWEIGHT"}) {
    if (!fm.architecture.has_stored(key))
      continue;
    const std::vector<std::string> all = fm.architecture(key);
    std::size_t offset = 0;
    for (const core::KeyLine &l : fm.architecture.key_lines(key)) {
      const std::vector<std::string> values(
          all.begin() + std::min(offset, all.size()),
          all.begin() + std::min(offset + l.values, all.size()));
      offset += l.values;
      if (!l.potential)
        continue;
      if (std::find(sources.begin(), sources.end(), l.source) == sources.end())
        sources.push_back(l.source);
      std::vector<std::string> &to = of[l.source][key];
      to.insert(to.end(), values.begin(), values.end());
    }
  }
  std::vector<BlockFixLines> out;
  for (const std::string &source : sources) {
    const auto &keys = of[source];
    const auto index = keys.find("FIXINDEX");
    if (index == keys.end())
      continue;
    const auto weight = keys.find("FIXWEIGHT");
    std::vector<std::string> values =
        weight == keys.end() ? std::vector<std::string>() : weight->second;
    std::vector<std::string> entries = fixindex_entries(index->second);
    // Each index with its value, in the order of the line; those that a
    // FIX line holds are left out.
    std::vector<std::size_t> numbers;
    try {
      for (const std::string &e : entries)
        for (std::size_t i : core::parse_indices_strict(e))
          numbers.push_back(i);
    } catch (const std::exception &) {
      numbers.clear();
    }
    const bool paired = !numbers.empty() &&
                        (values.empty() || values.size() == numbers.size());
    if (paired && !held.empty()) {
      std::vector<std::pair<std::size_t, std::string>> kept;
      for (std::size_t k = 0; k < numbers.size(); ++k)
        if (!held.count(numbers[k]))
          kept.push_back({numbers[k], values.empty() ? "" : values[k]});
      if (kept.empty())
        continue;
      if (kept.size() < numbers.size()) {
        std::sort(kept.begin(), kept.end());
        std::vector<std::size_t> n;
        std::vector<std::string> v;
        for (const auto &p : kept) {
          n.push_back(p.first);
          if (!values.empty())
            v.push_back(p.second);
        }
        entries = {index_list(n)};
        values = v;
      }
    }
    BlockFixLines fix;
    fix.source = source;
    fix.lines.push_back("FIXINDEX " + join(index->second, " "));
    if (weight != keys.end())
      fix.lines.push_back("FIXWEIGHT " + join(weight->second, " "));
    fix.list = "(" + join(entries, ",") + ")";
    fix.place = words.place({"STAGE1"}, {"FIX WEIGHTS " + fix.list +
                                         (values.empty()
                                              ? std::string()
                                              : " " + join(values, " "))});
    out.push_back(fix);
  }
  return out;
}

/* The WARNING of a run of @p fm that names the lines of a potential the
 * configuration includes that the run does not read
 * (potential_lines_beside_block(), the lines of @p provenance), "" for
 * none: of each key of keys_not_read_from_a_potential() that the run reads,
 * where its line stands in the block (@p words), whether the run gives it,
 * and the value it takes without a line. A data setting is read where a
 * DATA block is read in a role it acts in, and given when each block of
 * the data a potential's line prepared has its line: each block read as
 * training data, and in a run that reads none each block it acts on. A run
 * setting is read where the completed block has its line (the run settings
 * of every build, and those of the iterative solvers in a run that has
 * one), but for
 * those of training_data_run_settings() in a run that reads no training
 * data, which refuses them set. @p eshift: where the ESHIFT of the run
 * comes from. The FIXINDEX and FIXWEIGHT lines of a potential
 * (potential_fix_lines()) are named with the linear parameters they held
 * that no FIX line of a stage holds (none under FIX LINEAR): the run fits
 * those. */
std::string ignored_potential_lines(const FitMode &fm, const Wording &words,
                                    const Registry &registry,
                                    const KeyProvenance &provenance,
                                    const BlockEshift &eshift) {
  const bool reads_training =
      std::any_of(fm.data.begin(), fm.data.end(),
                  [](const DataView &d) { return !d.training_of.empty(); });
  const std::vector<std::string> &training_only = training_data_run_settings();
  std::map<std::string, BlockKeyRead> read;
  for (const std::string &key : keys_not_read_from_a_potential()) {
    const KeyEntry *entry = any_key(registry, key);
    if (!entry)
      continue;
    BlockKeyRead r;
    if (entry->kind == SettingKind::Data) {
      bool acts = false;
      r.given = true;
      for (const DataView &d : fm.data) {
        if (d.training_of.empty() &&
            (entry->training_only || d.validation_of.empty()))
          continue;
        acts = true;
        if (reads_training && d.training_of.empty())
          continue;
        const std::vector<SettingLine> &lines =
            fm.completed.blocks[d.block].lines;
        r.given = r.given && std::any_of(lines.begin(), lines.end(),
                                         [&](const SettingLine &l) {
                                           return l.key == key &&
                                                  l.source == Source::Line;
                                         });
      }
      if (!acts)
        continue;
      r.place = words.line_place({"DATA"});
    } else if (entry->kind == SettingKind::Run) {
      const SettingLine *l = fm.completed.line(key);
      if (!l || (!reads_training &&
                 std::find(training_only.begin(), training_only.end(), key) !=
                     training_only.end()))
        continue;
      r.given = l->source == Source::Line || l->source == Source::Option;
      r.set_true = r.given && l->values.size() == 1 &&
                   upper(l->values.front()) == "TRUE";
      if (l->source == Source::Default)
        r.taken = l->values;
      r.by_option = kept_option(key);
      r.place = words.line_place({});
    } else {
      continue;
    }
    read[key] = r;
  }
  // The linear parameters that the FIX lines of the stages hold.
  bool every = false;
  std::set<std::size_t> held;
  for (const auto &s : fm.stages)
    for (const SettingLine &f : s.second.fix) {
      if (f.values.empty())
        continue;
      if (upper(f.values.front()) == "LINEAR") {
        every = true;
      } else if (f.values.size() > 1 && f.values[1].size() > 2) {
        try {
          for (std::size_t i : core::parse_indices_strict(
                   f.values[1].substr(1, f.values[1].size() - 2)))
            held.insert(i);
        } catch (const std::exception &) {
        }
      }
    }
  return potential_lines_beside_block(
      provenance, read, eshift,
      every ? std::vector<BlockFixLines>()
            : potential_fix_lines(fm, words, held));
}

/* The ESHIFT of a run of @p fm: its lines in the configuration's own files
 * (the file of -c and each file it includes that is no potential) and in
 * a potential that it includes (KeyLine::potential), and the lines
 * ESHIFT_ATOM true and ESHIFT_DBATOM true directly in FITMODE, which ask
 * to derive it. */
struct EshiftLines {
  const core::KeyLine *own = nullptr;
  const core::KeyLine *potential = nullptr;
  /* Copies: the run changes the lines of the completed block. */
  std::vector<SettingLine> derivations;
  std::vector<core::KeyLine> lines;  // those of ESHIFT: own, potential

  explicit EshiftLines(const FitMode &fm)
      : lines(fm.architecture.key_lines("ESHIFT")) {
    const LineOrigin &at = fm.completed.origin;
    const std::string &top =
        at.included_by.empty() ? at.file : at.included_by.front().file;
    for (const core::KeyLine &l : lines) {
      if (l.values == 0)
        continue;
      if (l.potential && l.source != top) {
        if (!potential)
          potential = &l;
      } else if (!own) {
        own = &l;
      }
    }
    for (const char *key : {"ESHIFT_ATOM", "ESHIFT_DBATOM"})
      if (const SettingLine *l = fm.completed.line(key))
        if (l->source == Source::Line && !l->values.empty() &&
            upper(l->values.front()) == "TRUE")
          derivations.push_back(*l);
  }
  EshiftLines(const EshiftLines &) = delete;
  EshiftLines &operator=(const EshiftLines &) = delete;
};

/* "ESHIFT_DBATOM true". */
std::string toggle_words(const SettingLine &l) {
  return l.key + " " + join(l.values, " ");
}

/* Where the line @p at is, named in a sentence after a line of the file
 * @p file: "line 9" for a line of that file that is not included, else as
 * an error names it. */
std::string next_line_text(const LineOrigin &at, const std::string &file) {
  return at.included_by.empty() && at.file == file
             ? "line " + std::to_string(at.first)
             : at.text();
}

/* The refusals of the ESHIFT of @p fm whose reason is in its lines: an
 * ESHIFT line of the configuration's own files beside a derivation, both
 * derivations, and a derivation that would replace the ESHIFT of an
 * included potential while a stage holds linear parameters of that
 * potential (FIX LINEAR, FIX WEIGHTS without values), which belong to its
 * reference. */
std::vector<std::string> eshift_refusals(const FitMode &fm,
                                         const EshiftLines &e) {
  std::vector<std::string> out;
  if (e.own)
    for (const SettingLine &d : e.derivations)
      out.push_back("ESHIFT on " + e.own->where +
                    " gives the reference energies, and " + toggle_words(d) +
                    " on " + next_line_text(d.origin, e.own->source) +
                    " asks to derive them; one of the two lines stays");
  if (e.derivations.size() == 2) {
    const SettingLine &a = e.derivations[0], &b = e.derivations[1];
    out.push_back(toggle_words(a) + " on " + a.origin.text() + " and " +
                  toggle_words(b) + " on " +
                  (a.origin.included_by.empty()
                       ? next_line_text(b.origin, a.origin.file)
                       : b.origin.text()) +
                  " both ask to derive the reference energies; one of the "
                  "two lines stays");
  }
  if (!out.empty() || !e.potential || e.derivations.empty())
    return out;
  std::vector<std::string> holding;
  for (const auto &s : fm.stages)
    for (const SettingLine &f : s.second.fix)
      if (f.values.size() == 1 ||
          (f.values.size() == 2 && upper(f.values.front()) == "WEIGHTS")) {
        holding.push_back(std::to_string(s.first));
        break;
      }
  if (holding.empty())
    return out;
  const SettingLine &d = e.derivations.front();
  const bool one = holding.size() == 1;
  out.push_back(toggle_words(d) + " on " + d.origin.text() +
                " would replace the ESHIFT of " + e.potential->source +
                ", and " + (one ? "stage " : "stages ") +
                listing(holding, " and ") +
                (one ? " holds" : " hold") +
                " linear parameters of that potential, which belong to its "
                "reference; the line " + d.key + " is left out, or the " +
                (one ? "stage fits" : "stages fit") +
                " every linear parameter");
  return out;
}

void throw_all(const std::vector<std::string> &texts) {
  if (!texts.empty())
    throw std::runtime_error(join(texts, "\n"));
}

void record_lines(const CompletedBlock &block, std::size_t depth,
                  std::vector<std::string> &out) {
  const std::string indent(4 * depth, ' ');
  out.push_back(indent + block.name);
  for (const SettingLine &l : block.lines) {
    std::string line = indent + "    " + l.key;
    for (const std::string &v : l.values)
      line += " " + v;
    out.push_back(line);
  }
  for (const CompletedBlock &b : block.blocks)
    record_lines(b, depth + 1, out);
  out.push_back(indent + "END" + block.name);
}

/* The FIX lines of @p view, each by its words and its place: "FIX LINEAR
 * on line 7 of refit.train", "FIX WEIGHTS (3) on line 14 of t.train". */
std::vector<std::string> fix_line_names(const StageView &view) {
  std::vector<std::string> lines;
  for (const SettingLine &line : view.fix) {
    const bool all = upper(line.values.front()) == "LINEAR";
    lines.push_back("FIX " + upper(line.values.front()) +
                    (all ? "" : " " + line.values[1]) + " on " +
                    line.origin.text());
  }
  return lines;
}

/* The warning of a fit whose FIX lines, those of @p view, hold every
 * linear parameter, of the WEIGHTS of @p architecture for FIX LINEAR:
 * "tadah train: FIX LINEAR on line 7 of refit.train holds every linear
 * parameter, all 9 of them, ..."; empty for a stage without a FIX line. */
std::string held_warning(const StageView &view,
                         const core::Context &architecture) {
  std::set<std::size_t> held;
  for (const SettingLine &line : view.fix) {
    if (upper(line.values.front()) == "LINEAR")
      for (std::size_t i = 1; i <= architecture.size("WEIGHTS"); ++i)
        held.insert(i);
    else
      for (std::size_t i : core::parse_indices_strict(
               line.values[1].substr(1, line.values[1].size() - 2)))
        held.insert(i);
  }
  const std::vector<std::string> lines = fix_line_names(view);
  if (lines.empty())
    return std::string();
  const bool one = lines.size() == 1;
  return "tadah train: " + listing(lines) + (one ? " holds" : " hold") +
         " every linear parameter, all " + std::to_string(held.size()) +
         " of them, so the fit changes none: the WEIGHTS of the potential "
         "written are the values " +
         (one ? "it holds" : "they hold") + "; without the FIX line" +
         (one ? "" : "s") + " the stage fits every one";
}

/* The words of the FIT line @p words of a stage, its first value lowered
 * to the key that a candidate of the parser of the stage writes: a setting
 * of a stage inside it by its key (STAGE1.OBJECTIVE.FSIGMA (1) to FSIGMA
 * (1)), its rank tolerance as the second value of OALGO
 * (STAGE1.SOLVER.RANK_TOL (1) to OALGO (2)), the priority of an entry of a
 * DATA block of the training data of the stage inside at its position in
 * the joined DBFILE entries of that stage (train.WDBFILE (1) to WDBFILE
 * (1)). Other words are kept: the parser reads WEIGHTS, the key of the
 * architecture and the path of a DESCRIPTOR block. */
std::vector<std::string> lowered_fit(const FitMode &fm, int stage,
                                     std::vector<std::string> words) {
  if (words.size() < 3)
    return words;
  const std::string what = upper(words[1]);
  std::vector<std::string> parts;
  std::size_t from = 0;
  for (std::size_t dot; (dot = what.find('.', from)) != std::string::npos;
       from = dot + 1)
    parts.push_back(what.substr(from, dot - from));
  parts.push_back(what.substr(from));
  const auto shifted = [&](std::size_t by) {
    const std::string &list = words[2];
    std::vector<std::size_t> n;
    try {
      n = core::parse_indices_strict(list.substr(1, list.size() - 2));
    } catch (const std::exception &) {
      return list;
    }
    for (std::size_t &i : n)
      i += by;
    return "(" + index_list(n) + ")";
  };
  if (parts.size() == 3 && parts[0].compare(0, 5, "STAGE") == 0) {
    if (parts[1] == "OBJECTIVE") {
      words[1] = parts[2];
    } else if (parts[1] == "SOLVER" && parts[2] == "RANK_TOL") {
      words[1] = "OALGO";
      words[2] = shifted(1);
    }
  } else if (parts.size() == 2 && parts[1] == "WDBFILE") {
    for (const DataView &d : fm.data) {
      if (d.id.empty() || upper(d.id) != parts[0])
        continue;
      for (int m : d.training_of) {
        if (m >= stage)
          continue;
        std::size_t base = 0;
        for (std::size_t t : fm.stages.at(m).training) {
          if (&fm.data[t] == &d)
            break;
          base += fm.data[t].files.size();
        }
        words[1] = "WDBFILE";
        words[2] = shifted(base);
        return words;
      }
    }
  }
  return words;
}

/* The stage @p number of the FITMODE block @p root, the tree as written,
 * as the parser of the stage of its strategy reads it: its lines and
 * blocks, without the TRAINING and VALIDATION lines that name its data and
 * the FORM line of its OBJECTIVE, which the resolver read; each FIT line
 * with its list of indices as one word, as the resolver read it, its words
 * lowered (lowered_fit()) and its text as written; and the run settings
 * directly in FITMODE that the parser reads (of the module, read by no fit:
 * WORKERS, PC_ISOLATION, DUMP, ...), each as written, but a key that the
 * stage restates; a line KEY NONE of the stage, which switches the value of
 * the run off there, is left out too. The lines keep their origins, in the
 * order of the file. */
ConfigNode stage_node(const ConfigNode &root, const FitMode &fm, int number,
                      const Registry &reg) {
  const std::string name = "STAGE" + std::to_string(number);
  ConfigNode node;
  for (const ConfigNode &b : root.blocks)
    if (b.name == name)
      node = b;
  node.name = name;
  if (node.origin.file.empty())
    node.origin = root.origin;
  std::vector<LogicalLine> lines;
  std::set<std::string> restated;
  for (LogicalLine l : node.lines) {
    const std::string key = upper(l.words.front());
    if (key == "TRAINING" || key == "VALIDATION")
      continue;
    if (key == "FIT") {
      for (const SettingLine &fit : fm.stages.at(number).fit)
        if (fit.source == Source::Line && same_origin(fit.origin, l.origin)) {
          l.words = {l.words.front()};
          l.words.insert(l.words.end(), fit.values.begin(), fit.values.end());
        }
      /* The text as the resolver read the line, the path as written, and
       * the words lowered, which the parser of the stage reads: a refusal
       * names the line as written. */
      const std::size_t lead = l.text.find_first_not_of(" \t");
      l.text = l.text.substr(0, lead == std::string::npos ? 0 : lead) +
               join(l.words, " ");
      l.words = lowered_fit(fm, number, l.words);
    }
    restated.insert(key);
    // KEY NONE: the stage does not take the value of the run, and the
    // parser of the stage reads no line of the key.
    const KeyEntry *restates = reg.key(key, "STAGE");
    if (restates && restates->restate && l.words.size() == 2 &&
        upper(l.words[1]) == "NONE")
      continue;
    lines.push_back(std::move(l));
  }
  for (ConfigNode &b : node.blocks)
    if (b.name == "OBJECTIVE")
      b.lines.erase(std::remove_if(b.lines.begin(), b.lines.end(),
                                   [](const LogicalLine &l) {
                                     return upper(l.words.front()) == "FORM";
                                   }),
                    b.lines.end());
  // The defaults of a stage around a fit (Registry::around), which the
  // completed block holds and the stage as written does not: its loss
  // terms, its algorithm and the settings that the algorithm takes with
  // it. Each is a line of the file of the stage at no line of it, read
  // before the lines of its block; a block that the stage does not write
  // is read after the lines of the stage.
  const StageView &view = fm.stages.at(number);
  if (view.inside > 0) {
    const CompletedBlock &completed = fm.completed.blocks[view.block];
    for (const char *name : {"OBJECTIVE", "SOLVER"}) {
      const CompletedBlock *b = completed.block(name);
      std::vector<LogicalLine> defaults;
      if (b)
        for (const SettingLine &l : b->lines) {
          if (l.source != Source::Default || l.key == "FORM")
            continue;
          LogicalLine line;
          line.words = {l.key};
          line.words.insert(line.words.end(), l.values.begin(),
                            l.values.end());
          line.text = join(line.words, " ");
          line.origin.file = node.origin.file;
          line.origin.included_by = node.origin.included_by;
          defaults.push_back(std::move(line));
        }
      if (defaults.empty())
        continue;
      ConfigNode *at = nullptr;
      for (ConfigNode &c : node.blocks)
        if (c.name == name)
          at = &c;
      if (!at) {
        ConfigNode c;
        c.name = name;
        c.origin = c.end = node.end.first != 0 ? node.end : node.origin;
        node.blocks.push_back(std::move(c));
        at = &node.blocks.back();
      }
      at->lines.insert(at->lines.begin(), defaults.begin(), defaults.end());
    }
  }
  for (const LogicalLine &l : root.lines) {
    const std::string key = upper(l.words.front());
    const KeyEntry *e = reg.key(key, root.name);
    if (e && e->module == Module::Solvers && e->context == Lowering::None &&
        e->kind == SettingKind::Run && !restated.count(key))
      lines.push_back(l);
  }
  std::stable_sort(lines.begin(), lines.end(),
                   [](const LogicalLine &a, const LogicalLine &b) {
                     return a.origin.first < b.origin.first;
                   });
  node.lines = std::move(lines);
  return node;
}

/* The refusals of a configuration with a FITMODE block of the command of
 * the blueprint task @p command, the trees @p trees of its parse and its
 * context @p configuration, before the block is resolved: a block of the
 * grammar at the top level of a file, outside FITMODE; a retired option of
 * its command line, which sets a key the file states (tadah train) or
 * names a file whose lines the block holds (--hpotarget of tadah analysis
 * check_bounds); a block out of its place; and a line of the
 * configuration's own files of a key that the block holds, or of a retired
 * key. Returns the FITMODE block. */
const ConfigNode &placed_fitmode(const std::vector<ConfigNode> &trees,
                                 const core::Context &configuration,
                                 const KeyProvenance *provenance,
                                 const Registry &registry,
                                 const std::string &command) {
  // A block of the grammar at the top level of a file, outside FITMODE.
  const ConfigNode *fitmode = nullptr;
  for (const ConfigNode &tree : trees)
    if (!fitmode && tree.name == "FITMODE")
      fitmode = &tree;
  {
    std::vector<std::string> outside;
    for (const ConfigNode &tree : trees) {
      if (tree.name == "FITMODE")
        continue;
      const BlockEntry *entry = registry.block(tree.name);
      std::vector<std::string> to;
      if (entry && !entry->parents.empty() &&
          entry->parents.front() != "FITMODE") {
        const BlockEntry *home = registry.block(entry->parents.front());
        to = {home && home->numbered ? home->name + "1"
                                     : entry->parents.front()};
      }
      const std::vector<std::string> lines{tree.name, "its lines",
                                           "END" + tree.name};
      std::string place;
      if (fitmode) {
        place = Wording(*fitmode, nullptr, registry).place(to, lines);
      } else {
        std::vector<std::string> all{"FITMODE"};
        all.insert(all.end(), to.begin(), to.end());
        all.insert(all.end(), lines.begin(), lines.end());
        for (std::size_t k = to.size(); k-- > 0;)
          all.push_back("END" + to[k]);
        all.push_back("ENDFITMODE");
        place = "the lines " + join(all, ", ") + " at the top level of " +
                tree.origin.file;
      }
      outside.push_back(
          tree.name + " on " + tree.origin.text() +
          " stands outside FITMODE, and " + article(tree.name) + " " +
          tree.name + " block stands " +
          parents_words(registry, entry ? entry->parents
                                        : std::vector<std::string>()) +
          ": " + place);
    }
    throw_all(outside);
  }
  const ConfigNode &root = *fitmode;
  Wording words(root, nullptr, registry);
  const std::string stage = "STAGE1";
  const std::string file = root.origin.file;

  // A retired option of the command line, which sets a key the file
  // states: with the place of its line; or names a file whose lines the
  // block holds: with the place of those lines.
  std::vector<std::string> refused;
  if (provenance)
    for (const auto &option : command_options(command)) {
      const std::string &key = option.first;
      const core::BlueprintKey *retired = retired_task_option(command, key);
      if (!retired ||
          provenance->origin(key).kind != KeyOrigin::Kind::CommandLine)
        continue;
      const std::string line =
          key + " " + join(configuration(key), " ");
      std::string place = words.file_place(key, configuration(key));
      if (place.empty()) {
        if (const KeyEntry *e = any_key(registry, key))
          place = words.place(words.home(*e, stage), {line});
        else
          place = "the line " + line + " at the top level of " + file +
                  ", outside FITMODE";
      }
      refused.push_back(retired_task_option_text(command, *retired, place));
    }
  throw_all(refused);

  // A block out of its place. A retired block of a target file is refused
  // by its name when the block is resolved: the blocks inside one whose
  // lines are read as those of a SOLVER block (RetiredEntry::as_solver)
  // stand as in a SOLVER block, and those inside another are not read.
  const std::function<void(const ConfigNode &, const std::string &,
                           std::vector<std::string> &)>
      walk = [&](const ConfigNode &node, const std::string &as,
                 std::vector<std::string> &path) {
        for (const ConfigNode &b : node.blocks) {
          if (const RetiredEntry *r = registry.retired_name(b.name, as)) {
            if (!r->opens_in.empty() && r->as_solver) {
              path.push_back(b.name);
              walk(b, "SOLVER", path);
              path.pop_back();
            }
            if (!r->opens_in.empty())
              continue;
          }
          const std::string text = words.misplaced(b, path, as);
          if (!text.empty()) {
            refused.push_back(text);
            continue;
          }
          path.push_back(b.name);
          walk(b, b.name, path);
          path.pop_back();
        }
      };
  for (const ConfigNode &tree : trees) {
    std::vector<std::string> path;
    walk(tree, tree.name, path);
  }
  throw_all(refused);

  // The configuration's own lines of a key that the block holds, and of a
  // retired key; a potential's lines are its record of the fit that wrote
  // it, which reach no stage.
  {
    // The line FIX WEIGHTS of the FIXINDEX and FIXWEIGHT lines.
    if (configuration.has_stored("FIXINDEX"))
      words.fix_line = fix_weights_line(
          configuration("FIXINDEX"), configuration.has_stored("FIXWEIGHT")
                                         ? configuration("FIXWEIGHT")
                                         : std::vector<std::string>());
    std::vector<std::string> keys;
    for (const KeyEntry &e : registry.keys)
      if (e.kind != SettingKind::None &&
          std::find(keys.begin(), keys.end(), e.name) == keys.end())
        keys.push_back(e.name);
    // And HPOTARGET and VALIDATION, which named the files of a nested fit
    // of the retired command (Wording::retired_file()).
    for (const char *k : {"OALGO", "FIXINDEX", "FIXWEIGHT", "MODEL",
                          "HPOTARGET", "VALIDATION"})
      keys.push_back(k);
    bool fix_named = false;
    // The refusals by file and line.
    std::vector<std::pair<std::pair<std::string, std::size_t>, std::string>>
        found;
    for (const std::string &key : keys) {
      // The lines of the file, also of a key that an option replaced (-o,
      // -v), with the values the option replaced.
      const bool replaced =
          provenance &&
          provenance->origin(key).kind == KeyOrigin::Kind::CommandLine;
      const std::vector<core::KeyLine> lines =
          provenance ? provenance->file_key_lines(key)
                     : configuration.key_lines(key);
      const std::vector<std::string> all =
          replaced ? provenance->origin(key).overridden
          : configuration.has_stored(key) ? configuration(key)
                                          : std::vector<std::string>();
      std::size_t offset = 0;
      for (const core::KeyLine &l : lines) {
        const std::vector<std::string> values(
            all.begin() + std::min(offset, all.size()),
            all.begin() + std::min(offset + l.values, all.size()));
        offset += l.values;
        if (l.potential)
          continue;
        if (key == "MODEL" && values.size() < 3)
          continue;
        if ((key == "FIXINDEX" || key == "FIXWEIGHT") && fix_named)
          continue;
        const std::string head =
            "Key " + key + " on " + l.where + " is not accepted here: ";
        std::string text;
        const std::pair<std::string, std::size_t> at{l.source, l.line};
        if (words.retired_file(key, values, text)) {
          found.push_back({at, head + text});
          continue;
        }
        if (words.retired(key, values, stage, text)) {
          fix_named = fix_named || key == "FIXINDEX" || key == "FIXWEIGHT";
          found.push_back({at, head + text});
          continue;
        }
        if (const KeyEntry *e = any_key(registry, key))
          found.push_back(
              {at, head + "the configuration has a FITMODE block, and " +
                       words.setting_text(*e, key + " " + join(values, " "),
                                          stage)});
      }
    }
    std::stable_sort(found.begin(), found.end(),
                     [](const auto &a, const auto &b) {
                       return a.first < b.first;
                     });
    for (const auto &f : found)
      refused.push_back(f.second);
  }
  throw_all(refused);
  return root;
}

/* Refuses what the resolver found in @p fm, worded by @p texts, but each
 * issue that @p unread selects: each issue once, the layout of the DATA
 * blocks once, and no END line of a line that opened no block (STAGE 1,
 * ENDSTAGE 1). */
void refuse_issues(const FitMode &fm, const Wording &texts,
                   const std::function<bool(const Issue &)> &unread) {
  std::vector<std::string> refused;
  bool layout = false;
  std::set<std::pair<std::string, std::string>> unknown;
  for (const Issue &issue : fm.issues) {
    if (unread(issue))
      continue;
    const bool of_layout = issue.code == Issue::Code::MissingId ||
                           issue.code == Issue::Code::TrainingNotNamed ||
                           issue.code == Issue::Code::NoValidationData;
    if (of_layout && layout)
      continue;
    if (issue.code == Issue::Code::UnknownKey) {
      if (issue.key.compare(0, 3, "END") == 0 &&
          unknown.count({issue.block, issue.key.substr(3)}))
        continue;
      unknown.insert({issue.block, issue.key});
    }
    layout = layout || of_layout;
    refused.push_back(texts.issue_text(issue));
  }
  throw_all(refused);
}

}  // namespace

core::BlockNames train_block_names(const Registry &registry) {
  const auto reason_of = [&registry](const std::string &name) {
    // A block that names itself with an ID line gets the line to write.
    const bool takes_id = registry.key("ID", name) != nullptr;
    return core::BlockNames::ValueReason(
        [name, takes_id](const std::vector<std::string> &values) {
          std::string text = name + " opens a block and takes no value "
                                    "(unexpected '" +
                             join(values, " ") + "')";
          if (takes_id && values.size() == 1)
            text += "; the line ID " + values.front() +
                    " inside the block names it";
          return text;
        });
  };
  core::BlockNames names = block_names(registry, reason_of);
  // Each block inside FITMODE opens in every block inside FITMODE too, and
  // at the top level of a file, so that one out of its place is refused by
  // its name, not by its END line.
  std::vector<std::string> inside{std::string()};
  for (const BlockEntry &b : registry.blocks)
    for (const std::string &n : opened_names(registry, b))
      inside.push_back(n);
  for (const BlockEntry &b : registry.blocks) {
    if (b.parents == std::vector<std::string>{"ROOT"})
      continue;
    for (const std::string &n : opened_names(registry, b))
      names.add(n, inside, reason_of(n));
  }
  // A retired block of a target file opens where that file opened it
  // (RetiredEntry::opens_in), on a line of its name alone, so that it is
  // refused once, by its name; a line of the name with values is a line,
  // refused by the resolver with the text of the name. The blocks inside
  // FITMODE and the other retired blocks open in it, so that its END line
  // closes it.
  std::vector<std::string> retired;
  for (const RetiredEntry &r : registry.retired)
    if (!r.opens_in.empty())
      retired.push_back(upper(r.name));
  for (const RetiredEntry &r : registry.retired) {
    if (r.opens_in.empty())
      continue;
    std::vector<std::string> within = retired;
    for (const std::string &p : r.opens_in) {
      const BlockEntry *b = registry.block(p);
      if (b)
        for (const std::string &n : opened_names(registry, *b))
          within.push_back(n);
      else
        within.push_back(upper(p));
    }
    names.add(r.name, within, core::BlockNames::ValueReason());
    if (r.end_optional)
      names.set_end_optional(r.name);
  }
  for (const BlockEntry &b : registry.blocks) {
    if (b.parents == std::vector<std::string>{"ROOT"} || retired.empty())
      continue;
    for (const std::string &n : opened_names(registry, b))
      names.add(n, retired, reason_of(n));
  }
  // A key of the block at the top level: its kind and where it stands.
  names.set_key_reason([registry](const std::string &key) {
    // A numbered block of a number that no strategy has (STAGE3): the
    // stages of each strategy.
    for (const BlockEntry &b : registry.blocks) {
      if (!b.numbered || key.size() <= b.name.size() ||
          key.compare(0, b.name.size(), b.name) != 0 ||
          !std::all_of(key.begin() + b.name.size(), key.end(), [](char c) {
            return std::isdigit(static_cast<unsigned char>(c));
          }))
        continue;
      std::vector<std::string> each;
      for (const StrategyEntry &s : registry.strategies) {
        std::vector<std::string> stages;
        for (int n = 1; n <= s.stages; ++n)
          stages.push_back(b.name + std::to_string(n));
        each.push_back("STRATEGY " + s.name + " has " +
                       (s.stages == 1 ? std::string("one stage, ")
                                      : std::to_string(s.stages) +
                                            " stages, ") +
                       listing(stages));
      }
      return "no strategy has " + article(key) + " " + key + " block: " +
             join(each, "; ") + "; a stage block stands directly in "
             "FITMODE";
    }
    const KeyEntry *e = any_key(registry, key);
    if (!e)
      return std::string();
    const std::string block = e->blocks.empty() ? "" : e->blocks.front();
    const BlockEntry *b = registry.block(block);
    std::string where = "directly in FITMODE";
    if (b && b->numbered)
      where = "in a stage inside FITMODE";
    else if (b && b->parents == std::vector<std::string>{"FITMODE"})
      where = "in " + article(block) + " " + block + " block inside FITMODE";
    else if (b && block != "FITMODE")
      where = "in the " + block + " block of a stage inside FITMODE";
    if (e->kind == SettingKind::None)
      return article(e->name) + " " + e->name + " line stands " + where;
    return e->name + " is " + kind_words(e->kind) + ", and its line stands " +
           where;
  });
  return names;
}

TrainingRecord fitmode_record(const CompletedBlock &completed) {
  TrainingRecord record;
  record_lines(completed, 0, record.lines);
  return record;
}

FitModeRun fitmode_input(const std::vector<ConfigNode> &trees,
                         const core::Context &configuration,
                         const KeyProvenance *provenance,
                         const Registry &registry) {
  if (trees.empty())
    throw std::invalid_argument("fitmode_input");
  const ConfigNode &root =
      placed_fitmode(trees, configuration, provenance, registry, "TRAIN");
  FitMode fm = resolve(trees, configuration, registry);
  Wording texts(root, &fm, registry);

  // A strategy of the grammar that this program does not run.
  if (!fm.strategy.empty()) {
    std::string not_built;
    if (!runs_strategy(registry, fm.strategy, not_built)) {
      std::vector<std::string> run;
      for (const StrategyEntry &s : registry.strategies) {
        std::string ignored;
        if (runs_strategy(registry, s.name, ignored))
          run.push_back("STRATEGY " + s.name);
      }
      const SettingLine *line = fm.completed.line("STRATEGY");
      const std::string head =
          line && line->source == Source::Line
              ? "Key STRATEGY on " + line->origin.text() +
                    " is not accepted here: "
              : "tadah train: ";
      throw std::runtime_error(
          head + (not_built.empty()
                      ? "STRATEGY " + fm.strategy +
                            " is no strategy that tadah train runs; it runs " +
                            listing(run, " or ")
                      : not_built));
    }
  }

  // What the resolver finds.
  refuse_issues(fm, texts, [](const Issue &) { return false; });

  // A file that is training data of one stage and validation data of
  // another, through two DATA blocks: in a nest a file has one role, as
  // every strategy of today nests its stages (one block of both roles is
  // an issue of the resolver). Each such file, by the rule of a dataset
  // listed twice, with the DBFILE lines of both blocks.
  {
    struct Entry {
      std::string file;
      LineOrigin line;  // its DBFILE line
      std::size_t block;
      int stage;
    };
    const auto entries = [&](bool training) {
      std::vector<Entry> out;
      for (std::size_t d = 0; d < fm.data.size(); ++d) {
        const std::vector<int> &stages = training
                                             ? fm.data[d].training_of
                                             : fm.data[d].validation_of;
        if (stages.empty())
          continue;
        const CompletedBlock &block = fm.completed.blocks[fm.data[d].block];
        for (const SettingLine &line : block.lines)
          if (line.key == "DBFILE")
            for (const std::string &file : line.values)
              out.push_back({file, line.origin, d, stages.front()});
      }
      return out;
    };
    const std::vector<Entry> training = entries(true),
                             validation = entries(false);
    std::vector<std::string> refused;
    for (const Entry &t : training)
      for (const Entry &v : validation)
        if (t.block != v.block && same_dataset(t.file, v.file))
          refused.push_back(
              "tadah train: " + t.file + " is training data of stage " +
              std::to_string(t.stage) + " (DBFILE on " + t.line.text() +
              ") and validation data of stage " + std::to_string(v.stage) +
              (v.file == t.file ? std::string() : " as " + v.file) +
              " (DBFILE on " + v.line.text() +
              "); in a nest a file has one role. The DBFILE line of one of "
              "the two blocks names other data");
    throw_all(refused);
  }

  // A dataset that the DATA blocks of a VALIDATION line list twice would
  // count twice in the average over the validation datasets of every
  // validation metric, as one of a validation configuration would.
  for (const auto &stage : fm.stages) {
    std::vector<std::string> files, of_block;
    for (std::size_t d : stage.second.validation)
      for (const std::string &f : fm.data[d].files) {
        files.push_back(f);
        of_block.push_back(fm.data[d].id);
      }
    const auto twice = repeated_dataset(files);
    const SettingLine *line =
        fm.completed.blocks[stage.second.block].line("VALIDATION");
    if (!twice || !line)
      continue;
    const std::size_t i = twice->first, j = twice->second;
    const std::string blocks =
        of_block[i] == of_block[j]
            ? "both of the block " + of_block[i]
            : "of the blocks " + of_block[i] + " and " + of_block[j];
    throw std::runtime_error(
        "Key VALIDATION on " + line->origin.text() +
        " is not accepted here: the DATA blocks it names list one dataset "
        "twice: entry " + std::to_string(i + 1) + " (" + files[i] +
        ") and entry " + std::to_string(j + 1) + " (" + files[j] + "), " +
        blocks + ", are one file, so it would count twice in the average "
        "over the validation datasets of every validation metric. Each "
        "dataset is listed once, and indexed PC_ERMSE (i) and PC_FRMSE (i) "
        "lines weight the datasets");
  }

  // The ESHIFT of the run: given, or derived once from the training data;
  // the conflicts of its lines.
  const EshiftLines eshift(fm);
  throw_all(eshift_refusals(fm, eshift));

  // The options -o and -v are the lines of OUTFILE and VERBOSE; the default
  // OUTFILE is the registry's, pot_<strategy>.tadah.
  for (SettingLine &line : fm.completed.lines) {
    if (line.key != "OUTFILE" && line.key != "VERBOSE")
      continue;
    if (provenance &&
        provenance->origin(line.key).kind == KeyOrigin::Kind::CommandLine) {
      line.values = configuration(line.key);
      line.source = Source::Option;
      line.origin = LineOrigin();
    }
  }
  // The output is no file that the run reads: the configuration, the files
  // of its CONFIG and SETFL lines, the datasets of its DATA blocks, which a
  // stage reads each (a block that none reads is refused above). A new
  // output can be created, for either strategy, before any dataset is read.
  if (const SettingLine *out = fm.completed.line("OUTFILE")) {
    std::vector<FileRead> reads =
        configuration_reads(configuration, provenance, false);
    for (const DataView &data : fm.data)
      for (const SettingLine &line : fm.completed.blocks[data.block].lines)
        if (line.key == "DBFILE")
          for (const std::string &file : line.values)
            reads.push_back({file, "DBFILE on " + line.origin.text()});
    require_output_not_read(out->values.front(), reads,
                            outfile_line(provenance, true));
    require_output_creatable(out->values.front());
  }

  FitModeRun run;
  run.strategy = fm.strategy;
  RunInput &input = run.input;
  input.provenance = provenance;
  input.context = stage_context(fm, 1, registry);
  // The run settings that the loader of the data reads.
  for (const char *key : {"ESHIFT_ATOM", "ESHIFT_DBATOM"})
    if (const SettingLine *line = fm.completed.line(key))
      for (const std::string &v : line->values)
        input.context.add<std::string>(key, v);
  // The lines of a potential that the configuration includes which the run
  // does not read, named with the place of the run's own in the block.
  BlockEshift given;
  if (eshift.own)
    given.line = eshift.own->where;
  else if (eshift.potential)
    given.potential = eshift.potential->source;
  if (provenance)
    input.ignored_lines_warning =
        ignored_potential_lines(fm, texts, registry, *provenance, given);
  // A derivation: the loader refuses one that the training data do not
  // determine, naming its line. It replaces the ESHIFT of an included
  // potential (the refusals above leave no line of the configuration's own
  // beside it), with a WARNING that names both sets of values.
  if (!eshift.derivations.empty()) {
    const SettingLine &d = eshift.derivations.front();
    input.derivation.line = toggle_words(d) + " on " + d.origin.text();
    if (eshift.potential && input.context.has_stored("ESHIFT")) {
      input.derivation.potential = eshift.potential->source;
      input.derivation.replaced = input.context("ESHIFT");
      input.context.remove("ESHIFT");
    }
  }
  // The DATA blocks of stage 1, in the order of its TRAINING line, each
  // with its filters and its ZERO_COM_FORCE; then those that the other
  // stages read as validation data, each in the order of its VALIDATION
  // line, with its filters (ZERO_COM_FORCE acts on training data alone).
  const StageView &view = fm.stages.at(1);
  input.held_warning = held_warning(view, fm.architecture);
  for (std::size_t d : view.training)
    input.data.push_back(data_block(fm, d, true));
  for (const auto &stage : fm.stages)
    if (stage.first != 1)
      for (std::size_t d : stage.second.validation)
        input.data.push_back(data_block(fm, d, false));
  // The stage that a strategy of two stages searches, stage 2, by its lines
  // as written.
  if (fm.stages.count(2))
    input.stage = stage_node(root, fm, 2, registry);
  input.record = fitmode_record(fm.completed);
  input.fitmode = std::make_shared<const FitMode>(std::move(fm));
  return run;
}

FitModeReading fitmode_reading(const std::vector<ConfigNode> &trees,
                               const core::Context &configuration,
                               const KeyProvenance *provenance,
                               const std::string &command,
                               const Registry &registry) {
  if (trees.empty())
    throw std::invalid_argument("fitmode_reading");
  const ConfigNode &root =
      placed_fitmode(trees, configuration, provenance, registry, command);
  FitMode fm = resolve(trees, configuration, registry);

  // The OBJECTIVE and SOLVER blocks of a stage other than STAGE1, as
  // written: an issue within such a block, or of the algorithm of such a
  // stage, is not refused.
  const auto around = [&](const std::string &name) {
    const BlockEntry *entry = registry.block(name);
    return entry && entry->numbered && name != entry->name &&
           name != entry->name + "1";
  };
  std::vector<std::pair<LineOrigin, LineOrigin>> unread_blocks;
  for (const ConfigNode &stage : root.blocks)
    if (around(stage.name))
      for (const ConfigNode &b : stage.blocks)
        if (b.name == "OBJECTIVE" || b.name == "SOLVER")
          unread_blocks.emplace_back(b.origin, b.end);
  const auto unread = [&](const Issue &issue) {
    // The algorithm and the default loss of such a stage.
    if ((issue.code == Issue::Code::NoAlgorithm ||
         issue.code == Issue::Code::NoValidationData ||
         issue.code == Issue::Code::ScaleOfAnotherUnit ||
         issue.code == Issue::Code::NothingFitted) &&
        around(issue.block))
      return true;
    const LineOrigin &at = issue.origin;
    return std::any_of(unread_blocks.begin(), unread_blocks.end(),
                       [&](const std::pair<LineOrigin, LineOrigin> &b) {
                         return !at.file.empty() && at.file == b.first.file &&
                                at.first >= b.first.first &&
                                at.last <= b.second.last;
                       });
  };
  refuse_issues(fm, Wording(root, &fm, registry), unread);
  fm.issues.clear();

  // The option -v is the line of VERBOSE, as for tadah train: the context
  // of stage 1 sets the level of the log from it.
  if (provenance &&
      provenance->origin("VERBOSE").kind == KeyOrigin::Kind::CommandLine)
    for (SettingLine &line : fm.completed.lines)
      if (line.key == "VERBOSE") {
        line.values = configuration("VERBOSE");
        line.source = Source::Option;
        line.origin = LineOrigin();
      }

  FitModeReading out;
  out.context = stage_context(fm, 1, registry);
  // The FIT lines with bounds of each stage, lowered, in the order of the
  // file.
  out.bounds.file = root.origin.file;
  out.bounds.included_by = root.origin.included_by;
  out.bounds.fitmode = true;
  for (const auto &stage : fm.stages)
    for (const LogicalLine &l :
         stage_node(root, fm, stage.first, registry).lines)
      if (upper(l.words.front()) == "FIT" && l.words.size() > 2)
        out.bounds.lines.push_back(l);
  std::stable_sort(out.bounds.lines.begin(), out.bounds.lines.end(),
                   [](const LogicalLine &a, const LogicalLine &b) {
                     return a.origin.first < b.origin.first;
                   });
  // The training data, each block once.
  std::set<std::size_t> taken;
  for (const auto &stage : fm.stages)
    for (std::size_t d : stage.second.training)
      if (taken.insert(d).second)
        out.training.insert(out.training.end(), fm.data[d].files.begin(),
                            fm.data[d].files.end());
  out.fitmode = std::move(fm);
  return out;
}

std::string retired_target_text(const std::string &replacement) {
  return "HPOTARGET is retired. Replaced by: " + replacement;
}

std::string no_training_line(const FitMode &fitmode) {
  for (const DataView &d : fitmode.data)
    if (!d.training_of.empty())
      return std::string();
  for (const auto &s : fitmode.stages)
    if (s.second.no_training) {
      const SettingLine *line =
          fitmode.completed.blocks[s.second.block].line("TRAINING");
      return "TRAINING NONE" +
             (line ? " on " + line->origin.text() : std::string());
    }
  return std::string();
}

std::string unheld_refusal(const FitMode &fitmode, std::size_t linear) {
  for (const auto &s : fitmode.stages) {
    const StageView &view = s.second;
    if (!view.no_training)
      continue;
    std::set<std::size_t> held;
    for (const SettingLine &line : view.fix) {
      if (upper(line.values.front()) == "LINEAR") {
        for (std::size_t i = 1; i <= fitmode.architecture.size("WEIGHTS"); ++i)
          held.insert(i);
      } else {
        const std::string &list = line.values[1];
        for (std::size_t i :
             core::parse_indices_strict(list.substr(1, list.size() - 2)))
          held.insert(i);
      }
    }
    std::vector<std::size_t> by_lines, rest;
    for (std::size_t i = 1; i <= linear; ++i)
      (held.count(i) ? by_lines : rest).push_back(i);
    if (rest.empty())
      continue;
    const std::string stage = "STAGE" + std::to_string(s.first);
    const SettingLine *line =
        fitmode.completed.blocks[view.block].line("TRAINING");
    return "Key TRAINING on " +
           (line ? line->origin.text() : std::string()) +
           " is not accepted here: " + stage_words(stage) +
           " reads no training data, and the FIX lines of " + stage +
           " hold " +
           (by_lines.empty() ? std::string("none")
                             : "WEIGHTS (" + index_list(by_lines) + ")") +
           " of its " + std::to_string(linear) +
           " linear parameters, so it would fit WEIGHTS (" + index_list(rest) +
           ") to none; a FIX line holds them";
  }
  return std::string();
}

std::string fix_linear_refusal(const FitMode &fitmode, std::size_t linear) {
  // A FIX WEIGHTS line that lists a number past the last linear parameter.
  for (const auto &s : fitmode.stages)
    for (const SettingLine &line : s.second.fix) {
      if (line.values.size() < 2 || upper(line.values.front()) != "WEIGHTS")
        continue;
      const std::string &list = line.values[1];
      std::vector<std::size_t> past;
      try {
        for (std::size_t i :
             core::parse_indices_strict(list.substr(1, list.size() - 2)))
          if (i > linear)
            past.push_back(i);
      } catch (const std::exception &) {
        continue;
      }
      if (past.empty())
        continue;
      return "Key FIX on " + line.origin.text() +
             " is not accepted here: FIX WEIGHTS " + list + " names WEIGHTS (" +
             index_list(past) + "), and the model has " +
             std::to_string(linear) + " linear parameter" +
             (linear == 1 ? "" : "s") + ", WEIGHTS (" +
             (linear == 1 ? std::string("1") : "1-" + std::to_string(linear)) +
             ")";
    }
  const core::Context &arch = fitmode.architecture;
  if (!arch.has_stored("WEIGHTS") || arch.size("WEIGHTS") == linear)
    return std::string();
  std::vector<std::string> lines;
  for (const core::KeyLine &l : arch.key_lines("WEIGHTS"))
    if (l.values > 0)
      lines.push_back(l.where);
  const std::string n = std::to_string(linear);
  const std::string given =
      "WEIGHTS" + (lines.empty() ? std::string() : " on " + listing(lines)) +
      (lines.size() > 1 ? " give " : " gives ") +
      std::to_string(arch.size("WEIGHTS")) + " values";
  const std::string remedy =
      "; a WEIGHTS line of " + n + " values gives one for each";
  // FIX LINEAR, and FIX WEIGHTS with a list and no values, take their
  // values from WEIGHTS; FIX WEIGHTS with values does not.
  for (const auto &s : fitmode.stages)
    for (const SettingLine &line : s.second.fix) {
      if (line.values.empty())
        continue;
      const std::string head =
          "Key FIX on " + line.origin.text() + " is not accepted here: ";
      const std::string what = upper(line.values.front());
      if (what == "LINEAR")
        return head + "FIX LINEAR holds each of the " + n +
               " linear parameters of the model at its value in WEIGHTS, "
               "and " + given + remedy;
      if (what == "WEIGHTS" && line.values.size() == 2)
        return head + "FIX WEIGHTS " + line.values[1] +
               " holds each linear parameter it lists at its value in "
               "WEIGHTS, and " + given + " for the " + n +
               " linear parameters of the model" + remedy;
    }
  return std::string();
}

std::string fix_lines_text(const FitMode &fitmode, int stage) {
  const auto found = fitmode.stages.find(stage);
  return found == fitmode.stages.end()
             ? std::string()
             : listing(fix_line_names(found->second));
}

std::string evidence_intercepts_refusal(
    const FitMode &fitmode, const std::vector<std::size_t> &intercepts) {
  const auto stage = fitmode.stages.find(1);
  if (intercepts.empty() || stage == fitmode.stages.end() ||
      upper(stage->second.algo) != "SVD_EVIDENCE")
    return std::string();
  const StageView &view = stage->second;
  const bool one = intercepts.size() == 1;
  const std::string list = "WEIGHTS (" + index_list(intercepts) + ")";
  const std::string alike =
      "penalises every linear parameter alike, also " +
      (one ? std::string("the intercept")
           : "the " + std::to_string(intercepts.size()) + " intercepts") +
      " of BIAS true, " + list +
      ", which the penalty of every other algorithm leaves out";
  const CompletedBlock &block = fitmode.completed.blocks[view.block];
  const CompletedBlock *solver = block.block("SOLVER");
  const SettingLine *algo = solver ? solver->line("ALGO") : nullptr;
  const bool written = algo && algo->source == Source::Line;
  // FIT LAMBDA: the evidence approximation, or the cross-validation of
  // LAMBDA_CRITERION, fits LAMBDA. With the line ALGO SVD_EVIDENCE written,
  // a LAMBDA above 0 needs that line left out.
  const SettingLine *criterion =
      solver ? solver->line("LAMBDA_CRITERION") : nullptr;
  const std::string method = models::lambda_method_text(
      criterion && !criterion->values.empty()
          ? models::lambda_criterion_of(criterion->values.front())
          : models::LambdaCriterion::Evidence);
  for (const SettingLine &line : view.fit)
    if (line.values.size() == 1 && upper(line.values.front()) == "LAMBDA")
      return "Key FIT on " + line.origin.text() +
             " is not accepted here: FIT LAMBDA fits LAMBDA " + method +
             " with TADAH:SVD_EVIDENCE, which " + alike +
             ". FIT LAMBDA needs BIAS false, or the line "
             "FIX " + list + (one ? " with its value" : " with their values") +
             " in STAGE1; with BIAS true, " +
             (written ? "the line LAMBDA in the OBJECTIVE block of STAGE1 "
                        "takes the place of FIT LAMBDA: LAMBDA 0, or a "
                        "value above 0 without the line ALGO " +
                            algo->values.front() + " on " +
                            algo->origin.text()
                      : std::string("the line LAMBDA with a value of 0 or "
                                    "more, in the OBJECTIVE block of STAGE1, "
                                    "takes the place of FIT LAMBDA"));
  // ALGO SVD_EVIDENCE with a LAMBDA line other than 0.
  const CompletedBlock *objective = block.block("OBJECTIVE");
  const SettingLine *lambda = objective ? objective->line("LAMBDA") : nullptr;
  double value = 0.0;
  if (!lambda || lambda->values.empty() ||
      !core::parse_decimal_finite(lambda->values.front(), value) ||
      value == 0.0)
    return std::string();
  const SettingLine &at = written ? *algo : *lambda;
  return "Key " + at.key + " on " + at.origin.text() +
         " is not accepted here: TADAH:SVD_EVIDENCE " + alike +
         ", so with BIAS true it takes LAMBDA 0 alone; TADAH:SVD, TADAH:QR or "
         "TADAH:CHOLESKY fits with LAMBDA " + lambda->values.front();
}

std::string ranks_refusal(const FitMode &fitmode, int ranks,
                          const Registry &registry) {
  if (ranks <= 1 || fitmode.stages.empty())
    return std::string();
  // The outermost stage: those inside it are executed in the evaluations
  // of each rank.
  const StageView &view = fitmode.stages.rbegin()->second;
  const AlgorithmEntry *algorithm = registry.algorithm(view.lib, view.algo);
  const std::string solver = algorithm ? algorithm->lib + ":" + algorithm->name
                                       : view.lib + ":" + view.algo;
  // The first line or block of its SOLVER with which it runs on one rank.
  std::string with;
  if (const CompletedBlock *block =
          fitmode.completed.blocks[view.block].block("SOLVER"))
    for (const std::string &name : registry.one_rank) {
      const SettingLine *line = block->line(name);
      const CompletedBlock *inner = block->block(name);
      if (line && line->source == Source::Line)
        with = name + " on " + line->origin.text();
      else if (inner && inner->source == Source::Line)
        with = name + " on " + inner->origin.text();
      if (!with.empty())
        break;
    }
  const std::vector<std::string> &several = registry.rank_algorithms;
  if (with.empty() &&
      std::find(several.begin(), several.end(), solver) != several.end())
    return std::string();
  const std::string head = "tadah train: this run is on " +
                           std::to_string(ranks) +
                           " MPI ranks, and the solver of stage " +
                           std::to_string(view.number) + ", " + solver +
                           (with.empty() ? "" : " with " + with) +
                           ", uses one";
  if (several.empty())
    return head + "; every run is started on one rank";
  return head + ". " + listing(several) +
         (several.size() == 1 ? " uses" : " use") + " several ranks" +
         (with.empty() ? std::string()
                       : " in a SOLVER block without " +
                             listing(registry.one_rank, " or ")) +
         "; every other run is started on one rank";
}

}  // namespace fit
}  // namespace mlip
}  // namespace tadah
