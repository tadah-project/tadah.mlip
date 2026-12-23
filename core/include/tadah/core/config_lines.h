// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_CORE_CONFIG_LINES_H
#define TADAH_CORE_CONFIG_LINES_H

#include <cstddef>
#include <string>
#include <vector>

namespace tadah {
namespace core {

/**
 * @brief A line that includes a file in a configuration (a `CONFIG` line):
 *        its key and where it is.
 */
struct IncludeLine {
  /// The key of the line, as a message names it: `CONFIG`.
  std::string key;
  /// The file the line is in, as the parse names it; empty for lines of no
  /// file.
  std::string file;
  /// The first physical line of the line in its file, from 1.
  std::size_t first = 0;
  /// The last physical line of the line in its file, from 1.
  std::size_t last = 0;

  /// The key and the lines, as LineOrigin::lines_text() names them:
  /// `CONFIG on line 2 of run.train`.
  std::string text() const;
};

/**
 * @brief The lines @p chain (outermost first, as LineOrigin::included_by
 *        holds them), innermost first, each by IncludeLine::text():
 *        `CONFIG on line 3 of mid.train, which CONFIG on line 2 of
 *        run.train includes`; empty for an empty chain.
 */
std::string included_by_text(const std::vector<IncludeLine> &chain);

/**
 * @brief A file that a `CONFIG` line of a configuration includes: the path
 *        the line gives, as the parse opens it (relative to the working
 *        directory), and the lines that include it, outermost first, the
 *        line that names it last (included_by_text() words them).
 */
struct IncludedFile {
  std::string path;
  std::vector<IncludeLine> included_by;
};

/**
 * @brief Where a logical line is: its file, the physical lines it spans and
 *        the lines that include the file.
 */
struct LineOrigin {
  /// The file, as the parse names it (the path given to the parse, or the
  /// path of the line that includes it); empty for lines of no file.
  std::string file;
  /// The first physical line, from 1.
  std::size_t first = 0;
  /// The last physical line, from 1: @c first, but for a line that
  /// continues on the next ones.
  std::size_t last = 0;
  /// The lines that include the file, outermost first: the line of the
  /// file of the parse, then the line of each included file down to this
  /// one; empty for a line of the file of the parse.
  std::vector<IncludeLine> included_by;

  /// The lines in the file: `line 2 of inc.train`, `lines 2 to 3 of
  /// inc.train` for a line whose @c last is past its @c first, `line 2` for
  /// lines of no file.
  std::string lines_text() const;
  /// Where the line is, as an error of the line names it: lines_text() and,
  /// for a line of an included file, included_by_text() in parentheses:
  /// `line 2 of inc.train (CONFIG on line 2 of run.train)`, `line 1 of
  /// deep.train (CONFIG on line 3 of mid.train, which CONFIG on line 2 of
  /// run.train includes)`.
  std::string text() const;
};

/**
 * @brief A logical line of a file: a line that holds more than blanks and a
 *        comment, with the lines it continues on.
 */
struct LogicalLine {
  /// The text: each physical line cut at its first `#` (a comment runs to
  /// the end of the line, wherever it starts) with the blanks at its end
  /// removed, the lines it continues on joined to it without a separator
  /// (each without its last character, the backslash), and the blanks at
  /// the end of the whole removed. The blanks at its start are kept.
  std::string text;
  /// The words of @c text: its parts between blanks, in order; never empty.
  std::vector<std::string> words;
  /// Where the line is.
  LineOrigin origin;
  /// With continuation, the line ends with a backslash on the last physical
  /// line of the file, which has no next line to continue on: @c text keeps
  /// that backslash, and the reader of the file refuses the line.
  bool unfinished = false;
};

/** @brief Whether a line that ends with a backslash continues on the next. */
enum class Continuation {
  Off,  ///< a backslash is a character of the line like any other
  On    ///< the backslash is removed, and the next physical line joined
};

/**
 * @brief The logical lines of a file, in order: @p physical holds its
 *        physical lines, the first of them line 1 of @p file (empty: lines
 *        of no file), which the lines @p included_by include (outermost
 *        first; empty for the file of the parse).
 *
 * A physical line that holds blanks and a comment alone is skipped. With
 * @p continuation On, a line whose text ends with a backslash continues on
 * the next physical line, whatever it holds: a blank or comment line after
 * the backslash is joined, and ends the line. A line whose joined text holds
 * no word is skipped. Each line carries its origin: @p file, its first and
 * last physical lines and @p included_by.
 */
std::vector<LogicalLine> logical_lines(
    const std::vector<std::string> &physical, const std::string &file,
    const std::vector<IncludeLine> &included_by, Continuation continuation);

}  // namespace core
}  // namespace tadah

#endif  // TADAH_CORE_CONFIG_LINES_H
