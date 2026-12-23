// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fit/start_report.h>

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/number_format.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/utils.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/lambda_criterion.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <utility>

namespace tadah {
namespace mlip {
namespace fit {

namespace {

using core::LineOrigin;

/* The longest line of the report. */
constexpr std::size_t kWidth = 80;
/* The column where the source of a row starts, at the least. */
constexpr std::size_t kSourceColumn = 49;
/* The width of the label of a row of a stage: VALIDATION and a blank. */
constexpr std::size_t kLabel = 11;

/* The keys of the architecture whose values are nonlinear parameters, in
 * the order of the table, each with the key that switches its term on
 * (none: a key of every term): the cutoffs, the grids and the parameters of
 * the descriptors and of the embedding, those of a kernel, the weights of
 * the elements. The parameters of a DESCRIPTOR block are named by their
 * paths (models::embed_bindings()). */
const struct {
  const char *key;
  const char *term;
} kNonlinear[] = {{"RCUT2B", "INIT2B"},    {"RCUTMB", "INITMB"},
                  {"RCUTENV", "INITMB"},   {"CGRID2B", "INIT2B"},
                  {"SGRID2B", "INIT2B"},   {"CGRIDMB", "INITMB"},
                  {"SGRIDMB", "INITMB"},   {"SEMBFUNC", "INITMB"},
                  {"CEMBFUNC", "INITMB"},  {"AMPGRIDMB", "INITMB"},
                  {"MPARAMS", nullptr},    {"WATOM", nullptr}};

/* The objective settings of one quantity, which a fit reads only when the
 * key of the quantity is true. */
const struct {
  const char *key;
  const char *quantity;
} kOfQuantity[] = {{"ESIGMA", "ENERGY"},
                   {"ENORM", "ENERGY"},
                   {"FSIGMA", "FORCE"},
                   {"SSIGMA", "STRESS"}};

/* The run settings of the transforms, which the loader of the data reads
 * before any stage: the section of the transforms states them. */
const char *const kOfTransforms[] = {"ESHIFT_ATOM", "ESHIFT_DBATOM"};

std::string join(const std::vector<std::string> &items,
                 const std::string &separator) {
  std::string out;
  for (std::size_t k = 0; k < items.size(); ++k)
    out += (k == 0 ? "" : separator) + items[k];
  return out;
}

std::string pad(const std::string &s, std::size_t width) {
  return s.size() >= width ? s : s + std::string(width - s.size(), ' ');
}

/* "1 file", "2 files". */
std::string count(std::size_t n, const std::string &one,
                  const std::string &many) {
  return std::to_string(n) + " " + (n == 1 ? one : many);
}

/* "stage 1", "stages 1 and 2", "stages 1, 2 and 3". */
std::string stages_text(const std::vector<int> &stages) {
  std::string out = stages.size() == 1 ? "stage " : "stages ";
  for (std::size_t k = 0; k < stages.size(); ++k)
    out += std::string(k == 0 ? "" : k + 1 == stages.size() ? " and " : ", ") +
           std::to_string(stages[k]);
  return out;
}

/* A number as the shortest text that reads back to it ("5.3" for
 * 5.29999999999999982); a text that is no number, as it is. */
std::string value_text(const std::string &v) {
  double x = 0.0;
  return core::parse_decimal_finite(v, x) ? core::format_roundtrip(x) : v;
}

/* @p bytes to three significant digits in kB, MB, GB, TB, PB or EB, powers
 * of 1000 ("975 kB", "41.5 GB"), below 1000 in bytes ("880 bytes"). */
std::string memory_text(std::uint64_t bytes) {
  if (bytes < 1000)
    return std::to_string(bytes) + " bytes";
  static const char *const kUnits[] = {"kB", "MB", "GB", "TB", "PB", "EB"};
  double value = static_cast<double>(bytes) / 1000.0;
  for (std::size_t unit = 0;; value /= 1000.0, ++unit)
    for (int decimals = 2; decimals >= 0; --decimals) {
      const double scale = std::pow(10.0, decimals);
      const double rounded = std::round(value * scale) / scale;
      if (rounded < 1000.0 / scale ||
          (decimals == 0 && unit + 1 == std::size(kUnits))) {
        std::ostringstream out;
        out << std::fixed << std::setprecision(decimals) << rounded << ' '
            << kUnits[unit];
        return out.str();
      }
    }
}

/* The line numbers @p n: "line 4", "lines 18, 19", "lines 20 to 22". */
std::string lines_words(std::vector<std::size_t> n) {
  std::sort(n.begin(), n.end());
  n.erase(std::unique(n.begin(), n.end()), n.end());
  std::vector<std::string> parts;
  for (std::size_t i = 0; i < n.size();) {
    std::size_t j = i;
    while (j + 1 < n.size() && n[j + 1] == n[j] + 1)
      ++j;
    if (j - i >= 2) {
      parts.push_back(std::to_string(n[i]) + " to " + std::to_string(n[j]));
      i = j + 1;
    } else {
      parts.push_back(std::to_string(n[i]));
      ++i;
    }
  }
  return (n.size() == 1 ? "line " : "lines ") + join(parts, ", ");
}

/* The source of a value: words in brackets ("default", "option -o",
 * "pot.tadah"), or the lines of a file that give it. */
struct Origin {
  std::string words;
  std::string file;                // lines: their file; empty for that of -c
  std::vector<std::size_t> lines;  // empty for words

