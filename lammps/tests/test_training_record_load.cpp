// SPDX-License-Identifier: LGPL-2.1-or-later
// pair_style tadah (tadah::LammpsTadah, the object pair_coeff builds from
// the potential file) and the training record of a potential: the comment
// block that tadah train, tadah hpo and tadah expand write above the key
// lines, naming the run's DBFILE, the keys that prepared its training data
// (EFILTER, FFILTER, ESHIFT_ATOM, ESHIFT_DBATOM, ZERO_COM_FORCE, WDBFILE),
// VALIDATION, HPOTARGET, VERBOSE, NUMERIC, OUTFILE, AUDIT, AUDIT_SAMPLE
// and HEALTH_LOG for the user's record. The block is
// comments only: pair_coeff reads neither its keys nor its values.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/logger.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/potential_format.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

/* A file unique to this process, removed with the object. */
struct TempFile {
  std::string path;
  TempFile(const std::string &stem, const std::string &body)
      : path(stem + "_" + std::to_string(::getpid())) {
    std::ofstream(path) << body;
  }
  ~TempFile() { std::remove(path.c_str()); }
};

/* A Ta pair potential (D2_BP, two functions) as tadah train writes it,
 * without a training record: the format line, then the key lines. */
std::string pair_potential() {
  tadah::core::Context c;
  c.add("ATOM", "Ta");
  c.add("WATOM", 73);
  c.add("BIAS", "false");
  c.add("NORM", "false");
  c.add("INIT2B", "true");
  c.add("INITMB", "false");
  c.add("TYPE2B", "D2_BP 2 2 Ta Ta");
  c.add("CGRID2B", "2.6 3.3");
  c.add("SGRID2B", "1.0 1.0");
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCUT2B", 5.0);
  c.add("MODEL", "M_BLR BF_Linear");
  c.add("WEIGHTS", std::vector<double>{0.25, -0.5});
  std::ostringstream os;
  c.write_potential(os, 18);
  return os.str();
}

/* The training record of a run whose configuration set every key a
 * potential keeps only there, VERBOSE 2 among them (a key line VERBOSE 2
 * would set the Tadah log level of the process), with a DBFILE that does
 * not exist, as tadah writes it (its opening line once said "(not read
 * by tadah)"). */
const char *const kRecord =
    "# --- training record (no key is read from it) ---\n"
    "# DBFILE no_such_dataset.db other.db\n"
    "# EFILTER -12 -2\n"
    "# FFILTER 20\n"
    "# ESHIFT_ATOM true\n"
    "# ESHIFT_DBATOM true\n"
    "# ZERO_COM_FORCE true\n"
    "# WDBFILE 1 0\n"
    "# VALIDATION config.val\n"
    "# HPOTARGET config.hpo\n"
    "# VERBOSE 2\n"
    "# NUMERIC 9\n"
    "# OUTFILE pot.tadah\n"
    "# AUDIT error\n"
    "# AUDIT_SAMPLE 64\n"
    "# HEALTH_LOG full\n"
    "# --- end of training record ---\n";

/* The potential @p text, which begins with the format line, with the
 * training record kRecord after that line, as tadah writes it. */
std::string with_record(const std::string &text) {
  const std::size_t eol = text.find('\n') + 1;
  return text.substr(0, eol) + kRecord + text.substr(eol);
}

/* The potential @p text without its first line, the format line: the form
 * of a potential of an earlier release. */
std::string earlier_form(const std::string &text) {
  return text.substr(text.find('\n') + 1);
}

/* What constructing LammpsTadah from the file @p path, as pair_coeff does,
 * throws; empty when it loads. */
std::string load_refusal(const std::string &path);

/* pair_coeff * * <file> Ta: LammpsTadah from the file, then the type map. */
std::unique_ptr<tadah::LammpsTadah> load(const std::string &path) {
  std::vector<std::string> args = {"*", "*", path, "Ta"};
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  std::unique_ptr<tadah::LammpsTadah> lt(
      new tadah::LammpsTadah(static_cast<int>(argv.size()), argv.data()));
  lt->initialize(static_cast<int>(argv.size()), argv.data());
  return lt;
}

std::string load_refusal(const std::string &path) {
  try {
    (void)load(path);
  } catch (const std::exception &e) {
    return e.what();
  }
  return std::string();
}

}  // namespace

