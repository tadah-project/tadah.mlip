// SPDX-License-Identifier: LGPL-2.1-or-later
#include "tadah/core/blueprint_parser.h"
#include "tadah/core/blueprint_validator.h"
#include "tadah/core/config_lines.h"
#include "tadah/core/config_tree.h"
#include "tadah/core/core_user_config_parser.h"
#include "tadah/core/deprecations.h"
#include "tadah/core/key_notice.h"
#include "tadah/core/logger.h"
#include "tadah/core/retired_keys.h"
#include "tadah/core/utils.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <unordered_set>

namespace {
/* "A, B, C": the allowed values of a key, for its error messages. */
std::string joinAllowed(const std::vector<std::string> &values) {
  std::string out;
  for (std::size_t i = 0; i < values.size(); ++i)
    out += (i ? ", " : "") + values[i];
  return out;
}
} // namespace

namespace tadah {
namespace core {

namespace {
  /**
   * @brief Holds the recursion depth of parse() to identify top-level calls.
   *
   * parse() might be called recursively when encountering nested CONFIG lines.
   * If parseDepth is zero, it means a top-level parse() call starts.
   */
  static thread_local int parseDepth = 0;

  /**
   * @brief The files whose lines are being read, outermost first: the file
   *        of the parse, then the file of each CONFIG line being read, each
   *        by its path as given (ReadingFile).
   *
   * A file is pushed before its lines are read and popped after them. If
   * parseDepth resets to zero, the chain is cleared.
   */
  static thread_local std::vector<std::string> configChain;

  /**
   * @brief Holds the file @p path in configChain while its lines are read.
   */
  class ReadingFile {
  public:
    explicit ReadingFile(const std::string &path) {
      configChain.push_back(path);
    }
    ~ReadingFile() { configChain.pop_back(); }
    ReadingFile(const ReadingFile &) = delete;
    ReadingFile &operator=(const ReadingFile &) = delete;
  };

  /**
   * @brief Whether @p path names a file of configChain: the same file,
   *        whatever path names it ("run.train", "./run.train", its absolute
   *        path or a link to it; std::filesystem::equivalent). A path that
   *        names no existing file is none of them: the file does not open.
   */
  bool beingRead(const std::string &path) {
    for (const std::string &file : configChain) {
      std::error_code ec;
      if (std::filesystem::equivalent(file, path, ec)) return true;
    }
    return false;
  }

  /**
   * @brief One parse() call: tracks the recursion depth and resets the
   *        per-parse state (the CONFIG chain) at the start and at the end
   *        of a top-level parse.
   *
   * RAII, so that a parse that throws (a malformed line, a missing CONFIG
   * file) cannot leave the depth raised: the next parse on this thread is
   * then a top-level parse again, with a fresh CONFIG chain.
   */
  class ParseScope {
  public:
    ParseScope() {
      if (parseDepth == 0) reset();
      ++parseDepth;
    }
    ~ParseScope() {
      --parseDepth;
      if (parseDepth == 0) reset();
    }
    ParseScope(const ParseScope &) = delete;
    ParseScope &operator=(const ParseScope &) = delete;

  private:
    static void reset() {
      configChain.clear();
    }
  };

  /**
   * @brief What one public parse knows of the lines it has read, over the
   *        files its CONFIG lines include (one Context holds them all: the
   *        configuration is the concatenation of its lines).
   */
  struct ParseState {
    /// The CONFIG lines that include the file being read, outermost first
    /// (LineOrigin::included_by of its lines); empty for the file of the
    /// parse.
    std::vector<IncludeLine> includedBy;
    /// Each key stored so far -> the lines that gave its values, in line
    /// order (Context::set_key_lines() at the end of the parse).
    std::map<std::string, std::vector<KeyLine>> lines;
    /// The names of the blocks the caller reads into trees (null: none),
    /// and the trees read so far, in line order (parse() with BlockNames).
    const BlockNames *blockNames = nullptr;
    std::vector<ConfigNode> *trees = nullptr;
    /// The files the CONFIG lines read so far include, in the order read
    /// (CoreUserConfigParser::included_files() at the end of the parse).
    std::vector<IncludedFile> included;
    /// The potential files without the format line read so far under
    /// PotentialReading::ListEarlier, in the order read
    /// (CoreUserConfigParser::earlier_potentials() at the end of the parse).
    std::vector<EarlierPotential> earlier;
    /// The deprecated keys, values and names read so far (deprecations()),
    /// in line order: the message of the read (topLevelParse).
    std::vector<DeprecatedUse> deprecated;
  };

  /** "a", "a and b", "a, b and c": the lines @p lines, by where they are. */
  std::string linesText(const std::vector<KeyLine> &lines) {
    std::string out;
    for (std::size_t k = 0; k < lines.size(); ++k)
      out += (k == 0 ? "" : k + 1 == lines.size() ? " and " : ", ") +
             lines[k].where;
    return out;
  }

  /**
   * @brief What a refusal of a line of a key adds when the key's lines are a
   *        potential's and another file's (KeyLine::potential): how a
   *        potential's value is changed. Empty when they are all of one
   *        kind (two lines of one copy of a potential among them).
   */
  std::string copyAdvice(const std::vector<KeyLine> &before, bool potential) {
    for (const KeyLine &l : before)
      if (l.potential != potential)
        return "; a potential's value is changed by editing its line in a "
               "copy of the potential (the Training page of the "
               "documentation, Retraining from a potential)";
    return std::string();
  }