  /* Values of one source share it: a row holds no two sources. */
  std::string key() const {
    std::string k = words + "\n" + file;
    for (std::size_t l : lines)
      k += " " + std::to_string(l);
    return k;
  }
};

/* "[default]", "[line 4]", "[lines 5, 6 of ta.arch]". */
std::string source_of(const Origin &o) {
  if (o.lines.empty())
    return "[" + o.words + "]";
  return "[" + lines_words(o.lines) + (o.file.empty() ? "" : " of " + o.file) +
         "]";
}

/* A setting, or a value, on a row: its text and its source. A text longer
 * than its row continues on the next rows, @p hang characters further in
 * than it starts (after its key). Items of another @p set start a row of
 * their own. */
struct Item {
  std::string text;
  Origin origin;
  std::size_t hang = 0;
  std::string set;
};

/* The words of @p text: a source in brackets, with the punctuation after
 * it, is one word ("[line 9]:"). */
std::vector<std::string> words_of(const std::string &text) {
  std::istringstream in(text);
  std::vector<std::string> out;
  for (std::string word; in >> word;) {
    for (std::string more; word.front() == '[' &&
                           word.find(']') == std::string::npos && in >> more;)
      word += " " + more;
    out.push_back(word);
  }
  return out;
}

/* Lines of @p units, one blank apart: the first after @p first, the others
 * after @p rest, each at most kWidth characters long but for a unit that
 * is longer on its own. */
void flow(std::vector<std::string> &out, const std::string &first,
          const std::string &rest, const std::vector<std::string> &units) {
  std::string line = first;
  bool empty = true;
  for (const std::string &u : units) {
    if (!empty && line.size() + 1 + u.size() > kWidth) {
      out.push_back(line);
      line = rest;
      empty = true;
    }
    line += (empty ? "" : " ") + u;
    empty = false;
  }
  if (!empty)
    out.push_back(line);
}

/* The words of @p text on lines after @p indent blanks (the first) and
 * @p rest blanks (the others). */
void wrap(std::vector<std::string> &out, std::size_t indent,
          const std::string &text, std::size_t rest) {
  flow(out, std::string(indent, ' '), std::string(rest, ' '), words_of(text));
}

void wrap(std::vector<std::string> &out, std::size_t indent,
          const std::string &text) {
  wrap(out, indent, text, indent);
}

/* The parts of @p text, at word boundaries: the first at most @p first
 * characters long, the others at most @p rest, but for a word longer on
 * its own. */
std::vector<std::string> split(const std::string &text, std::size_t first,
                               std::size_t rest) {
  std::vector<std::string> out;
  std::string part;
  for (const std::string &w : words_of(text)) {
    const std::size_t room = out.empty() ? first : rest;
    if (!part.empty() && part.size() + 1 + w.size() > room) {
      out.push_back(part);
      part.clear();
    }
    part += (part.empty() ? "" : " ") + w;
  }
  if (!part.empty())
    out.push_back(part);
  return out;
}

/**
 * Appends to @p out the rows of @p items: the first row starts with
 * @p head (its indent and its label), the others with as many blanks.
 * Consecutive items of one source and one set share rows, two blanks
 * apart, as many as the width leaves beside their source, which stands at
 * the column of their rows, kSourceColumn or further; a source that does
 * not fit beside its row stands on the next. An item longer than its row
 * continues on the rows after it, without a source.
 */
void rows(std::vector<std::string> &out, const std::string &head,
          const std::vector<Item> &items) {
  const std::string blank(head.size(), ' ');
  bool first = true;
  for (std::size_t g = 0; g < items.size();) {
    std::size_t end = g;
    while (end < items.size() &&
           items[end].origin.key() == items[g].origin.key() &&
           items[end].set == items[g].set)
      ++end;
    const std::string source = source_of(items[g].origin);
    const std::size_t room = kWidth > head.size() + 2 + source.size()
                                 ? kWidth - head.size() - 2 - source.size()
                                 : 0;
    const std::size_t whole = kWidth > head.size() ? kWidth - head.size() : 0;
    std::vector<std::string> texts;
    std::vector<bool> sourced;  // a row that takes the source
    std::string row;
    for (std::size_t i = g; i < end; ++i) {
      const Item &item = items[i];
      if (item.text.size() > room) {
        if (!row.empty()) {
          texts.push_back(row);
          sourced.push_back(true);
          row.clear();
        }
        std::vector<std::string> parts = split(
            item.text, room, whole > item.hang ? whole - item.hang : 0);
        // A key stays with its first value, though its source then moves
        // to the next row.
        if (item.hang > 0 && parts.size() > 1 &&
            parts.front().size() + 1 == item.hang) {
          parts[0] += " " + parts[1];
          parts.erase(parts.begin() + 1);
        }
        for (std::size_t p = 0; p < parts.size(); ++p) {
          texts.push_back(p == 0 ? parts[p]
                                 : std::string(item.hang, ' ') + parts[p]);
          sourced.push_back(p == 0);
        }
      } else if (row.empty()) {
        row = item.text;
      } else if (row.size() + 2 + item.text.size() <= room) {
        row += "  " + item.text;
      } else {
        texts.push_back(row);
        sourced.push_back(true);
        row = item.text;
      }
    }
    if (!row.empty()) {
      texts.push_back(row);
      sourced.push_back(true);
    }
    std::size_t column = kSourceColumn;
    for (std::size_t r = 0; r < texts.size(); ++r)
      if (sourced[r])
        column = std::max(column, head.size() + texts[r].size() + 2);
    for (std::size_t r = 0; r < texts.size(); ++r) {
      const std::string text = (first ? head : blank) + texts[r];
      first = false;
      if (!sourced[r]) {
        out.push_back(text);
      } else if (column + source.size() <= kWidth) {
        out.push_back(pad(text, column) + source);
      } else if (text.size() + 2 + source.size() <= kWidth) {
        out.push_back(pad(text, text.size() + 2) + source);
      } else {
        out.push_back(text);
        const std::size_t at =
            kSourceColumn + source.size() <= kWidth ? kSourceColumn
            : source.size() < kWidth                ? kWidth - source.size()
                                                    : 0;
        out.push_back(std::string(at, ' ') + source);
      }
    }
    g = end;
  }
}

/* The indices of a list "(26-28)", "(1,3-5)"; empty for none. */
std::vector<std::size_t> indices_of(const std::string &list) {
  if (list.size() < 3 || list.front() != '(' || list.back() != ')')
    return {};
  try {
    return core::parse_indices_strict(list.substr(1, list.size() - 2));
  } catch (const std::exception &) {
    return {};
  }
}

/* The ascending indices @p n as ranges: "1-25", "26-28", "1, 3-5". */
std::string ranges(const std::vector<std::size_t> &n) {
  std::vector<std::string> parts;
  for (std::size_t i = 0; i < n.size();) {
    std::size_t j = i;
    while (j + 1 < n.size() && n[j + 1] == n[j] + 1)
      ++j;
    parts.push_back(j > i ? std::to_string(n[i]) + "-" + std::to_string(n[j])
                          : std::to_string(n[i]));
    i = j + 1;
  }
  return join(parts, ", ");
}

/* The option of tadah train that sets @p key, short where it has one
 * ("-o"); empty for none. */
std::string option_of(const std::string &key) {
  const auto &tasks = core::BlueprintParser::getTasksMapRef();
  const auto t = tasks.find("TRAIN");
  if (t == tasks.end())
    return std::string();
  const auto flag = [&](const core::BlueprintKey &k) {
    const std::size_t dot = k.keyName.rfind('.');
    const std::string name = core::to_upper(
        dot == std::string::npos ? k.keyName : k.keyName.substr(dot + 1));
    if (name != key)
      return std::string();
    return k.cli_short_flag.empty() ? k.cli_long_flag : k.cli_short_flag;
  };
  for (const core::BlueprintKey &k : t->second.blueprintKeys)
    if (!flag(k).empty())
      return flag(k);
  for (const core::BlueprintKeyGroup &g : t->second.groups)
    for (const core::BlueprintKey &k : g.blueprintKeys)
      if (!flag(k).empty())
        return flag(k);
  return std::string();
}

/* The line of @p block, or of a block inside it, at @p at, written in the
 * file: the line that implies another. */
const SettingLine *at_origin(const CompletedBlock &block,
                             const LineOrigin &at) {
  for (const SettingLine &l : block.lines)
    if (l.source == Source::Line && l.origin.file == at.file &&
        l.origin.first == at.first)
      return &l;
  for (const CompletedBlock &b : block.blocks)
    if (const SettingLine *l = at_origin(b, at))
      return l;
  return nullptr;
}

/* The values of @p l that its line gave (FIT LAMBDA), or all of them. */
std::string given_text(const SettingLine &l) {
  const std::size_t n = l.source == Source::Line && l.given < l.values.size()
                            ? l.given
                            : l.values.size();
  return join(std::vector<std::string>(l.values.begin(), l.values.begin() + n),
              " ");
}

class Report {
public:
  Report(const FitMode &fm, const LoadedData &data,
         const core::Context &model, std::size_t linear,
         const DesignMatrixSize &matrix, const std::string &arrangement,
         const Registry &reg)
      : fm_(fm), data_(data), model_(model), linear_(linear), matrix_(matrix),
        arrangement_(arrangement), reg_(reg) {
    const LineOrigin &at = fm.completed.origin;
    file_ = at.included_by.empty() ? at.file : at.included_by.front().file;
    for (const std::string &key : reg.architecture)
      for (const core::KeyLine &l : fm.architecture.key_lines(key))
        if (l.potential && potential_.empty() && l.source != file_)
          potential_ = l.source;
  }

