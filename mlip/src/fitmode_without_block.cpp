// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/fit/without_block.h>

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/config_lines.h>
#include <tadah/core/potential_format.h>
#include <tadah/core/utils.h>
#include <tadah/mlip/fit/writer.h>
#include <tadah/mlip/key_provenance.h>
#include <tadah/mlip/retired_options.h>

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

namespace {

/* An option of tadah train that sets a key of its configuration: the key
 * (upper case) and the option ("--force"). */
struct KeyOption {
  std::string key;
  std::string flag;
};

/* The options of tadah train that set a key of its configuration: all but
 * the file (-c) and --dry-run. */
std::vector<KeyOption> key_options() {
  std::vector<KeyOption> out;
  const auto &tasks = core::BlueprintParser::getTasksMapRef();
  const auto t = tasks.find("TRAIN");
  if (t == tasks.end())
    return out;
  const auto take = [&](const core::BlueprintKey &k) {
    if (k.cli_long_flag.empty())
      return;
    const std::size_t dot = k.keyName.rfind('.');
    const std::string key = core::to_upper(
        dot == std::string::npos ? k.keyName : k.keyName.substr(dot + 1));
    if (key == "CONFIG" || key == "DRY_RUN")
      return;
    out.push_back({key, k.cli_long_flag});
  };
  for (const core::BlueprintKey &k : t->second.blueprintKeys)
    take(k);
  for (const core::BlueprintKeyGroup &g : t->second.groups)
    for (const core::BlueprintKey &k : g.blueprintKeys)
      take(k);
  return out;
}

/* A line of the configuration that the written block holds: its key, where
 * it is, and the lines that lead to it, from the configuration's own line
 * down (the order of the files). */
struct HeldLine {
  std::string key;
  std::string where;
  std::vector<std::size_t> order;
};

}  // namespace

