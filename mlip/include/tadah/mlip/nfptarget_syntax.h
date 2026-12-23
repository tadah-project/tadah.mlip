// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_NFPTARGET_SYNTAX_H
#define TADAH_MLIP_NFPTARGET_SYNTAX_H

// The syntax of a target file (the --hpotarget file of tadah hpo) as tadah
// hpo reads it: its lines with their origin, as the lexer of the
// configuration gives them (core::logical_lines: comments cut, continued
// lines joined), and the grammar of an OPTIM line,
//     OPTIM <KEY> (indices) <low> <high> [LIN | LOG | ASINH <c>]
//     OPTIM <KEY> (indices) AUTO [RATIO <f> | FRAC <p>] [FLOOR <a>]
//                                [GROUP_FLOOR <r>] [LIN | LOG | ASINH <c>]
// without the training configuration. Every refusal is tadah hpo's text.
// The reader of the OPTIM lines against a training configuration, which
// tadah hpo and tadah analysis check_bounds use, is nfptarget_optim.h.
//
// The words below are those of the target-file registry of HPO (its
// lexing table and the options of the OPTIM lines); HPO's tests hold them
// to it.

#include <tadah/core/config_lines.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace tadah {
namespace mlip {

/** The comment character of a target file, as the lexer of the
 *  configuration (core::logical_lines) reads it: a line is cut there. */
inline constexpr char kTargetComment = '#';
/** A line that ends with it continues on the next line, as the lexer reads
 *  a target file (core::Continuation::On). */
inline constexpr char kTargetContinuation = '\\';
/** The refusal of a file whose last line ends with kTargetContinuation. */
extern const char* const kTargetUnfinishedLineMsg;

/** \brief The lines of a target file with their origin, as both readers of
 *  a target file take them: the parser of tadah hpo (NFPTargets) and the
 *  reader of its OPTIM lines (read_optim_lines(), which tadah analysis
 *  check_bounds uses).
 *
 *  @c lines are logical lines of the file @c file as the lexer of the
 *  configuration gives them with continuation (core::logical_lines(): a
 *  line is cut at kTargetComment and the blanks at its end removed, a line
 *  left empty is skipped, a line that ends with kTargetContinuation takes
 *  the next physical line, a blank or comment line included, which ends
 *  it, and an unfinished last line is marked), each with its origin in that
 *  file, which the lines @c included_by include. The lines may start at
 *  any line of the file: a refusal names a line by its number in the file
 *  (where()), and a message that names another line names it by its number
 *  in the same file. */
struct TargetLines {
  /** The file, as the origin of each line names it (LineOrigin::file);
   *  empty for lines of no file. */
  std::string file;
  /** The CONFIG lines that include the file, outermost first, as the
   *  origin of each line holds them (LineOrigin::included_by); empty for a
   *  file of its own. */
  std::vector<core::IncludeLine> included_by;
  /** The logical lines, in the order of the file. */
  std::vector<core::LogicalLine> lines;
  /** The lines of a FITMODE block: the words of each FIT line lowered to
   *  the keys of its stage, and its text as written. */
  bool fitmode = false;

