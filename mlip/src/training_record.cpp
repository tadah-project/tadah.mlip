// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/training_record.h>

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/core_user_config_parser.h>  // core::run_setting_keys
#include <tadah/core/utils.h>
#include <tadah/mlip/fit/fitmode_registry.h>  // the keys of the architecture
#include <tadah/mlip/key_provenance.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {

const char *const kTrainingRecordOpen =
    "# --- training record (no key is read from it) ---";
const char *const kTrainingRecordEnd = "# --- end of training record ---";

const std::vector<std::string> &dataset_preparation_keys() {
  static const std::vector<std::string> keys = {
      "EFILTER",        "FFILTER", "ESHIFT_ATOM", "ESHIFT_DBATOM",
      "ZERO_COM_FORCE", "WDBFILE"};
  return keys;
}

const std::vector<std::string> &keys_not_read_from_a_potential() {
  // The record's keys but DBFILE (a retrain adds its own DBFILE line to a
  // copy of the potential): one list.
  static const std::vector<std::string> keys = [] {
    const std::vector<std::string> &record = training_record_keys();
    std::vector<std::string> k;
    for (const std::string &key : record)
      if (key != "DBFILE") k.push_back(key);
    return k;
  }();
  return keys;
}

const std::vector<std::string> &training_record_keys() {
  // The keys a potential does not use. Moving a key into the record (out
  // of the key lines of every potential tadah writes) is adding it here.
  static const std::vector<std::string> keys = [] {
    std::vector<std::string> k = {"DBFILE"};
    const std::vector<std::string> &data = dataset_preparation_keys();
    k.insert(k.end(), data.begin(), data.end());
    for (const char *key : {"VALIDATION", "HPOTARGET", "CHECK", "VERBOSE",
                            "NUMERIC", "OUTFILE", "AUDIT", "AUDIT_SAMPLE",
                            "HEALTH_LOG"})
      k.push_back(key);
    return k;
  }();
  return keys;
}

namespace {

// Whether the tokens @p a and @p b say the same: equal numbers, when both
// are numbers, else equal words whatever their letter case.
bool same_token(const std::string &a, const std::string &b) {
  const auto number = [](const std::string &t, double &v) {
    if (t.empty()) return false;
    char *end = nullptr;
    v = std::strtod(t.c_str(), &end);
    return end != t.c_str() && *end == '\0';
  };
  double x = 0.0, y = 0.0;
  if (number(a, x) && number(b, y)) return x == y;
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i])))
      return false;
  return true;
}

// Whether @p tokens are the default @p d (not empty).
bool same_tokens(const std::vector<std::string> &d,
                 const std::vector<std::string> &tokens) {
  if (d.empty() || d.size() != tokens.size()) return false;
  for (std::size_t i = 0; i < d.size(); ++i)
    if (!same_token(tokens[i], d[i])) return false;
  return true;
}

// Whether the stored @p tokens of @p key are its blueprint default: then
// the key means the same read or ignored.
bool at_blueprint_default(const std::string &key,
                          const std::vector<std::string> &tokens) {
  const auto &keys = core::BlueprintParser::getKeysMapRef();
  const auto found = keys.find(key);
  if (found == keys.end()) return false;
  return same_tokens(found->second.default_value, tokens);
}

// "KEY v1 v2".
std::string key_values(const std::string &key,
                       const std::vector<std::string> &tokens) {
  std::string s = key;
  for (const std::string &t : tokens) s += " " + t;
  return s;
}

// "a", "a and b", "a, b and c" (@p last "and"), or with "or".
std::string listed(const std::vector<std::string> &items,
                   const std::string &last) {
  std::string s;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i > 0) s += (i + 1 == items.size()) ? " " + last + " " : ", ";
    s += items[i];
  }
  return s;
}

// The long command-line option of @p key ("--efilter"), "" without one.
std::string option_of(const std::string &key) {
  const auto &keys = core::BlueprintParser::getKeysMapRef();
  const auto found = keys.find(key);
  return found == keys.end() ? std::string() : found->second.cli_long_flag;
}

const char *const kRecordNote =
    "(tadah keeps such keys in a potential's training record, not as key "
    "lines)";

}  // namespace

std::string ignore_potential_dataset_keys(core::Context &pot,
                                          const std::string &file) {
  std::vector<std::string> named;
  for (const std::string &key : dataset_preparation_keys()) {
    if (!pot.has_stored(key)) continue;
    const std::vector<std::string> tokens = pot(key);
    if (!at_blueprint_default(key, tokens))
      named.push_back(key_values(key, tokens));
    pot.remove(key);
  }
  if (named.empty()) return "";
  return "tadah predict: " + file + ": " + listed(named, "and") +
         " prepared the training data of the potential and " +
         (named.size() == 1 ? "is" : "are") +
         " not applied to the data predicted " + kRecordNote +
         "; --efilter, --ffilter and --zero-com-force filter the data "
         "predicted.";
}