WithoutBlock without_block_refusal(const core::Context &context,
                                   const KeyProvenance &provenance,
                                   const std::string &task) {
  const std::string &file = provenance.file_path();
  const bool data = context.has_stored("DBFILE") && !context("DBFILE").empty();
  const bool train = task == "TRAIN";
  std::string name = "tadah " + core::to_lower(task);
  std::replace(name.begin(), name.end(), '.', ' ');
  WithoutBlock out;

  // The options of the command line of tadah train that set a key, each
  // with its values, and the retired ones among them, each with the line
  // of its key. The options of tadah analysis check_bounds set none: its
  // -v stays on its command line.
  WriterInput input;
  input.configuration = file;
  std::vector<std::string> retired, lines;
  for (const KeyOption &o : train ? key_options() : std::vector<KeyOption>())
    if (provenance.origin(o.key).kind == KeyOrigin::Kind::CommandLine &&
        context.has_stored(o.key)) {
      input.options[o.key] = context(o.key);
      if (retired_task_option("TRAIN", o.key)) {
        retired.push_back(o.flag);
        lines.push_back(o.key + " " + core::concat(context(o.key)));
      }
    }
  const WrittenConfiguration written = write_configuration(input);

  // The lines of the configuration's files by file and line: their keys,
  // and whether they are lines of an included potential.
  std::map<std::pair<std::string, std::size_t>, core::KeyLine> by_line;
  std::map<std::pair<std::string, std::size_t>, std::string> key_of;
  for (const auto &kv : context.storage_snapshot())
    for (const core::KeyLine &l : provenance.file_key_lines(kv.first)) {
      by_line[{l.source, l.line}] = l;
      key_of[{l.source, l.line}] = core::to_upper(kv.first);
    }

  // The lines that the block holds, and not also a line outside it (the
  // MODEL line, whose third value is the FORM line of the block).
  std::set<std::pair<std::string, std::size_t>> outside;
  std::vector<core::LineOrigin> inside;
  bool in_block = false;
  for (const WrittenLine &l : written.lines) {
    in_block = in_block || l.text == "FITMODE";
    for (const core::LineOrigin &o : l.from) {
      if (in_block)
        inside.push_back(o);
      else
        outside.insert({o.file, o.first});
    }
  }
  std::vector<HeldLine> held;
  std::set<std::pair<std::string, std::size_t>> seen;
  // Whether a held line is a line of a configuration that is no potential.
  bool configuration_line = false;
  for (const core::LineOrigin &o : inside) {
    const std::pair<std::string, std::size_t> at{o.file, o.first};
    if (outside.count(at) || !seen.insert(at).second)
      continue;
    const auto line = by_line.find(at);
    if (line == by_line.end())
      continue;
    // A line of a potential that the configuration includes.
    if (line->second.potential && !o.included_by.empty())
      continue;
    configuration_line = configuration_line || !line->second.potential;
    HeldLine h;
    h.key = key_of[at];
    h.where = o.included_by.empty() ? "line " + std::to_string(o.first)
                                    : line->second.where;
    for (const core::IncludeLine &by : o.included_by)
      h.order.push_back(by.first);
    h.order.push_back(o.first);
    held.push_back(h);
  }
  std::stable_sort(held.begin(), held.end(),
                   [](const HeldLine &a, const HeldLine &b) {
                     return a.order < b.order;
                   });
  // A file that names no datasets and no key of the block, but in a
  // potential, describes a potential and no fit.
  // A potential of an earlier release among them is named first, with the
  // command that writes it with its format line.
  if (!data && !configuration_line && retired.empty()) {
    const std::vector<std::string> &earlier = written.upgraded;
    std::string upgrade;
    for (std::size_t i = 0; i < earlier.size(); ++i)
      upgrade += (i == 0 ? "" : i + 1 == earlier.size() ? " and " : ", ") +
                 core::upgrade_command(earlier[i]);
    std::string files;
    for (std::size_t i = 0; i < earlier.size(); ++i)
      files += (i == 0 ? "" : i + 1 == earlier.size() ? " and " : ", ") +
               earlier[i];
    out.message =
        name + ": " +
        (earlier.empty()
             ? std::string()
             : files +
                   (earlier.size() == 1 ? " has" : " have") +
                   " WEIGHTS and no POTENTIAL_FORMAT line, and " + upgrade +
                   (earlier.size() == 1
                        ? " writes the potential with its format line. "
                        : " write the potentials with their format "
                          "line. ")) +
        file +
        " has no FITMODE block: it describes a potential and no "
        "fit. A fit names its data: the lines FITMODE, DATA, "
        "DBFILE with the datasets, ENDDATA, ENDFITMODE";
    return out;
  }
  out.text = written.text();
  std::string named;
  for (const HeldLine &h : held)
    named += (named.empty() ? "" : ", ") + h.key + " on " + h.where;

  // The lines of retired keys of the configuration's own files, which the
  // text holds as they stand, under their reason and conversion (a
  // potential's lines are no lines of the text).
  std::vector<std::string> unconverted;
  {
    const auto &keys = core::BlueprintParser::getKeysMapRef();
    std::set<std::pair<std::string, std::size_t>> noted;
    for (const WrittenLine &l : written.lines) {
      if (l.text == "FITMODE")
        break;
      std::istringstream words(l.text);
      std::string word;
      if (l.from.empty() || !(words >> word) || word[0] == '#')
        continue;
      const auto key = keys.find(core::to_upper(word));
      if (key == keys.end() || !key->second.isRetired())
        continue;
      const core::LineOrigin &o = l.from.front();
      if (!noted.insert({o.file, o.first}).second)
        continue;
      unconverted.push_back(core::to_upper(word) + " on " +
                            (o.included_by.empty()
                                 ? "line " + std::to_string(o.first)
                                 : o.text()));
    }
  }

  out.message = name + ": " + file + " has no FITMODE block";
  if (!held.empty())
    out.message += ", and " + std::to_string(held.size()) +
                   (held.size() == 1 ? " of its lines is a key of that block"
                                     : " of its lines are keys of that block") +
                   " (" + named + ")";
  // A line CHECK true is not in the printed configuration: the check is
  // the option --dry-run. tadah analysis check_bounds checks the bounds of
  // the FIT lines of the stages, which the configuration gets.
  const std::string command =
      train ? std::string("tadah train ") +
                  (written.dry_run ? "--dry-run " : "") + "-c fit.train"
            : name + " -c fit.train";
  const std::string saved = !train ? "it is checked with: "
                            : written.dry_run ? "it is checked, as its CHECK "
                                                "line asks, with: "
                                              : "it runs with: ";
  const std::string bounds =
      train ? std::string()
            : ", and " + name.substr(name.rfind(' ') + 1) +
                  " checks the FIT lines with bounds of its stages";
  if (data)
    out.message += ". The same fit with the block is printed on standard "
                   "output" + bounds + ". Saved as a file" +
                   (train ? "" : " with those lines") + ", for example "
                   "fit.train, " + saved + command;
  else
    out.message += ". It names no datasets, so it describes no fit: the "
                   "configuration with the block is printed on standard "
                   "output, and a fit names its data inside FITMODE with "
                   "the lines DATA, DBFILE with the datasets, ENDDATA" +
                   bounds + ". Saved as a file with those lines, for example "
                   "fit.train, " + saved + command;
  const auto listed = [](const std::vector<std::string> &words) {
    std::string text;
    for (std::size_t i = 0; i < words.size(); ++i)
      text += (i == 0 ? "" : i + 1 == words.size() ? " and " : ", ") +
              words[i];
    return text;
  };
  // The lines of retired keys, which a run of the text refuses.
  if (!unconverted.empty())
    out.message +=
        unconverted.size() == 1
            ? ". Its line of a retired key (" + unconverted.front() +
                  ") stands in the printed configuration as it is, under "
                  "its reason and conversion, and a run refuses it until it "
                  "is converted"
            : ". Its lines of retired keys (" + listed(unconverted) +
                  ") stand in the printed configuration as they are, under "
                  "the reason and conversion of each, and a run refuses "
                  "them until they are converted";
  // The potentials of an earlier release that the printed configuration
  // includes by their upgraded files, and the command that writes each.
  const std::string upgrade = upgrade_sentence(written);
  if (!upgrade.empty())
    out.message += ". " + upgrade;
  // The retired options of the command line, and their lines.
  if (!retired.empty()) {
    out.message += retired.size() == 1
                       ? ". The option " + retired.front() +
                             " is retired; its line, " + lines.front() +
                             ", is in the printed configuration"
                       : ". The options " + listed(retired) +
                             " are retired; their lines, " + listed(lines) +
                             ", are in the printed configuration";
  }

  return out;
}

}  // namespace fit
}  // namespace mlip
}  // namespace tadah
