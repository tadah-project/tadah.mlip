// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_DESCRIPTORS_DESCRIPTOR_TEXT_H
#define TADAH_MODELS_DESCRIPTORS_DESCRIPTOR_TEXT_H

#include <cstddef>
#include <string>
#include <vector>

namespace tadah {
namespace models {

class D_Base;

/** \brief One row of the parameter table of a descriptor: one or more
 *  parameters of its TYPE2B or TYPEMB line that share a text.
 *
 *  The parameters of a row follow one another on the line, in the order of
 *  `names`. */
struct DescriptorParamText {
  /// The parameters as the TYPE line writes them: {"a0"}, {"p0", "p1"}.
  std::vector<std::string> names;
  /// What each of them is, without a full stop: "screening multiplier".
  std::string text;
  /// The value that selects the descriptor's default ("-1"); empty for a
  /// parameter without a default.
  std::string default_by;
  /// The default it selects, as the code has it ("0.88534").
  std::string default_value;
  /// How the refusal of a line without its parameters names them, in place
  /// of `names` ("the basis code"); empty: by `names`.
  std::string in_error;
};

/** \brief The text of a registered descriptor, the one table that `tadah
 *  explain <name>` (descriptor_help()), the refusal of a line without its
 *  parameters (D_Base::element_tokens, descriptor_param_words()) and the
 *  roles of meta() (descriptor_param_role()) read.
 *
 *  A TYPE line holds the descriptor's name, its family parameters (the
 *  rows of `params`), one parameter for the number of values of each of
 *  its list keys (D_Base::keys, then D_Base::data_keys), and its element
 *  pairs. The text of the list-key parameters comes from those keys, so
 *  the table holds the family parameters alone: their number is
 *  D_Base::nparams less the number of list keys. A descriptor that a
 *  DESCRIPTOR block makes (DM_Embed, `made_by`) is named on no TYPE line:
 *  its rows are what its block and its TYPEMB line give. */
struct DescriptorText {
  std::string name;         ///< As the registry spells it: "D2_ZBL".
  /// What it is, one sentence without its full stop.
  std::string description;
  std::vector<DescriptorParamText> params;  ///< The family parameters.
  /// The lines of its synopsis, when they are not the TYPE line of a name,
  /// parameters and element pairs (D2_mJoin, DM_mJoin, DM_Embed).
  std::vector<std::string> synopsis;
  /// Which element pairs share its functions, when not those of one line
  /// (DM_Embed: those of the PAIRS line of a block).
  std::string pairs;
  /// A configuration that uses it: one line, or several separated by '\n'.
  std::string example;
  std::string page;  ///< The title of its page of the documentation.
  /// How a configuration makes a descriptor that no TYPE line names, for
  /// the refusal of a line that names it (DM_Embed: "a TYPEMB line names
  /// DM_Embed by the ID of its block, ..."); empty for one that its TYPE
  /// line names.
  std::string made_by;
};

/** \brief The text of the descriptor @p name, spelt as the registry spells
 *  it (core::Registry<D_Base>::names()); nullptr for any other name. */
const DescriptorText *descriptor_text(const std::string &name);

/** \brief What `tadah explain` prints for @p name, in any letter case: a
 *  descriptor of the registry, or DESCRIPTOR, the block of DM_Embed; empty
 *  for any other name.
 *
 *  A descriptor gives a head, "<name>: <description> (TYPE2B)." or
 *  "(TYPEMB).", the key of its line, then, each indented by two spaces, its
 *  synopsis ("TYPE2B D2_ZBL a0 s0 p0 p1 <EL1> <EL2> ..."),
 *  a row for each family parameter, with its default, "(-1: 0.23)", where
 *  it has one, and one for each list-key parameter ("N_C  the number of
 *  CGRID2B values"), the sentence that the element pairs of one line share
 *  its functions, "Example: " and the example (an example of several lines
 *  on lines of its own below "Example:", indented by four), and "Page: "
 *  and its page with a full stop. A line longer than 79 characters is
 *  broken at blanks, a row's text continuing under its start. DESCRIPTOR
 *  gives the block and DM_Embed's page, a blank line and DM_Embed's text.
 *
 *  @throws std::logic_error for a registered descriptor without a text, or
 *          whose text gives more family parameters than its line takes. */
std::string descriptor_help(const std::string &name);

/** \brief The parameters of the TYPE line of @p d, registered as @p name,
 *  for the refusal of a line without them: the family parameters by name,
 *  with the value that selects their default ("a0 s0 p0 p1 (-1 for the
 *  default of each)"), then the list-key parameters ("the numbers of
 *  CGRID2B and SGRID2B values"), joined by "and" ("L and the numbers of
 *  CGRIDMB and SGRIDMB values").
 *
 *  @throws std::logic_error for a name without a text, one whose text
 *          does not give the family parameters of @p d, or one that a
 *          DESCRIPTOR block makes (DescriptorText::made_by). */
std::string descriptor_param_words(const std::string &name, const D_Base &d);

/** \brief The role, for meta(), of family parameter @p pos (from 0) of the
 *  TYPE line of @p name: its name, its text and its default, with a full
 *  stop: "a0, screening length scale in Å (-1: 0.52917721067).".
 *
 *  @throws std::logic_error for a name without a text or a position
 *          past its family parameters. */
std::string descriptor_param_role(const std::string &name, std::size_t pos);

}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_DESCRIPTORS_DESCRIPTOR_TEXT_H