  std::vector<std::string> lines() {
    out_.push_back("tadah train: " + file_);
    strategy();
    if (!potential_.empty()) {
      out_.push_back("Architecture");
      out_.push_back("  that of the potential " + potential_);
    }
    data_blocks();
    transforms();
    parameters();
    for (const auto &s : fm_.stages)
      stage(s.second);
    design_matrix();
    run();
    return out_;
  }

private:
  const FitMode &fm_;
  const LoadedData &data_;
  const core::Context &model_;
  std::size_t linear_;
  DesignMatrixSize matrix_;  // without the rows of the training data
  std::string arrangement_;
  const Registry &reg_;
  std::string file_;       // the file of -c
  std::string potential_;  // the potential it includes; empty for none
  std::vector<std::string> out_;

  /* The source of the line at @p at. */
  Origin line_of(const LineOrigin &at) const {
    Origin o;
    o.lines = {at.first};
    if (!(at.included_by.empty() && at.file == file_))
      o.file = at.file;
    return o;
  }

  static Origin words(const std::string &w) {
    Origin o;
    o.words = w;
    return o;
  }

  /* "line 9", "line 9 of fit.inc". */
  static std::string where(const Origin &o) {
    return lines_words(o.lines) + (o.file.empty() ? "" : " of " + o.file);
  }

  /* The source of the value of the key @p key of the architecture, @p o:
   * the lines of its file that give it, or the potential that holds it;
   * false for a key that no line gives. */
  bool key_origin(const std::string &key, Origin &o) const {
    const std::vector<core::KeyLine> lines = fm_.architecture.key_lines(key);
    if (lines.empty())
      return false;
    const core::KeyLine &l = lines.front();
    o = Origin();
    if (l.potential && l.source != file_) {
      o.words = l.source;
      return true;
    }
    for (const core::KeyLine &k : lines)
      if (k.source == l.source)
        o.lines.push_back(k.line);
    if (l.source != file_)
      o.file = l.source;
    return true;
  }

  Origin origin(const SettingLine &l) const {
    switch (l.source) {
    case Source::Line:
      return line_of(l.origin);
    case Source::Default:
      return words("default");
    case Source::Implied: {
      const SettingLine *by = at_origin(fm_.completed, l.origin);
      return words("implied by " +
                   (by ? by->key + " " + given_text(*by)
                       : where(line_of(l.origin))));
    }
    case Source::Option:
      return words("option " + option_of(l.key));
    case Source::Fitted:
      return words("fitted");
    }
    return Origin();
  }

  /* The item of a line of a block: its key and values, continued under
   * its values. */
  Item item(const SettingLine &l) const {
    Item i{l.key + (l.values.empty() ? "" : " " + join(l.values, " ")),
           origin(l), l.key.size() + 1, std::string()};
    return i;
  }

  void strategy() {
    const SettingLine *line = fm_.completed.line("STRATEGY");
    const std::string text =
        "Strategy  " + fm_.strategy + " " +
        source_of(line ? origin(*line) : words("default")) + ": " +
        arrangement_;
    if (text.size() <= kWidth)
      out_.push_back(text);
    else
      wrap(out_, 0, text, 2);
  }

  void data_blocks() {
    // A run of no DATA block (TRAINING NONE, and a stage that scores a
    // script alone) has no part of its data.
    if (fm_.data.empty())
      return;
    out_.push_back("Data");
    for (const DataView &d : fm_.data) {
      const std::string name =
          d.id.empty() ? "DATA of " + where(line_of(d.origin))
                       : d.id + " " + source_of(line_of(d.origin));
      std::string text = name + ": " + count(d.files.size(), "file", "files");
      const LoadedSet *set = data_.find(d.id, DataRole::Training);
      if (!set)
        set = data_.find(d.id, DataRole::Validation);
      // The structures its filters keep, of those its files hold.
      if (set) {
        const std::size_t kept = set->structures.size();
        const std::size_t read = kept + set->report.n_dropped_energy +
                                 set->report.n_dropped_force;
        text += ", " + (read == kept ? std::string()
                                     : std::to_string(kept) + " of ") +
                count(read, "structure", "structures");
      }
      std::vector<std::string> readers;
      if (!d.training_of.empty())
        readers.push_back("training data of " + stages_text(d.training_of));
      if (!d.validation_of.empty())
        readers.push_back("validation data of " +
                          stages_text(d.validation_of));
      text += "; " + (readers.empty() ? std::string("read by no stage")
                                      : join(readers, "; "));
      wrap(out_, 2, text, 4);
      std::vector<Item> lines;
      for (const SettingLine &l : fm_.completed.blocks[d.block].lines)
        lines.push_back(item(l));
      rows(out_, "    ", lines);
    }
  }