  /** \brief Where line @p n of the file is, as a refusal at the line names
   *  it: core::LineOrigin::text() of that line alone, with the file and the
   *  CONFIG lines that include it. */
  std::string where(std::size_t n) const;
};

/** \brief The lines of the target file read from @p in: its first line is
 *  line 1 of @p file (empty: lines of no file), a file of its own. */
TargetLines read_target_lines(std::istream& in, const std::string& file);

/** \brief A refusal of a line of a target file: what() is the reason (tadah
 *  hpo's text), @c line the last physical line of the logical line (its
 *  number in its file, LineOrigin::last) and @c text its text. */
class TargetLineError : public std::runtime_error {
 public:
  TargetLineError(std::size_t line, std::string text, const std::string& what);
  std::size_t line;
  std::string text;
};

/** \brief " (too small: ...)" when @p tok is in the number grammar and its
 *  magnitude is below the smallest normal double (a finite decimal that
 *  core::parse_decimal_normal refuses, as tadah hpo refuses it); "" else. */
std::string number_underflow_note(const std::string& tok);

/** \brief The text between the parentheses that follow the key of an OPTIM
 *  line or of an indexed metric line of tadah hpo (blanks before the
 *  opening parenthesis skipped); refuses a missing opening or closing
 *  parenthesis, a second opening one, empty parentheses and a character
 *  other than a blank right after the closing one. @p what names the line
 *  in a refusal ("OPTIM <KEY>" or the metric key). */
std::string read_index_selector(std::istringstream& iss,
                                const std::string& what);

/** \brief How a refusal names the line it reads: an OPTIM line by its key
 *  ("OPTIM CGRID2B"), a FIT line of a FITMODE block by its key or the path
 *  of a setting as the configuration writes it ("FIT
 *  STAGE1.OBJECTIVE.FSIGMA"). */
struct OptimLineName {
  bool fit = false;   ///< a FIT line
  /** A FIT line of a FITMODE block (its words lowered to the keys of its
   *  stage): a refusal names the lines of the block, its FIX lines, its
   *  FIT LAMBDA, the RANK_TOL of stage 1. */
  bool block = false;
  std::string key;    ///< the key or the path, as the line names it
  /** "OPTIM" or "FIT". */
  std::string word() const { return fit ? "FIT" : "OPTIM"; }
  /** The word and the key: "OPTIM CGRID2B", "FIT STAGE1.OBJECTIVE.FSIGMA". */
  std::string text() const { return word() + " " + key; }
  /** What a refusal of the key says of it: " is not a valid search
   *  target: " of an OPTIM line, " cannot be fitted: " of a FIT line. */
  std::string refused() const {
    return fit ? " cannot be fitted: " : " is not a valid search target: ";
  }
};

/** \brief The index list of an OPTIM line and the tokens after it. */
struct OptimSelector {
  /** core::parse_indices_strict of the list: 1-based, in the order
   *  written. */
  std::vector<std::size_t> indices;
  std::string index_text;            ///< the text between the parentheses
  std::vector<std::string> tokens;   ///< the tokens after the list
};

/** \brief Reads the index list of an OPTIM line and the tokens after it
 *  from @p rest (the line after its key): a token holding a parenthesis,
 *  fewer than one token after the list, an index list core::
 *  parse_indices_strict refuses and the index 0 are refused, as tadah hpo
 *  refuses them. @p key is the key, upper-cased; @p name, when it names a
 *  key, names the line in a refusal (a FIT line: "FIT <path>"), else
 *  "OPTIM <key>". */
OptimSelector read_optim_selector(std::istringstream& rest,
                                  const std::string& key,
                                  const OptimLineName& name = {});

/** \brief The number added to every index of a FIT line of a FITMODE block
 *  when it is lowered to the words the parser reads (STAGE1.SOLVER.RANK_TOL
 *  (1) is OALGO (2)): the least index of @p lowered less the least index of
 *  @p written. The lowering adds one number to every index of the list and
 *  writes it in ascending order, so the index as the line writes it is the
 *  lowered index less this shift, whatever the order of the written list; 0
 *  when either list is empty. */
long optim_index_shift(const std::vector<std::size_t>& lowered,
                       const std::vector<std::size_t>& written);

/** \brief The shape tag of an OPTIM line (the search coordinate). */
enum class OptimShape : std::uint8_t { Linear, Log, Asinh };

/** \brief The box of an OPTIM line as written: an explicit box or AUTO with
 *  its options, and the shape tag. */
struct OptimBoxSyntax {
  bool auto_box = false;      ///< AUTO
  // An explicit box: the bounds, and as written.
  double low = 0.0, high = 0.0;
  std::string low_tok, high_tok;
  // AUTO: RATIO <f> (geometric) or FRAC <p> (linear), FLOOR, GROUP_FLOOR.
  bool mode_set = false;      ///< RATIO or FRAC given
  bool geometric = false;     ///< RATIO given
  double factor = 0.0;        ///< the RATIO or FRAC value
  std::string factor_tok;     ///< as written
  double floor = 0.0;         ///< FLOOR
  double group_floor = 0.0;   ///< GROUP_FLOOR
  std::string group_floor_tok;
  bool floor_set = false;     ///< FLOOR or GROUP_FLOOR given
  // The shape tag: LIN (the default), LOG, ASINH <c>.
  OptimShape shape = OptimShape::Linear;
  double c = 1.0;             ///< the c of ASINH <c>
  std::string c_tok;          ///< as written
  bool tagged = false;        ///< the line writes LIN, LOG or ASINH <c>
};

/** \brief The box of an OPTIM line from @p tokens, the tokens after its
 *  index list (OptimSelector::tokens), without the training configuration:
 *  AUTO with its options and tag (each option once, a value each, RATIO or
 *  FRAC, RATIO > 1, FRAC, FLOOR and GROUP_FLOOR >= 0), or two bounds with
 *  a tag, the high one above the low one; ASINH takes c > 0. Every number
 *  is in the number grammar (core::parse_decimal_normal). Throws tadah
 *  hpo's text. @p key is the key, upper-cased; @p name, when it names a
 *  key, names the line in a refusal and its grammar (a FIT line), else
 *  "OPTIM <key>". */
OptimBoxSyntax read_optim_box(std::vector<std::string> tokens,
                              const std::string& key,
                              const OptimLineName& name = {});

/** The options of an AUTO box: RATIO, FRAC, FLOOR, GROUP_FLOOR. */
const std::array<std::string_view, 4>& optim_auto_options();
/** The shape tags of an OPTIM line: LIN, LOG, ASINH. */
const std::array<std::string_view, 3>& optim_shape_tags();
/** The word of an AUTO box. */
inline constexpr std::string_view kOptimAutoWord = "AUTO";
/** The distance cutoffs of the training configuration, which take no AUTO
 *  box (each index: a joined descriptor has a cutoff for each of its
 *  descriptors). A key is listed by what it is, not by its name: RCUTENV,
 *  the width of the envelope of DM_mBlipEnv in units of the density, takes
 *  an AUTO box. */
inline constexpr std::array<std::string_view, 2> kOptimAutoExcludedKeys = {
    "RCUT2B", "RCUTMB"};

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_NFPTARGET_SYNTAX_H