/* Pins: pair_coeff loads a potential whose key lines follow its training
 * record (DBFILE of a dataset that does not exist, the six keys that
 * prepared the training data, VALIDATION, HPOTARGET, VERBOSE 2, NUMERIC
 * 9, OUTFILE, AUDIT error, AUDIT_SAMPLE 64, HEALTH_LOG full) to the same
 * context, key by key, as the same key lines without the block (a
 * potential without a record, as every earlier version wrote, loads as
 * before), with none of the fifteen keys but VERBOSE, which the
 * model's construction stores at its default as for the potential without
 * the block (not the record's 2), and leaves the Tadah log level where the
 * potential without the block leaves it.
 * Before the fix: passes as well (a pin: core::CoreUserConfigParser, the
 * reader of pair_coeff, skips every line whose first non-blank character
 * is '#', and the training record is a block of such lines, whatever its
 * opening line says). */
TEST_CASE("pair_style tadah ignores the training record of a potential",
          "[lammps_tadah][training_record]") {
  tadah::core::PeriodicTable::initialize();
  auto &log = tadah::core::Logger::instance();
  const auto old_level = log.getLogLevel();
  const std::string body = pair_potential();
  const TempFile bare("training_record_bare.tadah", body);
  const TempFile with("training_record_with.tadah", with_record(body));

  log.setLogLevel(tadah::core::LogLevel::WARNING);
  std::unique_ptr<tadah::LammpsTadah> lt_bare = load(bare.path);
  const auto level_bare = log.getLogLevel();
  log.setLogLevel(tadah::core::LogLevel::WARNING);
  std::unique_ptr<tadah::LammpsTadah> lt_with = load(with.path);
  const auto level_with = log.getLogLevel();
  log.setLogLevel(old_level);

  REQUIRE(lt_bare != nullptr);
  REQUIRE(lt_with != nullptr);
  CHECK(lt_with->c.storage_snapshot() == lt_bare->c.storage_snapshot());
  for (const char *key :
       {"DBFILE", "EFILTER", "FFILTER", "ESHIFT_ATOM", "ESHIFT_DBATOM",
        "ZERO_COM_FORCE", "WDBFILE", "VALIDATION", "HPOTARGET", "NUMERIC",
        "OUTFILE", "AUDIT", "AUDIT_SAMPLE", "HEALTH_LOG"}) {
    INFO("key " << key);
    CHECK_FALSE(lt_with->c.has_stored(key));
  }
  // The model's construction stores VERBOSE at its blueprint default, as
  // for the potential without the block: not the record's 2.
  CHECK(lt_with->c.stored_value("VERBOSE") ==
        lt_bare->c.stored_value("VERBOSE"));
  CHECK(lt_with->c.stored_value("VERBOSE") != std::optional<std::string>("2"));
  CHECK(level_with == level_bare);
}

/* The key lines of the run settings a potential of an earlier version can
 * have (every 1.5.x best_pot.tadah has HPOTARGET, VERBOSE and NUMERIC, and
 * VALIDATION when its run had a validation file), VERBOSE 2 among them. */
static const char *const kOldRunSettings = "VALIDATION config.val\n"
                                           "HPOTARGET config.hpo\n"
                                           "VERBOSE 2\n"
                                           "NUMERIC 12\n"
                                           "OUTFILE pot.tadah\n"
                                           "AUDIT warn\n"
                                           "AUDIT_SAMPLE 2\n"
                                           "HEALTH_LOG full\n";

/* Pins: pair_coeff refuses a potential of an earlier version, without the
 * format line, whose key lines include the run settings of the run that
 * wrote it -- VALIDATION, HPOTARGET, VERBOSE 2, NUMERIC 12, OUTFILE,
 * AUDIT, AUDIT_SAMPLE and HEALTH_LOG -- before a line of it is read
 * (core::PotentialWithoutFormatLine, the text of the programs of tadah,
 * which names tadah upgrade; pair_style tadah gives its own), and the
 * Tadah log level stays where LAMMPS has it (ERROR, the Logger's own;
 * pair_style tadah sets none). The same lines in a potential with the
 * format line are refused at the first of them, VALIDATION, a setting of a
 * run that a potential of that format does not hold. The potential
 * without them loads.
 * Before the fix: core::CoreUserConfigParser stored the eight, and adding
 * VERBOSE 2 to the context set the Tadah log level of the LAMMPS process to
 * INFO (Tadah's INFO lines on every rank's standard output for the rest of
 * the run) and the model's verbosity to 2. Before the refusal: the earlier
 * potential loaded to the context of the potential without the eight
 * lines, which were not read. */