bool potential_line_not_read(const std::set<std::string> &file_keys,
                             const std::string &key) {
  if (!file_keys.count("WEIGHTS")) return false;
  const std::vector<std::string> &keys = keys_not_read_from_a_potential();
  return std::find(keys.begin(), keys.end(), key) != keys.end();
}

namespace {

/* One key of a potential that was not read: its values as written. */
struct IgnoredKey {
  std::string key;
  std::vector<std::string> values;
};

/* The key name @p key_name of a blueprint key ("TASKS.train.keys.outfile",
 * "outfile"), upper case. */
std::string key_of(const std::string &key_name) {
  const std::size_t dot = key_name.rfind('.');
  return core::to_upper(dot == std::string::npos ? key_name
                                                 : key_name.substr(dot + 1));
}

/* What a run of the blueprint task @p task reads of the keys of
 * keys_not_read_from_a_potential(): the keys of TASKS.<task> and of its
 * input groups (the task's command-line options: tadah hpo's VALIDATION
 * and HPOTARGET are group keys), with the task's own default where it
 * defines one (OUTFILE pot.tadah of tadah train), and the run settings
 * that tadah train and tadah hpo read from any configuration although no
 * option of theirs sets them: NUMERIC (the significant digits of the
 * potential files they write), AUDIT and AUDIT_SAMPLE (the pre-flight
 * audit) and, for tadah hpo, HEALTH_LOG (the health monitor of its
 * evaluations). */
struct TaskKeys {
  std::set<std::string> read;     // every key the run reads
  std::set<std::string> options;  // the keys the task has an option for
  std::map<std::string, std::vector<std::string>> defaults;  // the task's
};

/* The blueprint name of the task @p task as a user writes it: its command
 * upper case, then its subcommand ("train" -> "TRAIN", "analysis
 * check_bounds" -> "ANALYSIS.check_bounds"). */
std::string blueprint_task_name(const std::string &task) {
  std::istringstream words(task);
  std::string name, word;
  while (words >> word)
    name += name.empty() ? core::to_upper(word) : "." + word;
  return name;
}

TaskKeys task_keys(const std::string &task) {
  const std::string name = blueprint_task_name(task);
  // A retired command too (tadah hpo): its files are read as it read them.
  const core::BlueprintTask *found = core::blueprint_command(name);
  if (!found)
    throw std::invalid_argument(
        "ignore_configuration_potential_lines: no blueprint task '" + task +
        "'");
  TaskKeys t;
  const auto add = [&t](const core::BlueprintKey &k) {
    const std::string key = key_of(k.keyName);
    t.read.insert(key);
    t.options.insert(key);
    if (!k.default_value.empty()) t.defaults[key] = k.default_value;
  };
  for (const auto &k : found->blueprintKeys) add(k);
  for (const auto &g : found->groups)
    for (const auto &k : g.blueprintKeys) add(k);
  const std::string &up = name;
  if (up == "TRAIN" || up == "HPO")
    for (const char *key : {"NUMERIC", "AUDIT", "AUDIT_SAMPLE"})
      t.read.insert(key);
  if (up == "HPO") t.read.insert("HEALTH_LOG");
  return t;
}

/* Whether @p tokens of @p key are its default for the task @p t: the
 * task's own default when it defines one, else the key's. */
bool at_task_default(const TaskKeys &t, const std::string &key,
                     const std::vector<std::string> &tokens) {
  const auto d = t.defaults.find(key);
  if (d != t.defaults.end()) return same_tokens(d->second, tokens);
  return at_blueprint_default(key, tokens);
}

/* Where the ESHIFT of the run's configuration came from, for the sentence
 * on the toggles: none, a line of a file (or a context without a
 * provenance), the option --eshift, or the option over a line of the
 * configuration; beside a FITMODE block, a line of the configuration's own
 * files, or the ESHIFT line of a potential that it includes. */
enum class EshiftSource {
  None,
  Line,
  Option,
  OptionOverLine,
  BlockLine,
  BlockPotential
};

/* The sentence that says when ESHIFT is derived from the data of the run
 * when a potential's toggle is named and the run's configuration has
 * ESHIFT (@p source), by where that ESHIFT came from; "" for none. Begins
 * with a blank, ends without its period. @p where: for BlockLine the line
 * ("line 3 of run.train"), for BlockPotential the potential. Beside a
 * FITMODE block a line of the configuration's own files and a derivation
 * are refused together, and a derivation replaces the ESHIFT of a
 * potential, unless a stage holds linear parameters of that potential. */
std::string eshift_sentence(EshiftSource source, const std::string &where) {
  const std::string overrules =
      ", the energy reference of the model, overrules ESHIFT_ATOM and "
      "ESHIFT_DBATOM: ESHIFT is derived from the data of this run when ";
  const std::string toggles = "the run is given ESHIFT_ATOM true or "
                              "ESHIFT_DBATOM true";
  switch (source) {
  case EshiftSource::None:
    return "";
  case EshiftSource::BlockLine:
    return " ESHIFT on " + where +
           " gives the energy reference of the model: ESHIFT is derived "
           "from the data of this run when that line is deleted and " +
           toggles;
  case EshiftSource::BlockPotential:
    return " The ESHIFT of " + where +
           " gives the energy reference of the model: ESHIFT is derived "
           "from the data of this run in its place when " + toggles +
           " and holds none of the linear parameters of " + where;
  case EshiftSource::Line:
    return " The ESHIFT of the configuration" + overrules +
           "the ESHIFT line is deleted and the run is given one of them";
  case EshiftSource::Option:
    return " The ESHIFT given with --eshift" + overrules +
           "--eshift is left out and the run is given one of them";
  case EshiftSource::OptionOverLine:
    return " The ESHIFT given with --eshift" + overrules +
           "--eshift is left out, the ESHIFT line is deleted and the run is "
           "given one of them";
  }
  return "";
}

/* The option of the command line that gives @p key to a run: "" for
 * none. */
using OptionOf = std::function<std::string(const std::string &)>;

/* The option of @p key of the task @p t ("--efilter"), "" when the task
 * has none. */
OptionOf task_option(const TaskKeys &t) {
  return [&t](const std::string &key) {
    return t.options.count(key) ? option_of(key) : std::string();
  };
}

/* The sentence of the FIXINDEX and FIXWEIGHT lines @p fix of a potential,
 * which reach no stage of a run with a FITMODE block, and of the line that
 * holds their values, without its period; @p after: it follows a sentence
 * of the notice ("Its ... too"), else it is the first ("its ..."). */
std::string fix_lines_sentence(const BlockFixLines &fix, bool after) {
  const bool lines = fix.place.compare(0, 10, "the lines ") == 0;
  return (after ? " Its " : "its ") + listed(fix.lines, "and") +
         " held linear parameters in the fit that wrote it and " +
         (fix.lines.size() == 1 ? "is" : "are") + " ignored" +
         (after ? " too" : "") + ": this run fits WEIGHTS " + fix.list +
         ". T" +
         fix.place.substr(1) + (lines ? ", hold" : ", holds") + " them";
}

/* The sentences of the notice for the keys @p ignored (in the order of
 * keys_not_read_from_a_potential(), none at its default) of the potential
 * @p subject ("the configuration file pot.train"); @p advice(keys,
 * optioned, options) says where the run's own go (keys: the named keys;
 * optioned: those of them that have an option, @p option; options: those
 * options, in the same order), "" for none; @p eshift: where the
 * ESHIFT of the run's configuration came from, which overrules a toggle
 * the run gives. Two kinds of key, each a sentence: the keys that prepared
 * the training data, and the run settings; the first ends with the note on
 * the training record, the other with "too". @p fix: the FIXINDEX and
 * FIXWEIGHT lines of the potential that no stage reads, a sentence after
 * the advice (fix_lines_sentence()); null for none. */
template <class Advice>
std::string ignored_keys_notice(const std::string &who,
                                const std::string &subject,
                                const std::vector<IgnoredKey> &ignored,
                                const OptionOf &option, Advice advice,
                                EshiftSource eshift,
                                const std::string &eshift_where,
                                const BlockFixLines *fix = nullptr) {
  const std::vector<std::string> &data = dataset_preparation_keys();
  std::vector<std::string> prepared, settings, keys, optioned, options;
  bool toggle_named = false;
  for (const IgnoredKey &k : ignored) {
    keys.push_back(k.key);
    const std::string flag = option(k.key);
    if (!flag.empty()) {
      optioned.push_back(k.key);
      options.push_back(flag);
    }
    if (std::find(data.begin(), data.end(), k.key) != data.end()) {
      prepared.push_back(key_values(k.key, k.values));
      if (k.key == "ESHIFT_ATOM" || k.key == "ESHIFT_DBATOM")
        toggle_named = true;
    } else {
      settings.push_back(key_values(k.key, k.values));
    }
  }
  // Each sentence without its "its" and its end.
  std::vector<std::string> sentences;
  if (!prepared.empty())
    sentences.push_back(listed(prepared, "and") +
                        " prepared the training data of the fit that wrote "
                        "it, not of this run, and " +
                        (prepared.size() == 1 ? "is" : "are") + " ignored");
  if (!settings.empty())
    sentences.push_back(listed(settings, "and") +
                        (settings.size() == 1 ? " was a setting" : " were settings") +
                        " of the run that wrote it, not of this run, and " +
                        (settings.size() == 1 ? "is" : "are") + " ignored");
  std::string s = who + ": " + subject + " is a potential (it has WEIGHTS): ";
  for (std::size_t i = 0; i < sentences.size(); ++i)
    s += i == 0 ? "its " + sentences[i] + " " + kRecordNote + "."
                : " Its " + sentences[i] + " too.";
  const std::string where =
      keys.empty() ? std::string() : advice(keys, optioned, options);
  if (!where.empty()) s += " " + where;
  if (fix) {
    if (!where.empty()) s += ".";
    s += fix_lines_sentence(*fix, !sentences.empty());
  }
  if (toggle_named && eshift != EshiftSource::None) {
    if (!where.empty() || fix) s += ".";
    s += eshift_sentence(eshift, eshift_where);
  }
  // The advice, the sentence of the FIX lines and the toggle sentence end
  // without their period.
  return s + " (the Training page of the documentation, Retraining from a "
             "potential).";
}

/* Whether @p c is a vowel letter. */
bool vowel(char c) { return std::string("AEIOU").find(c) != std::string::npos; }

/* "an" or "a" before the key @p key as it is read: one that begins with a
 * vowel takes "an" ("an EFILTER", "an AUDIT", "an OUTFILE"); one that begins with a consonant and a vowel is read as a
 * word and takes "a" ("a VERBOSE", "a NUMERIC", "a HEALTH_LOG", "a
 * ZERO_COM_FORCE"); one that begins with two consonants is read letter by
 * letter: "an" before a letter whose name begins with a vowel sound ("an
 * FFILTER", "an HPOTARGET"), else "a" ("a WDBFILE"). */
std::string article(const std::string &key) {
  if (key.empty()) return "a";
  if (vowel(key[0])) return "an";
  if (key.size() > 1 && vowel(key[1])) return "a";
  const std::string vowel_sounds = "FHLMNRSX";
  return vowel_sounds.find(key[0]) != std::string::npos ? "an" : "a";
}

/* Whether the run gives @p key itself: on the command line, or on a line
 * of a configuration file without WEIGHTS (the parse reads no line of a
 * potential's keys of keys_not_read_from_a_potential(), so such an origin
 * is the run's own). */
bool run_gives(const KeyProvenance &provenance, const std::string &key) {
  const KeyOrigin::Kind kind = provenance.origin(key).kind;
  return kind == KeyOrigin::Kind::CommandLine ||
         kind == KeyOrigin::Kind::ConfigFile;
}

/* The ESHIFT toggle that is not @p key, "" when @p key is not a toggle. */
std::string other_toggle(const std::string &key) {
  if (key == "ESHIFT_ATOM") return "ESHIFT_DBATOM";
  if (key == "ESHIFT_DBATOM") return "ESHIFT_ATOM";
  return "";
}

/* How a run reads the keys of the lines a parse skipped, for
 * skipped_lines_notice(). */
struct SkippedRules {
  /* Whether the run gives @p key itself: its own value applies. */
  std::function<bool(const std::string &)> gives;
  /* Whether the run's own value of @p key is true. */
  std::function<bool(const std::string &)> sets_true;
  /* Whether a potential's line of @p key with the values @p values is
   * named: the run reads the key, and the values are not those it takes
   * without the line. */
  std::function<bool(const std::string &, const std::vector<std::string> &)>
      named;
  /* The option of the command line that gives a key to the run. */
  OptionOf option;
  /* Where the run's own @p keys come from (@p optioned: those of them that
   * have an option, @p options: those options, in the same order), for the
   * lines of a potential that the configuration file @p top includes
   * (@p included) or is; "" for none. */
  std::function<std::string(const std::vector<std::string> &keys,
                            const std::vector<std::string> &optioned,
                            const std::vector<std::string> &options,
                            bool included, const std::string &top)>
      advice;
};

/* The notice of the lines TaskFactory's parse did not read
 * (KeyProvenance::skipped_key_lines), per potential file, as the run reads
 * their keys (@p rules); @p eshift as for ignored_keys_notice; @p fixes:
 * the FIXINDEX and FIXWEIGHT lines of potentials that no stage reads, each
 * named in the notice of its file (one with no other line named has a
 * notice of these alone). A line is
 * left out when the run gives its key itself (the run's own value
 * applies), and a toggle's line also when the run sets the other toggle
 * true: the two choose the source of the shift, so the run's own toggle is
 * its choice. Adding the potential's would set both, which gives the
 * WARNING "Multiple ESHIFT sources set; precedence: explicit > ATOM >
 * DBATOM." and takes ESHIFT_ATOM: the run's choice when the run sets
 * ESHIFT_ATOM, the potential's when the potential does. */
std::string skipped_lines_notice(
    const KeyProvenance &provenance, const std::string &who,
    const SkippedRules &rules, EshiftSource eshift,
    const std::string &eshift_where = "",
    const std::vector<BlockFixLines> &fixes = {}) {
  // The potential files, in the order their lines were read, and their
  // keys the run does not give itself.
  std::vector<std::string> sources;
  std::vector<std::vector<IgnoredKey>> per_source;
  for (const core::SkippedKeyLine &line : provenance.skipped_key_lines()) {
    if (rules.gives(line.key)) continue;  // the run's own applies
    const std::string other = other_toggle(line.key);
    if (!other.empty() && rules.sets_true(other))
      continue;  // the run's own toggle chose the source of the shift
    auto at = std::find(sources.begin(), sources.end(), line.source);
    if (at == sources.end()) {
      sources.push_back(line.source);
      per_source.emplace_back();
      at = sources.end() - 1;
    }
    std::vector<IgnoredKey> &keys = per_source[at - sources.begin()];
    auto k = std::find_if(keys.begin(), keys.end(),
                          [&](const IgnoredKey &i) { return i.key == line.key; });
    if (k == keys.end()) {
      keys.push_back({line.key, line.values});
    } else {
      k->values.insert(k->values.end(), line.values.begin(),
                       line.values.end());
    }
  }
  for (const BlockFixLines &fix : fixes)
    if (std::find(sources.begin(), sources.end(), fix.source) ==
        sources.end()) {
      sources.push_back(fix.source);
      per_source.emplace_back();
    }
  const std::vector<std::string> &order = keys_not_read_from_a_potential();
  const std::string &top = provenance.file_path();
  std::string out;
  for (std::size_t f = 0; f < sources.size(); ++f) {
    std::vector<IgnoredKey> ignored;
    for (const std::string &key : order)
      for (const IgnoredKey &k : per_source[f])
        if (k.key == key && rules.named(k.key, k.values))
          ignored.push_back(k);
    const auto held = std::find_if(
        fixes.begin(), fixes.end(),
        [&](const BlockFixLines &fix) { return fix.source == sources[f]; });
    const BlockFixLines *fix = held == fixes.end() ? nullptr : &*held;
    if (ignored.empty() && !fix) continue;
    const std::string &file = sources[f];
    const bool included = file != top;
    const std::string subject =
        included ? file + ", which the configuration file " + top +
                       " includes with CONFIG,"
                 : "the configuration file " + top;
    const auto advice = [&](const std::vector<std::string> &keys,
                            const std::vector<std::string> &optioned,
                            const std::vector<std::string> &options) {
      return rules.advice(keys, optioned, options, included, top);
    };
    const std::string notice =
        ignored_keys_notice(who, subject, ignored, rules.option, advice,
                            eshift, eshift_where, fix);
    out += (out.empty() ? "" : " ") + notice;
  }
  return out;
}

/* The words of the source of the run's own @p named keys, of which
 * @p optioned have the options @p options (in the same order), when they
 * are written as @p line ("an EFILTER or WDBFILE line in run.train"): the
 * option first when every key has one, "EFILTER or WDBFILE from --efilter
 * or --wdbfile on the command line, or from an EFILTER or WDBFILE line in
 * ...", else the line first, "VERBOSE or NUMERIC from a VERBOSE or NUMERIC
 * line in ..., or VERBOSE from --verbose on the command line" (an option
 * is never offered for a key it does not set). */
std::string own_source(const std::vector<std::string> &named,
                       const std::vector<std::string> &optioned,
                       const std::vector<std::string> &options,
                       const std::string &line) {
  const std::string head = listed(named, "or") + " from ";
  if (options.empty()) return head + line;
  const std::string command_line =
      listed(options, "or") + " on the command line";
  if (optioned.size() == named.size())
    return head + command_line + ", or from " + line;
  return head + line + ", or " + listed(optioned, "or") + " from " +
         command_line;
}

}  // namespace

