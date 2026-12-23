// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_CORE_CONFIG_TREE_H
#define TADAH_CORE_CONFIG_TREE_H

#include <tadah/core/config_lines.h>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace tadah {
namespace core {

/**
 * @brief A block of a configuration read into a tree: its name, the lines
 *        that open and close it, and what it holds, each line with its
 *        origin.
 *
 * A block opens on a line that holds its name alone and closes on a line
 * that holds END and its name alone (`STAGE1` ... `ENDSTAGE1`). The lines
 * between them are its lines and the blocks inside it, read the same way.
 */
struct ConfigNode {
  /// The name of the block, upper case.
  std::string name;
  /// Where the line that opens the block is.
  LineOrigin origin;
  /// Where the line that closes it is: END and the name.
  LineOrigin end;
  /// The lines directly in the block, in order: every line between its two
  /// lines that is not in a block inside it, a word alone that opens no
  /// block there among them.
  std::vector<LogicalLine> lines;
  /// The blocks directly in the block, in order.
  std::vector<ConfigNode> blocks;
};

/**
 * @brief The names of the blocks that a parse reads into trees, given by its
 *        caller: for each name, the blocks it opens in and the refusal of a
 *        line that gives it values.
 *
 * The reader of a tree knows no name of its own: a word alone on a line
 * opens a block only where the caller registers it, and stays a line of
 * the block around it anywhere else. A name is matched in any letter case.
 */
class BlockNames {
public:
  /// The reason a line that holds the name of a block and the values
  /// @p values (the words after the name, as written) is refused: what
  /// follows `is not accepted here:` in the refusal of the line.
  using ValueReason =
      std::function<std::string(const std::vector<std::string> &values)>;

  /**
   * @brief Registers @p name as the name of a block that opens directly
   *        inside each block of @p within, by their names; an empty name
   *        among them is the top level of a file, outside every block.
   *
   * @p takes_no_value words the refusal of a line that holds the name and
   * values; without one, such a line opens no block and stays a line of
   * the block around it. A later call for the same name adds its places
   * and replaces its reason.
   */
  void add(const std::string &name, const std::vector<std::string> &within,
           ValueReason takes_no_value);

  /**
   * @brief Whether @p word is the name of a block that opens directly inside
   *        the block @p within (its name; empty: the top level of a file).
   */
  bool opens(const std::string &word, const std::string &within) const;

  /**
   * @brief Whether a line that holds @p word, the name of a block, and
   *        values stays a line of the block around it: a name added without
   *        a reason for such a line (add()).
   */
  bool line_with_values(const std::string &word) const;

  /**
   * @brief Whether @p word is END and the name of a block, wherever that
   *        block opens: the word of a line that closes a block.
   */
  bool closes(const std::string &word) const;

  /**
   * @brief Lets the block @p name end without its END line: the END line of
   *        the block around it, or the end of the lines, ends it. The
   *        caller refuses such a block by its name, which a missing END
   *        line must not hide.
   */
  void set_end_optional(const std::string &name);

  /// Whether @p name was given set_end_optional().
  bool end_optional(const std::string &name) const;

  /**
   * @brief The reason a line of the name @p name and the values @p values
   *        is refused (the ValueReason of add()); empty for a name that is
   *        not registered.
   */
  std::string takes_no_value(const std::string &name,
                             const std::vector<std::string> &values) const;

  /// The reason a line of @p key (upper case), which is no key of a
  /// configuration, is refused at the top level of a file: what follows
  /// `is not accepted here:` in the refusal of the line; empty for the
  /// parse's own refusal of an unknown key, with the closest key.
  using KeyReason = std::function<std::string(const std::string &key)>;

  /** @brief Gives the reason of a line of a key that is no key of a
   *         configuration at the top level of a file (a key of a block
   *         written outside it); none: the parse's own refusal. */
  void set_key_reason(KeyReason reason);

  /** @brief The reason of set_key_reason() for @p key; empty for none. */
  std::string key_reason(const std::string &key) const;

private:
  struct Entry {
    std::set<std::string> within;
    ValueReason takes_no_value;
    bool end_optional = false;
  };
  /// Each name, upper case -> where it opens (upper case) and its reason.
  std::map<std::string, Entry> names_;
  KeyReason key_reason_;
};

}  // namespace core
}  // namespace tadah

#endif  // TADAH_CORE_CONFIG_TREE_H
