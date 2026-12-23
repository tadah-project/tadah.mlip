// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fit/writer.h>

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/config_lines.h>
#include <tadah/core/context.h>
#include <tadah/core/number_format.h>
#include <tadah/core/potential_format.h>
#include <tadah/core/retired_keys.h>
#include <tadah/core/utils.h>
#include <tadah/mlip/engines/engine_factory.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/key_provenance.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>
#include <tadah/mlip/weight_provisioning.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <fstream>
#include <functional>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

namespace {

using core::IncludeLine;
using core::LineOrigin;
using core::LogicalLine;

const std::size_t npos = std::string::npos;
/* The width of a comment line that the writer writes. */
const std::size_t kWidth = 79;

std::string upper(const std::string &s) { return core::to_upper(s); }

/* A line of a key and its values, one blank between words. */
std::string line_of(const std::string &key,
                    const std::vector<std::string> &values) {
  std::string out = key;
  for (const std::string &v : values)
    out += " " + v;
  return out;
}

/* The words of @p text that are no blanks, in order. */
std::vector<std::string> words_of(const std::string &text) {
  std::vector<std::string> out;
  std::size_t at = 0;
  while ((at = text.find_first_not_of(" \t\r", at)) != npos) {
    const std::size_t end = text.find_first_of(" \t\r", at);
    out.push_back(text.substr(at, end == npos ? npos : end - at));
    at = end;
  }
  return out;
}

/* Where each word of the physical line @p text ends, before its comment. */
std::vector<std::size_t> word_ends(const std::string &text) {
  const std::string code = text.substr(0, text.find('#'));
  std::vector<std::size_t> out;
  std::size_t at = 0;
  while ((at = code.find_first_not_of(" \t\r", at)) != npos) {
    at = code.find_first_of(" \t\r", at);
    out.push_back(at == npos ? code.size() : at);
  }
  return out;
}

bool blank(const std::string &text) {
  return text.find_first_not_of(" \t\r") == npos;
}

/* A physical line of a comment alone: blanks, then the comment. */
bool comment_only(const std::string &text) {
  const std::size_t at = text.find_first_not_of(" \t\r");
  return at != npos && text[at] == '#';
}

/* The blanks a physical line starts with. */
std::size_t lead_of(const std::string &text) {
  const std::size_t at = text.find_first_not_of(" \t");
  return at == npos ? text.size() : at;
}

/* The comment of a physical line, from its first '#' without the blanks at
 * its end; empty for none. */
std::string comment_of(const std::string &text) {
  const std::size_t at = text.find('#');
  return at == npos ? std::string() : core::trim(text.substr(at));
}

/* @p text and the comment @p comment at the column @p column when the text
 * ends before it, else two blanks after the text. */
std::string with_comment(const std::string &text, const std::string &comment,
                         std::size_t column) {
  if (comment.empty())
    return text;
  const std::size_t at = std::max(column, text.size() + 2);
  return text + std::string(at - text.size(), ' ') + comment;
}

/* The lines of @p text as comment lines of at most @p width characters. */
std::vector<std::string> comment_lines(const std::string &text,
                                       std::size_t width = kWidth) {
  std::vector<std::string> out;
  std::string line = "#";
  for (const std::string &w : words_of(text)) {
    if (line.size() > 1 && line.size() + 1 + w.size() > width) {
      out.push_back(line);
      line = "#";
    }
    line += " " + w;
  }
  if (line.size() > 1)
    out.push_back(line);
  return out;
}

/* The ITaskInput of tadah train: its configuration file and the options;
 * of the command @p task, HPO for tadah hpo. */
class TrainInput : public ITaskInput {
public:
  TrainInput(const std::string &configuration,
             const std::map<std::string, std::vector<std::string>> &options,
             const std::string &task = "TRAIN")
      : task_(task) {
    for (const auto &o : options)
      data_[upper(o.first)] = o.second;
    data_["CONFIG"] = {configuration};
  }
  std::string getTaskName() const override { return task_; }
  std::unordered_map<std::string, std::vector<std::string>>
  getKeyValueData() const override {
    return data_;
  }

private:
  std::string task_;
  std::unordered_map<std::string, std::vector<std::string>> data_;
};

/* A file of the configuration, as the writer reads it. */
struct File {
  std::string path;  // as the parse names it
  std::vector<IncludeLine> included_by;
  std::vector<std::string> physical;
  std::vector<LogicalLine> logical;
  /* The logical line of each physical line; -1 for a blank or comment line. */
  std::vector<long> owner;
  /* Whether a logical line opens a DESCRIPTOR block or stands in one. */
  std::vector<bool> descriptor;
  /* Whether a comment line continues the comment of the line above it, at
   * its column. */
  std::vector<bool> continues;
  /* A file whose own key lines have WEIGHTS. */
  bool potential = false;
  /* A potential whose own key lines have no POTENTIAL_FORMAT line: a
   * potential of an earlier release. */
  bool earlier = false;