std::string ignore_configuration_potential_lines(
    core::Context &config, const KeyProvenance *provenance,
    const std::string &task) {
  const std::string who = "tadah " + task;
  const TaskKeys t = task_keys(task);
  EshiftSource eshift = EshiftSource::None;
  if (config.has_stored("ESHIFT") && config.size("ESHIFT") > 0) {
    eshift = EshiftSource::Line;
    if (provenance) {
      const KeyOrigin o = provenance->origin("ESHIFT");
      if (o.kind == KeyOrigin::Kind::CommandLine)
        eshift = o.overridden.empty() ? EshiftSource::Option
                                      : EshiftSource::OptionOverLine;
    }
  }
  if (provenance) {
    SkippedRules rules;
    rules.gives = [provenance](const std::string &key) {
      return run_gives(*provenance, key);
    };
    rules.sets_true = [provenance, &config](const std::string &key) {
      return run_gives(*provenance, key) && config.has_stored(key) &&
             config.get<bool>(key);
    };
    rules.named = [&t](const std::string &key,
                       const std::vector<std::string> &values) {
      return t.read.count(key) && !at_task_default(t, key, values);
    };
    rules.option = task_option(t);
    // Where the run's own values come from: the command line, or a line of
    // the configuration file that includes the potential.
    rules.advice = [](const std::vector<std::string> &keys,
                      const std::vector<std::string> &optioned,
                      const std::vector<std::string> &options, bool included,
                      const std::string &top) {
      const std::string line =
          article(keys[0]) + " " + listed(keys, "or") + " line in " +
          (included ? top
                    : "a configuration file that includes the potential "
                      "with CONFIG");
      return "This run takes its own " +
             own_source(keys, optioned, options, line);
    };
    return skipped_lines_notice(*provenance, who, rules, eshift);
  }
  // A context a program built: one file. Its run settings are the
  // program's own -- no parse stores a potential's
  // (core::run_setting_keys()) -- and are kept; the other keys of the list
  // are taken as the potential's.
  const std::vector<std::string> &settings = core::run_setting_keys();
  std::set<std::string> keys;
  for (const auto &kv : config.storage_snapshot())
    if (!kv.second.empty()) keys.insert(kv.first);
  std::vector<IgnoredKey> ignored;
  for (const std::string &key : keys_not_read_from_a_potential()) {
    if (std::find(settings.begin(), settings.end(), key) != settings.end())
      continue;
    if (!config.has_stored(key) || !potential_line_not_read(keys, key))
      continue;
    const std::vector<std::string> tokens = config(key);
    if (t.read.count(key) && !at_task_default(t, key, tokens))
      ignored.push_back({key, tokens});
    config.remove(key);
  }
  if (ignored.empty()) return "";
  return ignored_keys_notice(
      who, "the configuration", ignored, task_option(t),
      // The keys that have an option, with their options (a key without
      // one has no command-line source to name).
      [](const std::vector<std::string> &,
         const std::vector<std::string> &optioned,
         const std::vector<std::string> &options) {
        if (options.empty()) return std::string();
        return "This run takes its own " + listed(optioned, "or") +
               " from " + listed(options, "or") + " on the command line";
      },
      eshift, "");
}

