// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_ENGINES_EXPLAIN_ENGINE_H
#define TADAH_MLIP_ENGINES_EXPLAIN_ENGINE_H

#include <tadah/core/blueprint_parser.h>
#include <tadah/core/context.h>
#include <tadah/mlip/engines/iengine.h>

#include <functional>
#include <ostream>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace engines {

/**
 * @brief Command for explaining other commands, options, configuration
 *        keys and the names of FITMODE.
 *
 * OPTION is `<command>`, `<command>.<option>` or
 * `<command>.<subcommand>.<option>` (a subcommand is also written
 * `<command>.<subcommand>`), `<KEY>`, `<NAME>` of FITMODE or
 * `<BLOCK>.<KEY>`, each name in any letter case.
 * run() prints the text of the command or subcommand it names
 * (explain_command_text, followed, for one this program was built without,
 * by a blank line and EngineFactory::notBuiltMessage with a full stop) and
 * the text of the option (explain_key_text). A last name that is no
 * command, subcommand or option of its command is looked up among the
 * configuration keys (ALLOWED_KEYS), so `tadah explain SETFL` and `tadah
 * explain expand.rhoform` print the text of a key that is no option of a
 * command; a command's own subcommand or option comes first (its text may
 * differ: data.MERGE is the merge subcommand, not the MERGE key).
 *
 * A single name is then looked up in FITMODE, in the registry of every
 * build (fit::every_build_registry()) and in the module's
 * (fit::module_texts()), so that every build explains every name: the
 * strategy of that name, the block (STAGE2: a stage), and each key of
 * that name, one for each entry (SEED: that of a SOLVER or EXPLORE block and
 * that of an INIT or RESTART block). Each section follows a
 * blank line when text comes before it: a head of what it is and where it
 * stands ("SEED: a solver setting in a SOLVER or EXPLORE block.",
 * "DATA ... ENDDATA: a block directly in FITMODE.", "STRATEGY NFP: a
 * strategy of two stages, STAGE1 and STAGE2."), the synopsis of a key's
 * line indented by two spaces, its text, for ALGO the closed-form
 * algorithms, "DEFAULT: " and its default, and, in a program built
 * without the module (set_explain_not_built), a blank line and the name
 * with those words and a full stop for what only the module reads (the
 * strategy: its StrategyRegistry::notBuiltMessage). A key whose text is
 * the configuration key printed before it gives its head and synopsis
 * alone, and its default where it differs. `<BLOCK>.<KEY>`, BLOCK no
 * command or a command without such a subcommand or option (DATA.ID),
 * prints the key of that block alone (SOLVER.SEED).
 *
 * A single name that is none of these is looked up among the descriptors
 * of the registry, in any letter case, and DESCRIPTOR, the block of
 * DM_Embed: models::descriptor_help() gives the text (`tadah explain
 * D2_ZBL`: the parameters of its TYPE2B line), and the refusal of a name
 * offers them as the closest names too. So are the models of MODEL, their
 * basis functions and kernels and the cutoff functions:
 * mlip::model_name_help() gives the text (`tadah explain Kern_RBF`, `tadah
 * explain Cut_Poly`).
 *
 * A single name is also asked of the application's explain hook
 * (set_explain_hook): tadah's prints the algorithms of a SOLVER block (ALGO,
 * LIB:ALGO). A name that is no command, configuration key or name of
 * FITMODE prints the hook's text; one that is any of these prints that
 * text, then, when the hook knows the name too, a blank line, "<NAME>
 * also names <what the hook's names are>:" and the hook's text (`tadah
 * explain RANDOM`: the data key RANDOM, then "RANDOM also names an
 * algorithm of a SOLVER block:" and TADAH:RANDOM's help); after a key of
 * FITMODE (ALGO) the hook's text follows the blank line alone, as more of
 * the same key. It throws
 * std::runtime_error, printing nothing, when the option names none of
 * these: "tadah explain: no command or configuration key 'bogus'", "tadah
 * explain: no command 'bogus'" (bogus.key: the first name of a dotted
 * option is a command), "tadah explain: data has no subcommand 'nosub'",
 * "tadah explain: expand has no option 'nosuchkey', and it is no
 * configuration key", "tadah explain: data has no subcommand or option
 * 'nosuch', and it is no configuration key" (a command with subcommands),
 * "tadah explain: 'a.b.c.d' is not <command>, <command>.<option> or
 * <command>.<subcommand>.<option>", "tadah explain: the SOLVER block of
 * FITMODE has no key 'nosuch'" (BLOCK.KEY, BLOCK no command).
 */