  LineOrigin origin(std::size_t first, std::size_t last) const {
    LineOrigin o;
    o.file = path;
    o.first = first;
    o.last = last;
    o.included_by = included_by;
    return o;
  }
  /* The comment lines right above the logical line @p i, which precede it,
   * by their physical index; none above the first logical line of the
   * file, where they describe the file. */
  std::vector<std::size_t> above(std::size_t i) const {
    std::vector<std::size_t> out;
    if (i == 0)
      return out;
    for (std::size_t p = logical[i].origin.first - 1; p-- > 0;) {
      if (owner[p] >= 0 || !comment_only(physical[p]) || continues[p])
        break;
      out.insert(out.begin(), p);
    }
    return out;
  }
  /* The comment lines below the logical line @p i that continue its
   * comment, by their physical index. */
  std::vector<std::size_t> below(std::size_t i) const {
    std::vector<std::size_t> out;
    for (std::size_t p = logical[i].origin.last;
         p < physical.size() && owner[p] < 0 && continues[p]; ++p)
      out.push_back(p);
    return out;
  }
};

File read_file(const std::string &path,
               const std::vector<IncludeLine> &included_by) {
  File f;
  f.path = path;
  f.included_by = included_by;
  std::ifstream in(path);
  std::string line;
  while (std::getline(in, line))
    f.physical.push_back(line);
  f.logical = core::logical_lines(f.physical, path, included_by,
                                  core::Continuation::On);
  f.owner.assign(f.physical.size(), -1);
  for (std::size_t i = 0; i < f.logical.size(); ++i)
    for (std::size_t p = f.logical[i].origin.first;
         p <= f.logical[i].origin.last; ++p)
      f.owner[p - 1] = static_cast<long>(i);
  // The DESCRIPTOR blocks, as today's parser reads them: a line of one
  // word opens a block inside, an END line closes the innermost.
  f.descriptor.assign(f.logical.size(), false);
  for (std::size_t i = 0; i < f.logical.size(); ++i) {
    if (upper(f.logical[i].words.front()) != "DESCRIPTOR")
      continue;
    std::vector<std::string> ends{"END"};
    std::size_t k = i;
    f.descriptor[k] = true;
    while (!ends.empty() && ++k < f.logical.size()) {
      f.descriptor[k] = true;
      const std::vector<std::string> &w = f.logical[k].words;
      if (upper(w.front()).rfind("END", 0) == 0)
        ends.pop_back();
      else if (w.size() == 1)
        ends.push_back("END");
    }
    i = k;
  }
  bool formatted = false;
  for (std::size_t i = 0; i < f.logical.size(); ++i) {
    if (f.descriptor[i])
      continue;
    const std::string key = upper(f.logical[i].words.front());
    f.potential = f.potential || key == "WEIGHTS";
    formatted = formatted || key == "POTENTIAL_FORMAT";
  }
  f.earlier = f.potential && !formatted;
  f.continues.assign(f.physical.size(), false);
  for (std::size_t p = 1; p < f.physical.size(); ++p) {
    if (f.owner[p] >= 0 || !comment_only(f.physical[p]))
      continue;
    const std::size_t above = f.physical[p - 1].find('#');
    const bool holds = f.owner[p - 1] >= 0 || f.continues[p - 1];
    f.continues[p] =
        holds && above != npos && above == f.physical[p].find('#');
  }
  return f;
}

/* Where a line of the block stands: directly in FITMODE, in its DATA
 * block, directly in STAGE1, in the OBJECTIVE or the SOLVER block of
 * STAGE1. */
enum class Slot { Run, Data, Stage, Objective, Solver };
const std::size_t kSlots = 5;

/* A line of the block, before the indentation of its block. */
struct Piece {
  enum class Indent {
    Block,     // the indentation of its block, the text, then its comment
    Verbatim,  // as it stands: a physical line that continues the one above
    Comment,   // a comment line that continues the comment of the line
               // above it: at the column of that comment
    Note       // the text of a note: comment lines at the indentation of
               // its block, of at most kWidth characters
  };
  std::string text;     // without its comment
  std::string comment;  // the comment of a key line; empty for none
  /* The column of the comment in its file, from 0: it stands there when
   * the indented text ends two blanks before it, else two blanks after the
   * text, as for 0. */
  std::size_t column = 0;
  Indent indent = Indent::Block;
  std::vector<LineOrigin> from;
  std::vector<std::string> options;
};

/* One of today's lines that the block takes. */
struct Source {
  std::string key;  // upper case
  std::vector<std::string> values;
  LineOrigin origin;
  bool potential = false;  // a line of a potential: no comment of its own
  std::vector<Piece> above, below;
  std::vector<Piece> text;  // its physical lines as they stand, re-indented
  std::string comment;      // its comment, for a line written anew
  std::size_t column = 0;   // the column of the comment in its file
};

/* A line, or lines, of the block made of today's lines of one key. */
struct Entry {
  Slot slot = Slot::Run;
  std::string key;  // FIX for FIXINDEX and FIXWEIGHT
  std::vector<Source> sources;
  std::vector<std::string> options;
};

class Writer {
public:
  Writer(const WriterInput &input, const Task &task)
      : context_(task.getContext()), provenance_(task.getKeyProvenance()),
        reg_(every_build_registry()) {
    // An option without values is not given, as TaskFactory reads it.
    for (const auto &o : input.options) {
      const std::string key = upper(o.first);
      if (key != "DRY_RUN" && key != "CONFIG" && !o.second.empty())
        options_[key] = o.second;
    }
    fit_lambda_ = evidence();
    // The third value of MODEL is the implementation of M_KRR, which no
    // other model reads: 2 is FORM KERNEL, 1 the default form. One that
    // today's fit refuses has no line of the block that keeps it, and is
    // refused with today's message.
    require_krr_implementation(context_);
    form_ = reg_.form("SUM");
    if (context_.has_stored("MODEL") && context_.size("MODEL") > 2 &&
        context_("MODEL")[0] == "M_KRR")
      for (const FormEntry &f : reg_.forms)
        if (f.model > 0 && f.model == krr_implementation(context_))
          form_ = &f;
  }

  WrittenConfiguration run(const std::string &configuration) {
    read(configuration);
    drop_unread_toggles();
    // A plain fit makes no evaluations: a run setting that only they read
    // (HEALTH_LOG), which tadah train refuses there, gives no line.
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&](const Entry &e) {
                                    const KeyEntry *k = entry_of(e.key);
                                    return k && k->evaluations_only();
                                  }),
                   entries_.end());
    // A line CHECK true asks for a check of the setup, which a FITMODE
    // block does not read: the line is not written, and the configuration
    // is checked with --dry-run (WrittenConfiguration::dry_run). The lines
    // HPOTARGET and VALIDATION named the files of a nested fit, which a fit
    // of this form did not read and tadah train refuses beside the block:
    // they are not written either.
    const bool dry_run =
        context_.has_stored("CHECK") && context_.get<bool>("CHECK");
    drop_top({"HPOTARGET", "VALIDATION", "CHECK"});
    WrittenConfiguration out = assemble();
    out.upgraded = upgraded_;
    out.dry_run = dry_run;
    return out;
  }

  /* The configuration of a nested fit: its training configuration
   * @p configuration with the lines @p nested of its other files, in the
   * DATA blocks of @p ids (nested_ids()). */
  WrittenConfiguration run_nested(const std::string &configuration,
                                  const NestedLines &nested,
                                  const NestedIds &ids) {
    read(configuration);
    drop_unread_toggles();
    // The potential of tadah hpo is best_pot.tadah, which OUTFILE does
    // not change: the line gives none.
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [](const Entry &e) {
                                    return e.key == "OUTFILE";
                                  }),
                   entries_.end());
    // The files of the nested fit, which its other lines give, and the
    // check, which no line gives.
    drop_top({"HPOTARGET", "VALIDATION", "CHECK"});
    // Without training datasets the settings that act on training data
    // act on none, today and in the text: the filters and priorities of
    // the training data, the energy shift that they would give, their
    // audit. They give no line.
    training_ = std::any_of(entries_.begin(), entries_.end(),
                            [](const Entry &e) { return e.key == "DBFILE"; });
    if (!training_)
      entries_.erase(
          std::remove_if(entries_.begin(), entries_.end(),
                         [&](const Entry &e) {
                           const std::string v =
                               context_.has_stored(e.key)
                                   ? upper(context_(e.key).front())
                                   : std::string();
                           return e.slot == Slot::Data ||
                                  ((e.key == "ESHIFT_ATOM" ||
                                    e.key == "ESHIFT_DBATOM") &&
                                   v == "TRUE") ||
                                  (e.key == "AUDIT" && !v.empty() &&
                                   v != "OFF");
                         }),
          entries_.end());
    WrittenConfiguration out = assemble_nested(nested, ids);
    out.upgraded = upgraded_;
    return out;
  }

  /* The IDs of the DATA blocks of a nested fit: train and val, each with
   * the lowest number after it that no DESCRIPTOR block has as its ID. */
  NestedIds nested_ids() const {
    const auto free = [&](const std::string &base) {
      std::string id = base;
      for (int n = 2; descriptor_has_id(id); ++n)
        id = base + std::to_string(n);
      return id;
    };
    return NestedIds{free("train"), free("val")};
  }