  /**
   * @brief The number of values the command @p task (a blueprint task name,
   *        "TRAIN"; empty: none) takes of each key of its table (value_N[0]
   *        of its BlueprintKey). A configuration file of the command is read
   *        with them: tadah train takes one OUTFILE value, as it writes one
   *        file, although OUTFILE takes any number.
   */
  std::map<std::string, int> commandValueCounts(const std::string &task) {
    std::map<std::string, int> out;
    if (task.empty()) return out;
    const BlueprintTask *t = blueprint_command(task);
    if (!t) return out;
    const auto take = [&out](const BlueprintKey &k) {
      if (k.isRetired() || k.value_N.empty()) return;
      const std::size_t dot = k.keyName.rfind('.');
      out[to_upper(dot == std::string::npos ? k.keyName
                                            : k.keyName.substr(dot + 1))] =
          k.value_N[0];
    };
    for (const BlueprintKey &k : t->blueprintKeys) take(k);
    for (const BlueprintKeyGroup &g : t->groups)
      for (const BlueprintKey &k : g.blueprintKeys) take(k);
    return out;
  }

  /**
   * @brief What the error of a value of @p key that its types do not take
   *        gives after its first line: "  Allowed schema:" and
   *        "    <key>   <type>" for each value type of the key, "  Format:"
   *        and "    <key>   <format>" for each of its formats and, when it
   *        has examples, "  Examples:" and "    <key>   <line>" for each
   *        non-blank line of each example (an example is a value of the
   *        key, the blueprint's rule).
   */
  std::vector<std::string> valueHelp(const std::string &key,
                                     const BlueprintKey &keyInfo) {
    std::vector<std::string> out{"  Allowed schema:"};
    for (const auto &schema : keyInfo.value_type)
      out.push_back("    " + key + "   " + schema);
    out.push_back("  Format:");
    for (const auto &fmt : keyInfo.value_format)
      out.push_back("    " + key + "   " + fmt);
    if (!keyInfo.examples.empty()) {
      out.push_back("  Examples:");
      for (const auto &ex : keyInfo.examples) {
        std::istringstream lines(ex);
        std::string line;
        while (std::getline(lines, line)) {
          line = trim(line);
          if (!line.empty()) out.push_back("    " + key + "   " + line);
        }
      }
    }
    return out;
  }

  /**
   * @brief The error of the value @p val of the key @p uKey (upper case),
   *        which its types or its allowed values do not take, at @p where
   *        ("line 3 of config.train"): "Invalid value for key <KEY> on
   *        <where>: ", then for a value of the key's types outside its
   *        allowed values the values allowed; for words a comma or a '+'
   *        joins, which blanks would make a value, the separator and the
   *        line to write; for any other value, or none, the key's schema,
   *        format and examples on the lines that follow (valueHelp).
   */
  std::string valueRefusal(const std::string &uKey, const std::string &val,
                           const BlueprintKey &keyInfo,
                           const std::string &where) {
    const std::string value = trim(val);
    const std::string head =
        "Invalid value for key " + uKey + " on " + where + ": ";
    if (!keyInfo.allowed_values.empty() &&
        CoreUserConfigParser::validateSchemaOnly(val, keyInfo))
      return head + "'" + value + "' (allowed: " +
             joinAllowed(keyInfo.allowed_values) + ")";
    std::string respaced;
    const std::string seps =
        CoreUserConfigParser::misusedSeparators(val, keyInfo, respaced);
    if (!seps.empty())
      return head + "'" + value + "' separates values with " + seps +
             ", which a configuration line is not split at (values are "
             "separated by blanks: " + uKey + " " + respaced + ")";
    std::string out =
        head + (value.empty() ? std::string("no value") : "'" + value + "'");
    for (const std::string &line : valueHelp(uKey, keyInfo))
      out += "\n" + line;
    return out;
  }

  /**
   * @brief The refusal of @p line, a line that holds the name of a block
   *        that opens where it stands (BlockNames::opens()) and values:
   *        `Key TWO on line 4 of run.train is not accepted here: ` and the
   *        reason @p names gives (BlockNames::takes_no_value()).
   */
  std::runtime_error blockValueRefusal(const LogicalLine &line,
                                       const BlockNames &names) {
    const std::string name = to_upper(line.words.front());
    return std::runtime_error(
        "Key " + name + " on " + line.origin.text() +
        " is not accepted here: " +
        names.takes_no_value(name, std::vector<std::string>(
                                       line.words.begin() + 1,
                                       line.words.end())));
  }

  /**
   * @brief Reads the block that opens at @p lines[@p at], a line of a name
   *        of @p names alone, into @p node; returns the index of its END
   *        line.
   *
   * Each line after it is one of three. A line of END and a name of
   * @p names (BlockNames::closes()) closes the block when it holds END and
   * the block's name alone, and is refused otherwise: `Mismatched ENDONE on
   * line 5 of run.train; expected ENDTWO`. A line of a name that opens a
   * block inside this block opens it, read the same way into
   * node.blocks, and is refused with values (blockValueRefusal()), but for
   * a name registered without a reason for that (BlockNames::
   * line_with_values()), whose line with values is a line. Any other line,
   * a word alone that opens no block here among them, is a line of
   * node.lines. When the lines end before its END line, the
   * innermost block open is refused: `TWO on line 3 of run.train is not
   * closed; expected ENDTWO`.
   */
  std::size_t readTree(const std::vector<LogicalLine> &lines, std::size_t at,
                       const BlockNames &names, ConfigNode &node) {
    node.name = to_upper(lines[at].words.front());
    node.origin = lines[at].origin;
    const std::string end = "END" + node.name;
    for (std::size_t k = at + 1; k < lines.size(); ++k) {
      const LogicalLine &line = lines[k];
      const std::string word = to_upper(line.words.front());
      const bool alone = line.words.size() == 1;
      if (names.closes(word)) {
        // A block that may end without its END line ends at the END line of
        // the block around it, which that block reads.
        if (alone && word != end && names.end_optional(node.name))
          return k - 1;
        if (!alone || word != end)
          throw std::runtime_error("Mismatched " + word + " on " +
                                   line.origin.text() + "; expected " + end);
        node.end = line.origin;
        return k;
      }
      if (names.opens(word, node.name) &&
          (alone || !names.line_with_values(word))) {
        if (!alone) throw blockValueRefusal(line, names);
        node.blocks.emplace_back();
        k = readTree(lines, k, names, node.blocks.back());
        continue;
      }
      node.lines.push_back(line);
    }
    if (names.end_optional(node.name)) return lines.size() - 1;
    throw std::runtime_error(node.name + " on " + node.origin.text() +
                             " is not closed; expected " + end);
  }

