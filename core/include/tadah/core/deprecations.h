// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_CORE_DEPRECATIONS_H
#define TADAH_CORE_DEPRECATIONS_H

#include <tadah/core/blueprint_parser.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace tadah {
namespace core {

/**
 * @file deprecations.h
 * @brief The deprecated items of the program, from the blueprint, and the
 *        one message that a read gives of those it uses.
 *
 * An item is marked deprecated by its entry in the blueprint, never in its
 * source (Deprecation): a key or an option (its table `deprecated`), a
 * value of a key (`deprecated_values`) or a registered name
 * ([DEPRECATED_NAMES]). A read of a configuration or a potential
 * (CoreUserConfigParser) and of a command line (TaskFactory) collects the
 * deprecated items it meets and gives, after the read, one message that
 * lists them (report_deprecations()); a read that meets none gives nothing.
 */

/** @brief The kinds of deprecated item, in the order that `tadah info
 *         deprecated` lists them. */
enum class DeprecatedKind { Key, Value, Name, Option };

/** @brief One deprecated item and its status. */
struct DeprecatedItem {
  DeprecatedKind kind = DeprecatedKind::Key;
  /// The item as a user writes it: the key (upper case), the value as the
  /// blueprint writes it, the name, the option's long flag ("--old").
  std::string name;
  /// What the item belongs to: the key of a value (upper case), the
  /// command of an option (its blueprint name, "TRAIN", "DATA.print");
  /// empty for a key and a name.
  std::string owner;
  Deprecation status;
  /// For an option, the key of its name (upper case: "OUTFILE" for
  /// --outfile); empty for another item.
  std::string key = "";
};

/**
 * @brief The deprecated items of the program: those of the embedded
 *        blueprint (from_blueprint()), or those a test installs
 *        (DeprecationsOverride).
 */
class Deprecations {
public:
  /**
   * @brief The deprecated items of the embedded blueprint: the keys of
   *        ALLOWED_KEYS and their values, the names of [DEPRECATED_NAMES]
   *        and the options of the commands of [TASKS] (an option inherits
   *        the status of its key). The options are looked up in the
   *        commands of the blueprint on the first call of option() or
   *        items(): a read of a configuration or a potential alone does not
   *        build them.
   */
  static Deprecations from_blueprint();

  /**
   * @brief Adds @p item, or replaces the item of its kind, name and owner.
   *        A key and the key of a value are matched in upper case, a value
   *        without regard to case, a name as it is written, an option by
   *        its owner and its key (DeprecatedItem::key).
   */
  void add(const DeprecatedItem &item);

  /// The status of the key @p key (upper case); null when not deprecated.
  const Deprecation *key(const std::string &key) const;
  /// The status of the value @p value (any case) of the key @p key.
  const Deprecation *value(const std::string &key,
                           const std::string &value) const;
  /// Whether a value of the key @p key is deprecated.
  bool has_values(const std::string &key) const;
  /// The status of the registered name @p name.
  const Deprecation *name(const std::string &name) const;
  /// Whether a name is deprecated.
  bool has_names() const { return !names_.empty(); }
  /// The item of the option of the key @p key (any case) of the command
  /// @p command (its blueprint name); null when not deprecated.
  const DeprecatedItem *option(const std::string &command,
                               const std::string &key) const;

  /// Every item, by kind, then owner, then name; an option whose key is
  /// a deprecated key is left out, as the key stands for it.
  std::vector<DeprecatedItem> items() const;

private:
  std::map<std::string, DeprecatedItem> keys_;
  std::map<std::string, std::map<std::string, DeprecatedItem>> values_;
  std::map<std::string, DeprecatedItem> names_;
  std::map<std::pair<std::string, std::string>, DeprecatedItem> options_;
  /// The options of the blueprint's commands count too (from_blueprint()).
  bool blueprint_options_ = false;
};

/** @brief The deprecated items of the program: those of the embedded
 *         blueprint, or those of the innermost DeprecationsOverride. */
const Deprecations &deprecations();

/**
 * @brief While it lives, deprecations() returns the items it holds in
 *        place of the blueprint's, in every thread: a test marks an item
 *        that has no entry in the blueprint. Not copyable; overrides nest.
 */
class DeprecationsOverride {
public:
  explicit DeprecationsOverride(Deprecations items);
  ~DeprecationsOverride();
  DeprecationsOverride(const DeprecationsOverride &) = delete;
  DeprecationsOverride &operator=(const DeprecationsOverride &) = delete;

private:
  Deprecations items_;
  const Deprecations *outer_;
};

/** @brief A deprecated item that a read met, and where. */
struct DeprecatedUse {
  DeprecatedItem item;
  /// Where it is: "line 3 of config.train", "line 3" for a line of no file,
  /// "the command line".
  std::string where;
};

/**
 * @brief The line of the deprecated item @p use in a message, without the
 *        blanks before it: the kind and the item, where it is, its
 *        replacement ("replaced by X", or "no replacement"; a key marked
 *        ignored adds that its value is ignored) and, when set, the release
 *        that drops it ("removed in 2.2.0"):
 *   "key OLD (line 3 of config.train): replaced by NEW; removed in 2.2.0"
 */
std::string deprecated_use_text(const DeprecatedUse &use);

/**
 * @brief The message of the deprecated items @p uses, without "WARNING: ";
 *        empty for none.
 *
 * Its first line gives their number ("3 deprecated items:"), then one line
 * per use, deprecated_use_text() after two blanks.
 */
std::string deprecation_message(const std::vector<DeprecatedUse> &uses);

/**
 * @brief Gives the message (deprecation_message()) of the items of @p uses
 *        that are due as a notice (report_key_notice(): standard error, or
 *        the capture of pair_style tadah, which writes it as a LAMMPS
 *        warning on rank 0); nothing when none is due.
 *
 * Each item is listed once, at its first use, and is due once per process
 * on standard error and once per IgnoredKeyNoticeCapture
 * (take_notice_key(); a deprecated key under its own name, as
 * ignored_key_reported() reads it): a process that reads the same
 * deprecated items again says nothing new, and each pair_coeff of
 * pair_style tadah, which loads under a capture of its own, writes the
 * warning.
 */
void report_deprecations(const std::vector<DeprecatedUse> &uses);

/**
 * @brief While it lives on a thread, a read on the thread hands the
 *        deprecated items it meets to it instead of reporting them: a
 *        command collects those of its command line and of its
 *        configuration file, and report() gives them in one message, as
 *        its destructor does with those it still holds (a command that
 *        failed). Collectors nest; the innermost receives. Not copyable.
 */
class DeprecationCollector {
public:
  DeprecationCollector();
  ~DeprecationCollector();
  DeprecationCollector(const DeprecationCollector &) = delete;
  DeprecationCollector &operator=(const DeprecationCollector &) = delete;

  /** The innermost collector of the calling thread; null for none. */
  static DeprecationCollector *active();

  void add(const DeprecatedUse &use) { uses_.push_back(use); }
  const std::vector<DeprecatedUse> &uses() const { return uses_; }
  /** report_deprecations() of the items received, which it then clears. */
  void report();

private:
  std::vector<DeprecatedUse> uses_;
  DeprecationCollector *outer_;
};

} // namespace core
} // namespace tadah

#endif // TADAH_CORE_DEPRECATIONS_H