  void transforms() {
    out_.push_back("Transforms");
    const LoadTransformReport &r = data_.report;
    Origin o;
    if (!key_origin("LSCALE", o))
      o = words("default");
    const std::string lscale =
        "LSCALE " + core::format_roundtrip(r.lscale) + " " + source_of(o);
    // The values, an element and its energy, each one unit of a line.
    std::vector<std::string> values;
    for (const auto &e : r.eshift)
      values.push_back(core::PeriodicTable::find_by_Z(e.first).symbol + " " +
                       core::format_roundtrip(e.second));
    std::vector<std::string> eshift{"ESHIFT"};
    if (r.eshift_source == LoadTransformReport::EshiftSource::User) {
      if (!key_origin("ESHIFT", o))
        o = words("default");
      eshift.insert(eshift.end(), values.begin(), values.end());
      eshift.push_back(source_of(o));
    } else if (r.eshift_source != LoadTransformReport::EshiftSource::None) {
      const std::string key =
          r.eshift_source == LoadTransformReport::EshiftSource::Atom
              ? "ESHIFT_ATOM"
              : "ESHIFT_DBATOM";
      const SettingLine *line = fm_.completed.line(key);
      for (const char *w : {"derived", "by"})
        eshift.push_back(w);
      eshift.push_back(key);
      if (line)
        eshift.push_back(source_of(origin(*line)));
      derivation(eshift, r.eshift_source ==
                             LoadTransformReport::EshiftSource::Atom);
      eshift.insert(eshift.end(), values.begin(), values.end());
    } else {
      // No ESHIFT: the lines of the settings that would derive it.
      std::vector<std::string> written;
      for (const char *key : kOfTransforms)
        if (const SettingLine *l = fm_.completed.line(key))
          if (l->source != Source::Default)
            written.push_back(l->key + " " + join(l->values, " ") + " " +
                              source_of(origin(*l)));
      eshift.push_back(written.empty() ? "none" : "none:");
      for (std::size_t k = 0; k < written.size(); ++k)
        eshift.push_back(written[k] + (k + 1 < written.size() ? "," : ""));
    }
    const std::string both = "  " + lscale + "; " + join(eshift, " ");
    if (both.size() <= kWidth) {
      out_.push_back(both);
    } else {
      out_.push_back("  " + lscale);
      flow(out_, "  ", "    ", eshift);
    }
  }

  /* The units of a line (flow()) of a derivation of ESHIFT after its key
   * and its source: the blocks it reads, the training data of the run, by
   * their IDs (the one block without one as "DATA of line 3"), then what
   * it takes of them, before the values: "from train, ext: 200 structures
   * with an energy;" for ESHIFT_DBATOM; for ESHIFT_ATOM (@p atom), the
   * one-atom structures with an energy of each element, with their blocks
   * where it reads several, "from train, ext: one-atom structures Nb 2 in
   * train, Ta 1 in train and 1 in ext;". A block, a count and an element
   * with its counts are each one unit. */
  void derivation(std::vector<std::string> &words, bool atom) const {
    std::vector<const LoadedSet *> training;
    for (const LoadedSet &set : data_.sets)
      if (set.role == DataRole::Training)
        training.push_back(&set);
    if (training.empty())
      return;
    std::vector<std::string> names;
    for (const LoadedSet *set : training) {
      std::string name = set->block;
      if (name.empty())
        for (const DataView &d : fm_.data)
          if (d.id.empty())
            name = "DATA of " + where(line_of(d.origin));
      names.push_back(name);
    }
    for (std::size_t k = 0; k < names.size(); ++k)
      words.push_back((k == 0 ? "from " : "") + names[k] +
                      (k + 1 < names.size() ? "," : ":"));
    if (!atom) {
      std::size_t n = 0;
      for (const LoadedSet *set : training)
        for (const auto &st : set->structures)
          if (st.eweight != 0.0)
            ++n;
      words.push_back(std::to_string(n) +
                      (n == 1 ? " structure" : " structures") +
                      " with an energy;");
      return;
    }
    // Each element with its one-atom structures with an energy, in each
    // block that holds one.
    std::map<int, std::vector<std::pair<std::size_t, std::size_t>>> counts;
    for (std::size_t k = 0; k < training.size(); ++k)
      for (const auto &e : isolated_atom_counts({&training[k]->structures}))
        if (e.second > 0)
          counts[e.first].push_back({e.second, k});
    words.push_back("one-atom structures");
    std::size_t left = counts.size();
    for (const auto &c : counts) {
      std::string w = core::PeriodicTable::find_by_Z(c.first).symbol;
      for (std::size_t j = 0; j < c.second.size(); ++j)
        w += (j > 0 ? " and " : " ") + std::to_string(c.second[j].first) +
             (training.size() > 1 ? " in " + names[c.second[j].second]
                                  : std::string());
      words.push_back(w + (--left > 0 ? "," : ";"));
    }
  }

  /* A row of the table of parameters: its key, the number of its values,
   * its class and what each stage does with it. */
  struct Parameter {
    std::string key;
    std::size_t number = 0;
    std::string kind;
    /// For each stage, the texts of its cell, each on a row of its own.
    std::vector<std::vector<std::string>> stages;
  };

  /* What the stage of @p view does with the linear parameters: they are
   * fitted, but those that a FIX line holds. */
  std::vector<std::string> linear_cell(const StageView &view) const {
    std::set<std::size_t> fixed;
    std::vector<std::string> held;
    for (const SettingLine &l : view.fix) {
      std::vector<std::size_t> n;
      if (core::to_upper(l.values.front()) == "LINEAR")
        for (std::size_t i = 1; i <= linear_; ++i)
          n.push_back(i);
      else if (l.values.size() > 1)
        n = indices_of(l.values[1]);
      fixed.insert(n.begin(), n.end());
      held.push_back(ranges(n) + " fixed " + source_of(origin(l)));
    }
    if (fixed.empty()) {
      std::string text = "fitted";
      Origin o;
      if (fm_.architecture.has_stored("WEIGHTS") && key_origin("WEIGHTS", o))
        text += ": the " + std::to_string(fm_.architecture.size("WEIGHTS")) +
                " values of " + (o.lines.empty() ? o.words : where(o)) +
                " are replaced";
      return {text};
    }
    std::vector<std::size_t> fitted;
    for (std::size_t i = 1; i <= linear_; ++i)
      if (!fixed.count(i))
        fitted.push_back(i);
    std::vector<std::string> out;
    if (!fitted.empty())
      out.push_back(ranges(fitted) + " fitted");
    out.insert(out.end(), held.begin(), held.end());
    return out;
  }