private:
  /* Whether a DESCRIPTOR block of the configuration has the ID @p id, in
   * any letter case: the head of a path, which a DATA block does not take
   * as its ID. */
  bool descriptor_has_id(const std::string &id) const {
    for (const core::ConfigBlock &b : context_.blocks("DESCRIPTOR")) {
      if (b.lines.empty())
        continue;
      const std::vector<std::string> w =
          words_of(b.lines.front().substr(0, b.lines.front().find('#')));
      if (w.size() > 1 && upper(w[1]) == upper(id))
        return true;
    }
    return false;
  }

  /* The lines ESHIFT_ATOM true and ESHIFT_DBATOM true that today's fit
   * does not act on give no line, as the precedence of today's loader
   * takes them (an ESHIFT, then ESHIFT_ATOM, then ESHIFT_DBATOM): beside
   * an ESHIFT, of a line, of an option or of an included potential,
   * neither, which a block refuses beside a line of the configuration and
   * which would replace the ESHIFT of a potential; beside ESHIFT_ATOM true,
   * ESHIFT_DBATOM true, which a block refuses with it. */
  void drop_unread_toggles() {
    const auto is_true = [&](const std::string &key) {
      return context_.has_stored(key) && context_.size(key) > 0 &&
             upper(context_(key).front()) == "TRUE";
    };
    const bool eshift =
        context_.has_stored("ESHIFT") && context_.size("ESHIFT") > 0;
    const bool atom = is_true("ESHIFT_ATOM");
    entries_.erase(
        std::remove_if(entries_.begin(), entries_.end(),
                       [&](const Entry &e) {
                         return (e.key == "ESHIFT_ATOM" && atom && eshift) ||
                                (e.key == "ESHIFT_DBATOM" &&
                                 is_true("ESHIFT_DBATOM") && (eshift || atom));
                       }),
        entries_.end());
  }

  /* The lines of the configuration @p configuration and of the options. */
  void read(const std::string &configuration) {
    const File top = read_file(configuration, {});
    if (top.potential) {
      WrittenLine l;
      l.text = line_of("CONFIG", {upgrade(top)});
      put_top(l);
      take_potential(top);
    } else {
      emit(top);
    }
    // The options of keys that no line gives.
    for (const auto &o : options_) {
      if (taken_.count(o.first))
        continue;
      if (moved(o.first)) {
        Entry e;
        e.slot = slot_of(o.first);
        e.key = o.first;
        e.options = {o.first};
        entries_.push_back(e);
      } else {
        WrittenLine l;
        l.text = line_of(o.first, o.second);
        l.options = {o.first};
        put_top(l);
      }
    }
  }

  const core::Context &context_;
  const KeyProvenance *provenance_;
  const Registry &reg_;
  std::map<std::string, std::vector<std::string>> options_;
  bool fit_lambda_ = false;
  /* A nested fit with training datasets (run_nested()). */
  bool training_ = true;
  const FormEntry *form_ = nullptr;
  std::vector<WrittenLine> top_;
  /* For each line of top_: whether a line of today's files was taken out
   * of the top level right before it. */
  std::vector<bool> gap_before_;
  bool gap_ = false;
  std::vector<Entry> entries_;
  /* The keys that a line or an entry holds: an option of one of them gives
   * no line of its own. */
  std::set<std::string> taken_;
  /* The keys of the top level whose first line, in the order of the
   * files, an option rewrites: that line holds their other lines. */
  std::set<std::string> rewritten_;
  /* The potentials of an earlier release that the text names by their
   * upgraded files (upgrade()), in the order read. */
  std::vector<std::string> upgraded_;

  /* LAMBDA -1 with OALGO 3: the evidence approximation, FIT LAMBDA. */
  bool evidence() const {
    if (!context_.has_stored("LAMBDA") || context_.size("LAMBDA") != 1 ||
        !context_.has_stored("OALGO"))
      return false;
    double lambda = 0.0;
    return core::parse_decimal_finite(context_("LAMBDA").front(), lambda) &&
           lambda == -1.0 && context_("OALGO").front() == "3";
  }

  const KeyEntry *entry_of(const std::string &key) const {
    for (const KeyEntry &e : reg_.keys)
      if (e.name == key && e.kind != SettingKind::None)
        return &e;
    return nullptr;
  }

  /* A key whose line the block takes: a setting of FITMODE, or a key that
   * a line of the block converts. */
  bool moved(const std::string &key) const {
    return entry_of(key) || key == "OALGO" || key == "FIXINDEX" ||
           key == "FIXWEIGHT";
  }

  Slot slot_of(const std::string &key) const {
    if (key == "OALGO")
      return Slot::Solver;
    if (key == "FIXINDEX" || key == "FIXWEIGHT")
      return Slot::Stage;
    if (key == "LAMBDA" && fit_lambda_)
      return Slot::Stage;
    const KeyEntry *e = entry_of(key);
    const std::string block = e && !e->blocks.empty() ? e->blocks.front() : "";
    if (block == "DATA")
      return Slot::Data;
    if (block == "STAGE")
      return Slot::Stage;
    if (block == "OBJECTIVE")
      return Slot::Objective;
    if (block == "SOLVER")
      return Slot::Solver;
    return Slot::Run;
  }

  /* Whether today's parse read the line of @p key that starts on line
   * @p line of @p file: one of the lines that gave the key its values. */
  bool read(const std::string &key, const std::string &file,
            std::size_t line) const {
    if (!provenance_)
      return false;
    for (const core::KeyLine &l : provenance_->file_key_lines(key))
      if (l.source == file && l.line == line)
        return true;
    return false;
  }

  /* A key that a line of the block gives once: all of today's lines of it,
   * and an option of it, are one line. */
  bool once(const std::string &key) const {
    if (options_.count(key) || key == "OALGO")
      return true;
    const KeyEntry *e = entry_of(key);
    return !e || e->repeat == Repeat::Once;
  }

  Source source_of(const File &f, std::size_t i, bool comments) const {
    const LogicalLine &l = f.logical[i];
    Source s;
    s.key = upper(l.words.front());
    s.values.assign(l.words.begin() + 1, l.words.end());
    s.origin = l.origin;
    s.potential = f.potential;
    if (!comments)
      return s;
    const std::size_t first = l.origin.first - 1;
    const std::size_t lead = lead_of(f.physical[first]);
    for (std::size_t p : f.above(i)) {
      Piece c;
      c.text = core::trim(f.physical[p]);
      c.from = {f.origin(p + 1, p + 1)};
      s.above.push_back(c);
    }
    const std::size_t at = f.physical[first].find('#');
    s.column = at == npos ? 0 : at;
    for (std::size_t p = first; p < l.origin.last; ++p) {
      Piece t;
      if (p == first) {
        // The text without the blanks before its comment, which stands at
        // its column again.
        t.text = core::trim(f.physical[p].substr(
            lead, at == npos ? npos : at - lead));
        t.comment = comment_of(f.physical[p]);
        t.column = s.column;
      } else {
        t.text = f.physical[p];
        t.indent = Piece::Indent::Verbatim;
      }
      t.from = {f.origin(p + 1, p + 1)};
      s.text.push_back(t);
      const std::string c = comment_of(f.physical[p]);
      if (!c.empty())
        s.comment += (s.comment.empty() ? "" : " ") + c;
    }
    for (std::size_t p : f.below(i)) {
      Piece c;
      c.text = core::trim(f.physical[p]);
      c.indent = Piece::Indent::Comment;
      c.from = {f.origin(p + 1, p + 1)};
      s.below.push_back(c);
    }
    return s;
  }

  /* Adds the line @p s of @p key to its entry: the entry of the key when a
   * line of the block gives it once, else an entry of its own. */
  void take(const std::string &key, Source s) {
    taken_.insert(key);
    const std::string tag =
        key == "FIXINDEX" || key == "FIXWEIGHT" ? "FIX" : key;
    if (once(key) || tag == "FIX")
      for (Entry &e : entries_)
        if (e.key == tag) {
          e.sources.push_back(std::move(s));
          return;
        }
    Entry e;
    e.slot = slot_of(key);
    e.key = tag;
    if (options_.count(key))
      e.options = {key};
    e.sources.push_back(std::move(s));
    entries_.push_back(std::move(e));
  }

  /* The FORM line of the MODEL line @p s, of three values, when the third
   * names the form of an implementation of M_KRR (FORM KERNEL for 2). */
  void take_form(const Source &s) {
    if (!form_ || form_->model == 0)
      return;
    Entry e;
    e.slot = Slot::Objective;
    e.key = "FORM";
    Source form;
    form.key = "FORM";
    form.values = {form_->name};
    form.origin = s.origin;
    form.potential = true;
    e.sources.push_back(form);
    entries_.push_back(e);
  }

  /* The lines of the potential @p f that today's fit reads, into the
   * block: the potential stays a file of its own. */
  void take_potential(const File &f) {
    for (std::size_t i = 0; i < f.logical.size(); ++i) {
      if (f.descriptor[i])
        continue;
      const LogicalLine &l = f.logical[i];
      const std::string key = upper(l.words.front());
      if (key == "CONFIG") {
        take_potential(read_file(config_path(l), include(f, l)));
      } else if (moved(key) && read(key, f.path, l.origin.first)) {
        take(key, source_of(f, i, false));
      } else if (key == "MODEL" && l.words.size() == 4) {
        take_form(source_of(f, i, false));
      }
    }
  }

  /* The path that names the potential @p f in the text: for a potential
   * of an earlier release, the file that tadah upgrade writes from it
   * (core::upgraded_path()), and @p f is listed in upgraded_. */
  std::string upgrade(const File &f) {
    if (!f.earlier)
      return f.path;
    if (std::find(upgraded_.begin(), upgraded_.end(), f.path) ==
        upgraded_.end())
      upgraded_.push_back(f.path);
    return core::upgraded_path(f.path);
  }

  /* The CONFIG line @p l, whose first physical line is @p text, naming
   * @p path in place of its file: its first physical line with the path
   * replaced, which keeps its blanks and its comment; a line continued on
   * several physical lines is written anew with its comment. */
  static std::string with_upgraded(const std::string &text,
                                   const LogicalLine &l,
                                   const std::string &path) {
    const std::string file = config_path(l);
    const std::size_t key = text.find_first_not_of(" \t");
    const std::size_t at =
        key == npos ? npos : text.find(file, key + l.words.front().size());
    if (l.origin.first == l.origin.last && at != npos)
      return text.substr(0, at) + path + text.substr(at + file.size());
    const std::string c = comment_of(text);
    return line_of("CONFIG", {path}) + (c.empty() ? "" : "  " + c);
  }

  /* The file of a CONFIG line, as today's parser names it. */
  static std::string config_path(const LogicalLine &l) {
    return core::removeFirstWord(core::trim(l.text), l.words.front());
  }

  static std::vector<IncludeLine> include(const File &f,
                                          const LogicalLine &l) {
    std::vector<IncludeLine> chain = f.included_by;
    chain.push_back(IncludeLine{"CONFIG", f.path, l.origin.first,
                                l.origin.last});
    return chain;
  }

  /* The lines of the keys @p keys at the top level that today's parse
   * read give no line: the lines after them stand as after a line taken
   * into the block. */
  void drop_top(const std::set<std::string> &keys) {
    std::vector<WrittenLine> kept;
    std::vector<bool> gaps;
    bool gap = false;
    for (std::size_t k = 0; k < top_.size(); ++k) {
      const WrittenLine &w = top_[k];
      const std::vector<std::string> w0 =
          words_of(w.text.substr(0, w.text.find('#')));
      const std::string key = w0.empty() ? std::string() : upper(w0.front());
      if (w.from.size() == 1 && keys.count(key) &&
          read(key, w.from.front().file, w.from.front().first)) {
        gap = true;
        continue;
      }
      kept.push_back(w);
      gaps.push_back(gap_before_[k] || gap);
      gap = false;
    }
    top_ = std::move(kept);
    gap_before_ = std::move(gaps);
    gap_ = gap_ || gap;
  }

  void put_top(const WrittenLine &w) {
    top_.push_back(w);
    gap_before_.push_back(gap_);
    gap_ = false;
  }

  void verbatim(const File &f, std::size_t p) {
    WrittenLine w;
    w.text = f.physical[p];
    w.from = {f.origin(p + 1, p + 1)};
    put_top(w);
  }

  /* The lines of the file @p f, no potential, at the top level, and its
   * lines of the keys of the block into the block. */
  void emit(const File &f) {
    enum class Action { Keep, Include, Move, Model, Note, Option };
    std::vector<Action> action(f.logical.size(), Action::Keep);
    std::vector<bool> moved_comment(f.physical.size(), false);
    for (std::size_t i = 0; i < f.logical.size(); ++i) {
      if (f.descriptor[i])
        continue;
      const LogicalLine &l = f.logical[i];
      const std::string key = upper(l.words.front());
      const auto &keys = core::BlueprintParser::getKeysMapRef();
      const auto info = keys.find(key);
      if (key == "CONFIG") {
        action[i] = Action::Include;
      } else if (moved(key) && read(key, f.path, l.origin.first)) {
        action[i] = Action::Move;
        for (std::size_t p : f.above(i))
          moved_comment[p] = true;
        for (std::size_t p : f.below(i))
          moved_comment[p] = true;
      } else if (key == "MODEL" && l.words.size() == 4) {
        action[i] = Action::Model;
      } else if (info != keys.end() && info->second.isRetired()) {
        action[i] = Action::Note;
      } else if (options_.count(key) && read(key, f.path, l.origin.first)) {
        action[i] = Action::Option;
      }
    }
    for (std::size_t p = 0; p < f.physical.size(); ++p) {
      if (f.owner[p] < 0) {
        if (moved_comment[p])
          gap_ = true;
        else
          verbatim(f, p);
        continue;
      }
      const std::size_t i = static_cast<std::size_t>(f.owner[p]);
      const LogicalLine &l = f.logical[i];
      if (p + 1 != l.origin.first)
        continue;
      const std::string key = upper(l.words.front());
      const std::size_t last = l.origin.last;
      switch (action[i]) {
      case Action::Keep:
        for (std::size_t q = p; q < last; ++q)
          verbatim(f, q);
        break;
      case Action::Include: {
        const File g = read_file(config_path(l), include(f, l));
        if (g.potential && g.earlier) {
          // The line names the file that tadah upgrade writes from it,
          // with its comment.
          WrittenLine w;
          w.text = with_upgraded(f.physical[p], l, upgrade(g));
          w.from = {l.origin};
          put_top(w);
          take_potential(g);
        } else if (g.potential) {
          for (std::size_t q = p; q < last; ++q)
            verbatim(f, q);
          take_potential(g);
        } else {
          // The comment of the line stands above the lines of the file.
          gap_ = true;
          const std::string c = comment_of(f.physical[p]);
          if (!c.empty()) {
            WrittenLine w;
            w.text = f.physical[p].substr(0, lead_of(f.physical[p])) + c;
            w.from = {l.origin};
            put_top(w);
          }
          emit(g);
        }
        break;
      }
      case Action::Move:
        take(key, source_of(f, i, true));
        gap_ = true;
        break;
      case Action::Model: {
        // The line without its third value, with its comment: a line on
        // one physical line keeps its blanks.
        const Source s = source_of(f, i, true);
        WrittenLine w;
        const std::string &text = f.physical[p];
        const std::string head = text.substr(0, lead_of(text));
        const std::vector<std::size_t> ends = word_ends(text);
        if (l.origin.first == last && ends.size() == 4)
          w.text = text.substr(0, ends[2]) + text.substr(ends[3]);
        else
          w.text = with_comment(head + line_of(l.words.front(),
                                               {s.values[0], s.values[1]}),
                                s.comment, s.column);
        w.from = {l.origin};
        put_top(w);
        take_form(s);
        break;
      }
      case Action::Note: {
        const auto &info = core::BlueprintParser::getKeysMapRef().at(key);
        for (const std::string &c :
             comment_lines(core::retired_key_text(key, info))) {
          WrittenLine w;
          w.text = c;
          w.from = {l.origin};
          put_top(w);
        }
        for (std::size_t q = p; q < last; ++q)
          verbatim(f, q);
        break;
      }
      case Action::Option: {
        // A further line of a key that an option replaces: the line of the
        // option, at the first line of the key, holds it.
        if (!rewritten_.insert(key).second) {
          for (WrittenLine &w : top_)
            if (!w.options.empty() && w.options.front() == key)
              w.from.push_back(l.origin);
          break;
        }
        const Source s = source_of(f, i, true);
        WrittenLine w;
        const std::string head =
            f.physical[p].substr(0, lead_of(f.physical[p]));
        w.text = with_comment(head + line_of(key, options_.at(key)), s.comment,
                              s.column);
        w.from = {l.origin};
        w.options = {key};
        put_top(w);
        taken_.insert(key);
        break;
      }
      }
    }
  }

  /* The key lines of the entry @p e. */
  std::vector<Piece> body(const Entry &e) const {
    std::vector<LineOrigin> from;
    std::string comment;
    std::size_t column = 0;
    for (const Source &s : e.sources) {
      from.push_back(s.origin);
      if (!s.comment.empty()) {
        if (comment.empty())
          column = s.column;
        comment += (comment.empty() ? "" : " ") + s.comment;
      }
    }
    const auto anew = [&](const std::vector<std::string> &lines) {
      std::vector<Piece> out;
      // A line that converts to no line keeps its comment, alone.
      if (lines.empty() && !comment.empty()) {
        Piece p;
        p.text = comment;
        p.from = from;
        out.push_back(p);
      }
      for (std::size_t k = 0; k < lines.size(); ++k) {
        Piece p;
        p.text = lines[k];
        if (k == 0) {
          p.comment = comment;
          p.column = column;
        }
        p.from = from;
        p.options = e.options;
        out.push_back(p);
      }
      return out;
    };
    // Lines of included potentials alone: their numbers are written in the
    // shortest form, and a setting at its default gives no line.
    bool potential = !e.sources.empty() && e.options.empty();
    for (const Source &s : e.sources)
      potential = potential && s.potential;
    const auto values = [&](const std::string &key) {
      const std::vector<std::string> v = context_.has_stored(key)
                                             ? context_(key)
                                             : std::vector<std::string>();
      return potential ? shortest(key, v) : v;
    };
    // A key that the objective of the form does not read (ALPHA and BETA
    // beside FORM KERNEL), which tadah train refuses there: no line, whatever
    // its values, under the words of that refusal; its comment stays alone.
    if (!read_by_form(e.key)) {
      Piece note;
      note.text = wrong_form_text(reg_, e.key, "STAGE1", form_->name);
      note.indent = Piece::Indent::Note;
      note.from = from;
      std::vector<Piece> out{note};
      for (const Piece &p : anew({}))
        out.push_back(p);
      return out;
    }
    if (e.key == "FIX") {
      // FIXINDEX or FIXWEIGHT alone, which today's fit refuses, is the line
      // of its key, which tadah train refuses at that line.
      if (!context_.has_stored("FIXINDEX"))
        return anew({line_of("FIXWEIGHT", values("FIXWEIGHT"))});
      if (!context_.has_stored("FIXWEIGHT"))
        return anew({line_of("FIXINDEX", values("FIXINDEX"))});
      // Indices that today's fit refuses (a coefficient named twice, a
      // descending range, a count other than that of the values) are
      // refused with today's message: a FIX line of them would be refused
      // for another reason.
      (void)core::parse_fixindex(context_, std::nullopt);
      // The entries as a fit reads them: "2, 1" is 2 and 1, "1 - 2" one
      // range (fixindex_entries()).
      std::string indices;
      for (const std::string &v : fixindex_entries(values("FIXINDEX")))
        indices += (indices.empty() ? "" : ",") + v;
      std::vector<std::string> words{"WEIGHTS", "(" + indices + ")"};
      for (const std::string &v : values("FIXWEIGHT"))
        words.push_back(v);
      return anew({line_of("FIX", words)});
    }
    if (e.key == "OALGO")
      return anew(solver_lines(values("OALGO"), potential));
    if (e.key == "LAMBDA" && fit_lambda_)
      return anew({line_of("FIT", {"LAMBDA"})});
    if (e.key == "FORM")
      return anew({line_of("FORM", e.sources.front().values)});
    // An option of a key that no line gives.
    if (e.sources.empty())
      return anew({line_of(e.key, values(e.key))});
    // A line of the configuration as it stands, re-indented.
    const Source &first = e.sources.front();
    if (e.sources.size() == 1 && !first.potential && e.options.empty()) {
      std::vector<Piece> out = first.text;
      return out;
    }
    // A line written anew: of the values of the line, or of every line and
    // option of a key that a line of the block gives once.
    std::vector<std::string> v = once(e.key) ? values(e.key) : first.values;
    if (potential) {
      v = shortest(e.key, v);
      if (at_default(e.key, v))
        return anew({});
    }
    return anew({line_of(e.key, v)});
  }

  /* @p values with each number of the key @p key, a key of numbers, in the
   * shortest form that reads back as the same number
   * (core::format_roundtrip()). */
  static std::vector<std::string> shortest(const std::string &key,
                                           std::vector<std::string> values) {
    const auto &keys = core::BlueprintParser::getKeysMapRef();
    const auto info = keys.find(key);
    if (info == keys.end() ||
        std::none_of(info->second.value_type.begin(),
                     info->second.value_type.end(),
                     [](const std::string &t) {
                       return t.find("DOUBLE") != npos;
                     }))
      return values;
    char buf[core::kReformatBufferSize];
    for (std::string &v : values) {
      const std::size_t n =
          core::reformat_double_token_exact(v, buf, sizeof buf);
      if (n > 0)
        v.assign(buf, n);
    }
    return values;
  }

  /* Whether @p a and @p b are the same values: each the same word in any
   * letter case, or the same number written with the same sign (-0 is not
   * 0, which a potential writes as it was given; the sign is read from the
   * text, which no optimisation of zeros changes). */
  static bool same_values(const std::vector<std::string> &a,
                          const std::vector<std::string> &b) {
    if (a.size() != b.size())
      return false;
    for (std::size_t k = 0; k < a.size(); ++k) {
      double x = 0.0, y = 0.0;
      if (upper(a[k]) != upper(b[k]) &&
          !(core::parse_decimal_finite(a[k], x) &&
            core::parse_decimal_finite(b[k], y) && x == y &&
            (a[k].front() == '-') == (b[k].front() == '-')))
        return false;
    }
    return true;
  }

  /* Whether the stage of the block has the line FIT @p word: FIT LAMBDA is
   * the one FIT line that the writer writes. */
  bool fits(const std::string &word) const {
    return fit_lambda_ && upper(word) == "LAMBDA";
  }

  /* Whether the values @p values of the key @p key, of a line of a
   * potential, give no line of the block: they are the default of the key,
   * which tadah train gives a stage that no line gives the key. A default
   * that it gives only to a stage of a FIT line (KeyEntry::read_with: ALPHA
   * and BETA with FIT LAMBDA) is the default of such a stage alone. */
  bool at_default(const std::string &key,
                  const std::vector<std::string> &values) const {
    const KeyEntry *e = entry_of(key);
    return e && !e->default_values.empty() && e->default_per.empty() &&
           same_values(values, e->default_values) &&
           (e->read_with.empty() || fits(e->read_with));
  }

  /* Whether the objective of the form of the stage reads the key @p key: a
   * key of the objective of other forms alone (ALPHA and BETA, of the sum)
   * is refused beside it. */
  bool read_by_form(const std::string &key) const {
    const KeyEntry *e = entry_of(key);
    return !e || e->forms.empty() || !form_ ||
           std::any_of(e->forms.begin(), e->forms.end(),
                       [&](const std::string &f) {
                         return upper(f) == upper(form_->name);
                       });
  }

  /* The SOLVER lines of today's OALGO @p values: LIB and ALGO of its
   * closed-form algorithm, and RANK_TOL of its second value; none for the
   * default of a line of a potential (@p potential), which the default
   * algorithm of the form gives. */
  std::vector<std::string> solver_lines(const std::vector<std::string> &values,
                                        bool potential) const {
    std::vector<std::string> out;
    if (values.empty())
      return out;
    const auto &keys = core::BlueprintParser::getKeysMapRef();
    const auto oalgo = keys.find("OALGO");
    const bool at_default = oalgo != keys.end() &&
                            same_values(values, oalgo->second.default_value);
    // A form that gives a fit no OALGO reads none: its default is no line.
    if (at_default && (potential || (form_ && !form_->oalgo)))
      return out;
    const AlgorithmEntry *algorithm = nullptr;
    for (const AlgorithmEntry &a : reg_.algorithms)
      if (a.closed_form() && std::to_string(a.oalgo) == values.front())
        algorithm = &a;
    if (!algorithm)
      return {line_of("OALGO", values)};
    // FIT LAMBDA implies its algorithm.
    if (!(fit_lambda_ && algorithm->implied_by == "LAMBDA")) {
      out.push_back(line_of("LIB", {algorithm->lib}));
      out.push_back(line_of("ALGO", {algorithm->name}));
    }
    if (values.size() > 1)
      out.push_back(line_of("RANK_TOL",
                            std::vector<std::string>(values.begin() + 1,
                                                     values.end())));
    return out;
  }

  /* The lines of the slot @p slot at the depth @p depth of the block. */
  void slot_lines(Slot slot, std::size_t depth,
                  std::vector<WrittenLine> &out) const {
    const std::string indent(4 * depth, ' ');
    // The column of the comment of the entry's last line that has one: a
    // comment line that continues it stands there.
    std::size_t at = 0;
    const auto put = [&](const Piece &p) {
      WrittenLine w;
      if (p.indent == Piece::Indent::Verbatim)
        w.text = p.text;
      else if (p.indent == Piece::Indent::Comment)
        w.text = std::string(at, ' ') + p.text;
      else
        w.text = with_comment(indent + p.text, p.comment, p.column);
      if (p.indent != Piece::Indent::Comment && w.text.find('#') != npos)
        at = w.text.find('#');
      w.from = p.from;
      w.options = p.options;
      out.push_back(w);
    };
    for (const Entry &e : entries_) {
      if (e.slot != slot)
        continue;
      at = indent.size();
      for (const Source &s : e.sources)
        for (const Piece &p : s.above)
          put(p);
      for (const Piece &p : body(e)) {
        if (p.indent != Piece::Indent::Note) {
          put(p);
          continue;
        }
        Piece line = p;
        line.indent = Piece::Indent::Block;
        for (const std::string &c :
             comment_lines(p.text, kWidth - indent.size())) {
          line.text = c;
          put(line);
        }
      }
      for (const Source &s : e.sources)
        for (const Piece &p : s.below)
          put(p);
    }
  }

  static WrittenLine bare(const std::string &text) {
    WrittenLine w;
    w.text = text;
    return w;
  }

  /* The lines at the top level, without the blank lines that the lines
   * taken into the block leave at the start, at the end and in a row, and
   * a blank line after them. */
  void top_lines(WrittenConfiguration &out) const {
    for (std::size_t k = 0; k < top_.size(); ++k) {
      const WrittenLine &w = top_[k];
      if (blank(w.text) &&
          (out.lines.empty() ||
           (gap_before_[k] && blank(out.lines.back().text))))
        continue;
      out.lines.push_back(w);
    }
    while (!out.lines.empty() && blank(out.lines.back().text))
      out.lines.pop_back();
    if (!out.lines.empty())
      out.lines.push_back(bare(""));
  }

  WrittenConfiguration assemble() const {
    WrittenConfiguration out;
    top_lines(out);
    std::array<std::vector<WrittenLine>, kSlots> slots;
    const std::array<std::size_t, kSlots> depth{1, 2, 2, 3, 3};
    for (std::size_t k = 0; k < kSlots; ++k)
      slot_lines(static_cast<Slot>(k), depth[k], slots[k]);
    const auto block = [&](const std::string &name, std::size_t at,
                           const std::vector<WrittenLine> &lines) {
      if (lines.empty())
        return;
      out.lines.push_back(bare(std::string(4 * at, ' ') + name));
      out.lines.insert(out.lines.end(), lines.begin(), lines.end());
      out.lines.push_back(bare(std::string(4 * at, ' ') + "END" + name));
    };
    out.lines.push_back(bare("FITMODE"));
    out.lines.insert(out.lines.end(),
                     slots[static_cast<std::size_t>(Slot::Run)].begin(),
                     slots[static_cast<std::size_t>(Slot::Run)].end());
    // The one DATA block needs no ID.
    block("DATA", 1, slots[static_cast<std::size_t>(Slot::Data)]);
    std::vector<WrittenLine> stage =
        slots[static_cast<std::size_t>(Slot::Stage)];
    const auto inner = [&](const std::string &name, Slot slot) {
      const std::vector<WrittenLine> &lines =
          slots[static_cast<std::size_t>(slot)];
      if (lines.empty())
        return;
      stage.push_back(bare("        " + name));
      stage.insert(stage.end(), lines.begin(), lines.end());
      stage.push_back(bare("        END" + name));
    };
    inner("OBJECTIVE", Slot::Objective);
    inner("SOLVER", Slot::Solver);
    block("STAGE1", 1, stage);
    out.lines.push_back(bare("ENDFITMODE"));
    return out;
  }

  /* The block @p name at the depth @p depth of FITMODE, with the lines
   * @p lines, appended to @p out; none without lines. */
  static void put_block(std::vector<WrittenLine> &out, const std::string &name,
                        std::size_t depth,
                        const std::vector<WrittenLine> &lines) {
    if (lines.empty())
      return;
    const std::string indent(4 * depth, ' ');
    out.push_back(bare(indent + name));
    out.insert(out.end(), lines.begin(), lines.end());
    out.push_back(bare(indent + "END" + name));
  }

  /* The configuration of a nested fit (run_nested()): with a DATA block
   * of validation data when its lines are given. */
  WrittenConfiguration assemble_nested(const NestedLines &nested,
                                       const NestedIds &ids) const {
    const bool validation = !nested.validation.empty();
    WrittenConfiguration out;
    top_lines(out);
    std::array<std::vector<WrittenLine>, kSlots> slots;
    const std::array<std::size_t, kSlots> depth{1, 2, 2, 3, 3};
    for (std::size_t k = 0; k < kSlots; ++k)
      slot_lines(static_cast<Slot>(k), depth[k], slots[k]);
    const auto of = [&](Slot slot) -> const std::vector<WrittenLine> & {
      return slots[static_cast<std::size_t>(slot)];
    };
    std::vector<WrittenLine> &body = out.lines;
    body.push_back(bare("FITMODE"));
    body.push_back(bare("    " + line_of("STRATEGY", {"NFP"})));
    body.insert(body.end(), of(Slot::Run).begin(), of(Slot::Run).end());
    body.insert(body.end(), nested.run.begin(), nested.run.end());
    // The training data, with its ID, which the TRAINING line of STAGE1
    // and the paths of STAGE2 name; then the validation data.
    const bool training = training_;
    std::vector<WrittenLine> data;
    if (training) {
      data.push_back(bare("        " + line_of("ID", {ids.training})));
      data.insert(data.end(), of(Slot::Data).begin(), of(Slot::Data).end());
    }
    put_block(body, "DATA", 1, data);
    data.clear();
    if (validation) {
      data.push_back(bare("        " + line_of("ID", {ids.validation})));
      data.insert(data.end(), nested.validation.begin(),
                  nested.validation.end());
    }
    put_block(body, "DATA", 1, data);
    // A nest without training data, whose stage 1 fits nothing (its FIX
    // lines hold every linear parameter), says so: TRAINING NONE.
    std::vector<WrittenLine> stage;
    stage.push_back(bare(
        "        " + line_of("TRAINING", {training ? ids.training : "NONE"})));
    stage.insert(stage.end(), of(Slot::Stage).begin(), of(Slot::Stage).end());
    put_block(stage, "OBJECTIVE", 2, of(Slot::Objective));
    put_block(stage, "SOLVER", 2, of(Slot::Solver));
    put_block(body, "STAGE1", 1, stage);
    stage.clear();
    if (validation)
      stage.push_back(
          bare("        " + line_of("VALIDATION", {ids.validation})));
    stage.insert(stage.end(), nested.stage.begin(), nested.stage.end());
    put_block(body, "STAGE2", 1, stage);
    body.push_back(bare("ENDFITMODE"));
    return out;
  }
};