std::string potential_lines_beside_block(
    const KeyProvenance &provenance,
    const std::map<std::string, BlockKeyRead> &read,
    const BlockEshift &eshift, const std::vector<BlockFixLines> &fixes) {
  const auto of = [&read](const std::string &key) -> const BlockKeyRead * {
    const auto found = read.find(key);
    return found == read.end() ? nullptr : &found->second;
  };
  SkippedRules rules;
  rules.gives = [of](const std::string &key) {
    const BlockKeyRead *r = of(key);
    return r && r->given;
  };
  rules.sets_true = [of](const std::string &key) {
    const BlockKeyRead *r = of(key);
    return r && r->set_true;
  };
  rules.named = [of](const std::string &key,
                     const std::vector<std::string> &values) {
    const BlockKeyRead *r = of(key);
    if (!r) return false;
    return r->taken.empty() ? !at_blueprint_default(key, values)
                            : !same_tokens(r->taken, values);
  };
  rules.option = [of](const std::string &key) {
    const BlockKeyRead *r = of(key);
    return r && r->by_option ? option_of(key) : std::string();
  };
  // Where the run's own lines stand in the block, the keys of one place
  // together, in the order of the first key of each place: "This run takes
  // its own EFILTER or WDBFILE from an EFILTER or WDBFILE line in the DATA
  // block, which opens on ..., and its own VERBOSE from --verbose on the
  // command line, or from a VERBOSE line directly in FITMODE, which opens
  // on ...".
  rules.advice = [of](const std::vector<std::string> &keys,
                      const std::vector<std::string> &,
                      const std::vector<std::string> &, bool,
                      const std::string &) {
    std::vector<std::string> places;
    std::vector<std::vector<std::string>> groups;
    for (const std::string &key : keys) {
      const std::string &place = of(key)->place;
      const auto at = std::find(places.begin(), places.end(), place);
      if (at == places.end()) {
        places.push_back(place);
        groups.push_back({key});
      } else {
        groups[at - places.begin()].push_back(key);
      }
    }
    std::string out = "This run takes its own ";
    for (std::size_t g = 0; g < groups.size(); ++g) {
      std::vector<std::string> optioned, options;
      for (const std::string &key : groups[g])
        if (of(key)->by_option) {
          optioned.push_back(key);
          options.push_back(option_of(key));
        }
      const std::string line = article(groups[g][0]) + " " +
                               listed(groups[g], "or") + " line " + places[g];
      out += (g == 0 ? "" : ", and its own ") +
             own_source(groups[g], optioned, options, line);
    }
    return out;
  };
  if (!eshift.line.empty())
    return skipped_lines_notice(provenance, "tadah train", rules,
                                EshiftSource::BlockLine, eshift.line, fixes);
  if (!eshift.potential.empty())
    return skipped_lines_notice(provenance, "tadah train", rules,
                                EshiftSource::BlockPotential,
                                eshift.potential, fixes);
  return skipped_lines_notice(provenance, "tadah train", rules,
                              EshiftSource::None, "", fixes);
}

