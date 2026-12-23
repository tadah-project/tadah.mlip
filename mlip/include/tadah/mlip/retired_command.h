// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_RETIRED_COMMAND_H
#define TADAH_MLIP_RETIRED_COMMAND_H

#include <tadah/core/blueprint_parser.h>
#include <tadah/mlip/fit/writer.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {

/**
 * @brief The refusal of a retired command: the message, for standard
 *        error, and the configuration that replaces the files of its
 *        command line, for standard output (empty for none).
 */
struct RetiredCommandRefusal {
  std::string message;
  std::string text;
};

/**
 * @brief The retired command ([RETIRED_TASKS] of the blueprint) of the word
 *        @p word of a command line, in any letter case ("hpo"); null for
 *        none.
 */
const core::BlueprintTask *retired_command(const std::string &word);

/**
 * @brief The keys of the arguments @p args of the command @p task, by its
 *        options as its command line took them: an option by its long or
 *        short flag, or --flag=value; a flag of a BOOL option is the value
 *        true, another option takes the words after it up to the next
 *        option, as many as its key takes. {"CONFIG", {"config.train"}} for
 *        -c config.train.
 *
 * @throws std::invalid_argument naming an argument that is no option of
 *         the command.
 */
std::map<std::string, std::vector<std::string>>
command_line_keys(const core::BlueprintTask &task,
                  const std::vector<std::string> &args);

/**
 * @brief The refusal of the retired command @p task, given the keys
 *        @p keys of its command line (command_line_keys()).
 *
 * The message is "tadah <command> is retired: <reason> Replaced by: ".
 * When @p keys name the first two files of the command
 * (core::RetiredCommand::files: for tadah hpo -c and --hpotarget, and
 * --validation when given), the text is the configuration that the writer
 * writes from them, with a line for each option of the command line that
 * sets a key (fit::write_configuration()), and the message names it: "the
 * configuration printed on standard output, which is config.train,
 * config.hpo and config.val in the current format. Saved as a file, for
 * example nested.train, it runs with: tadah train -c nested.train", with
 * --dry-run where the command only checked (--check, or a line CHECK true
 * of its configuration). Otherwise the text is empty and the message ends
 * with the command's replacement.
 *
 * The text is read as tadah train reads it before its first stage, saved
 * as nested.train in a directory of its own in the temporary directory:
 * its parse and the checks of its FITMODE block (fit::fitmode_input()).
 * Where they refuse it (a FIT line of OPTIM ALPHA, which no stage fits),
 * the message ends otherwise: "It cannot carry over OPTIM on line 2 of
 * config.hpo. Saved as a file, for example nested.train, it is refused by
 * tadah train -c nested.train: " and that refusal; the first sentence
 * names the lines of the files that the refused lines of the text hold
 * (fit::WrittenLine::from), a line continued with a backslash once, by its
 * key and all its physical lines ("OPTIM on lines 2 to 3 of config.hpo"),
 * and is left out where they hold none.
 *
 * @throws std::runtime_error with today's refusal of the files, which the
 *         writer gives, and when the text cannot be saved to be read.
 */
RetiredCommandRefusal retired_command_refusal(
    const core::BlueprintTask &task,
    const std::map<std::string, std::vector<std::string>> &keys);

/**
 * @brief The end of the message of a refusal that prints the configuration
 *        @p written in place of the files of a retired command or option
 *        of the command @p command ("tadah hpo"), after the sentence that
 *        names the configuration: "Saved as a file, for example
 *        nested.train, " @p runs @p run ("it runs with: tadah train -c
 *        nested.train").
 *
 * The text is saved as nested.train in a directory of its own in the
 * temporary directory and read by @p check, given that file, as the
 * command @p run reads it; nothing is printed. Where @p check refuses it,
 * the end is "It cannot carry over OPTIM on line 2 of config.hpo. Saved as
 * a file, for example nested.train, it is refused by " @p run ": " and
 * that refusal, which names the file nested.train; the first sentence
 * names the lines of the files of the command line that the refused lines
 * of the text hold (fit::WrittenLine::from), a line continued with a
 * backslash once, by its key and all its physical lines ("OPTIM on lines
 * 2 to 3 of config.hpo"), and is left out where they hold none.
 *
 * @throws std::runtime_error when the text cannot be saved to be read.
 */
std::string printed_configuration_end(
    const fit::WrittenConfiguration &written, const std::string &command,
    const std::string &runs, const std::string &run,
    const std::function<void(const std::string &)> &check);

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_RETIRED_COMMAND_H