class ExplainEngine: public IEngine {
public:
  int run(tadah::mlip::Task &task) override;
  void validate(const tadah::mlip::Task &task) override;
};

/**
 * @brief A source of `tadah explain` texts beyond the commands and the
 *        configuration keys.
 *
 * Called with a single name, as the user wrote it, after the text of a
 * command or configuration key of that name if there is one. It writes the
 * name's text to @p out and returns true, or returns false when the name
 * is not one of its own; it may throw std::runtime_error, whose message is
 * the command's error (a name it knows of but cannot explain). The
 * application sets it, so MLIP needs no module it serves: tadah sets the
 * optimiser help of HPO, or with HPO not built one that says so.
 */
using ExplainHook =
    std::function<bool(const std::string &name, std::ostream &out)>;

/**
 * @brief Sets the hook ExplainEngine::run asks (see ExplainHook), replacing
 *        an earlier one; an empty function removes it.
 *
 * @p what says what the hook's names are, for the line that introduces its
 * text after a command's or key's of the same name: "an algorithm of a
 * SOLVER block" gives "RANDOM also names an algorithm of a SOLVER block:".
 */
void set_explain_hook(ExplainHook hook, std::string what);

/**
 * @brief Records that this program was built without the optional module
 *        of the iterative solvers: `tadah explain` then ends the section
 *        of each key and block of FITMODE that only the module reads with
 *        a line of its name and @p words (" needs the Nested Fitting
 *        Procedure, ..."); empty words, the default: built with it.
 */
void set_explain_not_built(std::string words);

/**
 * @brief The lines of a blueprint long description as `tadah explain`
 *        prints them.
 *
 * The text is RST (the configuration-keys page renders it); the terminal
 * gets it as text, as the CLI page of the documentation shows it
 * (generate_cli.py's literal_text_lines): the indentation all its lines
 * share is removed and the rest kept, so a layout stays nested; the blank
 * lines around it are left out and those inside it are empty; and the RST
 * marker of a literal block, '::' closing a paragraph, is shown as RST
 * shows it: 'text::' as 'text:', 'text ::' as 'text', and a paragraph of
 * '::' alone, with the blank line after it, not at all. Inside the literal
 * block it opens (the lines indented more than that paragraph, and blank
 * lines), and inside a line, '::' is text. Outside a literal block an
 * inline role is shown as the documentation shows it, by its text:
 * ':ref:`Title <label>`' as 'Title', ':ref:`LAMBDA`' as 'LAMBDA',
 * ':math:`x^2`' as 'x^2' (the CLI page renders an option's text in a
 * parsed-literal block, which reads roles). Other RST markup is printed as
 * written.
 */
std::vector<std::string> explain_text_lines(const std::string &text);

/**
 * @brief What `tadah explain <command>.<key>` (or `<KEY>`) prints for
 *        @p key.
 *
 * Its description, then, when it has one, a blank line and its long
 * description, each as explain_text_lines renders it, one line each; when
 * it has a default, a blank line and "DEFAULT: <values>" (separated by
 * spaces); for a retired key
 * (BlueprintKey::isRetired()) then a blank line and the lines "RETIRED:
 * <reason>", "REPLACED BY: <replacement>" and "CONVERSION: <conversion>";
 * for a deprecated key or option (its status in core::deprecations()) a
 * blank line and "DEPRECATED: <reason>", then "REPLACED BY: <replacement>"
 * when it is set; for each deprecated value of the key, a blank line and
 * "DEPRECATED VALUE <value>: <reason>", with the same line;
 * then, when it has examples, a blank line, "EXAMPLES: " and each line of
 * each example (an example of several lines is one value per line)
 * indented by two spaces.
 */
std::string explain_key_text(const core::BlueprintKey &key);

/**
 * @brief What `tadah explain <command>` prints for @p task (before the note
 *        of a command this program was built without).
 *
 * Each help field of the command that is set and not blank, in the order of
 * core::COMMAND_FIELDS, as a section: its title and a colon on a line of
 * its own ("DESCRIPTION:", "LONG DESCRIPTION:", "INPUT:", "OUTPUT:",
 * "BEHAVIOUR:", "EXAMPLES:"), then its text, a blank line between two
 * sections. A text field is rendered by explain_text_lines; each line of an
 * example is trimmed and indented by two spaces, as a key's.
 */
std::string explain_command_text(const core::BlueprintTask &task);

} // namespace engines
} // namespace mlip
} // namespace tadah

#endif // TADAH_MLIP_ENGINES_EXPLAIN_ENGINE_H
