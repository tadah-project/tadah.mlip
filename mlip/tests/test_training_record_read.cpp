// SPDX-License-Identifier: LGPL-2.1-or-later
// read_training_record: the training record of a potential file, as tadah
// hpo reads the record of its best_pot.tadah (its balance table), and the
// files it refuses.
#include "catch2/catch.hpp"

#include <tadah/mlip/training_record.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Catch::Matchers::Contains;
using tadah::mlip::kTrainingRecordEnd;
using tadah::mlip::kTrainingRecordOpen;
using tadah::mlip::read_training_record;

/* A working directory of its own, removed with its files at the end. */
struct ScratchCwd {
  fs::path old_cwd, dir;
  ScratchCwd() {
    static int counter = 0;
    old_cwd = fs::current_path();
    dir = fs::temp_directory_path() /
          ("tadah_record_read_" + std::to_string(::getpid()) + "_" +
           std::to_string(counter++));
    fs::create_directories(dir);
    fs::current_path(dir);
  }
  ~ScratchCwd() {
    std::error_code ec;
    fs::current_path(old_cwd, ec);
    fs::remove_all(dir, ec);
  }
};

/* The key lines of a potential, as a writer puts them after the record. */
const std::string kKeyLines =
    "ATOM              Ta\n"
    "RCUT2B            5\n"
    "WEIGHTS           0.5   1.5\n";

/* The message read_training_record throws for @p path, or "no exception". */
std::string refusal(const std::string &path) {
  try {
    read_training_record(path);
  } catch (const std::exception &e) {
    return e.what();
  }
  return "no exception";
}

}  // namespace

/* Pins: read_training_record reads the lines of the record without their
 * '#' and the blank after it, and an empty record from a file without one;
 * it refuses, naming the file and the lines:
 *  - a file it cannot open (missing.tadah): "Cannot read the training
 *    record of missing.tadah: the file cannot be opened.";
 *  - no end line, key lines after the record (open.tadah: the opening line,
 *    "# DBFILE x.db", then the key lines from line 3: every writer puts the
 *    key lines right after the record, so a potential whose end line was
 *    deleted has this shape): "open.tadah: line 1 opens a training record
 *    ('<opening line>') that no end line ('<end line>') closes before line
 *    3, the first line after it that is not a comment: a file with the end
 *    line after the record, before line 3, or without the record, is
 *    accepted.", and not the key-line refusal ("is not a comment: every
 *    reader ...");
 *  - no end line before the end of the file (eof.tadah: the key lines, then
 *    the opening line on line 4 and "# DBFILE x.db"): "eof.tadah: line 4
 *    opens a training record (...) that no end line (...) closes: a file
 *    with the end line after the record, or without the record, is
 *    accepted.";
 *  - a second opening line before the end line (twice_open.tadah: lines 1
 *    and 3 open, line 5 ends): "twice_open.tadah: line 1 opens a training
 *    record (...) that no end line (...) closes before line 3, which opens
 *    another: a file with the end line after the record, before line 3, or
 *    without the record, is accepted.";
 *  - an end line without an opening line (no_open.tadah: "# DBFILE x.db",
 *    the end line on line 2): "no_open.tadah: line 2 ends a training record
 *    ('<end line>') that no opening line ('<opening line>') opens: a file
 *    with the opening line before the record, or without the end line, is
 *    accepted.";
 *  - a key line inside the block (keyline.tadah: line 2, "DBFILE x.db",
 *    between the opening line 1 and the end line 3): "keyline.tadah: line
 *    2, inside the training record that line 1 opens and line 3 ends, is
 *    not a comment: every reader of the potential reads it as a key. A line
 *    of the record begins with '#', and a key line comes after the end
 *    line.", and not the refusal of a missing end line.
 * tadah hpo reads the record of its best_pot.tadah with it; the refusals
 * were held by the tests of a command that edited potentials, which tadah
 * no longer has.
 * Before the fix: passes as well (a pin of the refusals). */
TEST_CASE("read_training_record reads a record and refuses one without its "
          "end line, without its opening line or with a key line inside",
          "[training_record]") {
  ScratchCwd cwd;
  const std::string open = kTrainingRecordOpen;
  const std::string end = kTrainingRecordEnd;
  const std::string open_quoted = "('" + open + "')";
  const std::string end_quoted = "('" + end + "')";

  std::ofstream("good.tadah") << open << "\n# DBFILE x.db\n#\n# VERBOSE 0\n"
                              << end << "\n" << kKeyLines;
  CHECK(read_training_record("good.tadah").lines ==
        std::vector<std::string>{"DBFILE x.db", "VERBOSE 0"});
  std::ofstream("none.tadah") << kKeyLines;
  CHECK(read_training_record("none.tadah").empty());

  CHECK(refusal("missing.tadah") ==
        "Cannot read the training record of missing.tadah: the file cannot "
        "be opened.");

  std::ofstream("open.tadah") << open << "\n# DBFILE x.db\n" << kKeyLines;
  CHECK_THAT(refusal("open.tadah"),
             Contains("open.tadah: line 1 opens a training record " +
                      open_quoted + " that no end line " + end_quoted +
                      " closes before line 3, the first line after it that "
                      "is not a comment: a file with the end line after the "
                      "record, before line 3, or without the record, is "
                      "accepted.") &&
                 !Contains("is not a comment: every reader"));

  std::ofstream("eof.tadah") << kKeyLines << open << "\n# DBFILE x.db\n";
  CHECK(refusal("eof.tadah") ==
        "eof.tadah: line 4 opens a training record " + open_quoted +
            " that no end line " + end_quoted +
            " closes: a file with the end line after the record, or "
            "without the record, is accepted.");

  std::ofstream("twice_open.tadah") << open << "\n# DBFILE x.db\n"
                                    << open << "\n# VERBOSE 0\n"
                                    << end << "\n" << kKeyLines;
  CHECK(refusal("twice_open.tadah") ==
        "twice_open.tadah: line 1 opens a training record " + open_quoted +
            " that no end line " + end_quoted +
            " closes before line 3, which opens another: a file with the "
            "end line after the record, before line 3, or without the "
            "record, is accepted.");

  std::ofstream("no_open.tadah") << "# DBFILE x.db\n" << end << "\n"
                                 << kKeyLines;
  CHECK(refusal("no_open.tadah") ==
        "no_open.tadah: line 2 ends a training record " + end_quoted +
            " that no opening line " + open_quoted +
            " opens: a file with the opening line before the record, or "
            "without the end line, is accepted.");

  std::ofstream("keyline.tadah") << open << "\nDBFILE x.db\n" << end << "\n"
                                 << kKeyLines;
  CHECK_THAT(refusal("keyline.tadah"),
             Contains("keyline.tadah: line 2, inside the training record "
                      "that line 1 opens and line 3 ends, is not a comment: "
                      "every reader of the potential reads it as a key. A "
                      "line of the record begins with '#', and a key line "
                      "comes after the end line.") &&
                 !Contains("no end line"));
}
