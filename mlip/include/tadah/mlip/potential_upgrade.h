// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_POTENTIAL_UPGRADE_H
#define TADAH_MLIP_POTENTIAL_UPGRADE_H

#include <string>
#include <vector>

namespace tadah {
namespace mlip {

/**
 * @brief A potential of an earlier release in the current format: the text
 *        of the potential file, the text of the file of its --hotvar values
 *        and the lines of the report of tadah upgrade.
 */
struct PotentialUpgrade {
  /// The potential file: the format line (kPotentialFormatLine), the
  /// training record, the key lines.
  std::string text;
  /// The text of stage2_hotvar.tadah beside the potential, for a potential
  /// of a nested fit with # HOT lines: "RUN <identity>", then
  /// "<script> <name> <value>" for each line; empty for none.
  std::string hotvar;
  /// The report, each line without its line break: the lines of the old
  /// file that the potential does not hold, each with why; the lines that
  /// the potential holds as a load of the old file reads them; the lines
  /// that it adds; what the old file does not tell.
  std::vector<std::string> report;
};

/**
 * @brief tadah upgrade -p @p old_path -o @p new_path: the potential file
 *        @p old_path, which has WEIGHTS and no line POTENTIAL_FORMAT, in
 *        the current format.
 *
 * The file is read as every reader of a potential reads it
 * (core::CoreUserConfigParser, its notices kept out of the output), and
 * the model of its key lines is built as the readers build it, so a file
 * that every reader refuses is refused with the reader's text: an unknown
 * key ("Invalid key FOO on line 3 of old.tadah (closest key: ...)"), the
 * cutoff Cut_SinInv, WEIGHTS that do not fit the descriptor (BIAS true
 * with two or more species, fitted before each species had its intercept),
 * a linear model with NORM true and BIAS false.
 *
 * The key lines are the keys of the architecture (keep_architecture_keys),
 * value for value, at 18 significant digits, as tadah predict reads them:
 * ESHIFT as pairs of an element and its value (name_potential_eshift), the
 * cutoff of a knot descriptor from its knots
 * (models::potedit::normalize_potential_knot_rcut; pair_style tadah reads
 * the stated one), EMBF0 ZERO for a DM_REAM potential without the line;
 * and RHOFORM SIGNED, the density form of its fit, for a DM_REAM potential
 * without RHOFORM, which every reader refuses. The report names each line
 * so changed or added; the reference of the embedding function of a fit
 * that wrote no EMBF0 is not known (below).
 *
 * The training record holds, first, the lines HPO_BEST_FORMAT,
 * HPO_BEST_LOSS, HPO_SOURCE_RANK, HPO_SOURCE_SLOT, HPO_SOURCE_EVAL and
 * HPO_SOURCE_RUN of the old file (a potential of a nested fit; a file with
 * # HOT lines and no HPO_SOURCE_RUN gets one with an identity drawn here,
 * the RUN of PotentialUpgrade::hotvar); then the command line; then, when
 * the old record holds a FITMODE block, the old record as it is; else
 * what the file tells of its fit as a FITMODE block, which the writer of a
 * configuration of today's form (fit::write_configuration()) writes from
 * the key lines of the file and those of its old record, WEIGHTS and the
 * lines that are not written left out, under a line that says that the
 * block is reconstructed, followed by the balance table of the old record.
 * What the file does not tell stands above the block and in the report:
 * stage 2 of a nested fit (the file keeps its banner and loss terms
 * alone), whether ESHIFT was given or derived when the file has
 * ESHIFT_ATOM true or ESHIFT_DBATOM true beside it, the reference of the
 * embedding function of a DM_REAM fit without EMBF0 (with the line EMBF0
 * FREE for a fit in the raw basis), and the fit itself when a line holds a
 * retired key that no key converts (EWEIGHT_TEMP).
 *
 * A deprecated key, a deprecated value and a deprecated name whose entry
 * sets rename (core::Deprecation::rename) are read in the file as their
 * replacement, the rules of upgrade_configuration() (a key whose
 * replacement the file has keeps its name), and the report lists
 * each, by its line ("Items of old.tadah that new.tadah converts:").
 *
 * Not written, each named in the report with why: a line of a retired key,
 * with its conversion; of a deprecated key, with its reason; HPOTARGET,
 * VALIDATION and CHECK, the files and the check of the nested fit that
 * wrote the file; a line of a key that only other commands read. Comment
 * lines outside the record are not written.
 *
 * The level of the Logger after the call is the caller's: a VERBOSE line
 * of the file, in its record too, does not set it.
 *
 * @throws std::runtime_error, and nothing is written, for a file that
 *         cannot be read; a file with the line POTENTIAL_FORMAT
 *         ("old.tadah has the line POTENTIAL_FORMAT 1 already; nothing was
 *         written"); a file without WEIGHTS ("fit.train has no WEIGHTS
 *         line: it is a configuration, not a potential"); an ESHIFT of
 *         values alone in a file without ATOM ("ESHIFT on line 9 of
 *         old.tadah has 2 values and the file has no ATOM line, so the
 *         elements they belong to are not known; an ATOM line in a copy of
 *         the file names them"); and a file that every reader refuses, with
 *         the reader's text.
 */
PotentialUpgrade upgrade_potential(const std::string &old_path,
                                   const std::string &new_path);

/**
 * @brief A training configuration in the current form: the text of the
 *        file and the lines of the report of tadah upgrade --config.
 */
struct ConfigurationUpgrade {
  /// The configuration file: the bytes of the old file, but the lines of
  /// the items converted.
  std::string text;
  /// The report, each line without its line break: "Items of old.train
  /// that new.train converts:", then one line per item, by its line of the
  /// old file; empty for none.
  std::vector<std::string> report;
  /// The deprecated and retired items that the configuration keeps, as the
  /// text of a warning without "WARNING: ": "new.train keeps 2 deprecated
  /// or retired items:", then one line per item, by its line and file;
  /// empty when the configuration is current.
  std::string kept;
};

/**
 * @brief tadah upgrade --config @p old_path -o @p new_path: the training
 *        configuration @p old_path with each deprecated and retired item
 *        replaced by the rule of its entry.
 *
 * The file is read as tadah train reads it (CoreUserConfigParser, with the
 * blocks of FITMODE, a potential that it includes read as every reader of
 * a potential reads it), so a file that it refuses is refused with its
 * text. Then each key line of the file outside a block (FITMODE,
 * DESCRIPTOR), in line order:
 * - a line of a retired key that deleting the line converts
 *   (RetiredKey::by_deletion) or of a deprecated key without effect
 *   (Deprecation::ignored) is deleted, and the report says "key MBLOCK
 *   (line 18): line deleted; its value is ignored" ("...; no replacement"
 *   for a retired key);
 * - a deprecated key, a deprecated value of the key and a deprecated name
 *   among its values whose entry sets rename (Deprecation::rename) are
 *   replaced by their replacement, each where it stands in the line, so
 *   that the blanks, the comments and the continuation of the line keep
 *   their bytes, and the report gives core::deprecated_use_text() of each.
 *   They keep their names, and ConfigurationUpgrade::kept lists them with
 *   the reason, in a line continued with a word split at a backslash ("...;
 *   kept, as a word of its line is split at a backslash"); so does a key
 *   whose replacement the configuration sets, in the file or in a file
 *   that it includes ("...; kept, as the configuration sets BIAS").
 * Every other line, comment and blank line is kept byte for byte, in its
 * order; the files that CONFIG lines include are not changed.
 *
 * The text is then read again, as tadah train reads it: what it still
 * holds of retired keys (each with its conversion: "key EWEIGHT (line 9
 * of new.train): retired. For cells of N atoms, ...") and of other
 * deprecated items (core::deprecated_use_text()), in the file and in the
 * files it includes, is listed in ConfigurationUpgrade::kept too.
 *
 * The level of the Logger after the call is the caller's.
 *
 * @throws std::runtime_error, and nothing is written, for a file that
 *         cannot be read and a file that tadah train refuses as it reads it,
 *         with its text.
 */
ConfigurationUpgrade upgrade_configuration(const std::string &old_path,
                                           const std::string &new_path);

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_POTENTIAL_UPGRADE_H