std::string missing_run_setting(const std::string &task,
                                const std::string &key,
                                const std::string &what,
                                const KeyProvenance *provenance) {
  // The potential files whose lines of the key the parse did not read, in
  // the order read, with those lines ("HPOTARGET config.hpo").
  std::vector<std::string> sources;
  std::vector<std::vector<std::string>> lines;
  if (provenance)
    for (const core::SkippedKeyLine &line : provenance->skipped_key_lines()) {
      if (line.key != key) continue;
      auto at = std::find(sources.begin(), sources.end(), line.source);
      if (at == sources.end()) {
        sources.push_back(line.source);
        lines.emplace_back();
        at = sources.end() - 1;
      }
      lines[at - sources.begin()].push_back(key_values(line.key, line.values));
    }
  const std::string a_line = article(key) + " " + key + " line";
  std::string s =
      "tadah " + task + ": no " + key + ": " + what + " is given with ";
  const TaskKeys t = task_keys(task);
  const std::string option = option_of(key);
  // A configuration file of a command whose -c needs the key's option
  // refuses a line of the key (tadah hpo: HPOTARGET): the option alone
  // gives it.
  if (t.options.count(key) && !option.empty() &&
      core::config_needs_option(blueprint_task_name(task), key))
    s += option + ".";
  else {
    if (t.options.count(key) && !option.empty()) s += option + ", or with ";
    s += a_line + " in a configuration file without WEIGHTS.";
  }
  for (std::size_t f = 0; f < sources.size(); ++f) {
    s += " " + sources[f] + " is a potential (it has WEIGHTS): its " +
         listed(lines[f], "and") +
         (lines[f].size() == 1
              ? " line was a setting of the run that wrote it and is not read."
              : " lines were settings of the run that wrote it and are not "
                "read.");
  }
  return s;
}