  /**
   * @brief The keys of the key lines of @p lines (KeyLineRule's file_keys):
   *        the first word, upper case, of each logical line, the lines
   *        inside a DESCRIPTOR block and inside a block of @p names (null:
   *        none) excepted (the block's own name is one of them).
   */
  std::set<std::string> fileKeys(const std::vector<LogicalLine> &lines,
                                 const BlockNames *names) {
    std::set<std::string> keys;
    std::string blockEnd;  // the END<block> awaited; empty outside a block
    for (std::size_t i = 0; i < lines.size(); ++i) {
      const LogicalLine &line = lines[i];
      if (!blockEnd.empty()) {
        if (to_upper(trim(line.text)) == blockEnd) blockEnd.clear();
        continue;
      }
      const std::string uKey = to_upper(line.words.front());
      keys.insert(uKey);
      if (uKey == "DESCRIPTOR") {
        blockEnd = "END" + uKey;
      } else if (names && line.words.size() == 1 && names->opens(uKey, "")) {
        // A block the parse refuses holds the rest of the lines, as a
        // DESCRIPTOR block that is not closed does: the parse names it.
        ConfigNode tree;
        try {
          i = readTree(lines, i, *names, tree);
        } catch (const std::runtime_error &) {
          break;
        }
      }
    }
    return keys;
  }

  /**
   * @brief Whether the line of @p key (upper case) of a file whose own key
   *        lines give @p file_keys is a run setting of a potential: the
   *        file has WEIGHTS and @p key is one of run_setting_keys(). No
   *        parse stores it.
   */
  bool potentialRunSetting(const std::set<std::string> &file_keys,
                           const std::string &key) {
    if (!file_keys.count("WEIGHTS")) return false;
    const std::vector<std::string> &keys = run_setting_keys();
    return std::find(keys.begin(), keys.end(), key) != keys.end();
  }

  /**
   * @brief What a parse refuses: the keys of refuse_keys() with their
   *        reasons, and the command whose configuration file it reads
   *        (set_command(): its blueprint task name, "TRAIN"; empty: none),
   *        whose file refuses a key only other commands read
   *        (BlueprintKey::command_only).
   */
  struct Refusal {
    const std::map<std::string, std::string> &keys;
    const std::string &command;
    /// How a potential file is read (set_potential_reading()).
    PotentialReading reading = PotentialReading::Any;
  };

  /**
   * @brief The key line rule of a parse and the list its skipped lines go
   *        to (both null: no rule).
   */
  struct LineSkip {
    const KeyLineRule *rule = nullptr;
    std::vector<SkippedKeyLine> *skipped = nullptr;
  };

  void parseFile(const std::string &filename, Context &ctx, ParseState &state,
                 const Refusal &refused, const LineSkip &skip,
                 const std::string &includedAt = "");