  /* The source of the parameter of the path @p path (TA.DENSITY.CENTRES)
   * of the DESCRIPTOR block of the ID @p id: the line of its key in the
   * blocks of the path, or the potential that holds the block; the default
   * for a key that the block does not write. */
  std::string path_source(const std::string &id,
                          const std::string &path) const {
    std::vector<std::string> parts;
    std::istringstream split_path(path);
    for (std::string p; std::getline(split_path, p, '.');)
      parts.push_back(core::to_upper(p));
    const auto upper_words = [](const std::string &line) {
      std::istringstream in(line.substr(0, line.find('#')));
      std::vector<std::string> out;
      for (std::string w; in >> w;)
        out.push_back(core::to_upper(w));
      return out;
    };
    for (const core::ConfigBlock &b : fm_.architecture.blocks("DESCRIPTOR")) {
      const std::vector<std::string> opening =
          b.lines.empty() ? std::vector<std::string>()
                          : upper_words(b.lines.front());
      if (opening.size() < 2 || opening[1] != core::to_upper(id))
        continue;
      if (b.source != file_ && b.source == potential_)
        return source_of(words(b.source));
      // The blocks open on a line of one word and close on its END line.
      std::vector<std::string> open{parts.empty() ? "" : parts.front()};
      for (std::size_t k = 1; k < b.lines.size(); ++k) {
        const std::vector<std::string> w = upper_words(b.lines[k]);
        if (w.empty())
          continue;
        if (w.size() == 1 && w[0].rfind("END", 0) == 0) {
          if (open.size() > 1)
            open.pop_back();
        } else if (w.size() == 1) {
          open.push_back(w[0]);
        } else if (!parts.empty() && w[0] == parts.back() &&
                   std::vector<std::string>(parts.begin(), parts.end() - 1) ==
                       open) {
          Origin o;
          o.lines = {b.first_line + k};
          if (b.source != file_)
            o.file = b.source;
          return source_of(o);
        }
      }
    }
    return source_of(words("default"));
  }

  /* "fixed at 5.3 [line 4]" for one value, "fixed [line 5]" for more. */
  static std::string fixed_cell(const std::vector<std::string> &values,
                                const std::string &source) {
    return "fixed" +
           (values.size() == 1 ? " at " + value_text(values.front())
                               : std::string()) +
           " " + source;
  }

  /* The bounds of the FIT line @p l of a value: "4.0 to 6.5", "0.01 to 1.0
   * LOG", "AUTO RATIO 0.2" (the words after its list of indices). */
  static std::string bounds_text(const SettingLine &l) {
    std::vector<std::string> w(l.values.begin() +
                                   std::min<std::size_t>(2, l.values.size()),
                               l.values.end());
    if (w.size() >= 2 && core::is_number(w[0]) && core::is_number(w[1])) {
      w[0] += " to " + w[1];
      w.erase(w.begin() + 1);
    }
    return join(w, " ");
  }

  /* What the stage of @p view does with the @p count values of the key or
   * path @p name, fixed at @p fixed unless a FIT line of the stage names
   * them: "fitted, 4.0 to 6.5 [line 17]" for one value, the indices before
   * it for more, and those it leaves fixed. */
  std::vector<std::string> fitted_cell(const StageView &view,
                                       const std::string &name,
                                       std::size_t count,
                                       const std::string &fixed) const {
    std::vector<std::string> out;
    std::set<std::size_t> fitted;
    for (const SettingLine &l : view.fit) {
      if (l.values.size() < 3 || core::to_upper(l.values[0]) != name)
        continue;
      const std::vector<std::size_t> n = indices_of(l.values[1]);
      fitted.insert(n.begin(), n.end());
      out.push_back((count == 1 ? std::string() : ranges(n) + " ") +
                    "fitted, " + bounds_text(l) + " " + source_of(origin(l)));
    }
    if (out.empty())
      return {fixed};
    std::vector<std::size_t> rest;
    for (std::size_t i = 1; i <= count; ++i)
      if (!fitted.count(i))
        rest.push_back(i);
    if (!rest.empty())
      out.push_back(ranges(rest) + " fixed");
    return out;
  }

  /* What a stage of the stages @p later after the first does with the
   * linear parameters: the first stage fits them in each of its
   * executions, but those that a FIX line holds there, which the stage
   * fits by a FIT line of WEIGHTS or leaves fixed. */
  std::vector<std::string> later_linear_cell(const StageView &first,
                                             const StageView &view) const {
    std::set<std::size_t> held;
    for (const SettingLine &l : first.fix) {
      if (core::to_upper(l.values.front()) == "LINEAR")
        for (std::size_t i = 1; i <= linear_; ++i)
          held.insert(i);
      else if (l.values.size() > 1)
        for (std::size_t i : indices_of(l.values[1]))
          held.insert(i);
    }
    std::vector<std::size_t> by_first;
    for (std::size_t i = 1; i <= linear_; ++i)
      if (!held.count(i))
        by_first.push_back(i);
    std::vector<std::string> out;
    const std::string inside = "fitted by stage " +
                               std::to_string(first.number) +
                               " in each evaluation";
    if (!by_first.empty())
      out.push_back(held.empty() ? inside : ranges(by_first) + " " + inside);
    if (!held.empty()) {
      std::vector<std::string> cells =
          fitted_cell(view, "WEIGHTS", linear_, std::string());
      if (cells.size() == 1 && cells.front().empty()) {
        std::vector<std::size_t> n(held.begin(), held.end());
        cells = {ranges(n) + " fixed"};
      } else if (!cells.empty() &&
                 cells.back().find(" fixed") != std::string::npos) {
        // Of the rest, those held: the others stage 1 fits.
        std::set<std::size_t> fitted;
        for (const SettingLine &l : view.fit)
          if (l.values.size() >= 3 &&
              core::to_upper(l.values[0]) == "WEIGHTS")
            for (std::size_t i : indices_of(l.values[1]))
              fitted.insert(i);
        std::vector<std::size_t> fixed;
        for (std::size_t i : held)
          if (!fitted.count(i))
            fixed.push_back(i);
        cells.pop_back();
        if (!fixed.empty())
          cells.push_back(ranges(fixed) + " fixed");
      }
      out.insert(out.end(), cells.begin(), cells.end());
    }
    return out;
  }

