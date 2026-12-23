// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_CORE_POTENTIAL_FORMAT_H
#define TADAH_CORE_POTENTIAL_FORMAT_H

#include <tadah/core/config_lines.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace core {

/** @file potential_format.h
 *  The format of a potential file. Its first line is the format line,
 *  kPotentialFormatLine; then come the comment lines of its training record
 *  and the key lines of its architecture (potential_keys()). A file whose
 *  own key lines give WEIGHTS and no POTENTIAL_FORMAT line is a potential
 *  of an earlier release: a reader of a potential refuses it
 *  (PotentialWithoutFormatLine, CoreUserConfigParser::set_potential_reading())
 *  and `tadah upgrade` writes it in this format. */

/** The format line, the first line of every potential file that tadah and
 *  Context::write_potential() write. */
extern const char *const kPotentialFormatLine;

/** The keys of the key lines of a potential with the format line: the keys
 *  of its architecture, in the order of the registry of the FITMODE block
 *  (its architecture keys are these, which a test of the module that
 *  holds the registry checks). A potential holds its DESCRIPTOR blocks
 *  beside them. */
const std::vector<std::string> &potential_keys();

/** The file that the texts of a refused potential of an earlier release
 *  name as the output of tadah upgrade: @p path with ".upgraded" before
 *  the extension of its file name ("pots/old.tadah" gives
 *  "pots/old.upgraded.tadah", "Ta.pot" gives "Ta.upgraded.pot", "pot"
 *  and ".pot" give "pot.upgraded" and ".pot.upgraded"). */
std::string upgraded_path(const std::string &path);

/** The command that writes the potential file @p file in the current
 *  format: "tadah upgrade -p old.tadah -o old.upgraded.tadah" (the output
 *  upgraded_path()). */
std::string upgrade_command(const std::string &file);

/** Whether the key line @p words (its key first, in any letter case) is a
 *  line of a potential with the format line: a key of potential_keys(),
 *  CONFIG, or a MODEL line of its two values. */
bool potential_key_line(const std::vector<std::string> &words);

/** The refusal of the key line @p words at @p at ("line 12 of pot.tadah")
 *  in a potential with the format line, which is no line of a potential
 *  (potential_key_line()): "Key LAMBDA on line 12 of pot.tadah is not
 *  accepted here: LAMBDA is a setting of a fit, and a potential with the
 *  line POTENTIAL_FORMAT 1 holds the keys of its model alone. A potential
 *  of an earlier release, a file without the POTENTIAL_FORMAT line, is
 *  written in this format by tadah upgrade". A retired key, a deprecated
 *  key, a run setting (run_setting_keys()) and a key that only some
 *  commands read are named as such, a MODEL line of three values "the
 *  third value of MODEL is a setting of a fit", and the line of a FITMODE
 *  block "FITMODE opens the block of a fit". */
std::string potential_line_refusal(const std::vector<std::string> &words,
                                   const std::string &at);

/** The check of a reader that reads the lines of a potential file itself
 *  (a seed of METHOD WARM): @p lines, the logical lines of the file
 *  @p file, are refused as the parse of a reader of a potential refuses
 *  them (CoreUserConfigParser::set_potential_reading()) -- a file whose key
 *  lines give WEIGHTS and no POTENTIAL_FORMAT line with
 *  PotentialWithoutFormatLine, and in a file with that line the first key
 *  line that is no line of a potential, at its line -- with no check of the
 *  values. The lines of a DESCRIPTOR block are no key lines. Nothing for a
 *  file whose key lines give no WEIGHTS. */
void require_current_potential(const std::vector<LogicalLine> &lines,
                               const std::string &file);

/**
 * @brief The refusal of a potential file without the format line by a
 *        reader of a potential (a program of tadah).
 *
 * what() is the text of the programs of tadah: "old.tadah has WEIGHTS and
 * no POTENTIAL_FORMAT line. tadah upgrade -p old.tadah -o
 * old.upgraded.tadah writes it with the line." For a file that a CONFIG
 * line includes, that line follows its name, "old.tadah (CONFIG on line 1
 * of fit.train) has ...", and the text ends ", and the CONFIG line then
 * names the new file." pair_style tadah, whose user may have no tadah,
 * writes its own text from file() and included_at().
 */
class PotentialWithoutFormatLine : public std::runtime_error {
public:
  /** @p file as its reader names it (the path given); @p included_at the
   *  CONFIG lines that include it ("CONFIG on line 1 of fit.train"), empty
   *  for the file of the parse. */
  PotentialWithoutFormatLine(std::string file, std::string included_at);

  const std::string &file() const { return file_; }
  const std::string &included_at() const { return included_at_; }

private:
  std::string file_;
  std::string included_at_;
};

} // namespace core
} // namespace tadah

#endif // TADAH_CORE_POTENTIAL_FORMAT_H