  /**
   * @brief Parse lines into an existing Context object.
   *
   * lines[i] is line i + 1 of source (empty: no name). They are read as
   * logical lines (logical_lines(): comments cut, blank lines skipped, a
   * line that ends with a backslash joined to the next), each with its
   * origin, which every error of a line names, with its key
   * (LineOrigin::text(): for a line of an included file, the CONFIG lines
   * that include it, state.includedBy): a last line that ends with a
   * backslash, an unknown
   * key, a key the caller refuses, a key of another command, a value the
   * key does not take, more values than the key takes, a second line of a
   * key of one value, a block that is not closed and a CONFIG line whose
   * file does not open or includes a file of the chain again.
   *
   * A CONFIG line reads the lines of its file into @p ctx at its place
   * (the configuration is the concatenation of its lines), with @p state:
   * a key of one value (|value_N[0]| 1) is set by one line of the
   * configuration, and a second line of it, in this file or another, is
   * refused naming both; a key of several values takes the values of its
   * lines in line order, up to the number it takes, and a line past it is
   * refused naming the lines before it. A line of a potential and a line
   * of another file of one such key are refused with the way to change a
   * potential's value (copyAdvice()). In a configuration file of a command
   * (refused.command), a key of the command's table takes the number of
   * values the table gives it (commandValueCounts(): OUTFILE of tadah
   * train, one).
   * A CONFIG line that names a file whose lines are being read (configChain:
   * the file of the parse and the files of the CONFIG lines being read) is
   * refused as a circular include before a line of the file is read again.
   *
   * A run setting of a potential (potentialRunSetting, by the keys of
   * @p lines: fileKeys) is checked and not stored, with or without a rule;
   * with a rule (@p skip), so is a key line the rule selects, and both are
   * appended to skip.skipped: such a line sets nothing. A CONFIG include is
   * read under the same rules, by the keys of its own lines.
   *
   * A block of a name that state.blockNames opens at the top level of a
   * file is read into a tree of state.trees (readTree()), in this file and
   * in the files it includes: its lines are no key lines of the file.
   */
  void parseLines(const std::vector<std::string> &lines, Context &ctx,
                  ParseState &state, const std::string &source,
                  const Refusal &refused, const LineSkip &skip = LineSkip()) {
    const auto keyMap = BlueprintParser::getKeysMapRef();
    const Deprecations &marked = deprecations();
    // The lines that hold more than blanks and a comment: logical[i] is
    // line i + 1 of them (KeyLine::ordinal). A line that ends with a
    // backslash continues on the next physical line; the last line of the
    // file has none, and is refused, as a target file refuses it.
    const std::vector<LogicalLine> logical =
        logical_lines(lines, source, state.includedBy, Continuation::On);
    if (!logical.empty() && logical.back().unfinished)
      throw std::runtime_error(
          logical.back().origin.text() +
          ": the line ends with \\, which continues it on the next line, and "
          "the file has no next line");
    const std::set<std::string> ownKeys = fileKeys(logical, state.blockNames);
    const bool potential = ownKeys.count("WEIGHTS") > 0;
    // A reader of a potential (set_potential_reading()) reads a potential
    // file of the current format, whose first line is the format line; a
    // potential in memory (no source) is not checked. A file without the
    // line is refused before a line of it is read, or read as the library
    // reads it and listed for the caller to refuse.
    const bool reader =
        refused.reading != PotentialReading::Any && !source.empty();
    const bool formatted = ownKeys.count("POTENTIAL_FORMAT") > 0;
    // A file with a key of no release of Tadah! (the file of another
    // program) is refused at the line of that key, as the library refuses
    // it, not as a potential of an earlier release: tadah upgrade refuses
    // it too. Its refusal as such a potential stands after its lines.
    const bool foreign = std::any_of(
        ownKeys.begin(), ownKeys.end(), [&](const std::string &k) {
          return k != "DESCRIPTOR" && keyMap.find(k) == keyMap.end() &&
                 !(state.blockNames && state.blockNames->opens(k, ""));
        });
    bool earlierAfterLines = false;
    if (reader && potential && !formatted) {
      const std::string at = included_by_text(state.includedBy);
      if (refused.reading == PotentialReading::Current) {
        if (!foreign)
          throw PotentialWithoutFormatLine(source, at);
        earlierAfterLines = true;
      } else {
        state.earlier.push_back(EarlierPotential{source, at});
      }
    }
    // A potential with the format line holds the keys of its model alone:
    // no line of it is passed over.
    const bool current = reader && potential && formatted;
    const std::map<std::string, int> commandCounts =
        commandValueCounts(refused.command);
    // A line of a key that only some commands read
    // (BlueprintKey::command_only), at @p at (its text @p text, "KEY
    // values" or "KEY" and its block): in a potential it is not read, with
    // one notice per key (a potential written before 2.0.0 may hold such a
    // line, as tadah train wrote what its configuration held), but for a
    // run setting (OUTFILE), which the potential's lines of the run that
    // wrote it hold and the run-setting rule below skips and lists; in a
    // configuration file of a command that does not read it, it is
    // refused (a configuration file of a command whose -c needs the key's
    // option is refused before, by neededOptionLine). True when the line
    // is not read.
    auto commandOnlyLine = [&](const std::string &uKey, const LineOrigin &at,
                               const std::string &text) {
      if (potential && potentialRunSetting(ownKeys, uKey)) return false;
      if (potential) {
        report_ignored_key_once(
            uKey, "Key " + uKey,
            text + " on " + at.lines_text() + " is " +
                command_key_role(uKey) + ", not a key of a potential; the "
                "line is not read");
        return true;
      }
      if (refused.command.empty()) return false;
      const std::string command = task_command_words(refused.command);
      if (command_reads_key(refused.command, uKey)) return false;
      throw std::runtime_error("Key " + uKey + " on " + at.text() +
                               " is not accepted here: " +
                               command_key_text(uKey) +
                               ", not a key of a configuration file of " +
                               command);
    };
    // A line of a key whose option -c of the command needs on the command
    // line (config_needs_option: OUTFILE of tadah analysis dataset_stats
    // and suggest_bounds, HPOTARGET of tadah hpo, RANGE and TYPE of tadah
    // analysis bfunc), at @p at, in a configuration file of that
    // command (not a potential, whose lines of a run setting the rule of
    // run settings skips): refused, as the option's value would replace
    // it, whether other commands read the key from a configuration file
    // (HPOTARGET: tadah analysis check_bounds) or only from their command
    // line (BlueprintKey::command_only).
    auto neededOptionLine = [&](const std::string &uKey,
                                const LineOrigin &at) {
      if (potential || refused.command.empty()) return;
      if (!config_needs_option(refused.command, uKey)) return;
      const std::string command = task_command_words(refused.command);
      throw std::runtime_error(
          "Key " + uKey + " on " + at.text() +
          " is not accepted here: " + uKey + " is the option " +
          option_text(uKey) + " that " + option_text("CONFIG") + " of " +
          command + " needs on the command line, not a key of a "
          "configuration file of " + command);
    };
    for (std::size_t i = 0; i < logical.size(); ++i) {
      const LineOrigin &at = logical[i].origin;
      // The line without its comment and the blanks around it: the value of
      // a key is the text up to the last non-blank character before the '#'
      // (CONFIG uses it as a path, also in its circular-include check).
      const std::string rawLine = trim(logical[i].text);
      const std::vector<std::string> &tokens = logical[i].words;

      // first token is the key
      const std::string &key = tokens[0];
      std::string uKey = to_upper(key);

      // A key the caller refuses for this input (refuse_keys()).
      if (const auto r = refused.keys.find(uKey); r != refused.keys.end()) {
        throw std::runtime_error("Key " + uKey + " on " + at.text() +
                                 " is not accepted here: " + r->second);
      }

      if (uKey == "DESCRIPTOR") {
        std::vector<std::string> ends{"ENDDESCRIPTOR"};
        std::size_t k = i + 1;
        for (; k < logical.size(); ++k) {
          const std::vector<std::string> &words = logical[k].words;
          const std::string word = to_upper(words.front());
          const bool has_extra = words.size() > 1;
          if (word.rfind("END", 0) == 0) {
            if (has_extra || word != ends.back())
              throw std::runtime_error("Mismatched " + word + " on " +
                                       logical[k].origin.text() +
                                       "; expected " + ends.back());
            ends.pop_back();
            if (ends.empty()) break;
          } else if (!has_extra) {
            ends.push_back("END" + word);
          }
        }
        if (!ends.empty())
          throw std::runtime_error("DESCRIPTOR on " + at.text() +
                                   " is not closed; expected " + ends.back());
        // The block holds its physical lines as written, from its own line
        // to its END line, the blank and comment lines among them.
        ctx.append_block(ConfigBlock{
            uKey, source, at.first,
            std::vector<std::string>(lines.begin() + (at.first - 1),
                                     lines.begin() + logical[k].origin.last)});
        i = k;
        continue;
      }

      // A potential with the format line holds no block of the caller (a
      // FITMODE block): its line is refused as a line of no potential.
      if (current && state.blockNames && state.blockNames->opens(uKey, "") &&
          !potential_key_line(tokens))
        throw std::runtime_error(potential_line_refusal(tokens, at.text()));

      // A block of a name the caller opens at the top level of a file
      // (state.blockNames): read into a tree of state.trees, and nothing of
      // it in the Context. A line of the name with values is refused, or
      // is a line of the file for a name registered without a reason.
      if (state.blockNames && state.blockNames->opens(uKey, "") &&
          (tokens.size() == 1 || !state.blockNames->line_with_values(uKey))) {
        if (tokens.size() > 1)
          throw blockValueRefusal(logical[i], *state.blockNames);
        ConfigNode tree;
        i = readTree(logical, i, *state.blockNames, tree);
        state.trees->push_back(std::move(tree));
        continue;
      }

      // A key that is no configuration key (a TASK line among them: a
      // file holds the keys of one command), at its line and file, with
      // the closest key.
      if (keyMap.find(uKey) == keyMap.end()) {
        // A key that the caller's blocks hold, with its reason.
        if (state.blockNames) {
          const std::string why = state.blockNames->key_reason(uKey);
          if (!why.empty())
            throw std::runtime_error("Key " + uKey + " on " + at.text() +
                                     " is not accepted here: " + why);
        }
        const std::string suggested =
            BlueprintParser::findClosestKey(uKey, keyMap);
        throw std::runtime_error(
            "Invalid key " + uKey + " on " + at.text() +
            (suggested.empty() ? std::string()
                               : " (closest key: " + suggested + ")"));
      }
      // The value against the key's types and allowed values: a value it
      // does not take is an error at its line, with no Logger line.
      std::string val = removeFirstWord(rawLine, key);
      const BlueprintKey &keyInfo = keyMap.at(uKey);
      if (!CoreUserConfigParser::validateSchemaOnly(val, keyInfo) ||
          !keyInfo.isAllowedValue(trim(val))) {
        throw std::runtime_error(
            valueRefusal(uKey, val, keyInfo, at.text()));
      }
      // The format line of a potential (POTENTIAL_FORMAT 1, the first line
      // of every potential that tadah writes): a format that this program
      // does not know is refused at its line, as a value that a key does
      // not allow, and no parse stores the line. A file without the line
      // is read as well, but by a reader of a potential (above).
      if (uKey == "POTENTIAL_FORMAT") {
        if (trim(val) != "1")
          throw std::runtime_error("Invalid value for key " + uKey + " on " +
                                   at.text() + ": '" + trim(val) +
                                   "' (allowed: 1)");
        continue;
      }
      if (current && !potential_key_line(tokens))
        throw std::runtime_error(potential_line_refusal(tokens, at.text()));
      neededOptionLine(uKey, at);
      if (keyInfo.command_only) {
        std::string text = uKey;
        for (std::size_t j = 1; j < tokens.size(); ++j) text += " " + tokens[j];
        if (commandOnlyLine(uKey, at, text)) continue;
      }
      // A deprecated key: listed in the message of the read (topLevelParse).
      if (const Deprecation *d = marked.key(uKey))
        state.deprecated.push_back(DeprecatedUse{
            DeprecatedItem{DeprecatedKind::Key, uKey, "", *d},
            at.lines_text()});
      if (keyInfo.isDeprecated() && keyInfo.deprecated.ignored) {
        // A key without effect: accepted so that older files still load,
        // but never stored, so that it is not written back to a potential.
        // The line is recorded on the result, so that a fit refuses it
        // naming the line and the file (MODELS inert_keys.h): a continued
        // line by its last line, as a target file names it, and its text
        // joined.
        ctx.record_deprecated_key(RetiredKeyLine{
            uKey, source, at.last,
            std::vector<std::string>(tokens.begin() + 1, tokens.end()),
            at.first == at.last ? trim(lines[at.first - 1]) : rawLine});
        continue;
      }
      if (keyInfo.isRetired()) {
        // A line the caller's rule selects is the caller's, as any other
        // line: listed in its skipped lines, not recorded.
        if (skip.rule && (*skip.rule)(ownKeys, uKey)) {
          if (skip.skipped)
            skip.skipped->push_back(SkippedKeyLine{
                source, at.first, uKey,
                std::vector<std::string>(tokens.begin() + 1, tokens.end())});
          continue;
        }
        // Accepted so that a potential that carries it still loads, and
        // recorded on the result, never stored: a fit refuses the
        // configuration with the conversion (retired_keys.h), and the parse
        // gives one notice listing its retired lines (topLevelParse); a
        // continued line is recorded as a deprecated one is.
        ctx.record_retired_key(RetiredKeyLine{
            uKey, source, at.last,
            std::vector<std::string>(tokens.begin() + 1, tokens.end()),
            at.first == at.last ? trim(lines[at.first - 1]) : rawLine});
        continue;
      }
      // A line no parse stores (a run setting of a potential: the program
      // that loads the potential keeps its own; a potential's VERBOSE line
      // would set the Logger level) or the caller's rule does not read
      // (checked above as any line).
      if (uKey != "CONFIG" &&
          (potentialRunSetting(ownKeys, uKey) ||
           (skip.rule && (*skip.rule)(ownKeys, uKey)))) {
        if (skip.skipped)
          skip.skipped->push_back(SkippedKeyLine{
              source, at.first, uKey,
              std::vector<std::string>(tokens.begin() + 1, tokens.end())});
        continue;
      }
      if (uKey == "CONFIG") {
        // CONFIG is a special case; check for circular dependency: a file
        // whose lines are being read, the file of the parse among them, is
        // refused before a line of it is read again.
        const IncludeLine configLine{uKey, source, at.first, at.last};
        if (beingRead(val)) {
          std::string chainStr;
          for (const auto &c : configChain) {
            chainStr += c + " -> ";
          }
          chainStr += val;
          throw std::runtime_error(
              "Circular dependency detected between CONFIG files: " +
              chainStr + " (" + configLine.text() + ")");
        }
        state.includedBy.push_back(configLine);
        state.included.push_back(IncludedFile{val, state.includedBy});

        // The included lines, read at this line into the same context,
        // under the same refusal and rule: their keys add to the lines
        // read so far, and their structured blocks follow the declarations
        // made so far. A file that does not open is named with every CONFIG
        // line that includes it.
        try {
          parseFile(val, ctx, state, refused, skip,
                    included_by_text(state.includedBy));
        } catch (...) {
          state.includedBy.pop_back();
          throw;
        }
        state.includedBy.pop_back();
        continue; // Skip adding "CONFIG" key or its value to the context
      }
      // A deprecated value of the key, and a deprecated name among the
      // values of a key whose values are names: listed in the message of
      // the read (topLevelParse).
      if (marked.has_values(uKey) || (keyInfo.names && marked.has_names()))
        for (std::size_t j = 1; j < tokens.size(); ++j) {
          if (const Deprecation *d = marked.value(uKey, tokens[j]))
            state.deprecated.push_back(DeprecatedUse{
                DeprecatedItem{DeprecatedKind::Value, tokens[j], uKey, *d},
                at.lines_text()});
          if (!keyInfo.names) continue;
          if (const Deprecation *d = marked.name(tokens[j]))
            state.deprecated.push_back(DeprecatedUse{
                DeprecatedItem{DeprecatedKind::Name, tokens[j], "", *d},
                at.lines_text()});
        }
      // Other keys store their values. A key of one value is set by one
      // line of the configuration: a second line is an error naming both.
      // A key of several values adds the values of each of its lines, up
      // to the number it takes (value_N; in a configuration file of a
      // command, the command's): more is an error at the line that exceeds
      // it, naming the lines before it.
      const std::size_t keyMost =
          static_cast<std::size_t>(std::abs(keyInfo.value_N.at(0)));
      const auto own = commandCounts.find(uKey);
      const std::size_t most =
          own == commandCounts.end()
              ? keyMost
              : static_cast<std::size_t>(std::abs(own->second));
      const std::string here = at.text();
      const std::vector<KeyLine> &before = state.lines[uKey];
      const std::size_t given =
          (ctx.has_stored(uKey) ? ctx.size(uKey) : 0) + tokens.size() - 1;
      if (most == 1 && !before.empty())
        throw std::runtime_error(
            "Key " + uKey + " is set on " + before.front().where + " and on " +
            here +
            ": a key of one value is set once in a configuration file and "
            "the files it includes with CONFIG" +
            copyAdvice(before, potential));
      if (given > most)
        throw std::runtime_error(
            "Too many values for key " + uKey + " on " + here + ": " + uKey +
            (most == keyMost ? std::string()
                             : " of " + task_command_words(refused.command)) +
            " takes at most " + std::to_string(most) +
            ", and its lines read so far give " + std::to_string(given) +
            (before.empty() ? std::string()
                            : ", with " + linesText(before) + " before it") +
            copyAdvice(before, potential));
      for (size_t j = 1; j < tokens.size(); ++j) {
        ctx.add(key, tokens[j]);
      }
      state.lines[uKey].push_back(KeyLine{here, potential, source,
                                          tokens.size() - 1, at.first, i + 1});
    }
    if (earlierAfterLines)
      throw PotentialWithoutFormatLine(source,
                                       included_by_text(state.includedBy));
  }