  /* The table has a column for each stage. A stage of a closed-form solver
   * fits no nonlinear parameter: with stages after it, its column says
   * "fixed" and the last says where a value comes from. */
  void parameters() {
    std::vector<const StageView *> views;
    for (const auto &st : fm_.stages)
      views.push_back(&st.second);
    const StageView &first = *views.front();
    const bool several = views.size() > 1;
    // The cells of the stages of a row, from the cell of its last stage
    // that a stage of a closed-form solver gives.
    const auto cells = [&](const std::string &name, std::size_t count,
                           const std::string &fixed) {
      std::vector<std::vector<std::string>> out;
      for (std::size_t k = 0; k < views.size(); ++k)
        out.push_back(k == 0 && several
                          ? std::vector<std::string>{"fixed"}
                          : fitted_cell(*views[k], name, count, fixed));
      return out;
    };
    std::vector<Parameter> table;
    {
      Parameter w{"WEIGHTS", linear_, "linear", {}};
      w.stages.push_back(linear_cell(first));
      for (std::size_t k = 1; k < views.size(); ++k)
        w.stages.push_back(later_linear_cell(first, *views[k]));
      table.push_back(w);
    }
    // A nonlinear parameter is fixed in a stage of a closed-form solver;
    // one of a term that is off is no parameter of the model.
    for (const auto &k : kNonlinear) {
      if (!model_.has_stored(k.key) ||
          (k.term && model_.has_stored(k.term) && !model_.get<bool>(k.term)))
        continue;
      std::vector<std::string> numbers;
      for (const std::string &v : model_(k.key))
        if (core::is_number(v))
          numbers.push_back(v);
      if (numbers.empty())
        continue;
      Origin o;
      if (!key_origin(k.key, o))
        o = words(std::string("default") +
                  (std::string(k.key) != "WATOM" ? ""
                   : numbers.size() == 1         ? ": the atomic number"
                                                 : ": the atomic numbers"));
      table.push_back(
          Parameter{k.key, numbers.size(), "nonlinear",
                    cells(k.key, numbers.size(),
                          fixed_cell(numbers, source_of(o)))});
    }
    // The parameters of the DESCRIPTOR blocks, by their paths.
    if (!model_.blocks("DESCRIPTOR").empty())
      for (const models::EmbedParameterBinding &b :
           models::embed_bindings(model_)) {
        std::vector<std::string> values;
        for (double v : b.values)
          values.push_back(core::format_roundtrip(v));
        table.push_back(Parameter{
            b.path, b.values.size(), "nonlinear",
            cells(core::to_upper(b.path), b.values.size(),
                  fixed_cell(values, path_source(b.owner, b.path)))});
      }

    std::size_t key_width = 7;
    for (const Parameter &p : table)
      key_width = std::max(key_width, p.key.size());
    key_width += 2;
    // The column of each stage starts after the widest cell of the stage
    // before it; the last cell of a row wraps.
    std::vector<std::size_t> column{2 + key_width + 8 + kLabel};
    std::string heading = "  " + pad("key", key_width) + "number  " +
                          pad("class", kLabel);
    for (std::size_t k = 0; k < views.size(); ++k) {
      const std::string name = "stage " + std::to_string(views[k]->number);
      std::size_t width = name.size();
      if (k + 1 < views.size())
        for (const Parameter &p : table)
          for (const std::string &text : p.stages[k])
            width = std::max(width, text.size());
      heading = pad(heading, column.back()) + name;
      column.push_back(column.back() + width + 2);
    }
    out_.push_back("Parameters");
    out_.push_back(heading);
    for (const Parameter &p : table) {
      const std::string number = std::to_string(p.number);
      const std::string head =
          "  " + pad(p.key, key_width) +
          std::string(number.size() < 6 ? 6 - number.size() : 0, ' ') +
          number + "  " + pad(p.kind, kLabel);
      // The rows of the cells, the cells of each stage in its column.
      std::vector<std::vector<std::string>> lines(p.stages.size());
      std::size_t height = 0;
      for (std::size_t k = 0; k < p.stages.size(); ++k) {
        for (const std::string &text : p.stages[k]) {
          if (k + 1 < p.stages.size()) {
            lines[k].push_back(text);
            continue;
          }
          std::vector<std::string> wrapped;
          wrap(wrapped, column[k], text);
          for (const std::string &l : wrapped)
            lines[k].push_back(l.substr(column[k]));
        }
        height = std::max(height, lines[k].size());
      }
      for (std::size_t r = 0; r < height; ++r) {
        std::string row = r == 0 ? head : std::string();
        for (std::size_t k = 0; k < lines.size(); ++k)
          if (r < lines[k].size())
            row = pad(row, column[k]) + lines[k][r];
        out_.push_back(row);
      }
    }
  }

  /* The words W of the FIT lines of @p view that fit the objective setting
   * W of the stage itself, by the algorithm the line implies (FIT LAMBDA,
   * the evidence approximation). */
  std::set<std::string> fitted_by_stage(const StageView &view) const {
    std::set<std::string> out;
    for (const SettingLine &f : view.fit) {
      if (f.values.size() != 1)
        continue;
      const std::string w = core::to_upper(f.values.front());
      for (const AlgorithmEntry &a : reg_.algorithms)
        if (a.implied_by == w && reg_.key(w, "OBJECTIVE"))
          out.insert(w);
    }
    return out;
  }