TrainingRecord training_record(const core::Context &config,
                               const KeyProvenance *provenance) {
  TrainingRecord record;
  // The stored tokens (has_stored and the snapshot never insert a
  // blueprint default).
  const auto stored = config.storage_snapshot();
  for (const std::string &key : training_record_keys()) {
    const auto it = stored.find(key);
    if (it == stored.end() || it->second.empty()) continue;
    if (provenance &&
        provenance->origin(key).kind == KeyOrigin::Kind::Default)
      continue;
    std::string line = key;
    for (const std::string &value : it->second) line += " " + value;
    record.lines.push_back(line);
  }
  return record;
}

void write_training_record(std::ostream &os, const TrainingRecord &record) {
  if (record.empty()) return;
  os << kTrainingRecordOpen << "\n";
  for (const std::string &line : record.lines) os << "# " << line << "\n";
  os << kTrainingRecordEnd << "\n";
}

namespace {

// @p line without the blanks at its end.
std::string rtrim(const std::string &line) {
  const std::size_t end = line.find_last_not_of(" \t\r");
  return end == std::string::npos ? std::string() : line.substr(0, end + 1);
}

}  // namespace

TrainingRecord read_training_record(const std::string &path) {
  std::ifstream in(path);
  if (!in)
    throw std::runtime_error("Cannot read the training record of " + path +
                             ": the file cannot be opened.");
  std::vector<std::string> lines;
  for (std::string raw; std::getline(in, raw);) lines.push_back(rtrim(raw));
  const std::string open_quoted =
      "('" + std::string(kTrainingRecordOpen) + "')";
  const std::string end_quoted = "('" + std::string(kTrainingRecordEnd) + "')";
  // The refusal of the block that line @p opened_at opens and no end line
  // closes.
  const auto unclosed = [&](std::size_t opened_at) {
    return path + ": line " + std::to_string(opened_at) + " opens a "
           "training record " + open_quoted + " that no end line " +
           end_quoted + " closes";
  };
  TrainingRecord record;
  std::size_t opened_at = 0;  // the line opening the block; 0 outside one
  for (std::size_t i = 0; i < lines.size(); ++i) {
    const std::string &line = lines[i];
    const std::size_t n = i + 1;
    if (opened_at == 0) {
      if (line == kTrainingRecordOpen)
        opened_at = n;
      else if (line == kTrainingRecordEnd)
        throw std::runtime_error(
            path + ": line " + std::to_string(n) + " ends a training "
            "record " + end_quoted + " that no opening line " + open_quoted +
            " opens: a file with the opening line before the record, or "
            "without the end line, is accepted.");
      continue;
    }
    if (line == kTrainingRecordEnd) {
      opened_at = 0;
      continue;
    }
    if (line == kTrainingRecordOpen)
      throw std::runtime_error(
          unclosed(opened_at) + " before line " + std::to_string(n) +
          ", which opens another: a file with the end line after the "
          "record, before line " + std::to_string(n) + ", or without the "
          "record, is accepted.");
    const std::size_t first = line.find_first_not_of(" \t");
    if (first == std::string::npos) continue;  // a blank line
    if (line[first] != '#') {
      // A line that is not a comment is inside the block only when an end
      // line follows it before any opening line. Every writer puts the key
      // lines right after the record, so without one the block has lost
      // its end line and this is the potential's first key line.
      std::size_t closed_at = 0;
      for (std::size_t j = i + 1; j < lines.size(); ++j) {
        if (lines[j] == kTrainingRecordOpen) break;
        if (lines[j] == kTrainingRecordEnd) {
          closed_at = j + 1;
          break;
        }
      }
      if (closed_at == 0)
        throw std::runtime_error(
            unclosed(opened_at) + " before line " + std::to_string(n) +
            ", the first line after it that is not a comment: a file with "
            "the end line after the record, before line " +
            std::to_string(n) + ", or without the record, is accepted.");
      throw std::runtime_error(
          path + ": line " + std::to_string(n) + ", inside the training "
          "record that line " + std::to_string(opened_at) + " opens and "
          "line " + std::to_string(closed_at) + " ends, is not a comment: "
          "every reader of the potential reads it as a key. A line of the "
          "record begins with '#', and a key line comes after the end line.");
    }
    std::string text = line.substr(first + 1);
    if (!text.empty() && text[0] == ' ') text.erase(0, 1);
    if (!text.empty()) record.lines.push_back(text);
  }
  if (opened_at != 0)
    throw std::runtime_error(unclosed(opened_at) +
                             ": a file with the end line after the record, "
                             "or without the record, is accepted.");
  return record;
}

void keep_architecture_keys(core::Context &pot) {
  const std::vector<std::string> &architecture =
      fit::every_build_registry().architecture;
  for (const auto &entry : pot.storage_snapshot()) {
    const std::string &key = entry.first;
    // The blocks of the architecture (DESCRIPTOR) and the record of the
    // retired lines a parse met are kept as they are.
    if (key.empty() || key.front() == '@')
      continue;
    if (std::find(architecture.begin(), architecture.end(), key) ==
        architecture.end()) {
      pot.remove(key);
      continue;
    }
    // The third value of MODEL is the form of the fit (FORM KERNEL), not
    // a part of the model.
    if (key == "MODEL" && entry.second.size() > 2) {
      pot.remove(key);
      for (std::size_t i = 0; i < 2; ++i)
        pot.add<std::string>(key, entry.second[i]);
    }
  }
}

void write_potential_with_record(std::ostream &os, const core::Context &pot,
                                 const TrainingRecord &record,
                                 int sig_digits, const std::string &header) {
  std::ostringstream comments;
  comments << header;
  write_training_record(comments, record);
  core::Context written = pot;
  keep_architecture_keys(written);
  written.write_potential(os, sig_digits, comments.str());
}

}  // namespace mlip
}  // namespace tadah