/* The reader of the files of a nested fit (set_nested_reader()). */
NestedReader &nested_reader() {
  static NestedReader reader;
  return reader;
}

/* The writer of a nested fit (write_configuration()). */
WrittenConfiguration write_nested(const WriterInput &input) {
  const NestedReader &reader = nested_reader();
  if (!reader) {
    const std::string why = engines::EngineFactory::notBuiltMessage("HPO");
    if (why.empty())
      throw std::invalid_argument("write_configuration");
    throw std::runtime_error(why);
  }
  // Today's parse of tadah hpo, with its refusals: its files are options
  // of the command line.
  std::map<std::string, std::vector<std::string>> options = input.options;
  options["HPOTARGET"] = {input.target};
  if (!input.validation.empty())
    options["VALIDATION"] = {input.validation};
  const std::vector<Task> tasks = TaskFactory().createTasksFromInput(
      TrainInput(input.configuration, options, "HPO"));
  const Task &task = tasks.front();
  if (!task.getTrees().empty())
    throw std::invalid_argument("write_configuration");
  // --check and the files of the nested fit give no line.
  WriterInput own = input;
  for (auto o = own.options.begin(); o != own.options.end();) {
    const std::string key = upper(o->first);
    if (key == "CHECK" || key == "HPOTARGET" || key == "VALIDATION")
      o = own.options.erase(o);
    else
      ++o;
  }
  Writer writer(own, task);
  const NestedIds ids = writer.nested_ids();
  const NestedLines lines =
      reader(input, task.getContext(), task.getKeyProvenance(), ids);
  WrittenConfiguration out = writer.run_nested(input.configuration, lines, ids);
  const core::Context &ctx = task.getContext();
  out.dry_run = ctx.has_stored("CHECK") && ctx.get<bool>("CHECK");
  return out;
}