  void stage(const StageView &view) {
    const CompletedBlock &block = fm_.completed.blocks[view.block];
    const std::set<std::string> by_stage = fitted_by_stage(view);
    out_.push_back("Stage " + std::to_string(view.number));
    // Its lines, each with its key as its label; the default TRAINING line
    // names the one DATA block, and TRAINING NONE says what it means.
    for (const SettingLine &l : block.lines) {
      Item i{join(l.values, " "), origin(l), 0, std::string()};
      if (l.key == "TRAINING" && l.source == Source::Default)
        i.origin = words("default: the one block");
      if (l.key == "TRAINING" && view.no_training)
        i.text += ": the stage reads no training data";
      if (l.key == "FIT" && l.values.size() == 1 &&
          by_stage.count(core::to_upper(l.values.front()))) {
        // The evidence approximation, or the criterion of a
        // LAMBDA_CRITERION line of its SOLVER block.
        const models::LambdaCriterion c = criterion(view);
        i.text += c == models::LambdaCriterion::Evidence
                      ? std::string("  by the evidence")
                      : "  by " + std::string(models::lambda_criterion_name(c));
      }
      rows(out_, "  " + pad(l.key, kLabel), {i});
    }
    // The one DATA block, without an ID, which no line names.
    if (!block.line("TRAINING") && !view.training.empty() &&
        fm_.data[view.training.front()].id.empty())
      rows(out_, "  " + pad("TRAINING", kLabel),
           {Item{"the DATA block of " +
                     where(line_of(fm_.data[view.training.front()].origin)),
                 words("default: the one block"), 0, std::string()}});
    for (const CompletedBlock &b : block.blocks)
      setting_block(b, view, by_stage);
    replaced_algorithm(view, block);
    if (!potential_.empty())
      wrap(out_, 2,
           "The objective and the solver are those of " + file_ +
               "; the record of " + potential_ +
               " shows those of the fit that wrote it.");
  }

  /* Why the stage of @p view does not read the objective setting @p l;
   * empty when it reads it. */
  /* How FIT LAMBDA of the stage of @p view chooses LAMBDA: the line
   * LAMBDA_CRITERION of its SOLVER block, the evidence approximation
   * without it. */
  models::LambdaCriterion criterion(const StageView &view) const {
    const CompletedBlock *solver =
        fm_.completed.blocks[view.block].block("SOLVER");
    const SettingLine *k = solver ? solver->line("LAMBDA_CRITERION") : nullptr;
    return k && !k->values.empty()
               ? models::lambda_criterion_of(k->values.front())
               : models::LambdaCriterion::Evidence;
  }

  std::string not_read(const SettingLine &l, const CompletedBlock &objective,
                       const StageView &view,
                       const std::set<std::string> &by_stage) const {
    if (by_stage.count(l.key))
      return "under FIT " + l.key;
    const KeyEntry *entry = reg_.key(l.key, "OBJECTIVE");
    if (entry && !entry->read_with.empty()) {
      const bool fits = std::any_of(
          view.fit.begin(), view.fit.end(), [&](const SettingLine &f) {
            return f.values.size() == 1 &&
                   core::to_upper(f.values.front()) == entry->read_with;
          });
      if (!fits)
        return "without FIT " + entry->read_with;
      // ALPHA and BETA start the evidence approximation, which a
      // cross-validation of LAMBDA_CRITERION replaces.
      const models::LambdaCriterion c = criterion(view);
      if (entry->read_with == "LAMBDA" &&
          c != models::LambdaCriterion::Evidence)
        return std::string("under LAMBDA_CRITERION ") +
               models::lambda_criterion_name(c);
    }
    for (const auto &q : kOfQuantity)
      if (l.key == q.key)
        if (const SettingLine *on = objective.line(q.quantity))
          if (!on->values.empty() && on->values.front() == "false")
            return std::string("without ") + q.quantity + " true";
    return std::string();
  }

  /* The rows of the block @p b of the stage of @p view (OBJECTIVE,
   * SOLVER), labelled with its name, and of each block inside it. A
   * setting that the stage does not read is left out, or, written, said
   * not to be used; the settings read with a FIT line are its start. */
  void setting_block(const CompletedBlock &b, const StageView &view,
                     const std::set<std::string> &by_stage) {
    std::vector<Item> items;
    bool written_terms = false;  // a line of the block gives a loss term
    for (const SettingLine &l : b.lines) {
      Item i = item(l);
      if (view.inside > 0 && l.source == Source::Default)
        i.origin = around_default(b, l, view);
      const KeyEntry *term = reg_.key(l.key, "OBJECTIVE");
      written_terms = written_terms || (b.name == "OBJECTIVE" && term &&
                                        term->loss_term &&
                                        l.source != Source::Default);
      const std::string why =
          b.name == "OBJECTIVE" ? not_read(l, b, view, by_stage) : "";
      if (!why.empty()) {
        if (l.source == Source::Default)
          continue;
        i.text += ": not used " + why;
      } else if (b.name == "OBJECTIVE") {
        const KeyEntry *entry = reg_.key(l.key, "OBJECTIVE");
        if (entry && !entry->read_with.empty())
          i.set = entry->read_with;
      }
      items.push_back(i);
    }
    // A run of settings read with FIT LAMBDA of one source: the start of
    // the evidence approximation.
    for (std::size_t k = 0; k < items.size(); ++k)
      if (!items[k].set.empty() &&
          (k + 1 == items.size() || items[k + 1].set != items[k].set ||
           items[k + 1].origin.key() != items[k].origin.key()))
        items[k].text += items[k].set == "LAMBDA"
                             ? ": the start of the evidence"
                             : ": read with FIT " + items[k].set;
    rows(out_, "  " + pad(b.name, kLabel), items);
    // The lines of a loss term replace the default terms of a stage around
    // a fit.
    if (written_terms && view.inside > 0 && !reg_.around.terms.empty()) {
      std::size_t n = 0;
      for (const SettingLine &l : b.lines) {
        const KeyEntry *term = reg_.key(l.key, "OBJECTIVE");
        n += term && term->loss_term ? 1 : 0;
      }
      wrap(out_, 2 + kLabel,
           std::string("(the default terms are replaced by the ") +
               (n == 1 ? "line" : "lines") + " of the block)");
    }
    for (const CompletedBlock &inner : b.blocks)
      setting_block(inner, view, by_stage);
  }

