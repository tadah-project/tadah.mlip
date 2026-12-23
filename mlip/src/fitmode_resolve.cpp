// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fit/resolve.h>

#include <tadah/core/number_format.h>
#include <tadah/core/utils.h>
#include <tadah/mlip/weight_provisioning.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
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

/** The solver setting whose value stage_context() gives a fit as the
 *  second value of OALGO, the rank threshold (linear_fit_terms()). */
const char *const kRankTol = "RANK_TOL";

std::string upper(const std::string &s) { return core::to_upper(s); }

std::string lower(std::string s) {
  for (char &c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool contains(const std::vector<std::string> &names, const std::string &name) {
  return std::find(names.begin(), names.end(), name) != names.end();
}

/** Whether the word @p word of a line names the key of @p entry: in any
 *  letter case, as the registry names some keys in mixed case (PC_ErRMSE). */
bool names_key(const std::string &word, const KeyEntry &entry) {
  return upper(word) == upper(entry.name);
}

/** A whole number as decimal digits without leading zeros ("0" for zero),
 *  and its sign: compared exactly, whatever its size. */
struct Whole {
  bool negative = false;
  std::string digits;
};

/** Reads @p text as decimal digits, after a sign where @p sign allows one;
 *  false for anything else. */
bool read_whole(const std::string &text, bool sign, Whole &out) {
  std::size_t at = 0;
  out.negative = false;
  if (sign && !text.empty() && (text[0] == '+' || text[0] == '-')) {
    out.negative = text[0] == '-';
    at = 1;
  }
  if (at == text.size())
    return false;
  for (std::size_t i = at; i < text.size(); ++i)
    if (!std::isdigit(static_cast<unsigned char>(text[i])))
      return false;
  const std::size_t first = text.find_first_not_of('0', at);
  out.digits = first == std::string::npos ? "0" : text.substr(first);
  out.negative = out.negative && out.digits != "0";
  return true;
}

/** The whole number of a bound of the registry, which holds one. */
Whole whole(double bound) {
  Whole w;
  read_whole(std::to_string(static_cast<long long>(bound)), true, w);
  return w;
}

/** Below 0, 0 or above 0 as @p a is below, equal to or above @p b. */
int compare(const Whole &a, const Whole &b) {
  if (a.negative != b.negative)
    return a.negative ? -1 : 1;
  int magnitude = a.digits.size() == b.digits.size()
                      ? a.digits.compare(b.digits)
                      : (a.digits.size() < b.digits.size() ? -1 : 1);
  magnitude = magnitude < 0 ? -1 : (magnitude > 0 ? 1 : 0);
  return a.negative ? -magnitude : magnitude;
}

/** Whether @p w lies within the bounds of @p form, outside its excluded
 *  values, and within [@p low, @p high] (empty digits: no such limit). */
bool whole_within(const ValueForm &form, const Whole &w, const Whole &low,
                  const Whole &high) {
  if (!low.digits.empty() && compare(w, low) < 0)
    return false;
  if (!high.digits.empty() && compare(w, high) > 0)
    return false;
  if (form.has_min) {
    const int c = compare(w, whole(form.min));
    if (c < 0 || (form.min_open && c == 0))
      return false;
  }
  if (form.has_max) {
    const int c = compare(w, whole(form.max));
    if (c > 0 || (form.max_open && c == 0))
      return false;
  }
  for (double x : form.excluded)
    if (compare(w, whole(x)) == 0)
      return false;
  return true;
}

/** Whether @p text is a sign, digits, a fraction of digits after a point
 *  and an exponent: the syntax of ValueType::Number. */
bool number_syntax(const std::string &text) {
  std::size_t at = 0;
  const auto digits = [&](bool sign) {
    if (sign && at < text.size() && (text[at] == '+' || text[at] == '-'))
      ++at;
    const std::size_t from = at;
    while (at < text.size() &&
           std::isdigit(static_cast<unsigned char>(text[at])))
      ++at;
    return at > from;
  };
  if (!digits(true))
    return false;
  if (at < text.size() && text[at] == '.') {
    ++at;
    if (!digits(false))
      return false;
  }
  if (at < text.size() && (text[at] == 'e' || text[at] == 'E')) {
    ++at;
    if (!digits(true))
      return false;
  }
  return at == text.size();
}

/** Whether @p v lies within the bounds of @p form, outside its excluded
 *  values. */
bool within(const ValueForm &form, double v) {
  if (form.has_min && (v < form.min || (form.min_open && v == form.min)))
    return false;
  if (form.has_max && (v > form.max || (form.max_open && v == form.max)))
    return false;
  return std::find(form.excluded.begin(), form.excluded.end(), v) ==
         form.excluded.end();
}

/** Whether @p v is a value of the type and bounds of @p form; the names of
 *  strategies and forms are those of @p reg. */
bool value_fits(const ValueForm &form, const std::string &v,
                const Registry &reg) {
  Whole w;
  double number = 0.0;
  switch (form.type) {
  case ValueType::Integer:
    return read_whole(v, true, w) &&
           whole_within(form, w, whole(std::numeric_limits<int>::min()),
                        whole(std::numeric_limits<int>::max()));
  case ValueType::Unsigned:
    return read_whole(v, false, w) && (v == "0" || v[0] != '0') &&
           whole_within(form, w, Whole(), Whole());
  case ValueType::Digits: {
    Whole high;
    read_whole(std::to_string(std::numeric_limits<std::uint64_t>::max()), false,
               high);
    return read_whole(v, false, w) && whole_within(form, w, Whole(), high);
  }
  case ValueType::Number:
    return number_syntax(v) && core::parse_decimal_finite(v, number) &&
           within(form, number);
  case ValueType::Decimal:
    return core::parse_decimal_normal(v, number) && within(form, number);
  case ValueType::Word:
    return std::any_of(
        form.words.begin(), form.words.end(), [&](const std::string &word) {
          return form.word_case == WordCase::Any ? upper(word) == upper(v)
                                                 : word == v;
        });
  case ValueType::Bool:
    return v == "true" || v == "false";
  case ValueType::String:
    return std::any_of(v.begin(), v.end(), [](char c) {
      return std::isalpha(static_cast<unsigned char>(c)) || c == '*';
    });
  case ValueType::Strategy:
    return std::any_of(reg.strategies.begin(), reg.strategies.end(),
                       [&](const StrategyEntry &s) { return s.name == v; });
  case ValueType::Form:
    return std::any_of(reg.forms.begin(), reg.forms.end(),
                       [&](const FormEntry &f) { return f.name == v; });
  case ValueType::Name:
  case ValueType::Tokens:
    return true;
  }
  return false;
}

/** The values of a FIT line with its list of indices as one word: the
 *  words from an opening bracket after the first value to the word that
 *  closes it, joined without their blanks ("(", "1", ")" as "(1)"), as the
 *  parser of a stage reads them. */
std::vector<std::string> fit_values(std::vector<std::string> values) {
  if (values.size() < 2 || values[1].empty() || values[1].front() != '(' ||
      values[1].find(')') != std::string::npos)
    return values;
  std::size_t end = 2;
  while (end < values.size() && values[end].find(')') == std::string::npos)
    ++end;
  if (end == values.size())
    return values;
  std::string list;
  for (std::size_t k = 1; k <= end; ++k)
    list += values[k];
  values.erase(values.begin() + 1, values.begin() + end + 1);
  values.insert(values.begin() + 1, list);
  return values;
}

/** The FIT or FIX line @p line holds the one word @p word. */
bool is_word(const SettingLine &line, const char *word) {
  return line.values.size() == 1 && upper(line.values[0]) == word;
}

/** The lines of a block that the registry takes, by key (upper case). */
using Written = std::map<std::string, std::vector<SettingLine>>;

class Resolver {
public:
  Resolver(const Registry &registry, FitMode &fm) : reg_(registry), fm_(fm) {}

  void run(const std::vector<ConfigNode> &trees);

private:
  const Registry &reg_;
  FitMode &fm_;
  const StrategyEntry *strategy_ = nullptr;
  bool iterative_ = false;  // a stage of the run has an iterative algorithm
  std::vector<Written> data_written_;  // the lines of each DATA block

  void issue(Issue::Code code, const LineOrigin &at, const std::string &key,
             const std::string &block, std::size_t value = 0,
             const LineOrigin &other = LineOrigin()) {
    Issue i;
    i.code = code;
    i.origin = at;
    i.key = key;
    i.block = block;
    i.value = value;
    i.other = other;
    fm_.issues.push_back(std::move(i));
  }

  bool values_ok(const std::vector<ValueForm> &forms,
                 const std::vector<std::string> &values,
                 const LineOrigin &origin, const std::string &key,
                 const std::string &block);
  Written read(const ConfigNode &node, const std::string &place);
  void compose(CompletedBlock &out, const std::string &place,
               const std::function<std::vector<SettingLine>(const KeyEntry &)>
                   &lines_of);
  std::vector<SettingLine> written_or_default(const Written &written,
                                              const KeyEntry &entry,
                                              bool with_default) const;
  CompletedBlock nested(const ConfigNode &node);
  void data_blocks(const std::vector<const ConfigNode *> &nodes);
  void compose_data();
  void stage(int number, const ConfigNode *node, const std::string &form);
  void check_fit(const SettingLine &line, int stage, const std::string &block,
                 const FormEntry &form, const AlgorithmEntry *algorithm);
  void check_path(const SettingLine &line, int stage, const std::string &block);
  std::vector<std::size_t> check_fix(const SettingLine &line,
                                     const std::string &block,
                                     const FormEntry &form);
  std::vector<std::size_t> data_of(const SettingLine &line,
                                   const std::string &block, int stage,
                                   bool training);
  bool reserved_id(const std::string &id, LineOrigin &block) const;
};

/* Whether @p id, in any letter case, is the name of a stage (STAGE<n>) or
 * the ID of a DESCRIPTOR block of the architecture, the other heads of a
 * path, or the word NONE of a TRAINING line. For a DESCRIPTOR block,
 * @p block is its first line. */
bool Resolver::reserved_id(const std::string &id, LineOrigin &block) const {
  // NONE on a TRAINING line names no block: the stage reads no training
  // data.
  if (upper(id) == "NONE")
    return true;
  const BlockEntry *entry = reg_.block(id);
  if (entry && entry->numbered && upper(id) != entry->name)
    return true;
  for (const core::ConfigBlock &b : fm_.architecture.blocks("DESCRIPTOR")) {
    if (b.lines.empty())
      continue;
    // The opening line: DESCRIPTOR, its ID and its type.
    std::istringstream words(
        b.lines.front().substr(0, b.lines.front().find('#')));
    std::string kind, name;
    if (words >> kind >> name && upper(name) == upper(id)) {
      block.file = b.source;
      block.first = block.last = b.first_line;
      return true;
    }
  }
  return false;
}

bool Resolver::values_ok(const std::vector<ValueForm> &forms,
                         const std::vector<std::string> &values,
                         const LineOrigin &origin, const std::string &key,
                         const std::string &block) {
  std::size_t required = 0;
  for (const ValueForm &f : forms)
    if (!f.optional)
      ++required;
  const bool open_end =
      !forms.empty() &&
      (forms.back().repeat || forms.back().type == ValueType::Tokens);
  if (values.size() < required || (!open_end && values.size() > forms.size())) {
    issue(Issue::Code::ValueCount, origin, key, block);
    return false;
  }
  for (std::size_t i = 0; i < values.size(); ++i)
    if (!value_fits(forms[std::min(i, forms.size() - 1)], values[i], reg_)) {
      issue(Issue::Code::InvalidValue, origin, key, block, i);
      return false;
    }
  return true;
}

Written Resolver::read(const ConfigNode &node, const std::string &place) {
  Written written;
  for (const LogicalLine &line : node.lines) {
    const std::string key = upper(line.words.front());
    const KeyEntry *entry = reg_.key(key, place);
    if (!entry) {
      issue(Issue::Code::UnknownKey, line.origin, key, node.name);
      continue;
    }
    auto given = written.find(key);
    if (entry->repeat == Repeat::Once && given != written.end()) {
      issue(Issue::Code::RepeatedKey, line.origin, key, node.name, 0,
            given->second.front().origin);
      continue;
    }
    SettingLine s;
    // The key by the registry's name, in whatever letter case the line
    // writes it: PC_ErRMSE for pc_errmse.
    s.key = entry->name;
    s.values.assign(line.words.begin() + 1, line.words.end());
    if (key == "FIT")
      s.values = fit_values(s.values);
    s.given = s.values.size();
    // KEY NONE in a stage, of a run setting that a stage may restate: the
    // stage does not take the value of the run.
    const bool none = place == "STAGE" && entry->restate &&
                      s.values.size() == 1 && upper(s.values[0]) == "NONE";
    if (!none &&
        !values_ok(entry->values, s.values, line.origin, key, node.name))
      continue;
    // An optional value the line leaves out takes its default.
    for (std::size_t i = s.values.size();
         i < entry->values.size() && i < entry->default_values.size() &&
         entry->values[i].optional;
         ++i)
      s.values.push_back(entry->default_values[i]);
    s.origin = line.origin;
    written[key].push_back(std::move(s));
  }
  return written;
}

void Resolver::compose(
    CompletedBlock &out, const std::string &place,
    const std::function<std::vector<SettingLine>(const KeyEntry &)> &lines_of) {
  const BlockEntry *block = reg_.block(place);
  for (const KeyEntry &entry : reg_.keys) {
    if (!block || !contains(entry.blocks, block->name))
      continue;
    for (SettingLine &line : lines_of(entry))
      out.lines.push_back(std::move(line));
  }
}

std::vector<SettingLine> Resolver::written_or_default(const Written &written,
                                                      const KeyEntry &entry,
                                                      bool with_default) const {
  // The written lines are kept by their key in upper case, and the
  // registry names some keys in mixed case (PC_ErRMSE).
  const auto given = written.find(upper(entry.name));
  if (given != written.end())
    return given->second;
  if (!with_default || entry.default_values.empty())
    return {};
  SettingLine line;
  line.key = entry.name;
  line.source = Source::Default;
  if (!entry.default_per.empty()) {
    // One value of the default for each value of that key in the block.
    const auto per = written.find(entry.default_per);
    if (per != written.end())
      for (const SettingLine &l : per->second)
        line.values.insert(line.values.end(), l.values.size(),
                           entry.default_values.front());
    return line.values.empty() ? std::vector<SettingLine>()
                               : std::vector<SettingLine>{line};
  }
  for (std::string v : entry.default_values) {
    const std::string mark = "{strategy}";
    const std::size_t at = v.find(mark);
    if (at != std::string::npos && strategy_)
      v.replace(at, mark.size(), lower(strategy_->name));
    line.values.push_back(v);
  }
  return {line};
}

CompletedBlock Resolver::nested(const ConfigNode &node) {
  CompletedBlock out;
  out.name = node.name;
  out.origin = node.origin;
  out.end = node.end;
  const Written written = read(node, node.name);
  compose(out, node.name, [&](const KeyEntry &e) {
    return written_or_default(written, e, false);
  });
  for (const ConfigNode &b : node.blocks) {
    // A retired block of a target file, which no block of FITMODE holds.
    if (reg_.retired_name(b.name, node.name)) {
      issue(Issue::Code::UnknownKey, b.origin, b.name, node.name);
      continue;
    }
    out.blocks.push_back(nested(b));
  }
  return out;
}

void Resolver::data_blocks(const std::vector<const ConfigNode *> &nodes) {
  std::map<std::string, LineOrigin> ids;
  for (const ConfigNode *node : nodes) {
    Written written = read(*node, "DATA");
    DataView data;
    data.origin = node->origin;
    const auto id = written.find("ID");
    if (id != written.end()) {
      const SettingLine &line = id->second.front();
      data.id = line.values.front();
      const auto first = ids.find(upper(data.id));
      LineOrigin reserved;
      if (first != ids.end())
        issue(Issue::Code::RepeatedId, line.origin, "ID", node->name, 0,
              first->second);
      else if (reserved_id(data.id, reserved))
        issue(Issue::Code::ReservedId, line.origin, "ID", node->name, 0,
              reserved);
      else
        ids.emplace(upper(data.id), line.origin);
    } else if (nodes.size() > 1) {
      issue(Issue::Code::MissingId, node->origin, "ID", node->name);
    }
    for (const SettingLine &line : written["DBFILE"])
      data.files.insert(data.files.end(), line.values.begin(),
                        line.values.end());
    const auto w = written.find("WDBFILE");
    if (data.files.empty())
      issue(Issue::Code::MissingKey, node->origin, "DBFILE", node->name);
    else if (w != written.end() &&
             w->second.front().values.size() != data.files.size())
      issue(Issue::Code::ValueCount, w->second.front().origin, "WDBFILE",
            node->name);
    // The block's lines are composed once the stages say how it is read.
    CompletedBlock out;
    out.name = node->name;
    out.origin = node->origin;
    out.end = node->end;
    data.block = fm_.completed.blocks.size();
    fm_.completed.blocks.push_back(std::move(out));
    fm_.data.push_back(std::move(data));
    data_written_.push_back(std::move(written));
  }
}

void Resolver::compose_data() {
  for (std::size_t d = 0; d < fm_.data.size(); ++d) {
    const bool training = !fm_.data[d].training_of.empty();
    compose(fm_.completed.blocks[fm_.data[d].block], "DATA",
            [&](const KeyEntry &e) {
              return written_or_default(data_written_[d], e,
                                        training || !e.training_only);
            });
  }
}

void Resolver::check_fit(const SettingLine &line, int stage,
                         const std::string &block, const FormEntry &form,
                         const AlgorithmEntry *algorithm) {
  const std::string what = upper(line.values.front());
  if (line.values.size() == 1 && (what == "LINEAR" || what == "LAMBDA")) {
    // The linear parameters are fitted by an objective of training data,
    // the sum or the kernel system; the evidence approximation is an
    // algorithm of a form: FIT LAMBDA is served only under a form one of
    // whose algorithms it implies.
    const bool served =
        what == "LINEAR"
            ? form.training
            : std::any_of(reg_.algorithms.begin(), reg_.algorithms.end(),
                          [&](const AlgorithmEntry &a) {
                            return a.implied_by == what &&
                                   contains(a.forms, form.name);
                          });
    if (!served)
      issue(Issue::Code::NotServed, line.origin, "FIT", block);
    return;
  }
  // FIT LINEAR and FIT LAMBDA take no value; LAMBDA between bounds is that
  // of a stage inside a stage of the loss, named by its path.
  if (what == "LINEAR" || (what == "LAMBDA" && form.training)) {
    issue(Issue::Code::ValueCount, line.origin, "FIT", block);
    return;
  }
  // A value between bounds: an iterative algorithm fits it.
  if (algorithm && algorithm->closed_form()) {
    issue(Issue::Code::NotServed, line.origin, "FIT", block);
    return;
  }
  check_path(line, stage, block);
}

/* The FIT line with bounds @p line of the stage @p stage (@p block): what
 * it names by its first word, a key or a path. A setting of a stage inside
 * it, before it in the strategy, is named STAGE<m>.OBJECTIVE.<KEY> or
 * STAGE<m>.SOLVER.<KEY>; the priority of a DATA block that such a stage
 * reads as training data, <ID>.WDBFILE; the key must be one that a fit can
 * determine. A key of such a setting without its path is refused with its
 * path. A key of the architecture, WEIGHTS and the path of a DESCRIPTOR
 * block are the parser's of the stage to read. */
void Resolver::check_path(const SettingLine &line, int stage,
                          const std::string &block) {
  std::vector<std::string> parts;
  {
    const std::string &what = line.values.front();
    std::size_t from = 0;
    for (std::size_t dot; (dot = what.find('.', from)) != std::string::npos;
         from = dot + 1)
      parts.push_back(upper(what.substr(from, dot - from)));
    parts.push_back(upper(what.substr(from)));
  }
  const auto refuse = [&](Issue::Code code) {
    issue(code, line.origin, "FIT", block);
  };
  if (parts.size() == 1) {
    const std::string &key = parts.front();
    if (key == "OALGO" || key == "FIXWEIGHT") {
      refuse(Issue::Code::PathNeeded);
      return;
    }
    for (const KeyEntry &e : reg_.keys)
      if (names_key(key, e) && e.kind != SettingKind::None) {
        const bool elsewhere = std::any_of(
            e.blocks.begin(), e.blocks.end(), [](const std::string &b) {
              return b == "OBJECTIVE" || b == "SOLVER" || b == "DATA";
            });
        refuse(e.fit && elsewhere ? Issue::Code::PathNeeded
                                  : Issue::Code::NotFittable);
        return;
      }
    return;
  }
  const std::string &head = parts.front();
  const BlockEntry *numbered = reg_.block(head);
  if (numbered && numbered->numbered && head != numbered->name) {
    // A setting of another stage: STAGE<m>.OBJECTIVE.<KEY> or
    // STAGE<m>.SOLVER.<KEY>, of a stage inside this one.
    const int m = std::atoi(head.c_str() + numbered->name.size());
    const auto inside = fm_.stages.find(m);
    if (parts.size() != 3 || m >= stage || inside == fm_.stages.end() ||
        (parts[1] != "OBJECTIVE" && parts[1] != "SOLVER")) {
      refuse(Issue::Code::UnknownPath);
      return;
    }
    const KeyEntry *entry = reg_.key(parts[2], parts[1]);
    if (entry && parts[1] == "OBJECTIVE" && !entry->forms.empty() &&
        !contains(entry->forms, inside->second.form))
      entry = nullptr;
    if (!entry || entry->kind == SettingKind::None)
      refuse(Issue::Code::UnknownPath);
    else if (!entry->fit)
      refuse(Issue::Code::NotFittable);
    return;
  }
  for (const DataView &d : fm_.data) {
    if (d.id.empty() || upper(d.id) != head)
      continue;
    // A setting of a DATA block: <ID>.<KEY>, of a block that a stage
    // inside this one reads as training data.
    const KeyEntry *entry =
        parts.size() == 2 ? reg_.key(parts[1], "DATA") : nullptr;
    if (!entry || entry->kind == SettingKind::None)
      refuse(Issue::Code::UnknownPath);
    else if (!entry->fit)
      refuse(Issue::Code::NotFittable);
    else if (std::none_of(d.training_of.begin(), d.training_of.end(),
                          [&](int s) { return s < stage; }))
      refuse(Issue::Code::NotTrainingData);
    return;
  }
}

/* Checks the FIX line @p line of the stage @p block, of the form @p form;
 * returns the numbers of the linear parameters it holds, from 1: none for a
 * line that is refused. */
std::vector<std::size_t> Resolver::check_fix(const SettingLine &line,
                                             const std::string &block,
                                             const FormEntry &form) {
  const std::size_t issues = fm_.issues.size();
  const std::vector<std::string> &v = line.values;
  const core::Context &arch = fm_.architecture;
  const bool weights = arch.has_stored("WEIGHTS");
  const std::string what = upper(v.front());
  std::vector<std::size_t> indices;
  if (what == "LINEAR") {
    if (v.size() > 1) {
      issue(Issue::Code::ValueCount, line.origin, "FIX", block);
      return {};
    }
    for (std::size_t i = 1; weights && i <= arch.size("WEIGHTS"); ++i)
      indices.push_back(i);
  } else if (what == "WEIGHTS") {
    const std::string &list = v.size() > 1 ? v[1] : std::string();
    bool listed = list.size() > 2 && list.front() == '(' && list.back() == ')';
    if (listed) {
      try {
        indices = core::parse_indices_strict(list.substr(1, list.size() - 2));
      } catch (const std::exception &) {
        listed = false;
      }
      listed = listed && !indices.empty() &&
               std::find(indices.begin(), indices.end(), std::size_t{0}) ==
                   indices.end();
    }
    if (!listed) {
      issue(Issue::Code::InvalidValue, line.origin, "FIX", block, 1);
      return {};
    }
    if (v.size() > 2 && v.size() - 2 != indices.size()) {
      issue(Issue::Code::ValueCount, line.origin, "FIX", block);
      return {};
    }
    // The values of a coefficient, as FIXWEIGHT takes them.
    ValueForm coefficient;
    coefficient.type = ValueType::Number;
    for (std::size_t i = 2; i < v.size(); ++i)
      if (!value_fits(coefficient, v[i], reg_)) {
        issue(Issue::Code::InvalidValue, line.origin, "FIX", block, i);
        return {};
      }
  } else {
    // A nonlinear parameter and a setting are fixed unless a FIT line names
    // them; their values have one home, the architecture or their block.
    const bool named =
        contains(reg_.architecture, what) ||
        std::any_of(reg_.keys.begin(), reg_.keys.end(), [&](const KeyEntry &e) {
          return names_key(what, e) && e.kind != SettingKind::None;
        });
    issue(named ? Issue::Code::FixNotLinear : Issue::Code::InvalidValue,
          line.origin, "FIX", block, 0);
    return {};
  }
  // The kernel system (M_KRR implementation 2, the third value of MODEL
  // that its form gives) fits every linear parameter at once and holds
  // none.
  if (form.model > 0) {
    issue(Issue::Code::FixUnderKernel, line.origin, "FIX", block);
    return {};
  }
  // What the fit cannot hold, reported together: under NORM true the
  // values of normalised descriptors; without values, those of no
  // potential, or of a basis the fit draws anew; past the last linear
  // parameter of an included potential, any.
  if (arch.contains("NORM") && arch.get<bool>("NORM"))
    issue(Issue::Code::FixUnderNorm, line.origin, "FIX", block);
  const bool given = v.size() > 2;
  if (!given && !weights)
    issue(Issue::Code::NoValuesToHold, line.origin, "FIX", block);
  else if (!given && basis_drawn_from_training_data(arch))
    issue(Issue::Code::BasisNotKept, line.origin, "FIX", block);
  else if (weights && !indices.empty() &&
           *std::max_element(indices.begin(), indices.end()) >
               arch.size("WEIGHTS"))
    issue(Issue::Code::InvalidValue, line.origin, "FIX", block, 1);
  return fm_.issues.size() == issues ? indices : std::vector<std::size_t>();
}

std::vector<std::size_t> Resolver::data_of(const SettingLine &line,
                                           const std::string &block, int stage,
                                           bool training) {
  std::vector<std::size_t> out;
  for (std::size_t i = 0; i < line.values.size(); ++i) {
    std::size_t found = fm_.data.size();
    for (std::size_t d = 0; d < fm_.data.size(); ++d)
      if (!fm_.data[d].id.empty() &&
          upper(fm_.data[d].id) == upper(line.values[i]))
        found = d;
    if (found == fm_.data.size()) {
      issue(Issue::Code::UnknownId, line.origin, line.key, block, i);
      continue;
    }
    out.push_back(found);
    (training ? fm_.data[found].training_of : fm_.data[found].validation_of)
        .push_back(stage);
  }
  return out;
}

void Resolver::stage(int number, const ConfigNode *node,
                     const std::string &default_form) {
  const std::string name = "STAGE" + std::to_string(number);
  const LineOrigin at = node ? node->origin : LineOrigin();
  CompletedBlock out;
  out.name = name;
  out.source = node ? Source::Line : Source::Default;
  if (node) {
    out.origin = node->origin;
    out.end = node->end;
  }
  Written written = node ? read(*node, "STAGE") : Written();

  const ConfigNode *objective = nullptr, *solver = nullptr;
  // A retired block of a target file that holds the lines of a SOLVER
  // block (OPTIMIZER) is refused by its name below, and its lines are read
  // as those of the SOLVER block of a stage that has none, so that what
  // they hold is refused with it.
  if (node && std::none_of(node->blocks.begin(), node->blocks.end(),
                           [&](const ConfigNode &b) {
                             const BlockEntry *e = reg_.block(b.name);
                             return e && e->name == "SOLVER";
                           }))
    for (const ConfigNode &b : node->blocks) {
      const RetiredEntry *retired = reg_.retired_name(b.name, "STAGE");
      if (retired && retired->as_solver) {
        solver = &b;
        break;
      }
    }
  if (node)
    for (const ConfigNode &b : node->blocks) {
      const BlockEntry *entry = reg_.block(b.name);
      const std::string kind = entry ? entry->name : std::string();
      if (kind != "OBJECTIVE" && kind != "SOLVER") {
        issue(Issue::Code::UnknownKey, b.origin, b.name, name);
        continue;
      }
      const ConfigNode *&slot = kind == "OBJECTIVE" ? objective : solver;
      if (slot)
        issue(Issue::Code::RepeatedBlock, b.origin, "", b.name, 0,
              slot->origin);
      else
        slot = &b;
    }

  // The objective: its form, and the keys of that form.
  Written in_objective = objective ? read(*objective, "OBJECTIVE") : Written();
  auto form_line = in_objective.find("FORM");
  const FormEntry *form_entry = reg_.form(
      form_line != in_objective.end() ? form_line->second.front().values.front()
                                      : default_form);
  // The generator of a registry holds each form of a strategy to a form.
  if (!form_entry)
    throw std::logic_error("resolve");
  // The third value of MODEL that a form gives is one of M_KRR: a stage of
  // another model is resolved under the default form of its stage.
  const core::Context &arch = fm_.architecture;
  if (form_entry->model > 0 && form_line != in_objective.end() &&
      arch.has_stored("MODEL") && arch("MODEL").front() != "M_KRR") {
    issue(Issue::Code::FormOfModel, form_line->second.front().origin, "FORM",
          "OBJECTIVE");
    in_objective.erase(form_line);
    form_line = in_objective.end();
    form_entry = reg_.form(default_form);
  }
  // A form of validation data scores the fit of a stage of training data
  // inside its stage, and STAGE1 of every strategy has none. Where the
  // strategy has the form in a later stage (the loss of STAGE2 of NFP), the
  // stage is resolved under its default form; in a strategy without it (a
  // plain fit), as written, for a stage that stands around a fit in
  // another strategy.
  if (form_entry->validation && form_line != in_objective.end() &&
      std::none_of(fm_.stages.begin(), fm_.stages.end(), [&](const auto &s) {
        const FormEntry *f = reg_.form(s.second.form);
        return s.first < number && f && f->training;
      })) {
    issue(Issue::Code::NoStageInside, form_line->second.front().origin, "FORM",
          "OBJECTIVE");
    const std::vector<std::string> &forms = strategy_->forms;
    if (std::find(forms.begin() + std::min<std::size_t>(number, forms.size()),
                  forms.end(), form_entry->name) != forms.end()) {
      in_objective.erase(form_line);
      form_line = in_objective.end();
      form_entry = reg_.form(default_form);
    }
  }
  const FormEntry &form = *form_entry;
  // FIT LAMBDA, served where an algorithm it implies minimises the form:
  // the stage then fits its own LAMBDA, which no line of its objective
  // gives, by the evidence approximation.
  const std::vector<SettingLine> &fits = written["FIT"];
  const SettingLine *fit_lambda = nullptr;
  for (const SettingLine &line : fits)
    if (is_word(line, "LAMBDA"))
      fit_lambda = &line;
  const bool evidence =
      fit_lambda && std::any_of(reg_.algorithms.begin(), reg_.algorithms.end(),
                                [&](const AlgorithmEntry &a) {
                                  return a.implied_by == "LAMBDA" &&
                                         contains(a.forms, form.name);
                                });
  const auto lambda = in_objective.find("LAMBDA");
  if (evidence && lambda != in_objective.end()) {
    issue(Issue::Code::Conflict, lambda->second.front().origin, "LAMBDA",
          "OBJECTIVE", 0, fit_lambda->origin);
    in_objective.erase(lambda);
  }
  for (auto k = in_objective.begin(); k != in_objective.end();) {
    const KeyEntry *entry = reg_.key(k->first, "OBJECTIVE");
    if (!entry->forms.empty() && !contains(entry->forms, form.name)) {
      for (const SettingLine &line : k->second)
        issue(Issue::Code::WrongForm, line.origin, k->first, "OBJECTIVE");
      k = in_objective.erase(k);
    } else {
      ++k;
    }
  }
  // A stage of an objective of validation data scores the fit of the stage
  // inside it: the last stage before it of an objective of training data.
  int inside = 0;
  if (form.validation)
    for (const auto &s : fm_.stages) {
      const FormEntry *f = reg_.form(s.second.form);
      if (s.first < number && f && f->training)
        inside = s.first;
    }
  // Without such a stage the loss has no fit to score (its FORM line is
  // refused above): the stage has no algorithm of a stage around a fit,
  // and misses none, as no line would make it run.
  const bool nothing_inside = form.validation && inside == 0;
  const AroundDefaults &around = reg_.around;
  // Its default loss terms, while no line of its objective gives a term:
  // one for each quantity of the objective inside, of the weight one over
  // the square of its error scale as that objective states it.
  bool default_terms = false;  // the stage has them, or a refused one
  if (inside > 0 &&
      std::none_of(in_objective.begin(), in_objective.end(),
                   [&](const auto &k) {
                     const KeyEntry *e = reg_.key(k.first, "OBJECTIVE");
                     return e && e->loss_term;
                   })) {
    const CompletedBlock *in =
        fm_.completed.blocks[fm_.stages.at(inside).block].block("OBJECTIVE");
    const auto first = [&](const std::string &key) {
      const SettingLine *l = in ? in->line(key) : nullptr;
      return l && !l->values.empty() ? l->values.front() : std::string();
    };
    for (const AroundDefaults::Term &term : around.terms) {
      if (first(term.quantity) != "true" || !reg_.key(term.key, "OBJECTIVE"))
        continue;
      default_terms = true;
      if (!around.word_key.empty() && term.key == around.term_key &&
          upper(first(around.word_key)) == upper(around.word)) {
        const SettingLine *l = in->line(around.word_key);
        issue(Issue::Code::ScaleOfAnotherUnit, l->origin, around.word_key,
              name);
        continue;
      }
      double scale = 0.0;
      if (!core::parse_decimal_finite(first(term.scale), scale) || scale <= 0)
        continue;
      std::ostringstream weight;
      weight.precision(15);
      weight << 1.0 / (scale * scale);
      SettingLine line;
      line.key = term.key;
      line.values = {"0", weight.str()};
      line.source = Source::Default;
      in_objective[term.key].push_back(std::move(line));
    }
  }
  CompletedBlock objective_out;
  objective_out.name = "OBJECTIVE";
  objective_out.source = objective ? Source::Line : Source::Default;
  if (objective) {
    objective_out.origin = objective->origin;
    objective_out.end = objective->end;
  }
  compose(objective_out, "OBJECTIVE", [&](const KeyEntry &e) {
    if (e.name == "FORM" && form_line == in_objective.end()) {
      SettingLine line;
      line.key = e.name;
      line.values = {form.name};
      line.source = Source::Default;
      return std::vector<SettingLine>{line};
    }
    if (e.name == "LAMBDA" && evidence)
      return std::vector<SettingLine>();
    return written_or_default(in_objective, e,
                              e.forms.empty() || contains(e.forms, form.name));
  });
  if (objective)
    for (const ConfigNode &b : objective->blocks)
      objective_out.blocks.push_back(nested(b));

  // The algorithm: the written one, the one FIT LAMBDA implies, or that
  // of the form.
  Written in_solver = solver ? read(*solver, "SOLVER") : Written();
  const auto lib = in_solver.find("LIB"), algo = in_solver.find("ALGO");
  const AlgorithmEntry *algorithm = nullptr;
  SettingLine lib_line, algo_line;
  lib_line.key = "LIB";
  algo_line.key = "ALGO";
  bool known = true;  // the algorithm is known, or none is named
  bool around_algorithm = false;  // the default algorithm of a stage around
  if ((lib == in_solver.end()) != (algo == in_solver.end())) {
    const bool has_lib = lib != in_solver.end();
    issue(Issue::Code::MissingKey,
          (has_lib ? lib : algo)->second.front().origin,
          has_lib ? "ALGO" : "LIB", "SOLVER");
    known = false;
  } else if (lib != in_solver.end()) {
    lib_line = lib->second.front();
    algo_line = algo->second.front();
    algorithm =
        reg_.algorithm(lib_line.values.front(), algo_line.values.front());
    if (!algorithm) {
      issue(Issue::Code::UnknownAlgorithm, algo_line.origin, "ALGO", "SOLVER");
      known = false;
    } else if (evidence && upper(algorithm->implied_by) != "LAMBDA") {
      issue(Issue::Code::Conflict, algo_line.origin, "ALGO", "SOLVER", 0,
            fit_lambda->origin);
    } else if (!contains(algorithm->forms, form.name)) {
      issue(Issue::Code::WrongForm, algo_line.origin, "ALGO", "SOLVER");
    }
  } else {
    if (fit_lambda)
      for (const AlgorithmEntry &a : reg_.algorithms)
        if (a.implied_by == "LAMBDA" && contains(a.forms, form.name) &&
            !algorithm) {
          algorithm = &a;
          lib_line.source = algo_line.source = Source::Implied;
          lib_line.origin = algo_line.origin = fit_lambda->origin;
        }
    if (!algorithm && !form.lib.empty()) {
      algorithm = reg_.algorithm(form.lib, form.algo);
      const bool by_line = form_line != in_objective.end();
      lib_line.source = algo_line.source =
          by_line ? Source::Implied : Source::Default;
      if (by_line)
        lib_line.origin = algo_line.origin = form_line->second.front().origin;
    }
    // A stage around a fit: the default algorithm of such a stage.
    if (!algorithm && inside > 0 && !around.lib.empty()) {
      algorithm = reg_.algorithm(around.lib, around.algo);
      lib_line.source = algo_line.source = Source::Default;
      around_algorithm = algorithm != nullptr;
    }
    if (algorithm) {
      lib_line.values = {algorithm->lib};
      algo_line.values = {algorithm->name};
    } else {
      if (!nothing_inside)
        issue(Issue::Code::NoAlgorithm, at, "ALGO", name);
      known = false;
    }
  }
  if (algorithm && !algorithm->closed_form())
    iterative_ = true;
  // A setting of the evaluations of a stage, restated in a stage of a
  // closed-form algorithm, which makes none.
  if (algorithm && algorithm->closed_form())
    for (auto k = written.begin(); k != written.end();) {
      const KeyEntry *entry = reg_.key(k->first, "STAGE");
      if (!entry || !entry->restate) {
        ++k;
        continue;
      }
      for (const SettingLine &line : k->second)
        issue(Issue::Code::NoEvaluations, line.origin, k->first, name);
      k = written.erase(k);
    }

  // The solver keys the algorithm takes.
  const auto takes = [&](const KeyEntry &e) {
    if (!algorithm)
      return true;
    if (reg_.algorithm_key(e.name) && !contains(algorithm->keys, e.name))
      return false;
    return !(e.module == Module::Solvers && algorithm->closed_form());
  };
  for (auto k = in_solver.begin(); k != in_solver.end();) {
    const KeyEntry *entry = reg_.key(k->first, "SOLVER");
    if (k->first != "LIB" && k->first != "ALGO" && known && !takes(*entry)) {
      for (const SettingLine &line : k->second)
        issue(Issue::Code::KeyOfAlgorithm, line.origin, k->first, "SOLVER");
      k = in_solver.erase(k);
    } else {
      ++k;
    }
  }
  // A key whose values the algorithm narrows.
  if (algorithm)
    for (auto k = in_solver.begin(); k != in_solver.end();) {
      const auto narrowed = algorithm->values.find(k->first);
      const bool fits =
          narrowed == algorithm->values.end() ||
          std::all_of(k->second.begin(), k->second.end(),
                      [&](const SettingLine &line) {
                        return values_ok(narrowed->second, line.values,
                                         line.origin, k->first, "SOLVER");
                      });
      k = fits ? std::next(k) : in_solver.erase(k);
    }
  // The solver settings that the default algorithm of a stage around a fit
  // takes with it, where no line gives them: a budget for each value that
  // the FIT lines with bounds of the stage fit.
  if (around_algorithm) {
    // Without a FIT line with bounds the default knows nothing to fit.
    if (std::none_of(fits.begin(), fits.end(), [](const SettingLine &l) {
          return l.values.size() > 1;
        }))
      issue(Issue::Code::NothingFitted, at, "FIT", name);
    std::size_t values = 0;
    for (const SettingLine &line : fits) {
      if (line.values.size() < 3 || line.values[1].size() < 3 ||
          line.values[1].front() != '(' || line.values[1].back() != ')')
        continue;
      try {
        values += core::parse_indices_strict(
                      line.values[1].substr(1, line.values[1].size() - 2))
                      .size();
      } catch (const std::exception &) {
      }
    }
    for (const AroundDefaults::SolverLine &d : around.solver) {
      if (in_solver.count(d.key) || !reg_.key(d.key, "SOLVER"))
        continue;
      SettingLine line;
      line.key = d.key;
      line.source = Source::Default;
      if (d.per_fitted_value) {
        if (values == 0)
          continue;
        line.values = {std::to_string(std::stoull(d.value) * values)};
      } else {
        line.values = {d.value};
      }
      in_solver[d.key].push_back(std::move(line));
    }
  }
  CompletedBlock solver_out;
  solver_out.name = "SOLVER";
  solver_out.source = solver ? Source::Line : Source::Default;
  if (solver) {
    solver_out.origin = solver->origin;
    solver_out.end = solver->end;
  }
  compose(solver_out, "SOLVER", [&](const KeyEntry &e) {
    if (e.name == "LIB" || e.name == "ALGO") {
      const SettingLine &line = e.name == "LIB" ? lib_line : algo_line;
      return line.values.empty() ? std::vector<SettingLine>()
                                 : std::vector<SettingLine>{line};
    }
    return written_or_default(in_solver, e, known && algorithm && takes(e));
  });
  // A closed-form algorithm takes no block of starting points, noise,
  // exploration, local solver or restarts, as it takes none of their keys.
  if (solver)
    for (const ConfigNode &b : solver->blocks) {
      if (reg_.retired_name(b.name, solver->name)) {
        issue(Issue::Code::UnknownKey, b.origin, b.name, solver->name);
        continue;
      }
      if (algorithm && algorithm->closed_form()) {
        issue(Issue::Code::KeyOfAlgorithm, b.origin, b.name, "SOLVER");
        continue;
      }
      solver_out.blocks.push_back(nested(b));
    }

  // What the stage fits, and the data it reads.
  StageView view;
  view.number = number;
  view.form = form.name;
  view.lib = lib_line.values.empty() ? std::string() : lib_line.values.front();
  view.algo =
      algo_line.values.empty() ? std::string() : algo_line.values.front();
  for (const SettingLine &line : fits)
    check_fit(line, number, name, form, algorithm);
  const std::vector<SettingLine> &fixes = written["FIX"];
  // A linear parameter is held by one FIX line: a line that holds one that
  // an earlier line holds conflicts with the line of the first of them.
  std::map<std::size_t, LineOrigin> held;
  for (const SettingLine &line : fixes) {
    // A FIX line holds linear parameters of a stage that fits them.
    if (!form.training) {
      issue(Issue::Code::NotServed, line.origin, "FIX", name);
      continue;
    }
    const LineOrigin *earlier = nullptr;
    for (std::size_t i : check_fix(line, name, form)) {
      const auto at = held.emplace(i, line.origin);
      if (!at.second && !earlier)
        earlier = &at.first->second;
    }
    if (earlier)
      issue(Issue::Code::Conflict, line.origin, "FIX", name, 0, *earlier);
  }
  // The sum and the kernel system, the objectives of training data, fit
  // the linear parameters that no FIX line holds without a FIT line.
  const bool fit_linear =
      std::any_of(fits.begin(), fits.end(),
                  [](const SettingLine &l) { return is_word(l, "LINEAR"); }) ||
      std::any_of(fixes.begin(), fixes.end(),
                  [](const SettingLine &l) { return is_word(l, "LINEAR"); });
  if (form.training && !fit_linear) {
    SettingLine line;
    line.key = "FIT";
    line.values = {"LINEAR"};
    line.source = Source::Default;
    view.fit.push_back(line);
  }
  view.fit.insert(view.fit.end(), fits.begin(), fits.end());
  view.fix = fixes;

  std::vector<SettingLine> training;
  const auto t = written.find("TRAINING");
  if (t != written.end()) {
    const SettingLine &line = t->second.front();
    // TRAINING NONE: the stage reads no training data. It holds every
    // linear parameter by its FIX lines, for a stage after it that fits
    // other parameters.
    const auto none = std::find_if(
        line.values.begin(), line.values.end(),
        [](const std::string &v) { return upper(v) == "NONE"; });
    if (!form.training) {
      issue(Issue::Code::NotRead, line.origin, "TRAINING", name);
    } else if (none == line.values.end()) {
      view.training = data_of(line, name, number, true);
    } else if (line.values.size() > 1) {
      issue(Issue::Code::NoneBesideId, line.origin, "TRAINING", name,
            none == line.values.begin() ? 1 : 0);
    } else if (number >= strategy_->stages) {
      issue(Issue::Code::NoneInLastStage, line.origin, "TRAINING", name);
    } else if (fixes.empty() ||
               basis_drawn_from_training_data(fm_.architecture)) {
      issue(Issue::Code::NoneFitsLinear, line.origin, "TRAINING", name);
    } else {
      view.no_training = true;
    }
    training = t->second;
  } else if (form.training && fm_.data.size() == 1) {
    // The line names the one block by its ID; a block without an ID is
    // read all the same, and the completed block has no line that would
    // name nothing.
    if (!fm_.data.front().id.empty()) {
      SettingLine line;
      line.key = "TRAINING";
      line.source = Source::Default;
      line.values = {fm_.data.front().id};
      training.push_back(line);
    }
    view.training = {0};
    fm_.data.front().training_of.push_back(number);
  } else if (form.training && fm_.data.size() > 1) {
    issue(Issue::Code::TrainingNotNamed, at, "TRAINING", name);
  }
  const auto v = written.find("VALIDATION");
  if (v != written.end()) {
    if (!form.validation)
      issue(Issue::Code::NotRead, v->second.front().origin, "VALIDATION", name);
    else
      view.validation = data_of(v->second.front(), name, number, false);
  } else if (default_terms) {
    // The default terms score validation data, which the stage names.
    issue(Issue::Code::NoValidationData, at, "VALIDATION", name);
  }
  view.inside = inside;

  compose(out, "STAGE", [&](const KeyEntry &e) {
    if (e.name == "FIT")
      return view.fit;
    if (e.name == "TRAINING")
      return training;
    return written_or_default(written, e, false);
  });
  out.blocks.push_back(std::move(objective_out));
  out.blocks.push_back(std::move(solver_out));
  view.block = fm_.completed.blocks.size();
  fm_.completed.blocks.push_back(std::move(out));
  fm_.stages[number] = std::move(view);
}

void Resolver::run(const std::vector<ConfigNode> &trees) {
  if (trees.empty()) {
    issue(Issue::Code::NoFitMode, LineOrigin(), "", "");
    return;
  }
  for (std::size_t i = 1; i < trees.size(); ++i)
    issue(Issue::Code::RepeatedBlock, trees[i].origin, "", trees[i].name, 0,
          trees.front().origin);
  const ConfigNode &root = trees.front();
  fm_.completed.name = root.name;
  fm_.completed.origin = root.origin;
  fm_.completed.end = root.end;
  Written top = read(root, root.name);

  const KeyEntry *strategy_key = nullptr;
  for (const KeyEntry &e : reg_.keys)
    if (!e.values.empty() && e.values.front().type == ValueType::Strategy)
      strategy_key = &e;
  const auto written_strategy =
      top.find(strategy_key ? strategy_key->name : "");
  if (written_strategy != top.end())
    strategy_ = reg_.strategy(written_strategy->second.front().values.front());
  else if (strategy_key && !strategy_key->default_values.empty())
    strategy_ = reg_.strategy(strategy_key->default_values.front());
  if (!strategy_)
    return;
  fm_.strategy = strategy_->name;

  std::vector<const ConfigNode *> data;
  std::map<int, const ConfigNode *> stages;
  for (const ConfigNode &b : root.blocks) {
    const BlockEntry *entry = reg_.block(b.name);
    if (entry && entry->name == "DATA") {
      data.push_back(&b);
      continue;
    }
    if (!entry || !entry->numbered) {
      issue(Issue::Code::UnknownKey, b.origin, b.name, root.name);
      continue;
    }
    const int n = std::atoi(b.name.c_str() + entry->name.size());
    if (stages.count(n))
      issue(Issue::Code::RepeatedBlock, b.origin, "", b.name, 0,
            stages[n]->origin);
    else if (n < 1 || n > strategy_->stages)
      issue(Issue::Code::StageNotInStrategy, b.origin, "", b.name);
    else
      stages[n] = &b;
  }
  // A FITMODE block without a DATA block is refused when a stage reads
  // training data, and the refusal stands before those of the stages.
  const std::size_t before_data = fm_.issues.size();
  data_blocks(data);
  for (int n = 1; n <= strategy_->stages; ++n)
    stage(n, stages.count(n) ? stages[n] : nullptr,
          strategy_->forms[static_cast<std::size_t>(n - 1)]);
  // A run setting that only the evaluations read (a setting of the
  // evaluations of a stage, WORKERS) directly in FITMODE, in a run that
  // makes none: every stage has a closed-form algorithm. Judged when
  // the algorithm of every stage is known; the refusals stand before those
  // of the blocks, as the lines do.
  const bool algorithms_known =
      std::all_of(fm_.stages.begin(), fm_.stages.end(), [&](const auto &s) {
        return reg_.algorithm(s.second.lib, s.second.algo) != nullptr;
      });
  if (algorithms_known && !iterative_) {
    std::vector<Issue> unread;
    for (auto k = top.begin(); k != top.end();) {
      const KeyEntry *entry = reg_.key(k->first, root.name);
      if (!entry || !entry->evaluations_only()) {
        ++k;
        continue;
      }
      for (const SettingLine &line : k->second) {
        Issue i;
        i.code = Issue::Code::NoEvaluations;
        i.origin = line.origin;
        i.key = k->first;
        i.block = root.name;
        unread.push_back(std::move(i));
      }
      k = top.erase(k);
    }
    // In the order of the file, as the lines stand in one block.
    std::stable_sort(unread.begin(), unread.end(),
                     [](const Issue &a, const Issue &b) {
                       return a.origin.first < b.origin.first;
                     });
    fm_.issues.insert(fm_.issues.begin() +
                          static_cast<std::ptrdiff_t>(before_data),
                      unread.begin(), unread.end());
  }
  const StageView *none = nullptr;  // a stage of TRAINING NONE
  bool reads_training = false;
  for (const auto &s : fm_.stages) {
    const FormEntry *f = reg_.form(s.second.form);
    if (s.second.no_training)
      none = &s.second;
    else if (f && f->training)
      reads_training = true;
  }
  if (data.empty() && reads_training) {
    Issue i;
    i.code = Issue::Code::NoData;
    i.origin = root.origin;
    i.block = root.name;
    fm_.issues.insert(fm_.issues.begin() +
                          static_cast<std::ptrdiff_t>(before_data),
                      std::move(i));
  }
  // A run that reads no training data: the run settings that act on them,
  // the derived ESHIFT and the audit of the training data.
  if (none && !reads_training) {
    const SettingLine *line =
        fm_.completed.blocks[none->block].line("TRAINING");
    const LineOrigin at = line ? line->origin : LineOrigin();
    for (const std::string &key : training_data_run_settings()) {
      const auto given = top.find(key);
      if (given == top.end())
        continue;
      const SettingLine &l = given->second.front();
      const std::string v = upper(l.values.front());
      if (v == "TRUE" || (key == "AUDIT" && v != "OFF"))
        issue(Issue::Code::NeedsTrainingData, l.origin, key, root.name, 0, at);
    }
  }
  // What each block is read as is known once the lines that decide it are
  // accepted: those of the stages and the ID lines. Beside an issue of one
  // of them, or the refusal of the layout of the data, which prints every
  // block with the lines that read it, the roles of a block are not judged:
  // the fix of that issue gives them.
  const auto within = [](const LineOrigin &at, const ConfigNode &node) {
    return !at.file.empty() && at.file == node.origin.file &&
           at.first >= node.origin.first && at.last <= node.end.last;
  };
  const bool roles_known =
      std::none_of(fm_.issues.begin(), fm_.issues.end(), [&](const Issue &i) {
        if (i.code == Issue::Code::MissingId ||
            i.code == Issue::Code::TrainingNotNamed ||
            i.code == Issue::Code::NoValidationData || i.key == "ID")
          return true;
        return std::any_of(
            root.blocks.begin(), root.blocks.end(), [&](const ConfigNode &b) {
              const BlockEntry *entry = reg_.block(b.name);
              return entry && entry->numbered && within(i.origin, b);
            });
      });
  // A block that no stage reads.
  for (const DataView &d : fm_.data)
    if (roles_known && d.training_of.empty() && d.validation_of.empty())
      issue(Issue::Code::DataNotRead, d.origin, "DATA", "DATA");
  // A block read as training data and as validation data: in a nest a
  // file has one role. Each strategy of today nests all its stages (NFP:
  // stage 1 inside every evaluation of stage 2), so every two stages of a
  // run are judged together. The VALIDATION line is refused, naming the
  // TRAINING line of the stage that reads the block as training data.
  for (const DataView &d : fm_.data) {
    if (!roles_known || d.training_of.empty() || d.validation_of.empty())
      continue;
    const SettingLine *validation =
        fm_.completed.blocks[fm_.stages.at(d.validation_of.front()).block]
            .line("VALIDATION");
    const SettingLine *training =
        fm_.completed.blocks[fm_.stages.at(d.training_of.front()).block]
            .line("TRAINING");
    if (!validation)
      continue;
    std::size_t at = 0;
    while (at + 1 < validation->values.size() &&
           upper(validation->values[at]) != upper(d.id))
      ++at;
    issue(Issue::Code::TrainingAsValidation, validation->origin, "VALIDATION",
          "STAGE" + std::to_string(d.validation_of.front()), at,
          training && training->source == Source::Line ? training->origin
                                                       : LineOrigin());
  }
  // The data settings that act on training data, in a block read as
  // validation data alone.
  for (std::size_t d = 0; d < fm_.data.size(); ++d) {
    if (!fm_.data[d].training_of.empty() || fm_.data[d].validation_of.empty())
      continue;
    for (const auto &k : data_written_[d]) {
      const KeyEntry *entry = reg_.key(k.first, "DATA");
      if (entry && entry->training_only)
        for (const SettingLine &l : k.second)
          issue(Issue::Code::ValidationDataOnly, l.origin, k.first, "DATA");
    }
  }

  compose_data();
  // The run settings: those of every build, and those of the iterative
  // solvers in a run that has one.
  compose(fm_.completed, root.name, [&](const KeyEntry &e) {
    return written_or_default(top, e, e.module == Module::Mlip || iterative_);
  });
}

/** Adds each of @p values to @p key of @p ctx. */
void add_values(core::Context &ctx, const std::string &key,
                const std::vector<std::string> &values) {
  for (const std::string &v : values)
    ctx.add<std::string>(key, v);
}

/** The values of @p line as a fit reads them from a configuration: of a
 *  line of the configuration those it gave, and no default of an optional
 *  value it leaves out (SSIGMA 0.4, not SSIGMA 0.4 0), as the key line of a
 *  configuration without the block gives them. */
std::vector<std::string> given_values(const SettingLine &line) {
  if (line.source != Source::Line || line.given >= line.values.size())
    return line.values;
  return std::vector<std::string>(line.values.begin(),
                                  line.values.begin() + line.given);
}

}  // namespace

const SettingLine *CompletedBlock::line(const std::string &key) const {
  // In any letter case: a line holds the registry's name of its key, which
  // is in mixed case for some keys (PC_ErRMSE).
  const std::string wanted = upper(key);
  for (const SettingLine &l : lines)
    if (upper(l.key) == wanted)
      return &l;
  return nullptr;
}

const CompletedBlock *CompletedBlock::block(const std::string &name) const {
  for (const CompletedBlock &b : blocks)
    if (b.name == name)
      return &b;
  return nullptr;
}

core::BlockNames block_names(
    const Registry &registry,
    const std::function<core::BlockNames::ValueReason(const std::string &)>
        &reason_of) {
  // The names of a block as a file writes them: STAGE1 to STAGE<n> for a
  // numbered one.
  const auto names_of = [&](const std::string &name) {
    const BlockEntry *entry = registry.block(name);
    std::vector<std::string> out;
    if (entry && entry->numbered)
      for (int n = 1; n <= registry.max_stages(); ++n)
        out.push_back(entry->name + std::to_string(n));
    else
      out.push_back(name);
    return out;
  };
  core::BlockNames names;
  for (const BlockEntry &entry : registry.blocks) {
    std::vector<std::string> within;
    for (const std::string &parent : entry.parents)
      if (parent == "ROOT")
        within.push_back(std::string());
      else
        for (const std::string &p : names_of(parent))
          within.push_back(p);
    for (const std::string &name : names_of(entry.name))
      names.add(name, within, reason_of(name));
  }
  return names;
}

const std::vector<std::string> &training_data_run_settings() {
  static const std::vector<std::string> keys = {"ESHIFT_ATOM",
                                                "ESHIFT_DBATOM", "AUDIT"};
  return keys;
}

FitMode resolve(const std::vector<core::ConfigNode> &trees,
                const core::Context &architecture, const Registry &registry) {
  FitMode fm;
  fm.architecture = architecture;
  Resolver(registry, fm).run(trees);
  return fm;
}

models::LinearFitTerms linear_fit_terms(int stage,
                                        const Registry &registry) {
  models::LinearFitTerms terms;
  for (const AlgorithmEntry &a : registry.algorithms)
    if (a.closed_form())
      terms.algorithms[a.oalgo] = a.lib + ":" + a.name;
  terms.rank_threshold = kRankTol;
  terms.fix_block = "STAGE" + std::to_string(stage);
  terms.held_by = "the FIX lines of " + terms.fix_block;
  terms.evidence = "FIT LAMBDA";
  return terms;
}

core::Context stage_context(const FitMode &fm, int stage,
                            const Registry &registry) {
  const auto found = fm.stages.find(stage);
  if (!fm.issues.empty() || found == fm.stages.end())
    throw std::invalid_argument("stage_context");
  const StageView &view = found->second;
  const CompletedBlock &block = fm.completed.blocks[view.block];
  const FormEntry *form = registry.form(view.form);
  core::Context ctx;
  std::map<std::string, std::vector<core::KeyLine>> key_lines;

  // The settings of this stage that another stage fits, by the path of a
  // FIT line with bounds: their first values are written whether they are
  // given or defaults (STAGE1.SOLVER.RANK_TOL, <ID>.WDBFILE of a block of
  // its training data).
  bool rank_tol_fitted = false;
  std::vector<std::string> priorities_fitted;  // the IDs, upper case
  for (const auto &other : fm.stages) {
    if (other.first == stage)
      continue;
    for (const SettingLine &line : other.second.fit) {
      if (line.values.size() < 2)
        continue;
      const std::string what = upper(line.values.front());
      if (what == "STAGE" + std::to_string(stage) + ".SOLVER.RANK_TOL")
        rank_tol_fitted = true;
      const std::size_t dot = what.find('.');
      if (dot != std::string::npos && what.substr(dot + 1) == "WDBFILE")
        priorities_fitted.push_back(what.substr(0, dot));
    }
  }

  // The architecture, with the third value of MODEL left to the form.
  for (const std::string &key : registry.architecture) {
    if (!fm.architecture.has_stored(key))
      continue;
    std::vector<std::string> values = fm.architecture(key);
    const bool whole = !(key == "MODEL" && values.size() > 2);
    if (!whole)
      values.resize(2);
    add_values(ctx, key, values);
    if (whole)
      key_lines[key] = fm.architecture.key_lines(key);
  }
  for (const core::ConfigBlock &b : fm.architecture.blocks())
    ctx.append_block(b);
  for (const core::RetiredKeyLine &l : fm.architecture.retired_keys())
    ctx.record_retired_key(l);
  for (const core::RetiredKeyLine &l : fm.architecture.deprecated_keys())
    ctx.record_deprecated_key(l);
  if (form->model > 0 && ctx.has_stored("MODEL"))
    ctx.add<std::string>("MODEL", std::to_string(form->model));

  // The training data, and their priorities when a line gives them: the
  // default, 1 for each entry, is what a fit takes without WDBFILE.
  if (form->training) {
    bool priorities = false;
    for (std::size_t d : view.training) {
      add_values(ctx, "DBFILE", fm.data[d].files);
      const SettingLine *w =
          fm.completed.blocks[fm.data[d].block].line("WDBFILE");
      priorities = priorities || (w && w->source != Source::Default) ||
                   contains(priorities_fitted, upper(fm.data[d].id));
    }
    if (priorities)
      for (std::size_t d : view.training)
        if (const SettingLine *w =
                fm.completed.blocks[fm.data[d].block].line("WDBFILE"))
          add_values(ctx, "WDBFILE", w->values);
  }

  // The objective; LAMBDA -1 is the evidence approximation of FIT LAMBDA,
  // whose objective has no LAMBDA line. The default of a setting that a fit
  // reads only with a FIT line (KeyEntry::read_with) is given to a stage of
  // that line alone.
  const auto fits = [&](const std::string &word) {
    return std::any_of(view.fit.begin(), view.fit.end(),
                       [&](const SettingLine &l) {
                         return is_word(l, upper(word).c_str());
                       });
  };
  const bool fit_lambda = fits("LAMBDA");
  if (const CompletedBlock *objective = block.block("OBJECTIVE"))
    for (const SettingLine &line : objective->lines) {
      const KeyEntry *entry = registry.key(line.key, "OBJECTIVE");
      if (!entry || entry->context != Lowering::Copy)
        continue;
      if (!entry->read_with.empty() && line.source == Source::Default &&
          !fits(entry->read_with))
        continue;
      add_values(ctx, line.key, given_values(line));
    }
  if (fit_lambda)
    ctx.add<std::string>("LAMBDA", std::to_string(-1));

  // OALGO: the closed-form algorithm, and a RANK_TOL a line gives.
  const AlgorithmEntry *algorithm = registry.algorithm(view.lib, view.algo);
  if (form->oalgo && algorithm && algorithm->closed_form()) {
    ctx.add<std::string>("OALGO", std::to_string(algorithm->oalgo));
    const CompletedBlock *solver = block.block("SOLVER");
    const SettingLine *tol = solver ? solver->line(kRankTol) : nullptr;
    if (tol && (tol->source != Source::Default || rank_tol_fitted))
      add_values(ctx, "OALGO", tol->values);
    // The settings of the algorithm that a fit reads under their own names
    // (POSTERIOR).
    if (solver)
      for (const SettingLine &line : solver->lines) {
        const KeyEntry *entry = registry.key(line.key, "SOLVER");
        if (entry && entry->context == Lowering::Copy)
          add_values(ctx, line.key, given_values(line));
      }
  }

  // FIXINDEX and FIXWEIGHT: the values of the FIX lines, or those of the
  // WEIGHTS of the architecture.
  for (const SettingLine &line : view.fix) {
    std::vector<std::size_t> indices;
    const bool all = upper(line.values.front()) == "LINEAR";
    if (all)
      for (std::size_t i = 1; i <= fm.architecture.size("WEIGHTS"); ++i)
        indices.push_back(i);
    else
      indices = core::parse_indices_strict(
          line.values[1].substr(1, line.values[1].size() - 2));
    for (std::size_t k = 0; k < indices.size(); ++k) {
      ctx.add<std::string>("FIXINDEX", std::to_string(indices[k]));
      ctx.add<std::string>("FIXWEIGHT",
                           !all && line.values.size() > 2
                               ? line.values[k + 2]
                               : fm.architecture("WEIGHTS")[indices[k] - 1]);
    }
  }

  // The run settings a fit reads.
  for (const SettingLine &line : fm.completed.lines) {
    const KeyEntry *entry = registry.key(line.key, fm.completed.name);
    if (entry && entry->context == Lowering::Copy)
      add_values(ctx, line.key, given_values(line));
  }
  ctx.set_key_lines(std::move(key_lines));
  return ctx;
}

}  // namespace fit
}  // namespace mlip
}  // namespace tadah
