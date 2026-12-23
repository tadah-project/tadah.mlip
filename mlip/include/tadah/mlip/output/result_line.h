// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_RESULT_LINE_H
#define TADAH_MLIP_RESULT_LINE_H

#include <cstddef>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {

/**
 * @p n and @p noun, plural unless @p n is 1: "1 structure", "3 structures",
 * "0 duplicates".
 */
std::string counted(std::size_t n, const std::string &noun);

/**
 * The structures written to each file, in order: "1 structure written to
 * a.tadah", "2 structures written to a.tadah and 3 to b.tadah", "2
 * structures written to a.tadah, 1 to b.tadah and 1 to c.tadah".
 * @p counts and @p files have one entry per file written.
 */
std::string structures_written(const std::vector<std::size_t> &counts,
                               const std::vector<std::string> &files);

/**
 * Prints "@p command: @p text" as one line on standard output when the
 * level of the Logger is WARNING (VERBOSE 1) or above, and nothing at
 * VERBOSE 0: the line in which a command that writes a dataset says, after
 * its output is written, how many structures it read and wrote.
 */
void print_result_line(const std::string &command, const std::string &text);

}  // namespace mlip
}  // namespace tadah

#endif