/* The OPTIM or FIT line @p i of the file @p f as the FIT line of STAGE2,
 * its words changed by fit_line_words() for the DATA block @p training:
 * its physical line with its comment, the first word replaced in place
 * (a shorter one keeps the column of the word after it); a line that
 * continues on others, its words joined by one blank and the comments of
 * its lines after them. */
WrittenLine stage_fit_line(const File &f, std::size_t i,
                           const std::string &training) {
  const LogicalLine &l = f.logical[i];
  const std::map<std::size_t, std::string> words =
      fit_line_words(l.words, training);
  WrittenLine out;
  for (std::size_t p = l.origin.first; p <= l.origin.last; ++p)
    out.from.push_back(f.origin(p, p));
  std::string text = f.physical[l.origin.first - 1];
  const std::vector<std::size_t> ends = word_ends(text);
  if (l.origin.first == l.origin.last && ends.size() == l.words.size()) {
    // From the last word back, so that the columns before stay.
    for (std::size_t k = ends.size(); k-- > 0;) {
      const auto w = words.find(k);
      if (w == words.end())
        continue;
      const std::size_t size = l.words[k].size();
      const std::size_t begin = ends[k] - size;
      text.replace(begin, size, w->second);
      const std::size_t next = begin + w->second.size();
      if (k == 0 && w->second.size() < size && next < text.size() &&
          (text[next] == ' ' || text[next] == '\t'))
        text.insert(next, std::string(size - w->second.size(), ' '));
    }
    out.text = "        " + text.substr(lead_of(text));
    return out;
  }
  std::string joined, comment;
  for (std::size_t k = 0; k < l.words.size(); ++k) {
    const auto w = words.find(k);
    joined += (k ? " " : "") + (w != words.end() ? w->second : l.words[k]);
  }
  for (std::size_t p = l.origin.first; p <= l.origin.last; ++p) {
    const std::string c = comment_of(f.physical[p - 1]);
    if (!c.empty())
      comment += (comment.empty() ? "" : " ") + c;
  }
  out.text = "        " + (comment.empty() ? joined : joined + "  " + comment);
  return out;
}

