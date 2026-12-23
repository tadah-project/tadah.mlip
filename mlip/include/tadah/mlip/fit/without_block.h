// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_WITHOUT_BLOCK_H
#define TADAH_MLIP_FIT_WITHOUT_BLOCK_H

#include <tadah/core/context.h>

#include <string>

namespace tadah {
namespace mlip {
class KeyProvenance;
namespace fit {

/**
 * @brief The refusal of a configuration of tadah train without a FITMODE
 *        block: the message, for standard error, and the configuration to
 *        run in its place, for standard output.
 */
struct WithoutBlock {
  /// The message: what the file holds, and what to run.
  std::string message;
  /// The text of the configuration with its FITMODE block that gives the
  /// fit of the file (write_configuration()); empty when the file describes
  /// a potential and no fit.
  std::string text;
};

/**
 * @brief The refusal of the configuration of tadah train that
 *        @p provenance names (KeyProvenance::file_path()), which holds no
 *        FITMODE block, read into @p context with the options of the
 *        command line that @p provenance records; for @p task
 *        "ANALYSIS.check_bounds", that of tadah analysis check_bounds.
 *
 * A configuration that names datasets (a DBFILE line, of its own files or
 * of a potential that it includes) is written by the writer
 * (write_configuration()) with the options of the command line that set a
 * key, each as the line of its key: the message names the lines of its own
 * files that the written FITMODE block holds (a line of a potential that
 * it includes, which the block holds in its place, is no line of the
 * configuration; a configuration that is itself a potential holds its own
 * lines). One that names none, and no key of the block but in the lines of
 * a potential, describes a potential and no fit: the message names the
 * lines that a fit adds, and there is no text. One that names none and
 * holds keys of the block is written so too, and the message names its
 * lines, says that it names no datasets, and names the lines that give
 * the block its data. A line of a retired key of the configuration's own
 * files (EWEIGHT, UNCERTAINTY), which the text holds as it stands under
 * its reason and conversion, is named in a sentence that says that a run
 * refuses it until it is converted. A potential without the format line
 * that the configuration is or includes is named by the file that tadah
 * upgrade writes from it (WrittenConfiguration::upgraded): the message of
 * a written configuration has the sentence upgrade_sentence(); that of a
 * configuration that describes a potential and no fit names the potential
 * and the command first ("tadah train: old.tadah has WEIGHTS and no
 * POTENTIAL_FORMAT line, and tadah upgrade -p old.tadah -o
 * old.upgraded.tadah writes the potential with its format line. old.tadah
 * has no FITMODE block: ..."). A retired option of tadah train among
 * the options
 * (retired_task_option(): --force, --efilter and the others that set a
 * key) is written too, and the message ends with a sentence that names
 * the retired options and their lines.
 *
 * The refusal of tadah analysis check_bounds begins "tadah analysis
 * check_bounds: ", writes no option of its command line (its -v stays
 * there), says that the command checks the FIT lines with bounds of the
 * stages, which the printed configuration lacks, and names the command
 * that checks the configuration saved with them: "tadah analysis
 * check_bounds -c fit.train".
 *
 * @throws std::runtime_error with the refusal of today's parse of the
 *         configuration, which the writer gives (write_configuration()).
 */
WithoutBlock without_block_refusal(const core::Context &context,
                                   const KeyProvenance &provenance,
                                   const std::string &task);

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_WITHOUT_BLOCK_H
