// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_WRITER_H
#define TADAH_MLIP_FIT_WRITER_H

#include <tadah/core/config_lines.h>
#include <tadah/core/context.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {
class KeyProvenance;
namespace fit {

/**
 * @brief What the writer reads: the files of a command of today's form and
 *        the options of its command line that set a key.
 *
 * The plain fit, `tadah train`: its configuration file and its options.
 * The nested fit, `tadah hpo`: its training configuration, its target file
 * and its validation configuration, if it has one, and its options.
 */
struct WriterInput {
  /// The configuration file of -c, as the command line gives it: a file
  /// that it includes with CONFIG is opened as today's parser opens it.
  std::string configuration;
  /// The options of tadah train that set a key, by key in any letter case,
  /// each with its values as the command line gives them: FORCE with true
  /// for -F, OUTFILE with the file of -o, EFILTER with its two values. The
  /// option --dry-run, DRY_RUN, sets no key of a file and gives no line; a
  /// key without values is an option not given, as TaskFactory reads it.
  /// For a nested fit, the options of tadah hpo, where --check, CHECK,
  /// gives no line.
  std::map<std::string, std::vector<std::string>> options;
  /// The target file of a nested fit, the file of --hpotarget of tadah hpo;
  /// empty for a plain fit.
  std::string target;
  /// The validation configuration of a nested fit, the file of
  /// --validation of tadah hpo; empty for none.
  std::string validation;
};

/**
 * @brief A line of the written configuration, with the lines of today's
 *        input that it holds or converts.
 */
struct WrittenLine {
  /// The line, without a line break.
  std::string text;
  /// The lines of today's files it holds or converts, in the order of the
  /// files: each by its file, as the parse names it, its physical lines
  /// and the CONFIG lines that include the file. Empty for a line of the
  /// block itself (FITMODE, the ID of the DATA block, the END lines).
  std::vector<core::LineOrigin> from;
  /// The options it holds, by key in upper case (FORCE for -F).
  std::vector<std::string> options;
};

/**
 * @brief The text of a configuration in the current form and the map of
 *        its lines: the line of the text, its number in it from 1, and the
 *        lines of today's input it came from (WrittenLine::from).
 */
struct WrittenConfiguration {
  std::vector<WrittenLine> lines;
  /// The input asks for the checks of a run alone, which no line of the
  /// text gives: tadah hpo --check, or a line CHECK true of its training
  /// configuration.
  bool dry_run = false;
  /// The potential files without the format line that the configuration
  /// is or includes, by the path that names each, in the order read. The
  /// CONFIG line of each in the text names the file that tadah upgrade
  /// writes from it (core::upgraded_path()), and a refusal that prints the
  /// text gives the command that writes it (core::upgrade_command()).
  std::vector<std::string> upgraded;
  /** The text: each line followed by a line break. */
  std::string text() const;
};

/**
 * @brief The IDs of the DATA blocks of a nested fit: @c training, that of
 *        the datasets of the training configuration, and @c validation,
 *        that of the datasets of the validation configuration.
 */
struct NestedIds {
  std::string training;
  std::string validation;
};

/**
 * @brief The lines of a nested fit that its target file and its validation
 *        configuration give, each with the blanks of its place in the
 *        FITMODE block in its text (four a level, FITMODE at none): what
 *        the reader of the module of nested fitting writes
 *        (set_nested_reader()).
 */
struct NestedLines {
  /// The run settings, directly in FITMODE.
  std::vector<WrittenLine> run;
  /// The DATA block of the validation datasets, without its DATA, ID and
  /// ENDDATA lines; empty without a validation configuration.
  std::vector<WrittenLine> validation;
  /// STAGE2, without its STAGE2, VALIDATION and ENDSTAGE2 lines.
  std::vector<WrittenLine> stage;
};

/**
 * @brief The reader of the target file and the validation configuration
 *        of a nested fit: their lines in the current form, read by today's
 *        parsers against @p context, the context of today's parse of the
 *        training configuration, which names the files (HPOTARGET and
 *        VALIDATION, of the options WriterInput::target and
 *        WriterInput::validation or of lines of the file), whose keys came
 *        from @p provenance, with the DATA blocks of @p ids. It throws
 *        today's refusal of either file.
 */
using NestedReader = std::function<NestedLines(
    const WriterInput &input, const core::Context &context,
    const KeyProvenance *provenance, const NestedIds &ids)>;

/**
 * @brief Sets the reader of the files of a nested fit, which the module of
 *        nested fitting sets (solvers::engines::registerAllSolversEngines()); a
 *        build without the module has none, and writes plain fits alone.
 */
void set_nested_reader(NestedReader reader);

/**
 * @brief The writer: the configuration of @p input, read by today's parser
 *        with today's options, written in the current form, with its
 *        FITMODE block. It fits nothing and changes no value: the text
 *        gives the fit that the input gives today.
 *
 * The input is read as tadah train reads it today (TaskFactory, the parse
 * of its configuration and the checks of its options), so an input that
 * today's parser refuses is refused with today's message, and nothing is
 * written.
 *
 * The text holds, in the order of the files:
 *  - the lines of the configuration as they stand, with their comments and
 *    blank lines: the architecture, the DESCRIPTOR blocks, and every line
 *    of a key that is no setting of FITMODE; a blank line is left out at
 *    the start and the end, and after a blank line when only lines taken
 *    into the block stood between them;
 *  - in place of a CONFIG line of a file that is no potential, the lines
 *    of that file, by the same rules; a CONFIG line of a potential (a file
 *    with WEIGHTS) as it stands: the potential stays a file of its own and
 *    no line of it, WEIGHTS among them, is copied. A configuration file
 *    that is itself a potential (a copy of one with a DBFILE line) is
 *    written as a CONFIG line of that file. The CONFIG line of a potential
 *    without the format line names the file that tadah upgrade writes
 *    from it, core::upgraded_path() (WrittenConfiguration::upgraded);
 *  - the MODEL line without a third value;
 *  - a line of a retired key (EWEIGHT, FWEIGHT and the other keys that
 *    core::retired_key_text() describes) as it was, under its note: comment
 *    lines of that text. tadah train refuses the written text at that line,
 *    with the refusal of today;
 *  - the line of LSCALE or ESHIFT that an option gives, in place of the
 *    first line of the key in the configuration's own files, or after the
 *    other lines when they have none (beside a potential that has the line,
 *    today's parser refuses the text naming both lines);
 *  - then the FITMODE block, its lines indented by four blanks a level.
 *
 * The block holds every line that sets a key of FITMODE, in the place that
 * its registry entry gives it, in the order of the files: directly in
 * FITMODE the run settings (VERBOSE, NUMERIC, OUTFILE, the audit, the
 * ESHIFT toggles; a line ESHIFT_ATOM true or ESHIFT_DBATOM true that
 * today's fit does not act on gives none: either toggle beside an ESHIFT
 * of a line, an option or an included potential, and ESHIFT_DBATOM beside
 * ESHIFT_ATOM true); one DATA block, which needs no ID line, with the
 * datasets, their priorities, the filters and ZERO_COM_FORCE; in STAGE1 the
 * objective settings in its OBJECTIVE block, and these conversions of
 * today's keys:
 *  - OALGO: the LIB and ALGO lines of its closed-form algorithm in the
 *    SOLVER block, and RANK_TOL for its second value. OALGO 3 with
 *    LAMBDA -1 is the line FIT LAMBDA in STAGE1, which implies the
 *    algorithm; OALGO at its default beside FORM KERNEL, which reads no
 *    OALGO, gives no line;
 *  - FIXINDEX and FIXWEIGHT: the line FIX WEIGHTS with their indices and
 *    values; indices that today's fit refuses (core::parse_fixindex(): a
 *    coefficient named twice, a descending range) are refused with
 *    today's message. One of them alone, which today's fit refuses, is the
 *    line of its key in STAGE1, which tadah train refuses at that line;
 *  - the third value of MODEL, the implementation of M_KRR: FORM KERNEL in
 *    the OBJECTIVE block for 2, no line for 1. Another model reads no
 *    third value, and its MODEL line gets no FORM line;
 *  - a key that the objective of the form does not read, which tadah train
 *    refuses there (ALPHA and BETA beside FORM KERNEL, which today's kernel
 *    fit accepts, reads not and writes into the potential): no line, at
 *    every value, of the configuration's own files and of an included
 *    potential alike, but a note in its place in the OBJECTIVE block,
 *    comment lines of the words of that refusal (wrong_form_text()). The
 *    fit is the same, and its potential holds neither line.
 * A line moves with its comment and with the comment lines right above
 * it (but for the first line of a file: those describe the file), and
 * with the comment lines below it that continue its comment at its
 * column; a line that converts to no line leaves its comment in its place
 * in the block. The comment of a line of the block stands at the column it
 * has in its file when the indented text ends two blanks before it, else
 * two blanks after the text, and the comment lines that continue it stand
 * at the column of that comment. A key that a line of the block gives
 * once, and that today's lines give on several lines, is one line with the
 * values of all, at the place of the first; a line of the configuration
 * keeps its values as written, a default among them. A line of an included
 * potential that today's fit reads (a retrain reads the potential's error
 * scales, LAMBDA, OALGO and the like) is written into the block, since a
 * stage reads no setting of an included potential: each of its numbers in
 * the shortest form that reads back as the same number (1e-07 for
 * 9.99999999999999955e-08), and no line for a setting at the default of its
 * key, the value of a key that no line gives (FSIGMA 0.1 0, OALGO 1). ALPHA
 * and BETA have that default in a stage of FIT LAMBDA alone: beside a fixed
 * LAMBDA their lines stay. An option is the line of its key, in place of
 * the lines it replaces, or after the lines of its block.
 *
 * A nested fit (WriterInput::target) reads its training configuration as
 * tadah hpo reads it, with the options of tadah hpo, and is written by the
 * same rules, with STRATEGY NFP directly in FITMODE: the DATA block of the
 * training datasets with an ID, that of the validation datasets after it,
 * the line TRAINING in STAGE1, which names the block of the training
 * datasets, or is TRAINING NONE for a nest without training datasets,
 * whose stage 1 fits nothing (FIXINDEX and FIXWEIGHT hold every linear
 * parameter): its settings that act on training data, which act on none
 * today (the filters and priorities of the training data, ESHIFT_ATOM and
 * ESHIFT_DBATOM true, an AUDIT other than off), give no line; and STAGE2
 * with its VALIDATION line, as the
 * reader of the module of nested fitting writes them (NestedLines), and
 * its run settings after those of the training configuration. An OUTFILE
 * of the training configuration gives no line: the potential of tadah hpo
 * is best_pot.tadah, which OUTFILE does not change. Nor do its
 * HPOTARGET and VALIDATION lines, which name the files of the nested fit
 * as the options do, and CHECK, the check of tadah hpo --check.
 *
 * @throws std::runtime_error with today's refusal of the input; also for an
 *         implementation of M_KRR that today's fit refuses (a third value of
 *         MODEL other than 1 and 2, require_krr_implementation()), which no
 *         line of the block keeps, in a file of the configuration or in a
 *         potential that it includes. For a nested fit in a build without
 *         the module, the message of tadah hpo in that build
 *         (engines::EngineFactory::notBuiltMessage()).
 * @throws std::invalid_argument for a configuration that holds a FITMODE
 *         block already, which is no input of today's form, and for a
 *         nested fit in a build without the module where tadah hpo has no
 *         message.
 */
WrittenConfiguration write_configuration(const WriterInput &input);

/**
 * @brief The words of the FIT line of STAGE2 that the OPTIM or FIT line of
 *        a target file of the words @p words gives, by their place in the
 *        line: the word FIT (0) and, for a setting of stage 1 that it fits,
 *        the path of the setting (1), with the index list of RANK_TOL (2).
 *        FIXWEIGHT is WEIGHTS, OALGO (2) is STAGE1.SOLVER.RANK_TOL (1), a
 *        key of the OBJECTIVE block (LAMBDA, and ALPHA and BETA, which no
 *        stage fits) is STAGE1.OBJECTIVE.<key>, and a key of a DATA block
 *        that a stage fits (WDBFILE) is <@p training>.<key>, @p training
 *        the ID of the DATA block of the training data. The other words
 *        are as written.
 */
std::map<std::size_t, std::string>
fit_line_words(const std::vector<std::string> &words,
               const std::string &training);

/**
 * @brief The configuration of `tadah analysis check_bounds` of the training
 *        configuration WriterInput::configuration and the target file
 *        WriterInput::target, which the command read with --hpotarget or
 *        an HPOTARGET line: what the command read of them, written in the
 *        current form, with its FITMODE block. Every build writes it.
 *
 * The configuration is read as tadah analysis check_bounds reads it (its
 * parse, with its refusals; the options WriterInput::options set no key
 * of it) and written as the nested fit of write_configuration(), but for
 * its STAGE2: the command read the OPTIM and FIT lines of the target file
 * alone, and STAGE2 holds them alone, each a FIT line (fit_line_words()),
 * in the order of the file, with its comment and the comment lines above
 * it. A target file without such a line gives the plain fit of the
 * configuration, which holds no FIT line with bounds.
 *
 * @throws std::runtime_error with the refusal of the parse.
 * @throws std::invalid_argument for a configuration that holds a FITMODE
 *         block already.
 */
WrittenConfiguration write_bounds_configuration(const WriterInput &input);

/**
 * @brief The sentence of a refusal that prints the configuration @p written
 *        on the potentials of an earlier release that it names by their
 *        upgraded files (WrittenConfiguration::upgraded), with the command
 *        that writes each: "The printed configuration includes
 *        old.upgraded.tadah in place of old.tadah, a potential without the
 *        POTENTIAL_FORMAT line, which tadah upgrade -p old.tadah -o
 *        old.upgraded.tadah writes first" (for several: "... includes
 *        a.upgraded.tadah and b.upgraded.tadah in place of a.tadah and
 *        b.tadah, potentials without the POTENTIAL_FORMAT line, which tadah
 *        upgrade -p a.tadah -o a.upgraded.tadah and tadah upgrade -p b.tadah
 *        -o b.upgraded.tadah write first"), without a full stop; empty when
 *        it names none.
 */
std::string upgrade_sentence(const WrittenConfiguration &written);

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_WRITER_H