/* The STAGE2 of tadah analysis check_bounds of the target file @p target:
 * its OPTIM and FIT lines, each with the comment lines above it, as FIT
 * lines (stage_fit_line()) for the DATA block @p training. */
std::vector<WrittenLine> bounds_stage(const std::string &target,
                                      const std::string &training) {
  const File f = read_file(target, {});
  std::vector<WrittenLine> out;
  for (std::size_t i = 0; i < f.logical.size(); ++i) {
    const std::string key = upper(f.logical[i].words.front());
    if (key != "OPTIM" && key != "FIT")
      continue;
    for (const std::size_t p : f.above(i)) {
      WrittenLine c;
      c.text = "        " + f.physical[p].substr(lead_of(f.physical[p]));
      c.from = {f.origin(p + 1, p + 1)};
      out.push_back(c);
    }
    out.push_back(stage_fit_line(f, i, training));
  }
  return out;
}

}  // namespace

std::map<std::size_t, std::string>
fit_line_words(const std::vector<std::string> &words,
               const std::string &training) {
  std::map<std::size_t, std::string> out{{0, "FIT"}};
  if (words.size() < 3)
    return out;
  const std::string what = upper(words[1]);
  if (what == "FIXWEIGHT") {
    out[1] = "WEIGHTS";
    return out;
  }
  if (what == "OALGO") {
    // Its second value is the rank tolerance of stage 1.
    const std::string &list = words[2];
    std::vector<std::size_t> n;
    try {
      n = core::parse_indices_strict(
          list.substr(1, list.size() > 2 ? list.size() - 2 : 0));
    } catch (const std::exception &) {
      return out;
    }
    std::string shifted;
    for (const std::size_t k : n)
      shifted += (shifted.empty() ? "" : ",") +
                 std::to_string(k > 0 ? k - 1 : k);
    out[1] = "STAGE1.SOLVER.RANK_TOL";
    out[2] = "(" + shifted + ")";
    return out;
  }
  // A setting of the objective of stage 1, also one that no stage fits
  // (ALPHA, BETA), which tadah train refuses by its path; the priority of
  // the training data.
  for (const KeyEntry &k : every_build_registry().keys) {
    if (k.name != what || k.blocks.empty())
      continue;
    if (k.blocks.front() == "OBJECTIVE")
      out[1] = "STAGE1.OBJECTIVE." + what;
    else if (k.fit && k.blocks.front() == "DATA")
      out[1] = training + "." + what;
    else
      continue;
    return out;
  }
  return out;
}