  /* The source of the default line @p l of the block @p b of the stage of
   * @p view, a stage around a fit: a default loss term with its weight,
   * "default: weight 1/ESIGMA^2, ESIGMA 1 of stage 1", and the budget of the
   * default algorithm with the settings it takes, "default: 25 for each of
   * 1 fitted value"; "default" for another. */
  Origin around_default(const CompletedBlock &b, const SettingLine &l,
                        const StageView &view) const {
    const AroundDefaults &around = reg_.around;
    if (b.name == "OBJECTIVE")
      for (const AroundDefaults::Term &t : around.terms) {
        if (t.key != l.key)
          continue;
        const CompletedBlock *in =
            fm_.stages.count(view.inside)
                ? fm_.completed.blocks[fm_.stages.at(view.inside).block].block(
                      "OBJECTIVE")
                : nullptr;
        const SettingLine *scale = in ? in->line(t.scale) : nullptr;
        return words("default: weight 1/" + t.scale + "^2, " + t.scale +
                     " " +
                     (scale && !scale->values.empty() ? scale->values.front()
                                                      : std::string()) +
                     " of stage " + std::to_string(view.inside));
      }
    if (b.name == "SOLVER") {
      const AroundDefaults::SolverLine *per = nullptr;
      bool of_algorithm = false;
      for (const AroundDefaults::SolverLine &d : around.solver) {
        of_algorithm = of_algorithm || d.key == l.key;
        if (d.per_fitted_value)
          per = &d;
      }
      const SettingLine *budget = per ? b.line(per->key) : nullptr;
      if (of_algorithm && budget && budget->source == Source::Default) {
        const unsigned long long each = std::stoull(per->value);
        const unsigned long long n =
            each > 0 ? std::stoull(budget->values.front()) / each : 0;
        return words("default: " + per->value + " for each of " +
                     std::to_string(n) + " fitted value" +
                     (n == 1 ? "" : "s"));
      }
    }
    return words("default");
  }

  /* A line under the solver of a stage whose written LIB and ALGO replace
   * the default algorithm: that of its form, or the one a FIT line
   * implies. */
  void replaced_algorithm(const StageView &view, const CompletedBlock &block) {
    const CompletedBlock *solver = block.block("SOLVER");
    const SettingLine *lib = solver ? solver->line("LIB") : nullptr;
    const SettingLine *algo = solver ? solver->line("ALGO") : nullptr;
    const FormEntry *form = reg_.form(view.form);
    if (!lib || !algo || lib->source != Source::Line || !form)
      return;
    // The default of the form, or of a stage around a fit.
    std::string by_default =
        !form->lib.empty() ? form->lib + ":" + form->algo
        : view.inside > 0 && !reg_.around.lib.empty()
            ? reg_.around.lib + ":" + reg_.around.algo
            : std::string();
    if (by_default.empty())
      return;
    for (const SettingLine &f : view.fit)
      for (const AlgorithmEntry &a : reg_.algorithms)
        if (!a.implied_by.empty() && f.values.size() == 1 &&
            core::to_upper(f.values.front()) == a.implied_by &&
            std::find(a.forms.begin(), a.forms.end(), form->name) !=
                a.forms.end())
          by_default = a.lib + ":" + a.name;
    if (by_default == lib->values.front() + ":" + algo->values.front())
      return;
    wrap(out_, 2 + kLabel,
         "(LIB and ALGO replace the default algorithm, " + by_default + ")");
  }

  /* The design matrix of the fit of stage 1 with its training data: its
   * rows of each kind and its columns, and the memory of the matrices that
   * the fit holds, or that it builds none; nothing without training data.
   * In a nested fit, where a stage is around the fit of stage 1, it is the
   * matrix of one evaluation, and each evaluation that runs at the same
   * time holds one. */
  void design_matrix() {
    DesignMatrixSize m = matrix_;
    for (const LoadedSet &set : data_.sets)
      if (set.role == DataRole::Training)
        m.add(set.structures);
    if (m.energies == 0)
      return;
    const bool nested =
        std::any_of(fm_.stages.begin(), fm_.stages.end(),
                    [](const auto &s) { return s.second.inside == 1; });
    out_.push_back(nested ? "Design matrix of one evaluation"
                          : "Design matrix");
    if (m.matrices == 0) {
      out_.push_back("  none: the fit of stage 1 builds none");
      return;
    }
    const std::string each = memory_text(m.bytes());
    std::string size = std::to_string(m.rows()) + " rows x " +
                       count(m.cols, "column", "columns") + ", ";
    if (m.matrices == 2)
      size += memory_text(m.matrices * m.bytes()) +
              ": the matrix and its copy, " + each + " each";
    else
      size += each;
    wrap(out_, 2, size, 4);
    std::vector<std::string> kinds{count(m.energies, "energy", "energies")};
    if (m.forces > 0)
      kinds.push_back(std::to_string(m.forces) + " force components");
    if (m.stresses > 0)
      kinds.push_back(std::to_string(m.stresses) + " stress components");
    kinds.push_back(std::to_string(m.cols) + " for LAMBDA");
    wrap(out_, 2, "rows: " + join(kinds, ", "), 8);
    if (nested)
      wrap(out_, 2,
           "Evaluations that run at the same time on several workers hold "
           "one each.");
  }

  /* The run settings that a stage reads, each with its source: those of
   * the transforms are stated with them, and AUDIT_SAMPLE is read only
   * with AUDIT warn or error. */
  void run() {
    out_.push_back("Run");
    const SettingLine *audit = fm_.completed.line("AUDIT");
    const bool audits = !audit || audit->values.empty() ||
                        core::to_upper(audit->values.front()) != "OFF";
    std::vector<Item> items;
    for (const SettingLine &l : fm_.completed.lines) {
      if (l.key == "STRATEGY" ||
          std::find(std::begin(kOfTransforms), std::end(kOfTransforms),
                    l.key) != std::end(kOfTransforms))
        continue;
      Item i = item(l);
      if (l.key == "AUDIT_SAMPLE" && !audits) {
        if (l.source == Source::Default)
          continue;
        i.text += ": not used under AUDIT off";
      }
      items.push_back(i);
    }
    rows(out_, "  ", items);
  }
};

}  // namespace

std::vector<std::string> start_report(const FitMode &fitmode,
                                      const LoadedData &data,
                                      const core::Context &model,
                                      std::size_t linear,
                                      const DesignMatrixSize &matrix,
                                      const std::string &arrangement,
                                      const Registry &registry) {
  return Report(fitmode, data, model, linear, matrix, arrangement, registry)
      .lines();
}

void print_start_report(std::ostream &out, const FitMode &fitmode,
                        const LoadedData &data, const core::Context &model,
                        std::size_t linear, const DesignMatrixSize &matrix,
                        const std::string &arrangement,
                        const Registry &registry) {
  for (const std::string &line : start_report(fitmode, data, model, linear,
                                              matrix, arrangement, registry))
    out << line << '\n';
  out.flush();
}

}  // namespace fit
}  // namespace mlip
}  // namespace tadah