  /**
   * @brief Reads the lines of the file @p filename into @p ctx, under the
   *        refusal @p refused and the rule @p skip (a top-level parse, or
   *        the file of the CONFIG line @p includedAt, "CONFIG on line 2 of
   *        config.train", which the error of a file that does not open
   *        names: "Failed to open config file: <file> (<includedAt>)").
   */
  void parseFile(const std::string &filename, Context &ctx, ParseState &state,
                 const Refusal &refused, const LineSkip &skip,
                 const std::string &includedAt) {
    ParseScope scope;

    std::ifstream infile(filename.c_str());
    if (!infile.is_open()) {
      throw std::runtime_error(
          "Failed to open config file: " + filename +
          (includedAt.empty() ? std::string() : " (" + includedAt + ")"));
    }

    std::vector<std::string> lines;
    {
      std::string line;
      while (std::getline(infile, line)) {
        lines.push_back(line);
      }
    }
    infile.close();

    // The file is among the files being read while its lines are read, so
    // that a CONFIG line naming it is refused as a circular include.
    const ReadingFile reading(filename);
    parseLines(lines, ctx, state, filename, refused, skip);
  }
  /* The deprecated items @p uses of a top-level parse: to the
   * DeprecationCollector of the thread, which gives them with those of the
   * command line, or as their message (report_deprecations()). */
  void deliverDeprecated(const std::vector<DeprecatedUse> &uses) {
    if (DeprecationCollector *collector = DeprecationCollector::active())
      for (const DeprecatedUse &use : uses) collector->add(use);
    else
      report_deprecations(uses);
  }