WrittenConfiguration write_bounds_configuration(const WriterInput &input) {
  // Today's parse of tadah analysis check_bounds, with its refusals; its
  // options set no key of the configuration.
  const std::vector<Task> tasks = TaskFactory().createTasksFromInput(
      TrainInput(input.configuration, {}, "ANALYSIS.check_bounds"));
  const Task &task = tasks.front();
  if (!task.getTrees().empty())
    throw std::invalid_argument("write_bounds_configuration");
  WriterInput own;
  own.configuration = input.configuration;
  Writer writer(own, task);
  const NestedIds ids = writer.nested_ids();
  NestedLines lines;
  lines.stage = bounds_stage(input.target, ids.training);
  if (lines.stage.empty())
    return writer.run(input.configuration);
  return writer.run_nested(input.configuration, lines, ids);
}

std::string upgrade_sentence(const WrittenConfiguration &written) {
  const std::vector<std::string> &files = written.upgraded;
  if (files.empty())
    return "";
  const auto listed = [&](const std::function<std::string(
                              const std::string &)> &of) {
    std::string out;
    for (std::size_t i = 0; i < files.size(); ++i)
      out += (i == 0 ? "" : i + 1 == files.size() ? " and " : ", ") +
             of(files[i]);
    return out;
  };
  const bool one = files.size() == 1;
  return "The printed configuration includes " +
         listed([](const std::string &f) { return core::upgraded_path(f); }) +
         " in place of " + listed([](const std::string &f) { return f; }) +
         (one ? ", a potential" : ", potentials") +
         " without the POTENTIAL_FORMAT line, which " +
         listed([](const std::string &f) { return core::upgrade_command(f); }) +
         (one ? " writes" : " write") + " first";
}

std::string WrittenConfiguration::text() const {
  std::string out;
  for (const WrittenLine &l : lines)
    out += l.text + "\n";
  return out;
}

void set_nested_reader(NestedReader reader) {
  nested_reader() = std::move(reader);
}

WrittenConfiguration write_configuration(const WriterInput &input) {
  if (!input.target.empty())
    return write_nested(input);
  // Today's parse of tadah train, with its refusals.
  const std::vector<Task> tasks = TaskFactory().createTasksFromInput(
      TrainInput(input.configuration, input.options));
  const Task &task = tasks.front();
  if (!task.getTrees().empty())
    throw std::invalid_argument("write_configuration");
  return Writer(input, task).run(input.configuration);
}

}  // namespace fit
}  // namespace mlip
}  // namespace tadah
