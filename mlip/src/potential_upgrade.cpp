// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/potential_upgrade.h>

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/config_lines.h>
#include <tadah/core/context.h>
#include <tadah/core/config_tree.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/deprecations.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/logger.h>
#include <tadah/core/registry.h>
#include <tadah/core/utils.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/fit/writer.h>
#include <tadah/mlip/load_transforms.h>
#include <tadah/mlip/training_record.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/descriptors/dm/rhoform.h>
#include <tadah/models/eam/pot_curve_edit.h>
#include <tadah/models/functions/function_base.h>
#include <tadah/models/functions/weights_fit.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

namespace tadah {
namespace mlip {

namespace {

namespace fs = std::filesystem;

std::string upper(const std::string &s) { return core::to_upper(s); }

/* The words of @p text. */
std::vector<std::string> words_of(const std::string &text) {
  std::istringstream in(text);
  std::vector<std::string> out;
  for (std::string w; in >> w;) out.push_back(w);
  return out;
}

/* @p line without the blanks at its end. */
std::string rtrim(const std::string &line) {
  const std::size_t end = line.find_last_not_of(" \t\r");
  return end == std::string::npos ? std::string() : line.substr(0, end + 1);
}

/* Whether @p line is a comment line; then @p text is its text after its
 * '#' and the one blank after it ("# DBFILE a" gives "DBFILE a"). */
bool comment_text(const std::string &line, std::string &text) {
  const std::size_t first = line.find_first_not_of(" \t");
  if (first == std::string::npos || line[first] != '#') return false;
  text = line.substr(first + 1);
  if (!text.empty() && text[0] == ' ') text.erase(0, 1);
  return true;
}

/* A line of a key with its values, as a message names it: "SIGMA 3 0.1
 * 0.2 and 7 more values" for a line of more than six values. */
std::string line_text(const std::vector<std::string> &words) {
  std::string out = words.front();
  const std::size_t values = words.size() - 1;
  const std::size_t shown = values > 6 ? 3 : values;
  for (std::size_t i = 1; i <= shown; ++i) out += " " + words[i];
  if (shown < values)
    out += " and " + std::to_string(values - shown) + " more values";
  return out;
}

/* The six lines of the result of a nested fit, which the publication of a
 * nested fit and METHOD WARM read. */
const std::vector<std::string> &result_names() {
  static const std::vector<std::string> names = {
      "HPO_BEST_FORMAT", "HPO_BEST_LOSS",   "HPO_SOURCE_RANK",
      "HPO_SOURCE_SLOT", "HPO_SOURCE_EVAL", "HPO_SOURCE_RUN"};
  return names;
}

/* A new identity of a run: eight hexadecimal digits, as a nested fit draws
 * its own. */
std::string drawn_identity() {
  const std::uint32_t id = std::random_device{}();
  std::ostringstream out;
  out << std::hex << std::setfill('0') << std::setw(8) << id;
  return out.str();
}

/* Why a line of the key @p key (upper case; its entry @p info) is not
 * written, or "" for a line that is: a retired key, with its conversion; a
 * deprecated key without effect (Deprecation::ignored), with its reason;
 * HPOTARGET, VALIDATION and CHECK; a key of other commands that a potential
 * does not hold. */
std::string not_written(const std::string &key, const core::BlueprintKey &info) {
  if (info.isRetired())
    return "a retired key. " + info.retired.conversion;
  if (info.isDeprecated() && info.deprecated.ignored)
    return "a deprecated key. " + info.deprecated.reason;
  if (key == "HPOTARGET" || key == "VALIDATION")
    return "a file of the nested fit that wrote the potential";
  if (key == "CHECK")
    return "a setting of the nested fit that wrote the potential";
  const std::vector<std::string> &run = core::run_setting_keys();
  if (info.command_only &&
      std::find(run.begin(), run.end(), key) == run.end())
    return core::command_key_role(key) + ", not a key of a potential";
  return std::string();
}

/* A temporary file, removed with the object. */
struct TemporaryFile {
  fs::path path;
  explicit TemporaryFile(const std::string &text) {
    static int count = 0;
    path = fs::temp_directory_path() /
           ("tadah_upgrade_" + std::to_string(::getpid()) + "_" +
            std::to_string(++count) + ".train");
    std::ofstream out(path);
    out << text;
    if (!out)
      throw std::runtime_error("tadah upgrade: cannot write the file " +
                               path.string());
  }
  ~TemporaryFile() {
    std::error_code ec;
    fs::remove(path, ec);
  }
  TemporaryFile(const TemporaryFile &) = delete;
  TemporaryFile &operator=(const TemporaryFile &) = delete;
};

/* @p text with every @p from replaced by @p to. */
std::string replaced(std::string text, const std::string &from,
                     const std::string &to) {
  for (std::size_t at = text.find(from); at != std::string::npos;
       at = text.find(from, at + to.size()))
    text.replace(at, from.size(), to);
  return text;
}

/* The level of the Logger as it stands when it is made, set back when it
 * ends: a VERBOSE line of the file (its record) that a parse of its lines
 * stores sets the level, and the command keeps its own. */
struct KeepLogLevel {
  const core::LogLevel level = core::Logger::instance().getLogLevel();
  ~KeepLogLevel() { core::Logger::instance().setLogLevel(level); }
};

/* A deprecated item whose entry sets rename (core::Deprecation::rename):
 * where it is, and why it keeps its name; empty: it is replaced. */
struct Rename {
  core::DeprecatedUse use;
  std::string kept;
};

/* The deprecated items of the key line @p words (the key, then its
 * values; @p where: "line 3") whose entry sets rename, in their order: the
 * key, then each deprecated value of the key and each deprecated name
 * among the values of a key of names. Each is replaced in @p words by its
 * replacement, but a key whose replacement is one of @p present (upper
 * case: the keys that the configuration sets), which keeps its name, so
 * that no value of the configuration is written over. */
std::vector<Rename> rename_items(std::vector<std::string> &words,
                                 const std::string &where,
                                 const std::set<std::string> &present) {
  std::vector<Rename> out;
  const auto &keys = core::BlueprintParser::getKeysMapRef();
  const std::string key = upper(words.front());
  const auto info = keys.find(key);
  if (info == keys.end()) return out;
  const core::Deprecations &marked = core::deprecations();
  const auto rename = [&](std::string &word, core::DeprecatedKind kind,
                          const std::string &name, const std::string &owner,
                          const core::Deprecation *d,
                          const std::string &kept) {
    if (!d || !d->rename) return false;
    out.push_back(Rename{core::DeprecatedUse{
                             core::DeprecatedItem{kind, name, owner, *d},
                             where},
                         kept});
    if (kept.empty()) word = d->replacement;
    return true;
  };
  if (const core::Deprecation *d = marked.key(key))
    rename(words[0], core::DeprecatedKind::Key, key, "", d,
           present.count(upper(d->replacement))
               ? "the configuration sets " + upper(d->replacement)
               : std::string());
  for (std::size_t j = 1; j < words.size(); ++j) {
    const std::string word = words[j];
    if (rename(words[j], core::DeprecatedKind::Value, word, key,
               marked.value(key, word), ""))
      continue;
    if (info->second.names)
      rename(words[j], core::DeprecatedKind::Name, word, "",
             marked.name(word), "");
  }
  return out;
}

/* Why tadah upgrade --config deletes a line of the key @p info: "no
 * replacement" for a retired key that deleting its line converts
 * (RetiredKey::by_deletion), "its value is ignored" for a deprecated key
 * without effect (Deprecation::ignored); empty for a line it keeps. */
std::string deleted_because(const core::BlueprintKey &info) {
  if (info.isRetired() && info.retired.by_deletion) return "no replacement";
  if (info.isDeprecated() && info.deprecated.ignored)
    return "its value is ignored";
  return std::string();
}

/* The configuration @p path read as tadah train reads it: the blocks of
 * FITMODE into trees, the lines of a potential that it includes as a
 * retrain reads them, and a potential without the format line refused.
 * Its deprecated items go to the DeprecationCollector of the caller. */
core::Context read_as_train(const std::string &path) {
  core::CoreUserConfigParser parser;
  parser.set_command("TRAIN");
  parser.set_potential_reading(core::PotentialReading::Current);
  std::vector<core::ConfigNode> trees;
  std::vector<core::SkippedKeyLine> skipped;
  return parser.parse(path, fit::train_block_names(fit::program_registry()),
                      trees, potential_line_not_read, skipped);
}

/* The words of the code of the physical line @p line (before its first
 * '#'; a backslash at its end, which continues it, left out when
 * @p continued), each by where it starts and its length. */
std::vector<std::pair<std::size_t, std::size_t>>
word_places(const std::string &line, bool continued) {
  std::size_t end = std::min(line.find('#'), line.size());
  while (end > 0 && (line[end - 1] == ' ' || line[end - 1] == '\t' ||
                     line[end - 1] == '\r'))
    --end;
  if (continued && end > 0 && line[end - 1] == '\\') --end;
  std::vector<std::pair<std::size_t, std::size_t>> out;
  for (std::size_t at = 0; at < end;) {
    const std::size_t first = line.find_first_not_of(" \t\r", at);
    if (first == std::string::npos || first >= end) break;
    std::size_t last = line.find_first_of(" \t\r", first);
    if (last == std::string::npos || last > end) last = end;
    out.emplace_back(first, last - first);
    at = last;
  }
  return out;
}

/* Writes the words @p to in place of the words @p from of the logical
 * line at @p origin of @p lines (physical lines, the first line 1), each
 * where it stands, so that the blanks, the comments and the continuation
 * keep their bytes. False, and @p lines as they were, for a line whose
 * words are not each on one physical line (a word split at a backslash). */
bool rewrite_words(std::vector<std::string> &lines,
                   const core::LineOrigin &origin,
                   const std::vector<std::string> &from,
                   const std::vector<std::string> &to) {
  struct Place {
    std::size_t line, at, size;
  };
  std::vector<Place> places;
  for (std::size_t p = origin.first; p <= origin.last; ++p)
    for (const auto &w : word_places(lines[p - 1], p < origin.last))
      places.push_back(Place{p - 1, w.first, w.second});
  bool same = places.size() == from.size();
  for (std::size_t k = 0; same && k < places.size(); ++k)
    same = lines[places[k].line].compare(places[k].at, places[k].size,
                                         from[k]) == 0;
  if (!same) return false;
  for (std::size_t k = places.size(); k-- > 0;)
    if (from[k] != to[k])
      lines[places[k].line].replace(places[k].at, places[k].size, to[k]);
  return true;
}

}  // namespace

PotentialUpgrade upgrade_potential(const std::string &old_path,
                                   const std::string &new_path) {
  const KeepLogLevel keep;
  std::vector<std::string> physical;
  {
    std::ifstream in(old_path);
    if (!in)
      throw std::runtime_error("tadah upgrade: cannot open the potential "
                               "file " + old_path);
    for (std::string line; std::getline(in, line);)
      physical.push_back(rtrim(line));
  }
  const auto &keys = core::BlueprintParser::getKeysMapRef();
  const auto info_of = [&keys](const std::string &key)
      -> const core::BlueprintKey * {
    const auto it = keys.find(key);
    return it == keys.end() ? nullptr : &it->second;
  };

  // The key lines of the file, outside a DESCRIPTOR block, each named by
  // its lines alone ("line 8"): the report names the file once.
  const std::vector<core::LogicalLine> logical =
      core::logical_lines(physical, "", {}, core::Continuation::On);
  std::vector<bool> in_descriptor(logical.size(), false);
  for (std::size_t i = 0, depth = 0; i < logical.size(); ++i) {
    const std::vector<std::string> &w = logical[i].words;
    const std::string first = upper(w.front());
    if (depth == 0 && first != "DESCRIPTOR") continue;
    in_descriptor[i] = true;
    if (first.rfind("END", 0) == 0 && w.size() == 1)
      --depth;
    else if (w.size() == 1)
      ++depth;
  }
  bool weights = false;
  for (std::size_t i = 0; i < logical.size(); ++i) {
    if (in_descriptor[i]) continue;
    const std::string key = upper(logical[i].words.front());
    if (key == "POTENTIAL_FORMAT")
      throw std::runtime_error(
          old_path + " has the line " + line_text(logical[i].words) +
          " already; nothing was written");
    weights = weights || key == "WEIGHTS";
  }
  if (!weights)
    throw std::runtime_error(old_path + " has no WEIGHTS line: it is a "
                             "configuration, not a potential");

  // The file as every reader reads it: its refusals are the reader's. The
  // notices of its lines that are not read go into the report below.
  core::Context ctx;
  {
    core::IgnoredKeyNoticeCapture quiet;
    ctx = core::CoreUserConfigParser().parse(old_path);
  }

  PotentialUpgrade out;
  std::vector<std::string> dropped, normalised, added, unknown;

  // The deprecated items that their entry renames, read as their
  // replacement (the rules of upgrade_configuration()), each listed by its
  // line.
  std::set<std::string> present;
  for (std::size_t i = 0; i < logical.size(); ++i)
    if (!in_descriptor[i]) present.insert(upper(logical[i].words.front()));
  std::vector<std::string> converted;
  for (std::size_t i = 0; i < logical.size(); ++i) {
    if (in_descriptor[i]) continue;
    std::vector<std::string> words = logical[i].words;
    for (const Rename &r :
         rename_items(words, logical[i].origin.lines_text(), present))
      if (r.kept.empty())
        converted.push_back(core::deprecated_use_text(r.use));
  }
  for (const auto &kv : ctx.storage_snapshot()) {
    std::vector<std::string> words{kv.first};
    words.insert(words.end(), kv.second.begin(), kv.second.end());
    const std::vector<std::string> before = words;
    rename_items(words, "", present);
    if (words == before) continue;
    ctx.storage_update(kv.first, {});
    ctx.storage_update(words.front(), std::vector<std::string>(
                                          words.begin() + 1, words.end()));
  }

  // ESHIFT by element, as a load names it.
  for (std::size_t i = 0; i < logical.size(); ++i) {
    if (in_descriptor[i] || upper(logical[i].words.front()) != "ESHIFT")
      continue;
    if (!eshift_names_elements(ctx) && ctx.has_stored("ESHIFT") &&
        !ctx.has_stored("ATOM")) {
      const std::size_t n = ctx.size("ESHIFT");
      throw std::runtime_error(
          "ESHIFT on " + logical[i].origin.lines_text() + " of " +
          old_path + " has " +
          std::to_string(n) +
          (n == 1 ? " value and the file has no ATOM line, so the element "
                    "it belongs to is not known; an ATOM line in a copy of "
                    "the file names it"
                  : " values and the file has no ATOM line, so the "
                    "elements they belong to are not known; an ATOM line "
                    "in a copy of the file names them"));
    }
    if (!eshift_names_elements(ctx)) {
      name_potential_eshift(ctx, old_path);
      std::string pairs;
      for (const std::string &v : ctx("ESHIFT")) pairs += " " + v;
      normalised.push_back("ESHIFT" + pairs + " (" +
                           logical[i].origin.lines_text() +
                           "): its values by element");
    }
    break;
  }
  // The cutoff of a knot descriptor, from its knots, as tadah predict
  // reads it (the load logs why); the pair style reads the stated one.
  {
    // Every value of the key, as its line holds them: a corrected value of
    // any of them is reported, not only of the first.
    const auto stated = [&ctx](const std::string &key) {
      std::string values;
      for (std::size_t i = 0;; ++i) {
        const std::optional<std::string> v = ctx.stored_value(key, i);
        if (!v) break;
        values += (i ? " " : "") + *v;
      }
      return values;
    };
    const std::string rcut2b = stated("RCUT2B"), rcutmb = stated("RCUTMB");
    models::potedit::normalize_potential_knot_rcut(ctx, "tadah upgrade");
    for (const auto &key_was : {std::make_pair(std::string("RCUT2B"), rcut2b),
                                std::make_pair(std::string("RCUTMB"), rcutmb)}) {
      const std::string now = stated(key_was.first);
      if (now == key_was.second) continue;
      std::string where;
      for (std::size_t i = 0; i < logical.size() && where.empty(); ++i)
        if (!in_descriptor[i] &&
            upper(logical[i].words.front()) == key_was.first)
          where = " (" + logical[i].origin.lines_text() + ")";
      normalised.push_back(
          key_was.first + " " + now + where +
          ": the cutoff that the knots of the descriptor give, which tadah "
          "predict reads; pair_style tadah reads the stated " +
          key_was.second + " of " + old_path +
          ", so its results with the two files can differ");
    }
  }
  // The density form of a DM_REAM potential without RHOFORM, which every
  // reader refuses: that of its fit.
  if (models::context_has_ream(ctx) && !ctx.has_stored("RHOFORM")) {
    ctx.add("RHOFORM", "SIGNED");
    added.push_back("RHOFORM SIGNED: the density form of the fit of a "
                    "DM_REAM potential without the line, which every reader "
                    "refuses");
  }

  // The model of the key lines, as every reader builds it: a potential that
  // every reader refuses is refused with the reader's text.
  {
    core::Context model = ctx;
    models::DC_Selector dcs(model);
    std::unique_ptr<models::Function_Base> f(
        core::factory<models::Function_Base, core::Context &>(
            model.get<std::string>("MODEL", 1), model));
    models::require_weights_fit(model, dcs.descriptor_size(), *f);
  }
  // EMBF0 ZERO, the reference that a load of a DM_REAM potential without
  // the line takes; the reference of its fit is not known.
  const bool embf0_taken =
      models::context_has_ream(ctx) && !ctx.has_stored("EMBF0");
  models::normalise_embf0_key(ctx);
  models::normalise_rhoform_key(ctx);

  // The comment lines: the old record, the result of a nested fit, its
  // --hotvar values and its banners.
  std::vector<std::string> record_lines;  // the old record, in order
  std::vector<std::size_t> record_at;     // the line of each, from 1
  std::vector<std::string> result, hot;
  bool nested = false, open = false;
  for (std::size_t n = 0; n < physical.size(); ++n) {
    std::string text;
    if (physical[n].find_first_not_of(" \t") == std::string::npos) continue;
    if (!comment_text(physical[n], text)) {
      open = false;  // a key line ends a record without its end line
      continue;
    }
    if (physical[n] == kTrainingRecordOpen) {
      open = true;
      continue;
    }
    if (physical[n] == kTrainingRecordEnd) {
      open = false;
      continue;
    }
    if (open) {
      record_lines.push_back(text);
      record_at.push_back(n + 1);
      continue;
    }
    const std::vector<std::string> w = words_of(text);
    if (w.empty()) continue;
    if (std::find(result_names().begin(), result_names().end(), w[0]) !=
        result_names().end()) {
      result.push_back(text);
      nested = true;
    } else if (w[0] == "HOT" && w.size() == 4) {
      hot.push_back(w[1] + " " + w[2] + " " + w[3]);
    } else if (w[0] == "HOT_A0" && w.size() == 3) {
      hot.push_back(w[1] + " hot_a0 " + w[2]);
    } else if (text.find("Tadah HPO") != std::string::npos) {
      nested = true;
    }
  }
  const bool resolved =
      std::any_of(record_lines.begin(), record_lines.end(),
                  [](const std::string &l) { return rtrim(l) == "FITMODE"; });
  if (!hot.empty()) {
    nested = true;
    std::string identity;
    for (const std::string &line : result) {
      const std::vector<std::string> w = words_of(line);
      if (w[0] == "HPO_SOURCE_RUN" && w.size() > 1) identity = w[1];
    }
    if (identity.empty()) {
      identity = drawn_identity();
      result.push_back("HPO_SOURCE_RUN " + identity);
    }
    out.hotvar = "RUN " + identity + "\n";
    for (const std::string &h : hot) out.hotvar += h + "\n";
  }

  // The lines that are not written, and the configuration of today's form
  // that the rest gives: the key lines but WEIGHTS and those not written,
  // and the key lines of the old record before its balance table, each at
  // its line of the file.
  std::vector<std::string> configuration(physical.size());
  std::string eshift_toggle;
  std::vector<std::string> unconverted;
  const auto take = [&](const std::vector<std::string> &w,
                        const std::string &text, std::size_t line,
                        const std::string &where) {
    const std::string key = upper(w.front());
    const core::BlueprintKey *info = info_of(key);
    if (!info) return;
    const std::string why = not_written(key, *info);
    if (!why.empty()) {
      dropped.push_back(line_text(w) + " (" + where + "): " + why);
      if (info->isRetired() && info->retired.unconverted)
        unconverted.push_back(line_text(w) + " (" + where + ")");
      return;
    }
    if ((key == "ESHIFT_ATOM" || key == "ESHIFT_DBATOM") && w.size() > 1 &&
        upper(w[1]) == "TRUE" && eshift_toggle.empty())
      eshift_toggle = key + " true (" + where + ")";
    if (key != "WEIGHTS") configuration[line - 1] = text;
  };
  for (std::size_t i = 0; i < logical.size(); ++i) {
    const core::LogicalLine &l = logical[i];
    if (in_descriptor[i]) {
      for (std::size_t p = l.origin.first; p <= l.origin.last; ++p)
        configuration[p - 1] = physical[p - 1];
      continue;
    }
    take(l.words, l.text, l.origin.first, l.origin.lines_text());
  }
  std::vector<std::string> balance;
  if (!resolved) {
    bool table = false;
    for (std::size_t r = 0; r < record_lines.size(); ++r) {
      table = table || record_lines[r].rfind("Fit balance:", 0) == 0;
      if (table) {
        balance.push_back(record_lines[r]);
        continue;
      }
      const std::vector<std::string> w = words_of(record_lines[r]);
      if (!w.empty())
        take(w, record_lines[r], record_at[r],
             "line " + std::to_string(record_at[r]) + ", in the record");
    }
  }

  // What the file does not tell.
  if (nested && !resolved)
    unknown.push_back("stage 2 of the nested fit that wrote " + old_path +
                      ", of which the file keeps its banner and loss terms "
                      "alone: the FITMODE block holds stage 1");
  if (!resolved && !eshift_toggle.empty() && ctx.has_stored("ESHIFT"))
    unknown.push_back("whether ESHIFT was given or derived: " + old_path +
                      " has ESHIFT and " + eshift_toggle +
                      ", and the FITMODE block holds neither ESHIFT_ATOM "
                      "nor ESHIFT_DBATOM");
  if (embf0_taken)
    unknown.push_back("the reference of the embedding function of the fit "
                      "of " + old_path + ", a DM_REAM potential without "
                      "EMBF0: " + new_path + " has EMBF0 ZERO, as a load of " +
                      old_path + " takes it; for a fit in the raw basis the "
                      "line EMBF0 FREE in its place gives the results of the "
                      "fit");
  for (const std::string &line : unconverted)
    unknown.push_back("the fit of " + old_path + ": " + line +
                      " is a retired key that no key converts, so the fit "
                      "cannot be repeated from the record");

  // The training record.
  TrainingRecord record;
  record.lines = result;
  record.lines.push_back("tadah upgrade -p " + old_path + " -o " + new_path);
  for (const std::string &u : unknown) record.lines.push_back("Not known: " + u);
  if (resolved) {
    record.lines.insert(record.lines.end(), record_lines.begin(),
                        record_lines.end());
  } else {
    std::string text;
    for (const std::string &line : configuration) text += line + "\n";
    const TemporaryFile file(text);
    fit::WriterInput input;
    input.configuration = file.path.string();
    std::vector<std::string> block;
    try {
      core::IgnoredKeyNoticeCapture quiet;
      const fit::WrittenConfiguration written =
          fit::write_configuration(input);
      bool inside = false;
      for (const fit::WrittenLine &w : written.lines) {
        inside = inside || w.text == "FITMODE";
        if (inside) block.push_back(w.text);
        if (w.text == "ENDFITMODE") inside = false;
      }
    } catch (const std::exception &e) {
      const std::string why =
          replaced(e.what(), file.path.string(), old_path);
      unknown.push_back("the settings of the fit of " + old_path +
                        " as a FITMODE block, since " + why);
      record.lines.push_back("Not known: " + unknown.back());
    }
    if (!block.empty()) {
      record.lines.push_back("The FITMODE block is reconstructed from the "
                             "lines of " + old_path + "; no run resolved "
                             "it.");
      record.lines.insert(record.lines.end(), block.begin(), block.end());
    }
    record.lines.insert(record.lines.end(), balance.begin(), balance.end());
  }

  std::ostringstream text;
  write_potential_with_record(text, ctx, record, 18);
  out.text = text.str();

  if (!dropped.empty()) {
    out.report.push_back("Lines of " + old_path + " that " + new_path +
                         " does not hold:");
    for (const std::string &d : dropped) out.report.push_back("  " + d);
  }
  if (!converted.empty()) {
    out.report.push_back("Items of " + old_path + " that " + new_path +
                         " converts:");
    for (const std::string &c : converted) out.report.push_back("  " + c);
  }
  if (!normalised.empty()) {
    out.report.push_back("Lines of " + new_path + " as a load of " +
                         old_path + " reads them:");
    for (const std::string &n : normalised) out.report.push_back("  " + n);
  }
  if (!added.empty()) {
    out.report.push_back("Lines of " + new_path + " that " + old_path +
                         " lacks:");
    for (const std::string &a : added) out.report.push_back("  " + a);
  }
  for (const std::string &u : unknown)
    out.report.push_back("Not known: " + u);
  return out;
}

ConfigurationUpgrade upgrade_configuration(const std::string &old_path,
                                           const std::string &new_path) {
  const KeepLogLevel keep;
  // The bytes of the file, by line: each without its line break.
  std::string bytes;
  {
    std::ifstream in(old_path, std::ios::binary);
    if (!in)
      throw std::runtime_error("tadah upgrade: cannot open the "
                               "configuration file " + old_path);
    std::ostringstream all;
    all << in.rdbuf();
    bytes = all.str();
  }
  std::vector<std::string> physical;
  for (std::size_t at = 0; at < bytes.size();) {
    const std::size_t end = bytes.find('\n', at);
    physical.push_back(bytes.substr(at, end - at));
    at = end == std::string::npos ? bytes.size() : end + 1;
  }

  // The file as tadah train reads it: its refusals are the run's. The keys
  // that it sets, in the files that it includes too, keep a key whose
  // replacement is one of them.
  std::set<std::string> present;
  {
    core::IgnoredKeyNoticeCapture quiet;
    core::DeprecationCollector read;
    for (const auto &kv : read_as_train(old_path).storage_snapshot())
      present.insert(kv.first);
  }

  // The key lines of the file outside its blocks, each by its lines alone
  // ("line 8"): the report names the file once.
  const core::BlockNames blocks =
      fit::train_block_names(fit::program_registry());
  const auto &keys = core::BlueprintParser::getKeysMapRef();
  std::vector<std::string> lines = physical;
  std::vector<bool> dropped(physical.size(), false);
  std::vector<std::string> converted;
  std::vector<std::string> kept;  // the items with a rule that keep their name
  std::vector<const core::LogicalLine *> key_lines;
  const std::vector<core::LogicalLine> logical =
      core::logical_lines(physical, "", {}, core::Continuation::On);
  std::string block_end;  // the END line awaited; empty outside a block
  for (const core::LogicalLine &l : logical) {
    const std::string key = upper(l.words.front());
    if (!block_end.empty()) {
      if (l.words.size() == 1 && key == block_end) block_end.clear();
      continue;
    }
    if (key == "DESCRIPTOR" ||
        (l.words.size() == 1 && blocks.opens(key, ""))) {
      block_end = "END" + key;
      continue;
    }
    key_lines.push_back(&l);
    present.insert(key);
  }
  for (const core::LogicalLine *line : key_lines) {
    const core::LogicalLine &l = *line;
    const std::string key = upper(l.words.front());
    const auto info = keys.find(key);
    if (info == keys.end()) continue;
    const std::string where = l.origin.lines_text();
    const std::string why = deleted_because(info->second);
    if (!why.empty()) {
      converted.push_back("key " + key + " (" + where + "): line deleted; " +
                          why);
      for (std::size_t p = l.origin.first; p <= l.origin.last; ++p)
        dropped[p - 1] = true;
      continue;
    }
    std::vector<std::string> words = l.words;
    const std::vector<Rename> renames = rename_items(words, where, present);
    const bool written =
        words == l.words || rewrite_words(lines, l.origin, l.words, words);
    // Where the line stands in the configuration written: the lines before
    // it that are deleted are known.
    const auto at = [&](std::size_t line) {
      return line - static_cast<std::size_t>(std::count(
                        dropped.begin(), dropped.begin() + (line - 1), true));
    };
    core::LineOrigin now = l.origin;
    now.file = new_path;
    now.first = at(l.origin.first);
    now.last = at(l.origin.last);
    for (Rename r : renames) {
      if (r.kept.empty() && written) {
        converted.push_back(core::deprecated_use_text(r.use));
        continue;
      }
      r.use.where = now.lines_text();
      kept.push_back(core::deprecated_use_text(r.use) + "; kept, as " +
                     (r.kept.empty() ? "a word of its line is split at a "
                                       "backslash"
                                     : r.kept));
    }
  }
  ConfigurationUpgrade out;
  for (std::size_t n = 0; n < lines.size(); ++n) {
    if (dropped[n]) continue;
    out.text += lines[n];
    if (n + 1 < lines.size() || bytes.back() == '\n') out.text += "\n";
  }
  if (!converted.empty()) {
    out.report.push_back("Items of " + old_path + " that " + new_path +
                         " converts:");
    for (const std::string &c : converted) out.report.push_back("  " + c);
  }

  // What the configuration still holds, in the file and in the files it
  // includes, as tadah train reads it; an item of the file that a rule
  // renames is in the list above.
  const TemporaryFile file(out.text);
  const std::string read_path = file.path.string();
  try {
    core::IgnoredKeyNoticeCapture quiet;
    core::DeprecationCollector read;
    const core::Context now = read_as_train(read_path);
    for (const core::RetiredKeyLine &r : now.retired_keys())
      kept.push_back("key " + r.key + " (line " + std::to_string(r.line) +
                     " of " + (r.source == read_path ? new_path : r.source) +
                     "): retired. " + keys.at(r.key).retired.conversion);
    for (core::DeprecatedUse use : read.uses()) {
      if (use.item.status.rename &&
          use.where.find(" of " + read_path) != std::string::npos)
        continue;
      use.where = replaced(use.where, read_path, new_path);
      kept.push_back(core::deprecated_use_text(use));
    }
  } catch (const std::exception &e) {
    throw std::runtime_error(replaced(e.what(), read_path, new_path));
  }
  if (!kept.empty()) {
    out.kept = new_path + " keeps " + std::to_string(kept.size()) +
               (kept.size() == 1 ? " deprecated or retired item:"
                                 : " deprecated or retired items:");
    for (const std::string &k : kept) out.kept += "\n  " + k;
  }
  return out;
}

}  // namespace mlip
}  // namespace tadah
