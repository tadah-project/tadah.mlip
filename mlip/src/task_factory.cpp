// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/task_factory.h>
#include <tadah/mlip/engines/engine_factory.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/retired_options.h>
#include <tadah/mlip/training_record.h>  // potential_line_not_read
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/context.h>
#include <tadah/core/logger.h>
#include <tadah/core/utils.h>
#include <tadah/core/blueprint_parser.h>
#include <tadah/core/blueprint_validator.h>
#include <tadah/core/retired_keys.h>
#include <tadah/core/deprecations.h>
#include <tadah/models/descriptors/d_mjoin.h>
#include <stdexcept>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>
#include <boost/algorithm/string.hpp>

namespace tadah {
namespace mlip {

namespace {

/* The blueprint entry of the task @p name. A name that is not a blueprint
 * task (an ITaskInput a program builds can pass any string; the command
 * line passes only blueprint names) is a
 * std::invalid_argument that names it, the task it matches but for the
 * case of its letters, if one, and the task names: those without tasks of
 * their own and those with an engine of their own, sorted. */
const core::BlueprintTask &blueprint_task(const std::string &name) {
  const auto &tasks = core::BlueprintParser::getTasksMapRef();
  // A retired command too (core::blueprint_command()): the refusal of
  // tadah hpo reads its files as tadah hpo read them.
  if (const core::BlueprintTask *found = core::blueprint_command(name))
    return *found;

  std::vector<std::string> names;
  for (const auto &kv : tasks) {
    const std::string prefix = kv.first + ".";
    const bool group = std::any_of(tasks.begin(), tasks.end(),
        [&](const auto &other) {
          return other.first.compare(0, prefix.size(), prefix) == 0;
        });
    if (!group || engines::EngineFactory::registered(kv.first))
      names.push_back(kv.first);
  }
  std::sort(names.begin(), names.end());

  std::string msg = "unknown task '" + name + "'";
  const auto same = std::find_if(names.begin(), names.end(),
      [&](const std::string &n) { return boost::iequals(n, name); });
  if (same != names.end())
    msg += ": task names are case-sensitive, and '" + *same +
           "' differs from it only in letter case.";
  else
    msg += ".";
  msg += " The tasks:";
  for (std::size_t i = 0; i < names.size(); ++i)
    msg += (i == 0 ? " " : ", ") + names[i];
  throw std::invalid_argument(msg + ".");
}

/* The default of the option @p option of a task: its own; for an option
 * that the task retires (tadah train --force), whose entry holds none, the
 * default of its key, which stays a key of the configuration (FORCE). */
const std::vector<std::string> &option_default(
    const core::BlueprintKey &option) {
  if (!option.isRetired() || !option.default_value.empty())
    return option.default_value;
  std::vector<std::string> tokens;
  boost::split(tokens, option.keyName, boost::is_any_of("."));
  const auto &keys = core::BlueprintParser::getKeysMapRef();
  const auto key = keys.find(core::to_upper(tokens.back()));
  if (key == keys.end() || key->second.isRetired())
    return option.default_value;
  return key->second.default_value;
}

/* Whether the configuration of the task @p name may hold a FITMODE block:
 * that of tadah train, of the analysis commands that read its data and
 * its FIT lines (fit::fitmode_reading()), and of tadah analysis bfunc,
 * which reads the descriptor of a training configuration and not its
 * block. */
bool reads_fitmode(const std::string &name) {
  return name == "TRAIN" || name == "ANALYSIS.check_bounds" ||
         name == "ANALYSIS.suggest_bounds" ||
         name == "ANALYSIS.dataset_stats" || name == "ANALYSIS.bfunc";
}

/* Whether the task @p name reads the file of CONFIG (-c) as its own
 * configuration: the field read_as_configuration of its option CONFIG
 * (false for tadah upgrade, which converts the file and reads it itself). */
bool reads_config(const std::string &name) {
  const core::BlueprintTask &bp = blueprint_task(name);
  const auto own = [](const core::BlueprintKey &k) {
    const std::size_t dot = k.keyName.find_last_of('.');
    return core::to_upper(dot == std::string::npos
                              ? k.keyName
                              : k.keyName.substr(dot + 1)) == "CONFIG";
  };
  for (const core::BlueprintKey &k : bp.blueprintKeys)
    if (own(k)) return k.read_as_configuration;
  for (const core::BlueprintKeyGroup &g : bp.groups)
    for (const core::BlueprintKey &k : g.blueprintKeys)
      if (own(k)) return k.read_as_configuration;
  return true;
}

}  // namespace

std::vector<Task> TaskFactory::createTasksFromInput(const ITaskInput &taskInput)
{
  // The base context: the key-value data of the input (the command-line
  // options). A configuration file it names (CONFIG, -c) is parsed, the
  // files it includes with it, and the base context merged over it: the
  // command line overrides the file. The result is the task of one command.

  // prepare the result vector
  std::vector<Task> tasksResult;

  // The deprecated options of the command line and the deprecated items of
  // the configuration file: one message once both are read.
  core::DeprecationCollector deprecated;

  // Step 0: Validate the taskInput key-value pairs against the blueprint.
  // When taskInput comes from CLI, it is already validated by the CLI11 parser.
  // But we validate anyway so class is generic.
  const auto &bpMap = tadah::core::BlueprintParser::getKeysMapRef();
  for (const auto &kvPair : taskInput.getKeyValueData()) {
    const std::string &longKey = kvPair.first;
    std::vector<std::string> keyTokens;
    boost::split(keyTokens, longKey, boost::is_any_of("."));
    std::string key = keyTokens.back(); // last token is the key

    const std::vector<std::string> &values = kvPair.second;
    if (values.empty()) {
      continue; // skip empty values
    }
    bool valid_schema = false;
    const core::BlueprintKey *keyInfo = nullptr;
    try {
      keyInfo = &bpMap.at(core::to_upper(key));
      valid_schema = core::CoreUserConfigParser::validateWithBlueprint(key, values, *keyInfo);
    } catch (const std::out_of_range &e) {
      // The parser's form of an unknown key, with the closest key.
      throw std::runtime_error(
          "Invalid key " + key + " (closest key: " +
          core::BlueprintParser::findClosestKey(key, bpMap) + ")");
    }
    // An option the task retires (tadah data balance --rescale), whatever
    // the key of that name is to the other commands: why, what replaces it
    // and its conversion. tadah train refuses its own with its
    // configuration, which the text needs (refuses_retired_options_itself()).
    if (const core::BlueprintKey *option =
            retired_task_option(taskInput.getTaskName(), key))
      if (!refuses_retired_options_itself(taskInput.getTaskName()))
        throw std::runtime_error(
            retired_task_option_text(taskInput.getTaskName(), *option));
    // A retired key (its command-line option is kept to say so): what
    // replaces it and its conversion, before its value is used.
    if (keyInfo->isRetired()) {
      const std::string name = keyInfo->cli_long_flag.empty()
                                   ? core::to_upper(key)
                                   : keyInfo->cli_long_flag;
      throw std::runtime_error(
          name + ": " + core::retired_key_text(core::to_upper(key), *keyInfo));
    }
    // A deprecated option of the command (its own status or its key's);
    // a deprecated key that the input gives without an option of the
    // command (an input a program builds).
    const core::Deprecations &marked = core::deprecations();
    if (const core::DeprecatedItem *option =
            marked.option(taskInput.getTaskName(), key))
      deprecated.add(core::DeprecatedUse{*option, "the command line"});
    else if (const core::Deprecation *d = marked.key(core::to_upper(key)))
      deprecated.add(core::DeprecatedUse{
          core::DeprecatedItem{core::DeprecatedKind::Key, core::to_upper(key),
                               "", *d},
          "the command line"});
    if (!valid_schema) {
      // Values joined by a comma or a '+' (one command-line word), which no
      // reader splits at: name the separator and the values as words.
      const std::string text = core::concat(values);
      std::string respaced;
      const std::string seps = core::CoreUserConfigParser::misusedSeparators(
          text, *keyInfo, respaced);
      // The option as it is given ("--percent"), else the key.
      const std::string name = keyInfo->cli_long_flag.empty()
                                   ? core::to_upper(key)
                                   : keyInfo->cli_long_flag;
      if (!seps.empty())
        throw std::runtime_error(
            name + " " + text + ": '" + text + "' separates values with " +
            seps + ", which is not a value separator; the values are "
            "separate words: " + respaced);
      std::string forms;
      for (std::size_t i = 0; i < keyInfo->value_format.size(); ++i)
        forms += (i == 0 ? "" : " or ") + keyInfo->value_format[i];
      throw std::runtime_error(name + " " + text + ": " + name + " takes " +
                               forms);
    }
  }

  // Step 1: Build a "base" context from the key-value data in the input.
  tadah::core::Context baseContext;
  auto kvmap = taskInput.getKeyValueData();
  for (auto &kv : kvmap) {
    std::string upKey = tadah::core::to_upper(kv.first);
    for (auto &val : kv.second) {
      baseContext.add<std::string>(upKey, val);
    }
  }

  // Step 2: the input names a blueprint task, or is refused here, before
  // any configuration file is read; a group of tasks (DATA) is no task:
  // only its tasks run (the command line refuses a group alone itself),
  // but for a group with an engine of its own (INFO).
  (void)blueprint_task(taskInput.getTaskName());
  for (const auto &kv : tadah::core::BlueprintParser::getTasksMapRef()) {
    if (kv.first.find(taskInput.getTaskName() + ".") == 0 &&
        !engines::EngineFactory::registered(taskInput.getTaskName())) {
      throw std::runtime_error(taskInput.getTaskName() +
                               " is a group of tasks, not a task");
    }
  }

  // Step 3: the configuration file given with CONFIG (-c), read by CORE's
  // parser, the files it includes with CONFIG too. A potential's lines of
  // the keys of its training record but DBFILE -- those that prepared the
  // training data of its own fit and the settings of the run that wrote it
  // (VALIDATION, HPOTARGET, CHECK, VERBOSE, NUMERIC, OUTFILE, AUDIT,
  // AUDIT_SAMPLE, HEALTH_LOG) -- are not read, wherever the file and its
  // CONFIG includes put it: every other line, and the command line, is the
  // run's. A key that only other commands read (an option of theirs such
  // as ANALYTICS of tadah predict, or a key of their configuration file
  // such as EAM of tadah expand) is refused at its line, as a file of
  // this command (CoreUserConfigParser::set_command), and not read from a
  // potential, with a notice. The command trains from a potential it reads
  // so (tadah train, tadah hpo, the analysis commands): a key
  // of the potential's descriptors set on two lines of the potential file
  // (a line appended to a copy) is refused, naming both, as a potential's
  // value is changed by editing its line (D_mJoin::check_potential_lines).
  // The configuration of tadah train may hold a FITMODE block, and so may
  // that of the commands that check its data and its bounds (analysis
  // check_bounds, suggest_bounds, dataset_stats) and that of analysis
  // bfunc, which plots the descriptor of a training configuration: it is
  // read into a tree, kept on the task beside the context, never in it.
  // A potential that the file is or includes is of the current format, as
  // every reader of a potential reads it (core::PotentialReading::Current):
  // one without the format line is refused, naming tadah upgrade. tadah
  // train reads one of an earlier release and lists it: with a FITMODE
  // block it refuses it so after the parse; without one its refusal of the
  // file prints the configuration to run, which includes the upgraded
  // potential (fit::without_block_refusal()). The files of the retired
  // tadah hpo are read so too, for its refusal, which prints them.
  core::Context fileContext;
  std::string configFile;
  std::vector<core::SkippedKeyLine> skipped;
  std::vector<core::ConfigNode> trees;
  std::vector<core::IncludedFile> included;
  if (baseContext.has_stored("CONFIG") &&
      reads_config(taskInput.getTaskName())) {
    configFile = baseContext.get<std::string>("CONFIG");
    core::CoreUserConfigParser parser;
    parser.set_command(taskInput.getTaskName());
    const bool train = taskInput.getTaskName() == "TRAIN";
    parser.set_potential_reading(train || taskInput.getTaskName() == "HPO"
                                     ? core::PotentialReading::ListEarlier
                                     : core::PotentialReading::Current);
    // DRY_RUN is the option --dry-run of tadah train and nothing else: its
    // line is refused in the files of the command too.
    if (taskInput.getTaskName() == "TRAIN")
      parser.refuse_keys({{"DRY_RUN", core::command_key_text("DRY_RUN") +
                                          ", not a key of a configuration "
                                          "file of tadah train"}});
    fileContext =
        reads_fitmode(taskInput.getTaskName())
            ? parser.parse(configFile,
                           fit::train_block_names(fit::program_registry()),
                           trees,
                           potential_line_not_read, skipped)
            : parser.parse(configFile, potential_line_not_read, skipped);
    if (train && !trees.empty() && !parser.earlier_potentials().empty()) {
      const core::EarlierPotential &earlier =
          parser.earlier_potentials().front();
      throw core::PotentialWithoutFormatLine(earlier.file,
                                             earlier.included_at);
    }
    included = parser.included_files();
    models::D_mJoin::check_potential_lines(fileContext,
                                           taskInput.getTaskName());
    baseContext.remove("CONFIG");
  }

  // Where the task's keys come from (KeyProvenance): the command-line
  // options, the configuration file and (below) the defaults.
  tasksResult.emplace_back(Task(
      taskInput.getTaskName(),
      configFile.empty() ? baseContext
                         : core::Context::merge(fileContext, baseContext)));

  // Add default keys to the context if not provided by the user
  for (std::size_t t = 0; t < tasksResult.size(); ++t) {
    auto &task = tasksResult[t];
    const std::string &taskName = task.getTaskName();
    core::Context &taskContext = task.getContext();
    const core::BlueprintTask &bp = blueprint_task(taskName);
    std::vector<std::string> defaulted;  // the keys added here

    // dealt with options keys
    for (const auto &bpKey : bp.blueprintKeys) {
      const std::vector<std::string> &defaults = option_default(bpKey);
      if (defaults.empty()) {
        continue; // skip if no default value
      }
      std::vector<std::string> tokens;
      boost::split(tokens, bpKey.keyName, boost::is_any_of("."));
      // contains() inserts the blueprint default itself: a key not stored
      // before it ends up holding the default either way.
      if (!taskContext.has_stored(tokens.back()))
        defaulted.push_back(core::to_upper(tokens.back()));
      if (!taskContext.contains(tokens.back())) {
        for (size_t i = 0; i < defaults.size(); ++i) {
          size_t const ni = (i < bpKey.value_N.size()) ? i : bpKey.value_N.size() - 1;
          taskContext.add<std::string>(tokens.back(), defaults[i], std::abs(bpKey.value_N[ni]));
        }
      }
    }

    // also deal with groups
    for (const auto &group : bp.groups) {
      for (const auto &bpKey : group.blueprintKeys) {
        if (bpKey.default_value.empty()) {
          continue; // skip if no default value
        }
        std::vector<std::string> tokens;
        boost::split(tokens, bpKey.keyName, boost::is_any_of("."));
        if (!taskContext.has_stored(tokens.back()))
          defaulted.push_back(core::to_upper(tokens.back()));
        if (!taskContext.contains(tokens.back())) {
          for (size_t i = 0; i < bpKey.default_value.size(); ++i) {
            size_t const ni = (i < bpKey.value_N.size()) ? i : bpKey.value_N.size() - 1;
            taskContext.add<std::string>(tokens.back(), bpKey.default_value[i], std::abs(bpKey.value_N[ni]));
          }
        }
      }
    }

    task.setKeyProvenance(KeyProvenance(baseContext, fileContext, configFile,
                                        std::move(defaulted), skipped,
                                        included));
    task.setTrees(trees);
  }

  deprecated.report();
  return tasksResult;
}

} // namespace mlip
} // namespace tadah