  /**
   * @brief A public parse: @p read reads into the Context, then, when it is
   *        a top-level parse (a parse that a parse in progress on this
   *        thread runs gives none: its lines are those of the outer parse),
   *        one notice for the retired lines it read (retired_keys_notice())
   *        and the deprecated items it met (deliverDeprecated()). A parse
   *        that fails delivers the deprecated items it met before its
   *        error, so that a later read does not report them again.
   */
  template <class Read>
  Context topLevelParse(ParseState &state, Read &&read) {
    Context ctx;
    try {
      read(ctx);
    } catch (...) {
      if (parseDepth == 0) deliverDeprecated(state.deprecated);
      throw;
    }
    if (parseDepth == 0) {
      const std::vector<RetiredKeyLine> retired = ctx.retired_keys();
      if (!retired.empty()) report_key_notice(retired_keys_notice(retired));
      deliverDeprecated(state.deprecated);
    }
    return ctx;
  }
} // end anonymous namespace

const std::vector<std::string> &run_setting_keys() {
  static const std::vector<std::string> keys = {
      "VALIDATION", "HPOTARGET", "CHECK",        "VERBOSE",   "NUMERIC",
      "OUTFILE",    "AUDIT",     "AUDIT_SAMPLE", "HEALTH_LOG"};
  return keys;
}

Context CoreUserConfigParser::parse(const std::string &filename) const {
  ParseState state;
  return topLevelParse(state, [&](Context &ctx) {
    parseFile(filename, ctx, state, Refusal{refused_, command_, reading_},
              LineSkip());
    ctx.set_key_lines(std::move(state.lines));
    included_ = std::move(state.included);
    earlier_ = std::move(state.earlier);
  });
}

Context CoreUserConfigParser::parse(const std::string &filename,
                                    const KeyLineRule &skip,
                                    std::vector<SkippedKeyLine> &skipped) const {
  ParseState state;
  return topLevelParse(state, [&](Context &ctx) {
    parseFile(filename, ctx, state, Refusal{refused_, command_, reading_},
              skip ? LineSkip{&skip, &skipped} : LineSkip());
    ctx.set_key_lines(std::move(state.lines));
    included_ = std::move(state.included);
    earlier_ = std::move(state.earlier);
  });
}

Context CoreUserConfigParser::parse(const std::string &filename,
                                    const BlockNames &blocks,
                                    std::vector<ConfigNode> &trees) const {
  ParseState state;
  state.blockNames = &blocks;
  state.trees = &trees;
  return topLevelParse(state, [&](Context &ctx) {
    parseFile(filename, ctx, state, Refusal{refused_, command_, reading_},
              LineSkip());
    ctx.set_key_lines(std::move(state.lines));
    included_ = std::move(state.included);
    earlier_ = std::move(state.earlier);
  });
}

Context CoreUserConfigParser::parse(const std::string &filename,
                                    const BlockNames &blocks,
                                    std::vector<ConfigNode> &trees,
                                    const KeyLineRule &skip,
                                    std::vector<SkippedKeyLine> &skipped) const {
  ParseState state;
  state.blockNames = &blocks;
  state.trees = &trees;
  return topLevelParse(state, [&](Context &ctx) {
    parseFile(filename, ctx, state, Refusal{refused_, command_, reading_},
              skip ? LineSkip{&skip, &skipped} : LineSkip());
    ctx.set_key_lines(std::move(state.lines));
    included_ = std::move(state.included);
    earlier_ = std::move(state.earlier);
  });
}

Context CoreUserConfigParser::parse(std::istream &in) const {
  ParseState state;
  return topLevelParse(state, [&](Context &ctx) {
    ParseScope scope;
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
    parseLines(lines, ctx, state, "", Refusal{refused_, command_, reading_});
    ctx.set_key_lines(std::move(state.lines));
    included_ = std::move(state.included);
    earlier_ = std::move(state.earlier);
  });
}

Context
CoreUserConfigParser::parse(const std::vector<std::string> &lines) const {
  ParseState state;
  return topLevelParse(state, [&](Context &ctx) {
    ParseScope scope;
    parseLines(lines, ctx, state, "", Refusal{refused_, command_, reading_});
    ctx.set_key_lines(std::move(state.lines));
    included_ = std::move(state.included);
    earlier_ = std::move(state.earlier);
  });
}

void CoreUserConfigParser::refuse_keys(
    std::map<std::string, std::string> reasons) {
  refused_.clear();
  for (auto &kv : reasons)
    refused_[to_upper(kv.first)] = std::move(kv.second);
}

void CoreUserConfigParser::set_command(const std::string &task) {
  if (!task.empty() && !blueprint_command(task))
    throw std::invalid_argument(
        "CoreUserConfigParser::set_command: no blueprint command '" + task +
        "'");
  command_ = task;
}

const std::vector<IncludedFile> &CoreUserConfigParser::included_files() const {
  return included_;
}

Context parse_potential_file(const std::string &file) {
  CoreUserConfigParser parser;
  parser.set_potential_reading(PotentialReading::Current);
  return parser.parse(file);
}

void CoreUserConfigParser::set_potential_reading(PotentialReading reading) {
  reading_ = reading;
}

const std::vector<EarlierPotential> &
CoreUserConfigParser::earlier_potentials() const {
  return earlier_;
}

bool CoreUserConfigParser::validateWithBlueprint(
    const std::string &key,
    const std::string &val,
    const BlueprintKey &keyInfo)
{
  return validateWithBlueprintImpl(key, val, keyInfo);
}

bool CoreUserConfigParser::validateWithBlueprint(
    const std::string &key,
    const std::vector<std::string> &vals,
    const BlueprintKey &keyInfo)
{
  std::string concatenated = core::concat(vals);
  return validateWithBlueprintImpl(key, concatenated, keyInfo);
}

bool CoreUserConfigParser::validateWithBlueprintImpl(
    const std::string &key,
    const std::string &text,
    const BlueprintKey &keyInfo)
{
  // The key as the pages name it and the value as written, in the words
  // of the refusal of a line (valueRefusal), which names the line as well.
  const std::string uKey = to_upper(key);
  const std::string value = trim(text);
  const std::string shown =
      value.empty() ? std::string("no value") : "'" + value + "'";

  // 1. Validate against the key's schema, then its allowed values
  //    (blueprint field `allowed_values`, matched without regard to case).
  if (validateSchemaOnly(text, keyInfo)) {
    if (keyInfo.isAllowedValue(value)) {
      return true;
    }
    Logger::instance().log(LogLevel::ERROR, "Invalid value for key ", uKey,
                           ": ", shown, " (allowed: ",
                           joinAllowed(keyInfo.allowed_values), ")");
    return false;
  }

  // 3. If validation fails, log details once:
  Logger::instance().log(LogLevel::ERROR, "Invalid value for key ", uKey,
                         ": ", shown);

  // The key's schema, format and examples, one Logger line each.
  for (const std::string &line : valueHelp(uKey, keyInfo)) {
    Logger::instance().log(LogLevel::ERROR, line);
  }

  // 4. Indicate failure
  return false;
}

namespace {
bool isBlankChar(char c) {
  return std::isspace(static_cast<unsigned char>(c)) != 0;
}
bool isDigitChar(char c) { return c >= '0' && c <= '9'; }

/* Whether text[i] is a '+' joined to the character before it, which no
 * value of a configuration line holds: not a sign after a blank or a comma,
 * nor an exponent's sign (an e or an E after a digit or a point, with a
 * digit after the '+': 1e+5, 2.5E+3). */
bool joiningPlus(const std::string &text, std::size_t i) {
  if (text[i] != '+' || i == 0) return false;
  const char before = text[i - 1];
  if (isBlankChar(before) || before == ',') return false;
  const bool exponent =
      (before == 'e' || before == 'E') && i >= 2 &&
      (isDigitChar(text[i - 2]) || text[i - 2] == '.') && i + 1 < text.size() &&
      isDigitChar(text[i + 1]);
  return !exponent;
}

/* Whether text holds a comma or a joining '+'. */
bool holdsSeparator(const std::string &text) {
  for (std::size_t i = 0; i < text.size(); ++i)
    if (text[i] == ',' || joiningPlus(text, i)) return true;
  return false;
}
}  // namespace

bool CoreUserConfigParser::validateSchemaOnly(const std::string &text,
                                              const BlueprintKey &keyInfo)
{
  // A name holds no ',' and no '+': there they separate two names.
  if (keyInfo.names && holdsSeparator(text)) return false;
  BlueprintValidator validator(keyInfo.value_type);
  return validator.validate(text);
}

std::string CoreUserConfigParser::misusedSeparators(const std::string &text,
                                                    const BlueprintKey &keyInfo,
                                                    std::string &respaced)
{
  struct Attempt {
    bool commas, pluses;
    const char *name;
  };
  const Attempt attempts[] = {{true, false, "','"},
                              {false, true, "'+'"},
                              {true, true, "',' and '+'"}};
  for (const Attempt &a : attempts) {
    std::string candidate = text;
    bool replaced_comma = false, replaced_plus = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
      if (a.commas && text[i] == ',') {
        candidate[i] = ' ';
        replaced_comma = true;
      } else if (a.pluses && joiningPlus(text, i)) {
        candidate[i] = ' ';
        replaced_plus = true;
      }
    }
    if (replaced_comma != a.commas || replaced_plus != a.pluses) continue;
    if (!validateSchemaOnly(candidate, keyInfo) ||
        !keyInfo.isAllowedValue(trim(candidate)))
      continue;
    std::istringstream words(candidate);
    std::string word, joined;
    while (words >> word) joined += (joined.empty() ? "" : " ") + word;
    respaced = joined;
    return a.name;
  }
  return "";
}

} // namespace core
} // namespace tadah
