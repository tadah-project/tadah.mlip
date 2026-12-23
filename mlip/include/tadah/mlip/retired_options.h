// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_RETIRED_OPTIONS_H
#define TADAH_MLIP_RETIRED_OPTIONS_H

#include <tadah/core/blueprint_parser.h>

#include <string>

namespace tadah {
namespace mlip {

/** The option @p name (any letter case) of the blueprint task @p task
 *  ("DATA.balance") when the task retires it (the blueprint field
 *  `retired` of the task's key, as tadah data balance retires --rescale);
 *  nullptr when the task does not exist, has no such option or does not
 *  retire it, and for a key that is retired itself (EWEIGHT,
 *  WDBFILE_AUTO, UNCERTAINTY: core::retired_key_text() says why, for every
 *  command) unless the task retires the option with a `retired` of its
 *  own, another reason or conversion than the key's (--error of tadah
 *  predict, whose key ERROR is retired too). A key of the configuration of
 *  that name stays what it is for the other commands (RESCALE of tadah
 *  analysis bfunc). */
const core::BlueprintKey *retired_task_option(const std::string &task,
                                              const std::string &name);

/** "--rescale of tadah data balance is retired: <reason> Replaced by:
 *  <replacement>. <conversion>": the text of the retired option @p option
 *  of the task @p task, named by its command-line option and its short
 *  form ("--force (-F)"; its key in upper case without one). TaskFactory
 *  refuses the option with it. */
std::string retired_task_option_text(const std::string &task,
                                     const core::BlueprintKey &option);

/** "--force (-F) of tadah train is retired: <reason> Replaced by:
 *  <replacement>": the text of the retired option @p option of the task
 *  @p task, as retired_task_option_text() gives it, with @p replacement,
 *  the place of its line in the configuration of the run, in place of its
 *  replacement and conversion. tadah train refuses its retired options so,
 *  with its configuration (fit::fitmode_input()). */
std::string retired_task_option_text(const std::string &task,
                                     const core::BlueprintKey &option,
                                     const std::string &replacement);

/** Whether the command of the blueprint task @p task refuses its retired
 *  options itself, with the configuration that its text needs: tadah
 *  train, whose retired options set a key of its FITMODE block; beside a
 *  block it names the line of the key and its block
 *  (fit::fitmode_input()), and for a file without the block its refusal
 *  prints the configuration with the line (fit::without_block_refusal()).
 *  And tadah analysis check_bounds, whose retired --hpotarget names a file
 *  of lines of STAGE2: beside a block it names where they stand
 *  (fit::fitmode_reading()), and for a file without the block its refusal
 *  prints the configuration with them (fit::write_bounds_configuration(),
 *  engines::AnalysisCheckBoundsEngine).
 *  TaskFactory refuses the retired options of every other command. */
bool refuses_retired_options_itself(const std::string &task);

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_RETIRED_OPTIONS_H