TEST_CASE("pair_style tadah refuses the run settings of an older "
          "potential, and its VERBOSE sets no log level",
          "[lammps_tadah][training_record][run_settings]") {
  tadah::core::PeriodicTable::initialize();
  auto &log = tadah::core::Logger::instance();
  const auto old_level = log.getLogLevel();
  const std::string body = pair_potential();
  const TempFile bare("run_settings_bare.tadah", body);
  const TempFile older("run_settings_older.tadah",
                       earlier_form(body) + kOldRunSettings);
  const TempFile lines("run_settings_lines.tadah", body + kOldRunSettings);
  const std::size_t first = static_cast<std::size_t>(
      std::count(body.begin(), body.end(), '\n')) + 1;

  log.setLogLevel(tadah::core::LogLevel::ERROR);
  std::unique_ptr<tadah::LammpsTadah> lt_bare = load(bare.path);
  std::vector<std::string> notices;
  std::string refused_older, refused_lines;
  {
    tadah::core::IgnoredKeyNoticeCapture capture;  // as pair_coeff loads
    try {
      (void)load(older.path);
    } catch (const tadah::core::PotentialWithoutFormatLine &e) {
      refused_older = e.what();
    }
    refused_lines = load_refusal(lines.path);
    notices = capture.notices();
  }
  const auto level = log.getLogLevel();
  log.setLogLevel(old_level);

  REQUIRE(lt_bare != nullptr);
  CHECK(level == tadah::core::LogLevel::ERROR);
  CHECK(notices.empty());
  CHECK(refused_older == older.path + " has WEIGHTS and no POTENTIAL_FORMAT "
                                      "line. " +
                             tadah::core::upgrade_command(older.path) +
                             " writes it with the line.");
  CHECK(refused_lines.rfind("Key VALIDATION on line " +
                                std::to_string(first) + " of " + lines.path +
                                " is not accepted here: VALIDATION is a "
                                "setting of a run",
                            0) == 0);
}

/* Pins: pair_coeff loads a potential whose first line is the format line
 * POTENTIAL_FORMAT 1, above its training record, and stores nothing of the
 * line; the same file without the line, a potential of an earlier release,
 * is refused before a line of it is read (core::PotentialWithoutFormatLine,
 * which names tadah upgrade); a file of a format it does not know,
 * POTENTIAL_FORMAT 2, is refused: "Invalid value for key POTENTIAL_FORMAT
 * on line 1 of <file>: '2' (allowed: 1)".
 * Before the change: the file with the line was refused, "Invalid key
 * POTENTIAL_FORMAT on line 1 of <file>". Before the refusal of a file
 * without the line: it loaded to the context of the file with it. */
TEST_CASE("pair_style tadah loads a potential with the format line "
          "POTENTIAL_FORMAT 1 and refuses another format",
          "[lammps_tadah][potential_format]") {
  tadah::core::PeriodicTable::initialize();
  const std::string body = with_record(pair_potential());
  const TempFile bare("potential_format_bare.tadah", earlier_form(body));
  const TempFile with("potential_format_1.tadah", body);
  const TempFile two("potential_format_2.tadah",
                     "POTENTIAL_FORMAT 2\n" + earlier_form(body));
  std::unique_ptr<tadah::LammpsTadah> lt_with = load(with.path);
  REQUIRE(lt_with != nullptr);
  CHECK_FALSE(lt_with->c.has_stored("POTENTIAL_FORMAT"));
  CHECK(lt_with->c.has_stored("WEIGHTS"));
  CHECK_THROWS_AS(load(bare.path), tadah::core::PotentialWithoutFormatLine);
  std::string error;
  try {
    load(two.path);
  } catch (const std::exception &e) {
    error = e.what();
  }
  CHECK(error == "Invalid value for key POTENTIAL_FORMAT on line 1 of " +
                     two.path + ": '2' (allowed: 1)");
}
