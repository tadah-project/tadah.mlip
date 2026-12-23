// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_RUN_OUTPUT_H
#define TADAH_MLIP_FIT_RUN_OUTPUT_H

#include <tadah/core/context.h>
#include <tadah/mlip/key_provenance.h>

#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

/** @brief A file that a run of `tadah train` reads: its path, as given, and
 *         what names it, as a refusal words it ("the option -c",
 *         "CONFIG on line 1 of refit.train", "DBFILE on line 5 of
 *         config.train"). */
struct FileRead {
  std::string path;
  std::string named_by;
};

/**
 * @brief The files that the configuration of a run reads: the file of -c
 *        and each file of its CONFIG lines (@p provenance; null: none), the
 *        files of its SETFL lines and, with @p datasets (a configuration
 *        without a FITMODE block), those of its DBFILE lines, each named by
 *        its line (@p configuration, the context of the task, holds their
 *        values).
 */
std::vector<FileRead> configuration_reads(const core::Context &configuration,
                                          const KeyProvenance *provenance,
                                          bool datasets);

/**
 * @brief The line that sets the output of a run, as a refusal of the output
 *        names it: with a FITMODE block (@p fitmode) "the line OUTFILE in
 *        FITMODE", which is read wherever the block stands; without one
 *        "the line OUTFILE of the configuration", or none when the file of
 *        -c (@p provenance) is a potential, whose OUTFILE line is not read.
 */
std::string outfile_line(const KeyProvenance *provenance, bool fitmode);

/**
 * @brief Refuses a run whose output @p output is a file of @p reads: the
 *        same file, whatever path names it ("pot.tadah", "./pot.tadah", its
 *        absolute path or a link to it; std::filesystem::equivalent). An
 *        output that names no existing file is none of them.
 *
 * The refusal names each line that reads it, and the way out, -o and
 * @p line (outfile_line(); empty: -o alone): "tadah train: the output file
 * pot_single.tadah is also read by this run (CONFIG on line 1 of
 * refit.train). A run does not write over a file it reads: -o names
 * another file, or the line OUTFILE in FITMODE."
 *
 * @throws std::runtime_error with the refusal.
 */
void require_output_not_read(const std::string &output,
                             const std::vector<FileRead> &reads,
                             const std::string &line);

/**
 * @brief Refuses a run whose output @p output cannot be created where the
 *        system would create it: a name at which nothing stands (no file, no
 *        directory, no symbolic link) in a directory that does not exist,
 *        that is not a directory, or that the run cannot write into
 *        (access(W_OK | X_OK)). A name at which something stands is not
 *        checked: the run writes over it or replaces it.
 *
 * The refusal names the output and its directory as @p output gives them,
 * or the working directory for an output without one: "tadah train: the
 * output file nodir/pot.tadah cannot be created: the directory 'nodir' does
 * not exist".
 *
 * @throws std::runtime_error with the refusal.
 */
void require_output_creatable(const std::string &output);

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_RUN_OUTPUT_H
