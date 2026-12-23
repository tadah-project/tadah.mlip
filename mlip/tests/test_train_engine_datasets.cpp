// SPDX-License-Identifier: LGPL-2.1-or-later
// test_train_engine_datasets.cpp
//
// TrainEngine::run (tadah train) and its
// training datasets: a potential has no DBFILE line (its training record, a
// comment block no loader of a potential reads, lists the datasets of its
// fit when there were any), so `tadah train -c pot.tadah` without a DBFILE
// line is the likely mistake on the documented retrain route; the
// configuration is refused before any file is read, naming the key, saying
// that a potential has no DBFILE line and how to retrain from one. The
// training record a potential of tadah train carries: the run's own keys, a
// retrain's too, and the keys that prepared the training data, which a
// retrain from a potential does not take from it.
// tadah train refuses a configuration file without a FITMODE block: the
// cases of such a file run the plain fit of the context of its parse
// (tadah_tests::run_plain_fit()), the strategy SINGLE that the refusal
// leaves to a program that builds its context.

#include "catch2/catch.hpp"
#include "plain_fit_task.h"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/logger.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/potential_format.h>
#include <tadah/mlip/engines/analysis_check_bounds_engine.h>
#include <tadah/mlip/engines/train_engine.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/fit/strategy.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/key_provenance.h>
#include <tadah/mlip/potential_upgrade.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>
#include <tadah/mlip/training_record.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using tadah::core::Context;
using tadah::mlip::Task;
using tadah::mlip::engines::TrainEngine;
namespace fs = std::filesystem;

/* A Ta pair potential as tadah train writes it (D2_BP, two functions, its
 * WEIGHTS), no DBFILE line, with the model @p model. */
Context potential_context(const std::string &model) {
  Context c;
  c.add("ATOM", "Ta");
  c.add("WATOM", 73);
  c.add("INIT2B", "true");
  c.add("INITMB", "false");
  c.add("TYPE2B", "D2_BP 2 2 Ta Ta");
  c.add("CGRID2B", "2.6 3.3");
  c.add("SGRID2B", "1.0 1.0");
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCUT2B", 5.0);
  c.add("BIAS", "false");
  c.add("NORM", "false");
  c.add("LAMBDA", 0);
  c.add("OALGO", 1);
  c.add("MODEL", model);
  if (model.rfind("M_KRR Kern_RBF", 0) == 0) {
    c.add("MPARAMS", 1.0);
    c.add("SBASIS", 4);
  }
  c.add("WEIGHTS", "0.25 -0.5");
  return c;
}

/* The working directory of a case: tadah train writes its OUTFILE there. */
struct ScratchCwd {
  fs::path old_cwd, dir;
  ScratchCwd() {
    static int counter = 0;
    old_cwd = fs::current_path();
    dir = fs::temp_directory_path() /
          ("tadah_train_datasets_" + std::to_string(::getpid()) + "_" +
           std::to_string(counter++));
    fs::create_directories(dir);
    fs::current_path(dir);
  }
  ~ScratchCwd() {
    fs::current_path(old_cwd);
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
};

/* The advice every refusal of a configuration without a training DBFILE
 * ends with (potential_has_no_datasets_advice). */
const std::string kNoDatasetsAdvice =
    "A potential has no DBFILE line (no potential tadah writes one; its "
    "training record, the comment block above its key lines, lists the "
    "datasets its weights were fitted to in a '# DBFILE' line when there "
    "were any): a retrain from one is a configuration that includes it "
    "with CONFIG and names the datasets in a DATA block of its FITMODE "
    "block (the Training page of the documentation, Retraining from a "
    "potential).";

/* What TrainEngine::run throws for @p c, "" when it does not throw; what
 * it prints on std::cout (the Logger's lines) goes to @p printed. */
std::string train_error(const Context &c, std::string &printed) {
  Task task("train", c);
  std::ostringstream captured;
  std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
  std::string what;
  try {
    TrainEngine().run(task);
  } catch (const std::exception &e) {
    what = e.what();
  }
  std::cout.rdbuf(old_buf);
  printed = captured.str();
  return what;
}

}  // namespace

/* Pins: TrainEngine::run of a potential with no DBFILE line (an M_BLR
 * BF_Linear and an M_KRR Kern_RBF 1 (SBASIS 4) Ta pair potential, OUTFILE
 * pot2.tadah) throws "The training configuration has no DBFILE: tadah train
 * fits the datasets it lists." followed by the advice every refusal of a
 * configuration without a training DBFILE gives (kNoDatasetsAdvice: a
 * potential has no DBFILE line, its training record lists the datasets
 * its weights were fitted to when there were any, which a potential of
 * an earlier version has not; a retrain takes a copy of it with a DBFILE
 * line added, and the fit changes the weights of a potential whose
 * FIXINDEX and FIXWEIGHT lines pin every weight only when they are
 * deleted), prints no
 * "Key not found" line, and writes no pot2.tadah. The advice says what a
 * retrain takes (before the fix of its wording: "to train from one, add a
 * DBFILE line to a copy of it; ..., so delete them from the copy ...",
 * instructions).
 * Before the fix: the DBFILE read of find_unique_elements threw "Key not
 * found in the Context object: DBFILE", after the Logger's ERROR line
 * "Context::operator() -> Key not found: DBFILE".
 * Before the advice named the pins: it ended "add a
 * DBFILE line to a copy of it (the Training page of the documentation,
 * Retraining from a potential).", and a potential whose pins cover every
 * weight so retrained fitted nothing (the next test case).
 * Before the training record: the advice
 * began "A potential records no DBFILE (no potential tadah writes has
 * one): to train from one, ...", and the case was named "..., saying that
 * a potential records none".
 * Before the advice said when the record lists a DBFILE: it said "the
 * DBFILE of the run that wrote it is in its training record, a comment
 * block tadah does not read", which a potential of a fit without
 * training datasets and one of an earlier version contradict: this check
 * fails. */
TEST_CASE("TrainEngine::run refuses a configuration without DBFILE, saying "
          "that a potential has no DBFILE line",
          "[train][potential_content]") {
  tadah::core::PeriodicTable::initialize();
  const std::string advice = kNoDatasetsAdvice;
  for (const char *model : {"M_BLR BF_Linear", "M_KRR Kern_RBF 1"})
    DYNAMIC_SECTION(model) {
      ScratchCwd cwd;
      Context c = potential_context(model);
      c.add("OUTFILE", "pot2.tadah");
      std::string printed;
      const std::string what = train_error(c, printed);
      INFO("thrown: " << what << "\nprinted:\n" << printed);
      CHECK(what == "The training configuration has no DBFILE: tadah train "
                    "fits the datasets it lists. " + advice);
      CHECK(printed.find("Key not found") == std::string::npos);
      CHECK_FALSE(fs::exists("pot2.tadah"));
    }
}

namespace {

/* Three four-atom bcc Ta structures (energies -0.001, -0.04, 0.02, each
 * plus @p de), written to @p path: no forces, but the force @p force (eV/A,
 * along x) on the first atom of the second structure. */
void write_ta_dataset(const fs::path &path, double de = 0.0,
                      double force = 0.0) {
  std::ofstream os(path);
  const double energies[] = {-0.001 + de, -0.04 + de, 0.02 + de};
  const double offsets[] = {0.0, 0.07, -0.05};
  for (int k = 0; k < 3; ++k) {
    const double x = offsets[k];
    os << "ta_" << k << "\n1.0 1.0 1.0\n" << energies[k] << " 0.0\n"
       << "3.301 0.0 0.0\n0.0 3.301 0.0\n0.0 0.0 6.602\n"
       << "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
       << "Ta " << x << " 0.0 0.0  " << (k == 1 ? force : 0.0)
       << " 0.0 0.0\n"
       << "Ta " << 1.6505 + x << " 1.6505 1.6505  0.0 0.0 0.0\n"
       << "Ta " << x << " 0.0 3.301  0.0 0.0 0.0\n"
       << "Ta " << 1.6505 + x << " 1.6505 4.9515  0.0 0.0 0.0\n\n";
  }
}

/* The Logger at LogLevel::WARNING for a scope (its WARNING lines are
 * printed), its level restored after. */
struct LoggerAtWarning {
  tadah::core::LogLevel old = tadah::core::Logger::instance().getLogLevel();
  LoggerAtWarning() {
    tadah::core::Logger::instance().setLogLevel(
        tadah::core::LogLevel::WARNING);
  }
  ~LoggerAtWarning() { tadah::core::Logger::instance().setLogLevel(old); }
};

/* The tokens of the line of @p key in the potential file @p p. */
std::vector<std::string> pot_line(const fs::path &p, const std::string &key) {
  std::ifstream in(p);
  for (std::string line; std::getline(in, line);) {
    std::istringstream ls(line);
    std::string k;
    if (!(ls >> k) || k != key) continue;
    std::vector<std::string> tok;
    for (std::string t; ls >> t;) tok.push_back(t);
    return tok;
  }
  return {};
}

}  // namespace

/* Pins: a training whose FIXINDEX and FIXWEIGHT pin every weight fits none
 * (the regressor is skipped: MODELS M_BLR_Train, every column fixed), and
 * TrainEngine::run says so in a WARNING, naming the potentials that pin
 * every weight and what to delete: "tadah train: FIXINDEX and FIXWEIGHT pin
 * every weight (all 2 of them), so the fit changes none: the WEIGHTS of the
 * potential written are the FIXWEIGHT values; without both lines the
 * weights are fitted to the DBFILE data."
 * (before the fix of its wording: "...: to fit the weights to the DBFILE
 * data, delete both lines from the training configuration ...") -- the
 * Ta pair potential of the case above with a DBFILE of three bcc Ta
 * structures:
 *   - M_BLR BF_Linear, FIXINDEX 1-2, FIXWEIGHT 0.25 -0.5: the WARNING, once,
 *     and pot2.tadah has WEIGHTS 0.25 -0.5;
 *   - M_KRR Kern_RBF 1 (SBASIS 4), FIXINDEX 1-4: the WARNING with "all 4 of
 *     them";
 *   - M_BLR with FIXINDEX 1 alone (FIXWEIGHT 0.25), which fits weight 2: no
 *     such WARNING.
 * Not a refusal: such a fit can be deliberate.
 * Before the fix: no WARNING: tadah train exited 0 with the input weights
 * and said nothing (a run before the fix: a potential with FIXINDEX 1-171,
 * retrained on eos_bcc.tadahdb, WEIGHTS byte-identical). */
TEST_CASE("TrainEngine::run warns when FIXINDEX pins every weight, so the "
          "fit changes none",
          "[train][potential_content][fixindex]") {
  tadah::core::PeriodicTable::initialize();
  const auto warning = [](std::size_t k) {
    return "tadah train: FIXINDEX and FIXWEIGHT pin every weight (all " +
           std::to_string(k) +
           " of them), so the fit changes none: the WEIGHTS of the potential "
           "written are the FIXWEIGHT values; without both lines the "
           "weights are fitted to the DBFILE data.";
  };
  const std::string head = "FIXINDEX and FIXWEIGHT pin every weight";
  struct Case {
    const char *model;
    const char *fixindex;
    const char *fixweight;
    std::size_t pinned_all;  // 0: not every weight
  };
  for (const Case &cs : {Case{"M_BLR BF_Linear", "1-2", "0.25 -0.5", 2},
                         Case{"M_KRR Kern_RBF 1", "1-4",
                              "0.25 -0.5 0.125 0.0625", 4},
                         Case{"M_BLR BF_Linear", "1", "0.25", 0}})
    DYNAMIC_SECTION(cs.model << ", FIXINDEX " << cs.fixindex) {
      ScratchCwd cwd;
      LoggerAtWarning at_warning;
      write_ta_dataset(cwd.dir / "db.tadah");
      Context c = potential_context(cs.model);
      c.add("DBFILE", (cwd.dir / "db.tadah").string());
      c.add("FIXINDEX", cs.fixindex);
      c.add("FIXWEIGHT", cs.fixweight);
      c.add("OUTFILE", "pot2.tadah");
      std::string printed;
      const std::string what = train_error(c, printed);
      INFO("thrown: " << what << "\nprinted:\n" << printed);
      REQUIRE(what.empty());
      REQUIRE(fs::exists("pot2.tadah"));
      if (cs.pinned_all) {
        CHECK(printed.find("WARNING: " + warning(cs.pinned_all)) !=
              std::string::npos);
        CHECK(printed.find(head) == printed.rfind(head));
        std::istringstream fw(cs.fixweight);
        std::vector<std::string> pins;
        for (std::string t; fw >> t;) pins.push_back(t);
        const std::vector<std::string> w = pot_line("pot2.tadah", "WEIGHTS");
        REQUIRE(w.size() == pins.size());
        for (std::size_t i = 0; i < w.size(); ++i)
          CHECK(std::stod(w[i]) == std::stod(pins[i]));
      } else {
        CHECK(printed.find(head) == std::string::npos);
      }
    }
}

namespace {

/* The opening and end lines of the training record of a potential file.
 * The opening line said "(not read by tadah)" before it was corrected:
 * tadah hpo reads the block, to print its balance table. */
const std::string kRecordOpen =
    "# --- training record (no key is read from it) ---";
const std::string kRecordEnd = "# --- end of training record ---";

std::string slurp(const fs::path &p) {
  std::ifstream in(p);
  return std::string(std::istreambuf_iterator<char>(in),
                     std::istreambuf_iterator<char>());
}

std::vector<std::string> file_lines(const fs::path &p) {
  std::ifstream in(p);
  std::vector<std::string> lines;
  for (std::string l; std::getline(in, l);) lines.push_back(l);
  return lines;
}

/* The training record of the potential file @p p as it is written: the
 * index of its opening line (found), of its end line (closed), and the
 * lines between them without their leading "# ": those of its keys
 * (lines), then the balance table of the fit, from its "Fit balance:" line
 * on (balance; fit_balance.h), which every potential of tadah train ends
 * its record with. */
struct Record {
  bool found = false, closed = false;
  std::size_t open = 0, end = 0;
  std::vector<std::string> lines;
  std::vector<std::string> balance;
};
Record read_record(const fs::path &p) {
  Record r;
  const std::vector<std::string> lines = file_lines(p);
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (!r.found) {
      if (lines[i] == kRecordOpen) {
        r.found = true;
        r.open = i;
      }
      continue;
    }
    if (lines[i] == kRecordEnd) {
      r.closed = true;
      r.end = i;
      break;
    }
    const std::string line =
        lines[i].rfind("# ", 0) == 0 ? lines[i].substr(2) : lines[i];
    if (!r.balance.empty() || line.rfind("Fit balance:", 0) == 0)
      r.balance.push_back(line);
    else
      r.lines.push_back(line);
  }
  return r;
}

/* The index of the first line of @p p after its format line (its first
 * line, POTENTIAL_FORMAT 1) that is neither blank nor a comment: the first
 * key line of the model. */
std::size_t first_key_line(const fs::path &p) {
  const std::vector<std::string> lines = file_lines(p);
  for (std::size_t i = 1; i < lines.size(); ++i) {
    std::istringstream ls(lines[i]);
    std::string k;
    if ((ls >> k) && k[0] != '#') return i;
  }
  return lines.size();
}

/* @p p without the lines of its training record (opening and end lines
 * included). */
std::string without_record(const fs::path &p) {
  std::string out;
  bool in_block = false;
  for (const std::string &l : file_lines(p)) {
    if (l == kRecordOpen) in_block = true;
    if (!in_block) out += l + "\n";
    if (l == kRecordEnd) in_block = false;
  }
  return out;
}

/* The keys a potential keeps only in its training record. */
const char *const kRecordKeys[] = {"DBFILE",  "VALIDATION", "HPOTARGET",
                                   "VERBOSE", "NUMERIC",    "OUTFILE",
                                   "AUDIT",   "AUDIT_SAMPLE", "HEALTH_LOG"};

/* A FITMODE block of a retrain: @p run (lines directly in FITMODE), one
 * DATA block of "DBFILE @p dbfile" and @p stage (the lines of STAGE1; none:
 * no STAGE1 block). */
std::string fitmode_block(const std::string &dbfile,
                          const std::string &run = "",
                          const std::string &stage = "") {
  return "FITMODE\n" + run + "    DATA\n        DBFILE " + dbfile +
         "\n    ENDDATA\n" +
         (stage.empty() ? std::string()
                        : "    STAGE1\n" + stage + "    ENDSTAGE1\n") +
         "ENDFITMODE\n";
}

/* The training record, up to its balance table, of a fit of
 * fitmode_block(@p dbfile) with the output @p outfile (-o): the completed
 * block, every other setting at its default. */
std::vector<std::string> default_block_record(const std::string &dbfile,
                                              const std::string &outfile) {
  return {"FITMODE",
          "    STRATEGY SINGLE",
          "    VERBOSE 1",
          "    NUMERIC 18",
          "    OUTFILE " + outfile,
          "    AUDIT off",
          "    AUDIT_SAMPLE 256",
          "    ESHIFT_ATOM false",
          "    ESHIFT_DBATOM false",
          "    DATA",
          "        DBFILE " + dbfile,
          "        WDBFILE 1",
          "        ZERO_COM_FORCE false",
          "    ENDDATA",
          "    STAGE1",
          "        FIT LINEAR",
          "        OBJECTIVE",
          "            FORM SUM",
          "            ENERGY true",
          "            FORCE false",
          "            STRESS false",
          "            ESIGMA 1",
          "            FSIGMA 0.1 0",
          "            SSIGMA 0.5 0",
          "            ENORM ATOM",
          "            LAMBDA 0",
          "            ALPHA 1.0",
          "            BETA 1.0",
          "        ENDOBJECTIVE",
          "        SOLVER",
          "            LIB TADAH",
          "            ALGO SVD",
          "            RANK_TOL 1e-8",
          "        ENDSOLVER",
          "    ENDSTAGE1",
          "ENDFITMODE"};
}

}  // namespace

/* Pins: TrainEngine::run of an M_BLR BF_Linear Ta pair potential whose
 * configuration sets every key a potential leaves out of its key lines --
 * DBFILE ./db1.tadah ./db2.tadah (two datasets), VALIDATION config.val,
 * HPOTARGET config.hpo (a best_pot.tadah of an earlier version used as the
 * configuration had them), VERBOSE 0, NUMERIC 9, OUTFILE pot.tadah, AUDIT
 * off, AUDIT_SAMPLE 64, HEALTH_LOG full -- writes
 * pot.tadah whose first line is the format line POTENTIAL_FORMAT 1 and whose
 * second line opens its training record ("# --- training
 * record (no key is read from it) ---"), then one "# KEY values" line per key
 * in that order with the values as the configuration has them (./db1.tadah
 * not normalised; under NUMERIC 9, which governs the key lines only), then
 * "# --- end of training record ---", before the first key line; no key
 * line of any of the nine; and the file parses (CoreUserConfigParser, the
 * reader of tadah predict, tadah train -c, tadah hpo -c and pair_style
 * tadah) to the same context, key by key, as the file without the block,
 * with none of the nine keys. (UNCERTAINTY, a key of the record until it
 * was retired, is no key a Context stores.)
 * Before the fix: no training record: the ten keys were dropped from the
 * potential.
 * Before the format line: the first line opened the training record.
 * Before the opening line was corrected: it read
 * "# --- training record (not read by tadah) ---", so no opening line is
 * found and the REQUIRE stops the case.
 * Before the fix that reads no ESHIFT_ATOM, ESHIFT_DBATOM or UNCERTAINTY
 * line of a potential: the potential's UNCERTAINTY false was read as the
 * run's and the record listed "UNCERTAINTY false" after "HPOTARGET
 * config.hpo". */
TEST_CASE("TrainEngine::run records the run's DBFILE and run inputs in the "
          "potential's training record, as written",
          "[train][potential_content][training_record]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;  // VERBOSE 0 below sets the level: restored
  write_ta_dataset(cwd.dir / "db1.tadah");
  write_ta_dataset(cwd.dir / "db2.tadah", 0.01);
  Context c = potential_context("M_BLR BF_Linear");
  c.add("DBFILE", "./db1.tadah");
  c.add("DBFILE", "./db2.tadah");
  c.add("VALIDATION", "config.val");
  // This test is about the key HPOTARGET: the training record lists it as
  // written. It runs no search.
  c.add("HPOTARGET", "config.hpo");
  c.add("VERBOSE", 0);
  c.add("NUMERIC", 9);
  c.add("OUTFILE", "pot.tadah");
  c.add("AUDIT", "off");
  c.add("AUDIT_SAMPLE", 64);
  c.add("HEALTH_LOG", "full");
  std::string printed;
  const std::string what = train_error(c, printed);
  INFO("thrown: " << what << "\nprinted:\n" << printed);
  REQUIRE(what.empty());
  INFO("pot.tadah:\n" << slurp("pot.tadah"));
  const Record r = read_record("pot.tadah");
  REQUIRE(r.found);
  REQUIRE(r.closed);
  CHECK(file_lines("pot.tadah").front() == "POTENTIAL_FORMAT 1");
  CHECK(r.open == 1u);
  CHECK(r.end < first_key_line("pot.tadah"));
  CHECK(r.lines == std::vector<std::string>{
                       "DBFILE ./db1.tadah ./db2.tadah",
                       "VALIDATION config.val", "HPOTARGET config.hpo",
                       "VERBOSE 0", "NUMERIC 9", "OUTFILE pot.tadah",
                       "AUDIT off", "AUDIT_SAMPLE 64", "HEALTH_LOG full"});
  // After the keys, the balance table of the fit of the two datasets: its
  // first line, the error scale of the energies, the column header, the
  // energy rows of both datasets and of each, and the prior's row
  // (fit_balance.h).
  REQUIRE(r.balance.size() == 7);
  CHECK(r.balance[0].rfind("Fit balance: LAMBDA 0; ", 0) == 0);
  CHECK(r.balance[1].rfind("  error scales: ESIGMA ", 0) == 0);
  CHECK(r.balance[3].rfind("  energy    all ", 0) == 0);
  CHECK(r.balance[4].rfind("  energy    1 ", 0) == 0);
  CHECK(r.balance[5].rfind("  energy    2 ", 0) == 0);
  CHECK(r.balance[6].rfind("  prior ", 0) == 0);
  for (const char *key : kRecordKeys) {
    INFO("key " << key);
    CHECK(pot_line("pot.tadah", key).empty());
  }
  CHECK(pot_line("pot.tadah", "WEIGHTS").size() == 2u);
  const Context back = tadah::core::CoreUserConfigParser().parse("pot.tadah");
  for (const char *key : kRecordKeys) {
    INFO("read back: key " << key);
    CHECK_FALSE(back.has_stored(key));
  }
  std::ofstream("bare.tadah") << without_record("pot.tadah");
  const Context bare = tadah::core::CoreUserConfigParser().parse("bare.tadah");
  CHECK(back.storage_snapshot() == bare.storage_snapshot());
}

/* Pins: a retrain from a potential -- pot1.tadah, trained on db1.tadah
 * (its record: DBFILE db1.tadah, OUTFILE pot1.tadah), parsed as the
 * configuration (no DBFILE: its record is a comment) with DBFILE db2.tadah
 * and OUTFILE pot2.tadah added -- writes pot2.tadah whose record is that
 * of the retrain: "DBFILE db2.tadah" and "OUTFILE pot2.tadah", and no
 * db1.tadah anywhere in the file (the old record is not kept); its WEIGHTS
 * are those of a fit of db2.tadah from the configuration pot1.tadah was
 * trained with (pot3.tadah), token for token: the retrain fits its own
 * DBFILE only.
 * Before the fix: neither potential has a training record: the check of
 * pot1.tadah's record fails, and the REQUIRE of pot2.tadah's stops the case
 * before the WEIGHTS comparison.
 * Before the opening line was corrected: the
 * same, the opening line being "# --- training record (not read by tadah)
 * ---". */
TEST_CASE("A retrain from a potential records the retrain's DBFILE, not "
          "the one of the potential",
          "[train][potential_content][training_record]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db1.tadah");
  write_ta_dataset(cwd.dir / "db2.tadah", 0.01);
  std::string printed;
  {
    Context c1 = potential_context("M_BLR BF_Linear");
    c1.add("DBFILE", "db1.tadah");
    c1.add("OUTFILE", "pot1.tadah");
    const std::string what = train_error(c1, printed);
    INFO("pot1: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
  }
  INFO("pot1.tadah:\n" << slurp("pot1.tadah"));
  CHECK(read_record("pot1.tadah").lines ==
        std::vector<std::string>{"DBFILE db1.tadah", "OUTFILE pot1.tadah"});
  {
    Context c2 = tadah::core::CoreUserConfigParser().parse("pot1.tadah");
    REQUIRE_FALSE(c2.has_stored("DBFILE"));
    c2.add("DBFILE", "db2.tadah");
    c2.add("OUTFILE", "pot2.tadah");
    const std::string what = train_error(c2, printed);
    INFO("pot2: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
  }
  {
    Context c3 = potential_context("M_BLR BF_Linear");
    c3.add("DBFILE", "db2.tadah");
    c3.add("OUTFILE", "pot3.tadah");
    const std::string what = train_error(c3, printed);
    INFO("pot3: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
  }
  INFO("pot2.tadah:\n" << slurp("pot2.tadah"));
  const Record r = read_record("pot2.tadah");
  REQUIRE(r.found);
  CHECK(r.closed);
  CHECK(r.lines ==
        std::vector<std::string>{"DBFILE db2.tadah", "OUTFILE pot2.tadah"});
  CHECK(slurp("pot2.tadah").find("db1.tadah") == std::string::npos);
  REQUIRE(pot_line("pot2.tadah", "WEIGHTS").size() == 2u);
  CHECK(pot_line("pot2.tadah", "WEIGHTS") == pot_line("pot3.tadah", "WEIGHTS"));
}

/* ---- the keys that prepared the training data: a potential's key lines
 * are what is needed to use the model (the model keys, the resolved ESHIFT
 * and LSCALE); EFILTER, FFILTER, ESHIFT_ATOM, ESHIFT_DBATOM, ZERO_COM_FORCE
 * and WDBFILE are written into its training record. */

namespace {

/* The keys that prepared the training data, in the order their transforms
 * apply (apply_load_transforms) and the training record lists them. */
const char *const kDatasetKeys[] = {"EFILTER",        "FFILTER",
                                    "ESHIFT_ATOM",    "ESHIFT_DBATOM",
                                    "ZERO_COM_FORCE", "WDBFILE"};

/* potential_context(@p model) without its WEIGHTS: a training
 * configuration, not a potential. */
Context training_context_of(const std::string &model) {
  Context c = potential_context(model);
  c.remove("WEIGHTS");
  return c;
}

using KV = std::unordered_map<std::string, std::vector<std::string>>;

/* What TaskFactory gets from the command line: the task @p task (the
 * blueprint name, "TRAIN") and its options keyed by the blueprint's
 * lower-case key names ({"config", {"retrain.train"}}). */
struct CommandInput : tadah::mlip::ITaskInput {
  std::string task;
  KV kv;
  CommandInput(std::string t, KV k) : task(std::move(t)), kv(std::move(k)) {}
  std::string getTaskName() const override { return task; }
  KV getKeyValueData() const override { return kv; }
};

/* What TaskFactory, and the run of each task it makes
 * (tadah_tests::run_plain_fit()), throw for @p input, "" when they do not
 * throw; std::cout goes to @p printed. */
std::string train_input_error(const tadah::mlip::ITaskInput &input,
                              std::string &printed) {
  std::ostringstream captured;
  std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
  std::string what;
  try {
    std::vector<Task> tasks =
        tadah::mlip::TaskFactory().createTasksFromInput(input);
    for (Task &t : tasks) tadah_tests::run_plain_fit(t);
  } catch (const std::exception &e) {
    what = e.what();
  }
  std::cout.rdbuf(old_buf);
  printed = captured.str();
  return what;
}

/* Writes @p c to @p path as the key lines of a potential file, every key
 * it stores, without the format line: a training configuration, or a
 * potential of an earlier release when @p c holds WEIGHTS. */
void write_pot_file(const fs::path &path, const Context &c) {
  std::ofstream os(path);
  c.write_key_lines(os, 18);
}

}  // namespace

/* Pins: TrainEngine::run of a training configuration (the Ta pair keys,
 * M_BLR BF_Linear, no WEIGHTS) with DBFILE db1.tadah db2.tadah and every
 * key that prepares the training data -- EFILTER -1 1 and FFILTER 100
 * (which keep every structure), ESHIFT_DBATOM true, ZERO_COM_FORCE true,
 * WDBFILE 1 0.5 -- writes pot.tadah whose training record is "DBFILE
 * db1.tadah db2.tadah", then those keys as the configuration has them, in
 * that order, then "OUTFILE pot.tadah"; no key line of any of them (nor of
 * the retired EWEIGHT_TEMP and WDBFILE_AUTO, which the record listed until
 * they were retired); and the ESHIFT line of the shift
 * ESHIFT_DBATOM resolved (one value, not 0: the energies are not 0), the
 * model's energy reference, a key line.
 * Before the fix: the eight were key lines of the potential and the record
 * listed DBFILE and OUTFILE alone, after the opening line "# --- training
 * record (not read by tadah) ---": REQUIRE(r.found) stops the case. */
TEST_CASE("TrainEngine::run writes the keys that prepared the training data "
          "into the training record, and the ESHIFT they resolved as a key "
          "line",
          "[train][potential_content][training_record][dataset_keys]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db1.tadah", -1.0);
  write_ta_dataset(cwd.dir / "db2.tadah", -0.99);
  Context c = training_context_of("M_BLR BF_Linear");
  c.add("DBFILE", "db1.tadah");
  c.add("DBFILE", "db2.tadah");
  c.add("EFILTER", "-1");
  c.add("EFILTER", "1");
  c.add("FFILTER", "100");
  c.add("ESHIFT_DBATOM", "true");
  c.add("ZERO_COM_FORCE", "true");
  c.add("WDBFILE", "1");
  c.add("WDBFILE", "0.5");
  c.add("OUTFILE", "pot.tadah");
  std::string printed;
  const std::string what = train_error(c, printed);
  INFO("thrown: " << what << "\nprinted:\n" << printed);
  REQUIRE(what.empty());
  INFO("pot.tadah:\n" << slurp("pot.tadah"));
  const Record r = read_record("pot.tadah");
  REQUIRE(r.found);
  CHECK(r.closed);
  CHECK(r.lines == std::vector<std::string>{
                       "DBFILE db1.tadah db2.tadah", "EFILTER -1 1",
                       "FFILTER 100", "ESHIFT_DBATOM true",
                       "ZERO_COM_FORCE true", "WDBFILE 1 0.5",
                       "OUTFILE pot.tadah"});
  for (const char *key : kDatasetKeys) {
    INFO("key " << key);
    CHECK(pot_line("pot.tadah", key).empty());
  }
  const std::vector<std::string> eshift = pot_line("pot.tadah", "ESHIFT");
  REQUIRE(eshift.size() == 2u);
  CHECK(eshift[0] == "Ta");
  CHECK(std::stod(eshift[1]) != 0.0);
  CHECK(pot_line("pot.tadah", "WEIGHTS").size() == 2u);
}

/* Pins: TrainEngine::run of a potential used as the configuration whose
 * key lines include the keys that prepared the data of its own fit, as a
 * potential of an earlier version has them -- the Ta pair potential
 * (WEIGHTS 0.25 -0.5) with ESHIFT 0.001, ESHIFT_DBATOM true, EFILTER 5 6
 * (it would drop every structure of the retrain: E/N is about -0.25 eV),
 * FFILTER 50, WDBFILE 1 1 (two values: the retrain has one dataset) and
 * ZERO_COM_FORCE false -- and the DBFILE db.tadah of a retrain: none of
 * them applies to the retrain (until EWEIGHT_TEMP and WDBFILE_AUTO were
 * retired, the case had their lines too):
 *   - without a KeyProvenance (every key the configuration's): the retrain
 *     trains (no "WDBFILE size" refusal, no structure dropped), prints the
 *     WARNING "tadah train: the configuration is a potential (it has
 *     WEIGHTS): its EFILTER 5 6, FFILTER 50, ESHIFT_DBATOM true and WDBFILE 1
 *     1 prepared the training data of the fit that wrote it, not of this run,
 *     and are ignored (tadah keeps such keys in a potential's training
 *     record, not as key lines). This run takes its own EFILTER, FFILTER,
 *     ESHIFT_DBATOM or WDBFILE from --efilter, --ffilter, --eshift-dbatom or
 *     --wdbfile on the command line. The ESHIFT of the configuration, the
 *     energy reference of the model, overrules ESHIFT_ATOM and ESHIFT_DBATOM:
 *     ESHIFT is derived from the data of this run when the ESHIFT line is
 *     deleted and the run is given one of them (the Training page of the
 *     documentation, Retraining from a potential)." (ZERO_COM_FORCE false,
 *     its default, changes nothing and is not named), and no "Multiple ESHIFT
 *     sources" WARNING; pot2.tadah has the potential's ESHIFT 0.001, a
 *     training record of DBFILE and OUTFILE alone, and the WEIGHTS of a
 *     training configuration of the same keys without them (pot3.tadah),
 *     token for token;
 *   - `tadah train -c retrain.train --wdbfile 2` (TaskFactory and
 *     TrainEngine::run), retrain.train being that potential as a file: the
 *     command line's WDBFILE 2 applies to the retrain and is recorded
 *     ("WDBFILE 2" after "DBFILE db.tadah" in pot2.tadah's record), the
 *     file's other dataset keys are not read, and the WARNING is "tadah
 *     train: the configuration file retrain.train is a potential (it has
 *     WEIGHTS): its EFILTER 5 6, FFILTER 50 and ESHIFT_DBATOM true prepared
 *     the training data of the fit that wrote it, not of this run, and are
 *     ignored (tadah keeps such keys in a potential's training record, not as
 *     key lines). This run takes its own EFILTER, FFILTER or ESHIFT_DBATOM
 *     from --efilter, --ffilter or --eshift-dbatom on the command line, or
 *     from an EFILTER, FFILTER or ESHIFT_DBATOM line in a configuration file
 *     that includes the potential with CONFIG. The ESHIFT of the
 *     configuration, ..." (no WDBFILE: the run gives its own). Each -c run of
 *     a file with WEIGHTS gives its output file with -o (the potN.tadah
 *     named): a potential's OUTFILE line is not read (before the fix that
 *     reads no run setting of a potential the copies had an OUTFILE line
 *     instead).
 * Before the fix: the potential's keys applied to the retrain: EFILTER 5 6
 * dropped every structure, the WARNING "Multiple ESHIFT sources set;
 * precedence: explicit > ATOM > DBATOM." was printed, and TrainEngine::run
 * threw "ESHIFT size (1) does not match number of unique elements (0)."
 * (no structure left, so no element for the ESHIFT value; the WDBFILE 1 1
 * of two values for one dataset, applied later, was not reached): the
 * REQUIRE stops each section.
 * Before the run's own dataset keys of a configuration that includes a
 * potential applied: the second section built
 * the KeyProvenance by hand, and the WARNING's advice was "Give --efilter
 * or --eweight-temp on the command line to apply one to this run.", which
 * named no line of the configuration file: the check of the WARNING
 * fails.
 * Before the fix that reads no ESHIFT_ATOM, ESHIFT_DBATOM or UNCERTAINTY
 * line of a potential (the toggles were skipped only beside the potential's
 * ESHIFT): the advice named neither toggle among the
 * keys the run can give ("Give --efilter, --eweight-temp or --wdbfile on
 * the command line ...") and ended "The potential's ESHIFT, the energy
 * reference of the model, is used: to derive ESHIFT from the data of this
 * run, delete the ESHIFT line and set ESHIFT_ATOM or ESHIFT_DBATOM", which
 * a toggle set in the copy of the potential no longer follows: both
 * WARNING checks fail.
 * Before the fix that states the advice in the impersonal voice: it read
 * "Give --efilter, --ffilter, --eshift-dbatom or --wdbfile on the command
 * line to apply one to this run." and "... to derive ESHIFT from the data
 * of this run, delete the ESHIFT line and give the run one of them": both
 * WARNING checks fail. */
TEST_CASE("The plain fit of a potential used as the configuration "
          "ignores the keys that prepared its own training data",
          "[train][potential_content][retrain][dataset_keys]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0);
  Context older = potential_context("M_BLR BF_Linear");
  older.add("ESHIFT", "0.001");
  older.add("ESHIFT_DBATOM", "true");
  older.add("EFILTER", "5");
  older.add("EFILTER", "6");
  older.add("FFILTER", "50");
  older.add("WDBFILE", "1");
  older.add("WDBFILE", "1");
  older.add("ZERO_COM_FORCE", "false");
  older.add("DBFILE", "db.tadah");
  older.add("OUTFILE", "pot2.tadah");
  std::string printed;
  SECTION("no KeyProvenance") {
    {
      Context c3 = training_context_of("M_BLR BF_Linear");
      c3.add("ESHIFT", "0.001");
      c3.add("DBFILE", "db.tadah");
      c3.add("OUTFILE", "pot3.tadah");
      const std::string what = train_error(c3, printed);
      INFO("pot3: thrown: " << what << "\nprinted:\n" << printed);
      REQUIRE(what.empty());
    }
    const std::string what = train_error(older, printed);
    INFO("pot2: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find(
              "WARNING: tadah train: the configuration is a potential (it has "
              "WEIGHTS): its EFILTER 5 6, FFILTER 50, ESHIFT_DBATOM true and "
              "WDBFILE 1 1 prepared the training data of the fit that wrote "
              "it, not of this run, and are ignored (tadah keeps such keys in "
              "a potential's training record, not as key lines). This run "
              "takes its own EFILTER, FFILTER, ESHIFT_DBATOM or WDBFILE from "
              "--efilter, --ffilter, --eshift-dbatom or --wdbfile on the "
              "command line. The ESHIFT of the configuration, the energy "
              "reference of the model, overrules ESHIFT_ATOM and "
              "ESHIFT_DBATOM: ESHIFT is derived from the data of this run "
              "when the ESHIFT line is deleted and the run is given one of "
              "them (the Training page of the documentation, Retraining from "
              "a potential).") != std::string::npos);
    CHECK(printed.find("Multiple ESHIFT sources") == std::string::npos);
    INFO("pot2.tadah:\n" << slurp("pot2.tadah"));
    const std::vector<std::string> eshift = pot_line("pot2.tadah", "ESHIFT");
    REQUIRE(eshift.size() == 2u);
    CHECK(eshift[0] == "Ta");
    CHECK(std::stod(eshift[1]) == 0.001);
    CHECK(read_record("pot2.tadah").lines ==
          std::vector<std::string>{"DBFILE db.tadah", "OUTFILE pot2.tadah"});
    REQUIRE(pot_line("pot2.tadah", "WEIGHTS").size() == 2u);
    CHECK(pot_line("pot2.tadah", "WEIGHTS") ==
          pot_line("pot3.tadah", "WEIGHTS"));
  }
  SECTION("WDBFILE on the command line") {
    write_pot_file("retrain.train", older);
    const CommandInput input("TRAIN", {{"config", {"retrain.train"}},
                                       {"wdbfile", {"2"}},
                                       {"outfile", {"pot2.tadah"}}});
    const std::string what = train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find(
              "WARNING: tadah train: the configuration file retrain.train is "
              "a potential (it has WEIGHTS): its EFILTER 5 6, FFILTER 50 and "
              "ESHIFT_DBATOM true prepared the training data of the fit that "
              "wrote it, not of this run, and are ignored (tadah keeps such "
              "keys in a potential's training record, not as key lines). This "
              "run takes its own EFILTER, FFILTER or ESHIFT_DBATOM from "
              "--efilter, --ffilter or --eshift-dbatom on the command line, "
              "or from an EFILTER, FFILTER or ESHIFT_DBATOM line in a "
              "configuration file that includes the potential with CONFIG. "
              "The ESHIFT of the configuration, the energy reference of the "
              "model, overrules ESHIFT_ATOM and ESHIFT_DBATOM: ESHIFT is "
              "derived from the data of this run when the ESHIFT line is "
              "deleted and the run is given one of them (the Training page of "
              "the documentation, Retraining from a "
              "potential).") != std::string::npos);
    CHECK(printed.find("WDBFILE 1 1") == std::string::npos);
    INFO("pot2.tadah:\n" << slurp("pot2.tadah"));
    CHECK(read_record("pot2.tadah").lines ==
          std::vector<std::string>{"DBFILE db.tadah", "WDBFILE 2",
                                   "OUTFILE pot2.tadah"});
    CHECK(pot_line("pot2.tadah", "WDBFILE").empty());
  }
}

/* Pins: the keys that prepared the training data that a run's own
 * configuration gives apply to a retrain from a potential it includes with
 * CONFIG, and are recorded; only the potential's lines of them are not
 * read. old.tadah is the Ta pair potential (WEIGHTS 0.25 -0.5) with the key
 * lines of an earlier version: ESHIFT 0.001, ESHIFT_DBATOM true, EFILTER 5
 * 6 (it would drop every structure: E/N is about -0.25 eV), FFILTER 50,
 * WDBFILE 1 1 and ZERO_COM_FORCE false (EWEIGHT_TEMP 300 and WDBFILE_AUTO
 * 0 too, until they were retired); db1.tadah,
 * db2.tadah and db3.tadah are three datasets (TaskFactory and
 * TrainEngine::run, as `tadah train -c` runs them):
 *   - `tadah train -c run.train`, run.train being "ZERO_COM_FORCE true",
 *     "CONFIG old.tadah", "DBFILE db1.tadah db2.tadah db3.tadah", "WDBFILE 1
 *     0.001 1", "EFILTER -1 1", "OUTFILE pot2.tadah": trains; pot2.tadah has
 *     the training record "DBFILE db1.tadah db2.tadah db3.tadah", "EFILTER -1
 *     1", "ZERO_COM_FORCE true", "WDBFILE 1 0.001 1", "OUTFILE pot2.tadah"
 *     (the line before CONFIG too: the potential's ZERO_COM_FORCE false does
 *     not replace it), the potential's ESHIFT 0.001, and the WEIGHTS of a
 *     training configuration of the same keys (pot3.tadah), token for token;
 *     the WARNING names the potential's lines the run does not give itself:
 *     "tadah train: old.tadah, which the configuration file run.train
 *     includes with CONFIG, is a potential (it has WEIGHTS): its FFILTER 50
 *     and ESHIFT_DBATOM true prepared the training data of the fit that wrote
 *     it, not of this run, and are ignored (tadah keeps such keys in a
 *     potential's training record, not as key lines). This run takes its own
 *     FFILTER or ESHIFT_DBATOM from --ffilter or --eshift-dbatom on the
 *     command line, or from an FFILTER or ESHIFT_DBATOM line in run.train.
 *     The ESHIFT of the configuration, the energy reference of the model,
 *     overrules ESHIFT_ATOM and ESHIFT_DBATOM: ... (the Training page of the
 *     documentation, Retraining from a potential)."; no "Multiple ESHIFT
 *     sources";
 *   - `tadah train -c none.train` with none of them ("CONFIG old.tadah",
 *     "DBFILE db1.tadah", "OUTFILE pot4.tadah": WDBFILE 1 1 has two values
 *     for its one dataset): trains, and the WARNING names EFILTER 5 6,
 *     FFILTER 50, ESHIFT_DBATOM true and WDBFILE 1 1, with "This run takes
 *     its own EFILTER, FFILTER, ESHIFT_DBATOM or WDBFILE from --efilter,
 *     --ffilter, --eshift-dbatom or --wdbfile on the command line, or from an
 *     EFILTER, FFILTER, ESHIFT_DBATOM or WDBFILE line in none.train.";
 *   - `tadah train -c outer.train`, outer.train being "CONFIG old.tadah",
 *     "DBFILE db1.tadah db2.tadah db3.tadah", "WDBFILE 1 0.001 1", "OUTFILE
 *     pot5.tadah": pot5.tadah's record is "DBFILE db1.tadah db2.tadah
 *     db3.tadah", "WDBFILE 1 0.001 1", "OUTFILE pot5.tadah", and the WARNING
 *     "tadah train: old.tadah, which the configuration file outer.train
 *     includes with CONFIG, is a potential (it has WEIGHTS): its EFILTER 5 6,
 *     FFILTER 50 and ESHIFT_DBATOM true prepared ... This run takes its own
 *     EFILTER, FFILTER or ESHIFT_DBATOM from --efilter, --ffilter or
 *     --eshift-dbatom on the command line, or from an EFILTER, FFILTER or
 *     ESHIFT_DBATOM line in outer.train. ...".
 * Before the fix: the CONFIG include mixed the potential's lines with the
 * run's, and the run's keys of a configuration with WEIGHTS that were not
 * command-line options were removed with the potential's: the WDBFILE of
 * outer.train was 1 1 1 0.001 1 (the run's values after the potential's)
 * and was removed with the WARNING "the configuration file outer.train is
 * a potential ...": the record has no WDBFILE, and the checks fail.
 * Before the fix that reads no ESHIFT_ATOM, ESHIFT_DBATOM or UNCERTAINTY
 * line of a potential: the advice did not name ESHIFT_DBATOM among the
 * keys the run can give ("Give --efilter or --eweight-temp ...") and ended
 * "The potential's ESHIFT, the energy reference of the model, is used: to
 * derive ESHIFT from the data of this run, delete the ESHIFT line and set
 * ESHIFT_ATOM or ESHIFT_DBATOM": the WARNING checks fail.
 * Before the fix that states the advice in the impersonal voice: it read
 * "Give --ffilter or --eshift-dbatom on the command line, or an FFILTER or
 * ESHIFT_DBATOM line in run.train, to apply one to this run." and "... to
 * derive ESHIFT from the data of this run, delete the ESHIFT line and give
 * the run one of them": the WARNING checks fail. */
TEST_CASE("A retrain from a potential included with CONFIG applies the "
          "run's own keys that prepare the training data",
          "[train][potential_content][retrain][dataset_keys]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db1.tadah", -1.0);
  write_ta_dataset(cwd.dir / "db2.tadah", -0.99);
  write_ta_dataset(cwd.dir / "db3.tadah", -0.98);
  Context older = potential_context("M_BLR BF_Linear");
  older.add("ESHIFT", "0.001");
  older.add("ESHIFT_DBATOM", "true");
  older.add("EFILTER", "5");
  older.add("EFILTER", "6");
  older.add("FFILTER", "50");
  older.add("WDBFILE", "1");
  older.add("WDBFILE", "1");
  older.add("ZERO_COM_FORCE", "false");
  write_pot_file("old.tadah", older);
  const std::string datasets = "db1.tadah db2.tadah db3.tadah";
  const std::string eshift_advice =
      " The ESHIFT of the configuration, the energy reference of the model, "
      "overrules ESHIFT_ATOM and ESHIFT_DBATOM: ESHIFT is derived from the "
      "data of this run when the ESHIFT line is deleted and the run is given "
      "one of them (the Training page of the documentation, Retraining from a "
      "potential).";
  std::string printed;
  SECTION("the configuration file's keys, after and before the CONFIG "
          "line") {
    std::ofstream("run.train") << "ZERO_COM_FORCE true\n"
                                  "CONFIG old.tadah\n"
                                  "DBFILE " << datasets << "\n"
                                  "WDBFILE 1 0.001 1\n"
                                  "EFILTER -1 1\n"
                                  "OUTFILE pot2.tadah\n";
    const CommandInput input("TRAIN", {{"config", {"run.train"}}});
    const std::string what = train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    INFO("pot2.tadah:\n" << slurp("pot2.tadah"));
    CHECK(read_record("pot2.tadah").lines ==
          std::vector<std::string>{"DBFILE " + datasets, "EFILTER -1 1",
                                   "ZERO_COM_FORCE true",
                                   "WDBFILE 1 0.001 1",
                                   "OUTFILE pot2.tadah"});
    const std::vector<std::string> eshift = pot_line("pot2.tadah", "ESHIFT");
    REQUIRE(eshift.size() == 2u);
    CHECK(eshift[0] == "Ta");
    CHECK(std::stod(eshift[1]) == 0.001);
    CHECK(printed.find(
              "WARNING: tadah train: old.tadah, which the configuration file "
              "run.train includes with CONFIG, is a potential (it has "
              "WEIGHTS): its FFILTER 50 and ESHIFT_DBATOM true prepared the "
              "training data of the fit that wrote it, not of this run, and "
              "are ignored (tadah keeps such keys in a potential's training "
              "record, not as key lines). This run takes its own FFILTER or "
              "ESHIFT_DBATOM from --ffilter or --eshift-dbatom on the command "
              "line, or from an FFILTER or ESHIFT_DBATOM "
              "line in run.train." + eshift_advice) !=
          std::string::npos);
    CHECK(printed.find("Multiple ESHIFT sources") == std::string::npos);
    Context c3 = training_context_of("M_BLR BF_Linear");
    c3.add("ESHIFT", "0.001");
    for (const char *db : {"db1.tadah", "db2.tadah", "db3.tadah"})
      c3.add("DBFILE", db);
    c3.add("WDBFILE", "1 0.001 1");
    c3.add("EFILTER", "-1 1");
    c3.add("ZERO_COM_FORCE", "true");
    c3.add("OUTFILE", "pot3.tadah");
    const std::string what3 = train_error(c3, printed);
    INFO("pot3: thrown: " << what3 << "\nprinted:\n" << printed);
    REQUIRE(what3.empty());
    REQUIRE(pot_line("pot2.tadah", "WEIGHTS").size() == 2u);
    CHECK(pot_line("pot2.tadah", "WEIGHTS") ==
          pot_line("pot3.tadah", "WEIGHTS"));
  }
  SECTION("a configuration file without such keys of its own") {
    std::ofstream("none.train") << "CONFIG old.tadah\n"
                                   "DBFILE db1.tadah\n"
                                   "OUTFILE pot4.tadah\n";
    const CommandInput input("TRAIN", {{"config", {"none.train"}}});
    const std::string what = train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find(
              "WARNING: tadah train: old.tadah, which the configuration file "
              "none.train includes with CONFIG, is a potential (it has "
              "WEIGHTS): its EFILTER 5 6, FFILTER 50, ESHIFT_DBATOM true and "
              "WDBFILE 1 1 prepared the training data of the fit that wrote "
              "it, not of this run, and are ignored (tadah keeps such keys in "
              "a potential's training record, not as key lines). This run "
              "takes its own EFILTER, FFILTER, ESHIFT_DBATOM or WDBFILE from "
              "--efilter, --ffilter, --eshift-dbatom or --wdbfile on the "
              "command line, or from an EFILTER, FFILTER, ESHIFT_DBATOM or "
              "WDBFILE line in none.train." +
              eshift_advice) != std::string::npos);
    CHECK(read_record("pot4.tadah").lines ==
          std::vector<std::string>{"DBFILE db1.tadah", "OUTFILE pot4.tadah"});
  }
  SECTION("a configuration file that includes the potential") {
    std::ofstream("outer.train") << "CONFIG old.tadah\n"
                                    "DBFILE " << datasets << "\n"
                                    "WDBFILE 1 0.001 1\n"
                                    "OUTFILE pot5.tadah\n";
    const CommandInput input("TRAIN", {{"config", {"outer.train"}}});
    const std::string what = train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    INFO("pot5.tadah:\n" << slurp("pot5.tadah"));
    CHECK(read_record("pot5.tadah").lines ==
          std::vector<std::string>{"DBFILE " + datasets, "WDBFILE 1 0.001 1",
                                   "OUTFILE pot5.tadah"});
    CHECK(printed.find(
              "WARNING: tadah train: old.tadah, which the configuration file "
              "outer.train includes with CONFIG, is a potential (it has "
              "WEIGHTS): its EFILTER 5 6, FFILTER 50 and ESHIFT_DBATOM true "
              "prepared the training data of the fit that wrote it, not of "
              "this run, and are ignored (tadah keeps such keys in a "
              "potential's training record, not as key lines). This run takes "
              "its own EFILTER, FFILTER or ESHIFT_DBATOM from --efilter, "
              "--ffilter or --eshift-dbatom on the command line, or from an "
              "EFILTER, FFILTER or ESHIFT_DBATOM line in "
              "outer.train." + eshift_advice) !=
          std::string::npos);
  }
}

/* Pins: a retrain reads no ESHIFT_ATOM or ESHIFT_DBATOM line of a
 * potential, with or without its ESHIFT line, and the run's own toggle
 * derives ESHIFT from the retrain's data (the documented way: delete the
 * ESHIFT line from the copy of the potential and give the run the toggle).
 * The Ta pair potential (WEIGHTS 0.25 -0.5) has no ESHIFT line; db.tadah
 * is one dataset (E/N about -0.25 eV); pot3.tadah is a training
 * configuration of the same keys with ESHIFT_DBATOM true (one ESHIFT
 * value):
 *   - without a KeyProvenance, the potential with "ESHIFT_DBATOM true":
 *     pot2.tadah has no ESHIFT line and the WEIGHTS of the training
 *     configuration without the toggle (pot5.tadah), token for token, and the
 *     WARNING is "tadah train: the configuration is a potential (it has
 *     WEIGHTS): its ESHIFT_DBATOM true prepared the training data of the fit
 *     that wrote it, not of this run, and is ignored (tadah keeps such keys
 *     in a potential's training record, not as key lines). This run takes its
 *     own ESHIFT_DBATOM from --eshift-dbatom on the command line (the
 *     Training page of the documentation, Retraining from a potential).";
 *   - `tadah train -c copy.train` (TaskFactory and TrainEngine::run),
 *     copy.train being that potential with "ESHIFT_DBATOM true": no ESHIFT
 *     line, the record "DBFILE db.tadah", "OUTFILE pot7.tadah", and the
 *     WARNING "tadah train: the configuration file copy.train is a potential
 *     (it has WEIGHTS): its ESHIFT_DBATOM true prepared ... This run takes
 *     its own ESHIFT_DBATOM from --eshift-dbatom on the command line, or from
 *     an ESHIFT_DBATOM line in a configuration file that includes the
 *     potential with CONFIG (...).";
 *   - `tadah train -c rederive.train --eshift-dbatom`, rederive.train being
 *     the potential without a toggle, and `tadah train -c outer.train`,
 *     outer.train being "CONFIG rederive.tadah" and "ESHIFT_DBATOM true":
 *     both write the ESHIFT of pot3.tadah, token for token, outer.train's
 *     record lists "ESHIFT_DBATOM true", and no WARNING calls a file a
 *     potential (a pin: the run's own toggle was read before the fix too);
 *   - the run's own toggle beside the potential's other one (the two choose
 *     one thing, the source of the shift, and exclude each other): `tadah
 *     train -c atom.train --eshift-dbatom`, atom.train being the potential
 *     with "ESHIFT_ATOM true", writes the ESHIFT of pot3.tadah, token for
 *     token, pot9.tadah's record is "DBFILE db.tadah", "ESHIFT_DBATOM true",
 *     "OUTFILE pot9.tadah", and nothing printed calls a file a potential or
 *     says "Multiple ESHIFT sources"; `tadah train -c dbatom.train
 *     --eshift-atom`, dbatom.train being the potential with "ESHIFT_DBATOM
 *     true", writes ESHIFT 0 (db.tadah has no isolated atom), the record
 *     "DBFILE db.tadah", "ESHIFT_ATOM true", "OUTFILE pot10.tadah", and the
 *     same nothing; a run's toggle given false chooses no source: `tadah
 *     train -c outer.train`, outer.train being "CONFIG dbatom.tadah" (the
 *     potential with "ESHIFT_DBATOM true"), "ESHIFT_ATOM false", "DBFILE
 *     db.tadah", "OUTFILE pot11.tadah", writes no ESHIFT line and the WARNING
 *     "tadah train: dbatom.tadah, which the configuration file outer.train
 *     includes with CONFIG, is a potential (it has WEIGHTS): its
 *     ESHIFT_DBATOM true prepared ... This run takes its own ESHIFT_DBATOM
 *     from --eshift-dbatom on the command line, or from an ESHIFT_DBATOM line
 *     in outer.train (...)." (that WARNING a pin: it was printed before this
 *     rule too);
 *   - `tadah train -c old.train`, old.train being the potential with the
 *     key lines "ESHIFT_ATOM false" and "ESHIFT_DBATOM false" that every
 *     potential of an earlier tadah train has when its run set no shift:
 *     pot6.tadah's training record is "DBFILE db.tadah", "OUTFILE
 *     pot6.tadah" (the potential's lines are not the run's), and no WARNING
 *     (the two are at their defaults).
 * Each -c run of a file with WEIGHTS gives its output file with -o (the
 * potN.tadah named): a potential's OUTFILE line is not read (before the fix
 * that reads no run setting of a potential the copies had an OUTFILE line
 * instead).
 * Before the fix: a toggle of a potential without an ESHIFT line was read:
 * the first two sections derived ESHIFT from the retrain's data (pot2.tadah
 * and pot7.tadah have an ESHIFT line) and printed no WARNING about it; the
 * last recorded "ESHIFT_ATOM false" and "ESHIFT_DBATOM false" as the run's.
 * Before that fix this case pinned the derivation from the potential's own
 * toggle (pot2.tadah's ESHIFT that of pot3.tadah).
 * Before the toggles were one setting of the notice: a potential's toggle
 * was left out only when the run gave that same toggle, so atom.train
 * with --eshift-dbatom printed "WARNING: tadah train: the configuration
 * file atom.train is a potential (it has WEIGHTS): its ESHIFT_ATOM true
 * ... Give --eshift-atom on the command line, ... to apply it to this run
 * ...", advice that sets both
 * toggles (ATOM then overrules the run's DBATOM, "Multiple ESHIFT sources
 * set"), and dbatom.train with --eshift-atom "... its ESHIFT_DBATOM true
 * ... Give --eshift-dbatom ...", advice that does not apply it (ATOM
 * wins): the two "is a potential" CHECKs fail.
 * Before the fix that states the advice in the impersonal voice: it read
 * "Give --eshift-dbatom on the command line to apply it to this run" (and
 * "..., or an ESHIFT_DBATOM line in outer.train, to apply it to this
 * run"): the WARNING checks fail. */
TEST_CASE("A retrain reads no ESHIFT_ATOM or ESHIFT_DBATOM line of a "
          "potential; the run's own derives ESHIFT",
          "[train][potential_content][retrain][dataset_keys]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0);
  std::string printed;
  {
    Context c3 = training_context_of("M_BLR BF_Linear");
    c3.add("ESHIFT_DBATOM", "true");
    c3.add("DBFILE", "db.tadah");
    c3.add("OUTFILE", "pot3.tadah");
    const std::string what = train_error(c3, printed);
    INFO("pot3: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
  }
  const std::vector<std::string> derived = pot_line("pot3.tadah", "ESHIFT");
  REQUIRE(derived.size() == 2u);
  CHECK(derived[0] == "Ta");
  SECTION("no KeyProvenance") {
    {
      Context c5 = training_context_of("M_BLR BF_Linear");
      c5.add("DBFILE", "db.tadah");
      c5.add("OUTFILE", "pot5.tadah");
      const std::string what = train_error(c5, printed);
      INFO("pot5: thrown: " << what << "\nprinted:\n" << printed);
      REQUIRE(what.empty());
    }
    Context c = potential_context("M_BLR BF_Linear");
    c.add("ESHIFT_DBATOM", "true");
    c.add("DBFILE", "db.tadah");
    c.add("OUTFILE", "pot2.tadah");
    const std::string what = train_error(c, printed);
    INFO("pot2: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    INFO("pot2.tadah:\n" << slurp("pot2.tadah"));
    CHECK(pot_line("pot2.tadah", "ESHIFT").empty());
    REQUIRE(pot_line("pot2.tadah", "WEIGHTS").size() == 2u);
    CHECK(pot_line("pot2.tadah", "WEIGHTS") ==
          pot_line("pot5.tadah", "WEIGHTS"));
    CHECK(printed.find(
              "WARNING: tadah train: the configuration is a potential (it has "
              "WEIGHTS): its ESHIFT_DBATOM true prepared the training data of "
              "the fit that wrote it, not of this run, and is ignored (tadah "
              "keeps such keys in a potential's training record, not as key "
              "lines). This run takes its own ESHIFT_DBATOM from "
              "--eshift-dbatom on the command line (the Training page of the "
              "documentation, Retraining from a potential).") !=
          std::string::npos);
  }
  SECTION("a copy of the potential with the toggle") {
    Context copy = potential_context("M_BLR BF_Linear");
    copy.add("ESHIFT_DBATOM", "true");
    copy.add("DBFILE", "db.tadah");
    write_pot_file("copy.train", copy);
    const CommandInput input("TRAIN", {{"config", {"copy.train"}},
                                       {"outfile", {"pot7.tadah"}}});
    const std::string what = train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    INFO("pot7.tadah:\n" << slurp("pot7.tadah"));
    CHECK(pot_line("pot7.tadah", "ESHIFT").empty());
    CHECK(read_record("pot7.tadah").lines ==
          std::vector<std::string>{"DBFILE db.tadah", "OUTFILE pot7.tadah"});
    CHECK(printed.find(
              "WARNING: tadah train: the configuration file copy.train is a "
              "potential (it has WEIGHTS): its ESHIFT_DBATOM true prepared "
              "the training data of the fit that wrote it, not of this run, "
              "and is ignored (tadah keeps such keys in a potential's "
              "training record, not as key lines). This run takes its own "
              "ESHIFT_DBATOM from --eshift-dbatom on the command line, or "
              "from an ESHIFT_DBATOM line in a configuration file that "
              "includes the potential with CONFIG (the Training page of the "
              "documentation, Retraining from a "
              "potential).") != std::string::npos);
  }
  SECTION("the run's own toggle") {
    const Context base = potential_context("M_BLR BF_Linear");
    write_pot_file("rederive.tadah", base);
    Context re = base;
    re.add("DBFILE", "db.tadah");
    write_pot_file("rederive.train", re);
    {
      const CommandInput input("TRAIN", {{"config", {"rederive.train"}},
                                         {"eshift_dbatom", {"true"}},
                                         {"outfile", {"pot4.tadah"}}});
      const std::string what = train_input_error(input, printed);
      INFO("--eshift-dbatom: thrown: " << what << "\nprinted:\n" << printed);
      REQUIRE(what.empty());
      CHECK(printed.find("is a potential") == std::string::npos);
      CHECK(pot_line("pot4.tadah", "ESHIFT") == derived);
    }
    std::ofstream("outer.train") << "CONFIG rederive.tadah\n"
                                    "ESHIFT_DBATOM true\n"
                                    "DBFILE db.tadah\n"
                                    "OUTFILE pot8.tadah\n";
    const CommandInput input("TRAIN", {{"config", {"outer.train"}}});
    const std::string what = train_input_error(input, printed);
    INFO("outer.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find("is a potential") == std::string::npos);
    CHECK(pot_line("pot8.tadah", "ESHIFT") == derived);
    CHECK(read_record("pot8.tadah").lines ==
          std::vector<std::string>{"DBFILE db.tadah", "ESHIFT_DBATOM true",
                                   "OUTFILE pot8.tadah"});
  }
  SECTION("the run's own toggle beside the other toggle of the potential") {
    {
      Context copy = potential_context("M_BLR BF_Linear");
      copy.add("ESHIFT_ATOM", "true");
      copy.add("DBFILE", "db.tadah");
      write_pot_file("atom.train", copy);
      const CommandInput input("TRAIN", {{"config", {"atom.train"}},
                                         {"eshift_dbatom", {"true"}},
                                         {"outfile", {"pot9.tadah"}}});
      const std::string what = train_input_error(input, printed);
      INFO("atom.train --eshift-dbatom: thrown: " << what << "\nprinted:\n"
                                                  << printed);
      REQUIRE(what.empty());
      INFO("pot9.tadah:\n" << slurp("pot9.tadah"));
      CHECK(printed.find("is a potential") == std::string::npos);
      CHECK(printed.find("Multiple ESHIFT sources") == std::string::npos);
      CHECK(pot_line("pot9.tadah", "ESHIFT") == derived);
      CHECK(read_record("pot9.tadah").lines ==
            std::vector<std::string>{"DBFILE db.tadah", "ESHIFT_DBATOM true",
                                     "OUTFILE pot9.tadah"});
    }
    {
      Context copy = potential_context("M_BLR BF_Linear");
      copy.add("ESHIFT_DBATOM", "true");
      copy.add("DBFILE", "db.tadah");
      write_pot_file("dbatom.train", copy);
      const CommandInput input("TRAIN", {{"config", {"dbatom.train"}},
                                         {"eshift_atom", {"true"}},
                                         {"outfile", {"pot10.tadah"}}});
      const std::string what = train_input_error(input, printed);
      INFO("dbatom.train --eshift-atom: thrown: " << what << "\nprinted:\n"
                                                  << printed);
      REQUIRE(what.empty());
      INFO("pot10.tadah:\n" << slurp("pot10.tadah"));
      CHECK(printed.find("is a potential") == std::string::npos);
      CHECK(printed.find("Multiple ESHIFT sources") == std::string::npos);
      const std::vector<std::string> atom = pot_line("pot10.tadah", "ESHIFT");
      REQUIRE(atom.size() == 2u);
      CHECK(atom[0] == "Ta");
      CHECK(std::stod(atom[1]) == 0.0);  // db.tadah has no isolated atom
      CHECK(read_record("pot10.tadah").lines ==
            std::vector<std::string>{"DBFILE db.tadah", "ESHIFT_ATOM true",
                                     "OUTFILE pot10.tadah"});
    }
    Context pot = potential_context("M_BLR BF_Linear");
    pot.add("ESHIFT_DBATOM", "true");
    write_pot_file("dbatom.tadah", pot);
    std::ofstream("outer.train") << "CONFIG dbatom.tadah\n"
                                    "ESHIFT_ATOM false\n"
                                    "DBFILE db.tadah\n"
                                    "OUTFILE pot11.tadah\n";
    const CommandInput input("TRAIN", {{"config", {"outer.train"}}});
    const std::string what = train_input_error(input, printed);
    INFO("outer.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    INFO("pot11.tadah:\n" << slurp("pot11.tadah"));
    CHECK(pot_line("pot11.tadah", "ESHIFT").empty());
    CHECK(printed.find(
              "WARNING: tadah train: dbatom.tadah, which the configuration "
              "file outer.train includes with CONFIG, is a potential (it has "
              "WEIGHTS): its ESHIFT_DBATOM true prepared the training data of "
              "the fit that wrote it, not of this run, and is ignored (tadah "
              "keeps such keys in a potential's training record, not as key "
              "lines). This run takes its own ESHIFT_DBATOM from "
              "--eshift-dbatom on the command line, or from an ESHIFT_DBATOM "
              "line in outer.train (the Training page of the documentation, "
              "Retraining from a potential).") != std::string::npos);
  }
  SECTION("an earlier version's toggles at their defaults") {
    Context old = potential_context("M_BLR BF_Linear");
    old.add("ESHIFT_ATOM", "false");
    old.add("ESHIFT_DBATOM", "false");
    old.add("DBFILE", "db.tadah");
    write_pot_file("old.train", old);
    const CommandInput input("TRAIN", {{"config", {"old.train"}},
                                       {"outfile", {"pot6.tadah"}}});
    const std::string what = train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find("is a potential") == std::string::npos);
    INFO("pot6.tadah:\n" << slurp("pot6.tadah"));
    CHECK(read_record("pot6.tadah").lines ==
          std::vector<std::string>{"DBFILE db.tadah", "OUTFILE pot6.tadah"});
  }
}

/* ---- the same beside a FITMODE block: the run's own lines are those of
 * the block, and a potential the configuration includes keeps lines of an
 * earlier version that no stage reads. */

namespace {

/* The Ta pair potential (WEIGHTS 0.25 -0.5), no DBFILE line, written to
 * @p path as a potential of an earlier version (no format line), followed
 * by @p extra (key lines of an earlier version). */
void write_potential_with(const fs::path &path, const std::string &extra) {
  write_pot_file(path, potential_context("M_BLR BF_Linear"));
  std::ofstream(path, std::ios::app) << extra;
}

/* The Ta pair potential (WEIGHTS 0.25 -0.5) as tadah writes it: the format
 * line, then the key lines of its model. */
void write_clean_potential(const fs::path &path) {
  std::ofstream os(path);
  potential_context("M_BLR BF_Linear").write_potential(os, 18);
}

/* The refusal of tadah train of the CONFIG line on line 1 of @p config,
 * which names @p potential, a potential of an earlier version. */
std::string earlier_config_refusal(const std::string &potential,
                                   const std::string &config) {
  return potential + " (CONFIG on line 1 of " + config +
         ") has WEIGHTS and no POTENTIAL_FORMAT line. " +
         tadah::core::upgrade_command(potential) +
         " writes it with the line, and the CONFIG line then names the new "
         "file.";
}

/* Writes the potential that tadah upgrade writes from @p old as @p out. */
void write_upgrade(const std::string &old, const std::string &out) {
  std::ofstream(out) << tadah::mlip::upgrade_potential(old, out).text;
}

}  // namespace

/* Pins: beside a FITMODE block, a retrain refuses a potential of an earlier
 * version that it includes, and the file that tadah upgrade writes from it
 * retrains as the potential without its line of an earlier version
 * (TaskFactory and TrainEngine::run, as `tadah train -c run.train -o
 * pot.tadah` runs them). db.tadah holds three structures, the second with
 * a force of 1 eV/A on an atom; old.tadah is the Ta pair potential
 * (WEIGHTS 0.25 -0.5) as an earlier version wrote it, without the format
 * line, with one key line of that version; run.train is "CONFIG
 * old.tadah" and a FITMODE block with one DATA block, "DBFILE db.tadah";
 * ref.tadah the fit of the same file that includes the potential without
 * the line, as tadah writes it. For each line -- EFILTER 5 6 (read, it
 * would drop every structure: E/N is about -0.25 eV), FFILTER 0.5 (read, it
 * would drop the second structure), ESHIFT_DBATOM true (read, it would
 * derive an ESHIFT), WDBFILE 1 1 (read, two priorities for one dataset are
 * refused):
 *   - run.train is refused, "old.tadah (CONFIG on line 1 of run.train) has
 *     WEIGHTS and no POTENTIAL_FORMAT line. tadah upgrade -p old.tadah -o
 *     old.upgraded.tadah writes it with the line, and the CONFIG line then
 *     names the new file.", and no potential is written;
 *   - old.tadah with the format line first is refused at the line, a
 *     setting of a fit that a potential of that format does not hold;
 *   - the file that tadah upgrade writes from old.tadah, included in its
 *     place, gives the fit of ref.tadah: no ESHIFT line, its WEIGHTS token
 *     for token, the training record of the block at its defaults, and
 *     nothing printed calls a file a potential whose line is not read.
 * With two DATA blocks read as training data, a and b, and "EFILTER -10
 * 10" in a alone (two.train), the potential with EFILTER 5 6 is refused
 * likewise, and its upgrade trains. A FFILTER 0.5 line of the DATA block
 * itself (own.train) gives other WEIGHTS: the line is read where it stands.
 * Before the fix: no WARNING named a line of a potential beside a FITMODE
 * block. Before the refusal of a potential without the format line: the
 * retrain read old.tadah, did not read its line and named it in a WARNING,
 * "tadah train: old.tadah, which the configuration file run.train includes
 * with CONFIG, is a potential (it has WEIGHTS): its EFILTER 5 6 prepared
 * the training data of the fit that wrote it, not of this run, and is
 * ignored (...). This run takes its own EFILTER from an EFILTER line in the
 * DATA block, which opens on line 3 of run.train (...)." */
TEST_CASE("Beside a FITMODE block, a retrain refuses a potential of an "
          "earlier version, and its upgrade retrains without the line",
          "[train][potential_content][retrain][dataset_keys][fitmode]"
          "[potential_format]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0, 1.0);
  const std::string block = fitmode_block("db.tadah");
  write_clean_potential("clean.tadah");
  std::ofstream("ref.train") << "CONFIG clean.tadah\n" << block;
  std::string printed;
  {
    const CommandInput input("TRAIN", {{"config", {"ref.train"}},
                                       {"outfile", {"ref.tadah"}}});
    const std::string what = train_input_error(input, printed);
    INFO("ref.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find("is a potential") == std::string::npos);
  }
  REQUIRE(pot_line("ref.tadah", "WEIGHTS").size() == 2u);
  const auto train = [&printed](const std::string &config,
                                const std::string &out) {
    const CommandInput input("TRAIN",
                             {{"config", {config}}, {"outfile", {out}}});
    return train_input_error(input, printed);
  };
  struct Line {
    std::string text, key;
  };
  for (const Line &l : {Line{"EFILTER 5 6", "EFILTER"},
                        Line{"FFILTER 0.5", "FFILTER"},
                        Line{"ESHIFT_DBATOM true", "ESHIFT_DBATOM"},
                        Line{"WDBFILE 1 1", "WDBFILE"}})
    DYNAMIC_SECTION(l.text) {
      write_potential_with("old.tadah", l.text + "\n");
      std::ofstream("run.train") << "CONFIG old.tadah\n" << block;
      const std::string what = train("run.train", "pot.tadah");
      INFO("run.train: thrown: " << what << "\nprinted:\n" << printed);
      CHECK(what == earlier_config_refusal("old.tadah", "run.train"));
      CHECK_FALSE(fs::exists("pot.tadah"));
      const std::string clean = slurp("clean.tadah");
      std::ofstream("lined.tadah") << clean << l.text << "\n";
      const std::size_t at = static_cast<std::size_t>(
                                 std::count(clean.begin(), clean.end(), '\n')) +
                             1;
      std::ofstream("lined.train") << "CONFIG lined.tadah\n" << block;
      const std::string lined = train("lined.train", "pot.tadah");
      INFO("lined.train: thrown: " << lined);
      CHECK(lined.rfind("Key " + l.key + " on line " + std::to_string(at) +
                            " of lined.tadah (CONFIG on line 1 of "
                            "lined.train) is not accepted here: " + l.key +
                            " is a setting of a fit",
                        0) == 0);
      CHECK_FALSE(fs::exists("pot.tadah"));
      write_upgrade("old.tadah", "old.upgraded.tadah");
      std::ofstream("up.train") << "CONFIG old.upgraded.tadah\n" << block;
      const std::string up = train("up.train", "pot.tadah");
      INFO("up.train: thrown: " << up << "\nprinted:\n" << printed);
      REQUIRE(up.empty());
      CHECK(printed.find("is a potential") == std::string::npos);
      INFO("pot.tadah:\n" << slurp("pot.tadah"));
      CHECK(pot_line("pot.tadah", "ESHIFT").empty());
      CHECK(pot_line("pot.tadah", "WEIGHTS") ==
            pot_line("ref.tadah", "WEIGHTS"));
      CHECK(read_record("pot.tadah").lines ==
            default_block_record("db.tadah", "pot.tadah"));
    }
  SECTION("FFILTER 0.5 in the DATA block") {
    std::ofstream("own.train")
        << "CONFIG clean.tadah\nFITMODE\n    DATA\n"
           "        DBFILE db.tadah\n        FFILTER 0.5\n"
           "    ENDDATA\nENDFITMODE\n";
    const std::string what = train("own.train", "own.tadah");
    INFO("own.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    REQUIRE(pot_line("own.tadah", "WEIGHTS").size() == 2u);
    CHECK(pot_line("own.tadah", "WEIGHTS") !=
          pot_line("ref.tadah", "WEIGHTS"));
  }
  SECTION("EFILTER in one of two DATA blocks") {
    write_ta_dataset(cwd.dir / "db2.tadah", -0.99);
    write_potential_with("old.tadah", "EFILTER 5 6\n");
    write_upgrade("old.tadah", "old.upgraded.tadah");
    const std::string blocks = "FITMODE\n"
                               "    DATA\n        ID a\n"
                               "        DBFILE db.tadah\n"
                               "        EFILTER -10 10\n    ENDDATA\n"
                               "    DATA\n        ID b\n"
                               "        DBFILE db2.tadah\n    ENDDATA\n"
                               "    STAGE1\n        TRAINING a b\n"
                               "    ENDSTAGE1\nENDFITMODE\n";
    std::ofstream("two.train") << "CONFIG old.tadah\n" << blocks;
    const std::string what = train("two.train", "two.tadah");
    INFO("two.train: thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what == earlier_config_refusal("old.tadah", "two.train"));
    std::ofstream("two_up.train") << "CONFIG old.upgraded.tadah\n" << blocks;
    const std::string up = train("two_up.train", "two.tadah");
    INFO("two_up.train: thrown: " << up << "\nprinted:\n" << printed);
    REQUIRE(up.empty());
    CHECK(printed.find("is a potential") == std::string::npos);
    CHECK(pot_line("two.tadah", "WEIGHTS").size() == 2u);
  }
}

namespace {

/* The FIX WEIGHTS line of the reconstructed FITMODE block of the training
 * record of the potential @p file, without its comment mark and
 * indentation; empty for none. */
std::string record_fix_line(const std::string &file) {
  for (const std::string &l : read_record(file).lines) {
    const std::size_t at = l.find("FIX WEIGHTS");
    if (at != std::string::npos) return l.substr(at);
  }
  return std::string();
}

}  // namespace

/* Pins: beside a FITMODE block, a retrain refuses a potential of an earlier
 * version whose FIXINDEX and FIXWEIGHT lines held linear parameters, and
 * the file that tadah upgrade writes from it holds them in the FIX WEIGHTS
 * line of the FITMODE block of its training record (TaskFactory and
 * TrainEngine::run; db.tadah of the case above): held.tadah, the Ta pair
 * potential without the format line, with "EFILTER 5 6", "FIXINDEX 1-2"
 * and "FIXWEIGHT 1 2", which run.train includes beside a block without
 * STAGE1, is refused at the CONFIG line; the record of its upgrade holds
 * "FIX WEIGHTS (1-2) 1 2", and the upgrade, included beside the block,
 * fits WEIGHTS (1-2) as ref.tadah does (the potential without the three
 * lines), with no WARNING that names a line of it; with the line "FIX
 * LINEAR" in STAGE1 (linear.train) the fit keeps the WEIGHTS 0.25 -0.5 of
 * the potential.
 * Before the fix: run.train named EFILTER 5 6 alone, and nothing said that
 * the run fits the linear parameters that the two lines held. Before the
 * refusal of a potential without the format line: run.train read
 * held.tadah and gave a WARNING that named its EFILTER 5 6, FIXINDEX 1-2
 * and FIXWEIGHT 1 2 lines and the lines STAGE1, FIX WEIGHTS (1-2) 1 2,
 * ENDSTAGE1 that hold them. */
TEST_CASE("Beside a FITMODE block, a retrain refuses a potential with "
          "FIXINDEX and FIXWEIGHT lines, whose upgrade holds them in a FIX "
          "line of its record",
          "[train][potential_content][retrain][fitmode][potential_format]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0, 1.0);
  const std::string block = fitmode_block("db.tadah");
  write_clean_potential("clean.tadah");
  write_potential_with("held.tadah",
                       "EFILTER 5 6\nFIXINDEX 1-2\nFIXWEIGHT 1 2\n");
  write_upgrade("held.tadah", "held.upgraded.tadah");
  const auto train = [](const std::string &config, const std::string &out,
                        std::string &printed) {
    const CommandInput input("TRAIN",
                             {{"config", {config}}, {"outfile", {out}}});
    return train_input_error(input, printed);
  };
  std::string printed;
  std::ofstream("ref.train") << "CONFIG clean.tadah\n" << block;
  REQUIRE(train("ref.train", "ref.tadah", printed).empty());
  REQUIRE(pot_line("ref.tadah", "WEIGHTS").size() == 2u);
  {
    std::ofstream("run.train") << "CONFIG held.tadah\n" << block;
    const std::string what = train("run.train", "pot.tadah", printed);
    INFO("run.train: thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what == earlier_config_refusal("held.tadah", "run.train"));
    CHECK_FALSE(fs::exists("pot.tadah"));
  }
  CHECK(record_fix_line("held.upgraded.tadah") == "FIX WEIGHTS (1-2) 1 2");
  {
    std::ofstream("up.train") << "CONFIG held.upgraded.tadah\n" << block;
    const std::string what = train("up.train", "pot.tadah", printed);
    INFO("up.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find("is a potential") == std::string::npos);
    CHECK(pot_line("pot.tadah", "WEIGHTS") ==
          pot_line("ref.tadah", "WEIGHTS"));
  }
  {
    std::ofstream("linear.train")
        << "CONFIG held.upgraded.tadah\n"
        << fitmode_block("db.tadah", "", "        FIX LINEAR\n");
    const std::string what = train("linear.train", "linear.tadah", printed);
    INFO("linear.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find("is a potential") == std::string::npos);
    std::vector<double> kept;
    for (const std::string &w : pot_line("linear.tadah", "WEIGHTS"))
      kept.push_back(std::stod(w));
    CHECK(kept == std::vector<double>{0.25, -0.5});
  }
}

/* Pins: the line FIX WEIGHTS that tadah upgrade writes into the FITMODE
 * block of the training record of a potential of an earlier version, for
 * its FIXINDEX and FIXWEIGHT lines, is one that the block accepts, and it
 * holds what the two lines held (TaskFactory and TrainEngine::run; db.tadah
 * and the Ta pair potential, WEIGHTS 0.25 -0.5, of the cases above). For
 * the lines of held.tadah:
 *   - "FIXINDEX 2, 1" (a blank after the comma, the order of a fit kept)
 *     and "FIXWEIGHT 1 2": "FIX WEIGHTS (2,1) 1 2";
 *   - "FIXINDEX 1 - 2" (blanks around the dash) and "FIXWEIGHT 1 2": "FIX
 *     WEIGHTS (1-2) 1 2".
 * A retrain refuses held.tadah, which has no format line; the line written
 * into STAGE1 of a configuration that includes the upgrade (held.train)
 * trains, and the WEIGHTS are the values held: 2 1 and 1 2.
 * Before the fix: the lines that the WARNING of a retrain offered were FIX
 * WEIGHTS (2,,1) 1 2 and FIX WEIGHTS (1,-,2) 1 2, which the block refuses
 * ("'(2,,1)' names no coefficients"). Before the refusal of a potential
 * without the format line: the retrain read held.tadah and its WARNING
 * offered the line, and a third case pinned the line it offered beside a
 * FIX WEIGHTS (2) 5 of STAGE1, "FIX WEIGHTS (1) 1": a line of the record
 * of a potential holds every parameter its lines held. */
TEST_CASE("Beside a FITMODE block, the FIX WEIGHTS line that tadah upgrade "
          "writes for the FIXINDEX and FIXWEIGHT lines of a potential is "
          "accepted and holds what they held",
          "[train][potential_content][retrain][fitmode][potential_format]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0, 1.0);
  struct Case {
    std::string lines, offered;
    std::vector<double> held;
  };
  for (const Case &c :
       {Case{"FIXINDEX 2, 1\nFIXWEIGHT 1 2\n", "FIX WEIGHTS (2,1) 1 2",
             {2.0, 1.0}},
        Case{"FIXINDEX 1 - 2\nFIXWEIGHT 1 2\n", "FIX WEIGHTS (1-2) 1 2",
             {1.0, 2.0}}})
    DYNAMIC_SECTION(c.lines) {
      write_potential_with("held.tadah", c.lines);
      std::ofstream("run.train")
          << "CONFIG held.tadah\n" << fitmode_block("db.tadah");
      std::string printed;
      const CommandInput input("TRAIN", {{"config", {"run.train"}},
                                         {"outfile", {"pot.tadah"}}});
      const std::string what = train_input_error(input, printed);
      INFO("run.train: thrown: " << what << "\nprinted:\n" << printed);
      CHECK(what == earlier_config_refusal("held.tadah", "run.train"));
      write_upgrade("held.tadah", "held.upgraded.tadah");
      const std::string offered = record_fix_line("held.upgraded.tadah");
      CHECK(offered == c.offered);
      std::ofstream("held.train")
          << "CONFIG held.upgraded.tadah\n"
          << fitmode_block("db.tadah", "", "        " + offered + "\n");
      const CommandInput again("TRAIN", {{"config", {"held.train"}},
                                         {"outfile", {"held_pot.tadah"}}});
      const std::string refused = train_input_error(again, printed);
      INFO("held.train with " << offered << ": thrown: " << refused
                              << "\nprinted:\n" << printed);
      REQUIRE(refused.empty());
      CHECK(printed.find("held linear parameters") == std::string::npos);
      std::vector<double> weights;
      for (const std::string &w : pot_line("held_pot.tadah", "WEIGHTS"))
        weights.push_back(std::stod(w));
      CHECK(weights == c.held);
    }
}

/* Pins: the counterparts beside a FITMODE block of the retrains above from
 * a potential with lines of an earlier version (TaskFactory and
 * TrainEngine::run; db.tadah, db1.tadah, db2.tadah and db3.tadah are
 * datasets of three structures). A retrain refuses each such potential,
 * which has no format line, at its CONFIG line, naming tadah upgrade, and
 * the file that tadah upgrade writes from it, whose training record holds
 * the lines, retrains as follows:
 *   - of "a copy of the potential with the toggle": toggle.tadah, the Ta
 *     pair potential with "ESHIFT_DBATOM true" and no ESHIFT line; its
 *     upgrade before a FITMODE block of "DBFILE db.tadah" (block.train):
 *     pot7.tadah has no ESHIFT line and the record of the block at its
 *     defaults; with the line "ESHIFT_DBATOM true" of the block (own.train),
 *     or that line beside the upgrade of a potential with "ESHIFT_ATOM
 *     true" (atom.train), the run derives the ESHIFT of a training
 *     configuration with the toggle, token for token, and nothing printed
 *     calls a file a potential or says "Multiple ESHIFT sources";
 *   - of the retrain from old.tadah, the Ta pair potential with ESHIFT
 *     0.001, ESHIFT_DBATOM true, EFILTER 5 6, FFILTER 50, WDBFILE 1 1 and
 *     ZERO_COM_FORCE false: its upgrade, which keeps ESHIFT 0.001 as a key
 *     line, beside a FITMODE block whose DATA block gives "DBFILE db1.tadah
 *     db2.tadah db3.tadah", "WDBFILE 1 0.001 1", "EFILTER -1 1" and
 *     "ZERO_COM_FORCE true" (run.train): pot2.tadah has the potential's
 *     ESHIFT 0.001 and the WEIGHTS of a training configuration of the same
 *     keys (pot3.tadah), token for token, and no "Multiple ESHIFT sources";
 *     beside the block of "DBFILE db1.tadah" alone (none.train) it trains,
 *     writes the record of the block at its defaults and the WEIGHTS of the
 *     training configuration of "DBFILE db1.tadah" and ESHIFT 0.001
 *     (pot5.tadah).
 * Before the fix: no WARNING named a line of a potential beside a FITMODE
 * block. Before a derivation replaced the ESHIFT of a potential: the
 * WARNING said "The ESHIFT of the configuration, the energy reference of
 * the model, overrules ESHIFT_ATOM and ESHIFT_DBATOM: ...". Before the
 * refusal of a potential without the format line: each retrain read the
 * potential of the earlier version itself, and a WARNING named its lines
 * that the run did not read, with the place in the block of the run's own
 * line of each key. */
TEST_CASE("Beside a FITMODE block, a retrain refuses a potential with the "
          "toggle and the dataset keys of an earlier version, and its "
          "upgrade retrains",
          "[train][potential_content][retrain][dataset_keys][fitmode]"
          "[potential_format]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  std::string printed;
  const auto train = [&printed](const std::string &config,
                                const std::string &out) {
    const CommandInput input("TRAIN",
                             {{"config", {config}}, {"outfile", {out}}});
    return train_input_error(input, printed);
  };
  SECTION("a potential with the toggle") {
    write_ta_dataset(cwd.dir / "db.tadah", -1.0);
    {
      Context c3 = training_context_of("M_BLR BF_Linear");
      c3.add("ESHIFT_DBATOM", "true");
      c3.add("DBFILE", "db.tadah");
      c3.add("OUTFILE", "pot3.tadah");
      const std::string what = train_error(c3, printed);
      INFO("pot3: thrown: " << what << "\nprinted:\n" << printed);
      REQUIRE(what.empty());
    }
    const std::vector<std::string> derived = pot_line("pot3.tadah", "ESHIFT");
    REQUIRE(derived.size() == 2u);
    write_potential_with("toggle.tadah", "ESHIFT_DBATOM true\n");
    write_upgrade("toggle.tadah", "toggle.upgraded.tadah");
    std::ofstream("block.train") << "CONFIG toggle.tadah\n"
                                 << fitmode_block("db.tadah");
    CHECK(train("block.train", "pot7.tadah") ==
          earlier_config_refusal("toggle.tadah", "block.train"));
    CHECK_FALSE(fs::exists("pot7.tadah"));
    std::ofstream("block_up.train") << "CONFIG toggle.upgraded.tadah\n"
                                    << fitmode_block("db.tadah");
    {
      const std::string what = train("block_up.train", "pot7.tadah");
      INFO("block_up.train: thrown: " << what << "\nprinted:\n" << printed);
      REQUIRE(what.empty());
      INFO("pot7.tadah:\n" << slurp("pot7.tadah"));
      CHECK(pot_line("pot7.tadah", "ESHIFT").empty());
      CHECK(read_record("pot7.tadah").lines ==
            default_block_record("db.tadah", "pot7.tadah"));
      CHECK(printed.find("is a potential") == std::string::npos);
    }
    write_potential_with("atom.tadah", "ESHIFT_ATOM true\n");
    write_upgrade("atom.tadah", "atom.upgraded.tadah");
    std::ofstream("own.train")
        << "CONFIG toggle.upgraded.tadah\n"
        << fitmode_block("db.tadah", "    ESHIFT_DBATOM true\n");
    std::ofstream("atom.train")
        << "CONFIG atom.upgraded.tadah\n"
        << fitmode_block("db.tadah", "    ESHIFT_DBATOM true\n");
    for (const char *file : {"own.train", "atom.train"}) {
      INFO(file);
      const std::string what = train(file, "pot8.tadah");
      INFO("thrown: " << what << "\nprinted:\n" << printed);
      REQUIRE(what.empty());
      CHECK(printed.find("is a potential") == std::string::npos);
      CHECK(printed.find("Multiple ESHIFT sources") == std::string::npos);
      CHECK(pot_line("pot8.tadah", "ESHIFT") == derived);
    }
  }
  SECTION("a potential of an earlier version") {
    write_ta_dataset(cwd.dir / "db1.tadah", -1.0);
    write_ta_dataset(cwd.dir / "db2.tadah", -0.99);
    write_ta_dataset(cwd.dir / "db3.tadah", -0.98);
    write_potential_with("old.tadah", "ESHIFT 0.001\n"
                                      "ESHIFT_DBATOM true\n"
                                      "EFILTER 5 6\n"
                                      "FFILTER 50\n"
                                      "WDBFILE 1 1\n"
                                      "ZERO_COM_FORCE false\n");
    write_upgrade("old.tadah", "old.upgraded.tadah");
    const std::string data = "FITMODE\n"
                             "    DATA\n"
                             "        DBFILE db1.tadah db2.tadah "
                             "db3.tadah\n"
                             "        WDBFILE 1 0.001 1\n"
                             "        EFILTER -1 1\n"
                             "        ZERO_COM_FORCE true\n"
                             "    ENDDATA\n"
                             "ENDFITMODE\n";
    std::ofstream("run.train") << "CONFIG old.tadah\n" << data;
    CHECK(train("run.train", "pot2.tadah") ==
          earlier_config_refusal("old.tadah", "run.train"));
    CHECK_FALSE(fs::exists("pot2.tadah"));
    std::ofstream("run_up.train") << "CONFIG old.upgraded.tadah\n" << data;
    {
      const std::string what = train("run_up.train", "pot2.tadah");
      INFO("run_up.train: thrown: " << what << "\nprinted:\n" << printed);
      REQUIRE(what.empty());
      INFO("pot2.tadah:\n" << slurp("pot2.tadah"));
      const std::vector<std::string> eshift = pot_line("pot2.tadah", "ESHIFT");
      REQUIRE(eshift.size() == 2u);
      CHECK(std::stod(eshift[1]) == 0.001);
      CHECK(printed.find("is a potential") == std::string::npos);
      CHECK(printed.find("Multiple ESHIFT sources") == std::string::npos);
      Context c3 = training_context_of("M_BLR BF_Linear");
      c3.add("ESHIFT", "0.001");
      for (const char *db : {"db1.tadah", "db2.tadah", "db3.tadah"})
        c3.add("DBFILE", db);
      c3.add("WDBFILE", "1 0.001 1");
      c3.add("EFILTER", "-1 1");
      c3.add("ZERO_COM_FORCE", "true");
      c3.add("OUTFILE", "pot3.tadah");
      const std::string what3 = train_error(c3, printed);
      INFO("pot3: thrown: " << what3 << "\nprinted:\n" << printed);
      REQUIRE(what3.empty());
      REQUIRE(pot_line("pot2.tadah", "WEIGHTS").size() == 2u);
      CHECK(pot_line("pot2.tadah", "WEIGHTS") ==
            pot_line("pot3.tadah", "WEIGHTS"));
    }
    std::ofstream("none.train") << "CONFIG old.upgraded.tadah\n"
                                << fitmode_block("db1.tadah");
    const std::string what = train("none.train", "pot4.tadah");
    INFO("none.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    INFO("pot4.tadah:\n" << slurp("pot4.tadah"));
    CHECK(read_record("pot4.tadah").lines ==
          default_block_record("db1.tadah", "pot4.tadah"));
    CHECK(printed.find("is a potential") == std::string::npos);
    Context c5 = training_context_of("M_BLR BF_Linear");
    c5.add("ESHIFT", "0.001");
    c5.add("DBFILE", "db1.tadah");
    c5.add("OUTFILE", "pot5.tadah");
    const std::string what5 = train_error(c5, printed);
    INFO("pot5: thrown: " << what5 << "\nprinted:\n" << printed);
    REQUIRE(what5.empty());
    REQUIRE(pot_line("pot4.tadah", "WEIGHTS").size() == 2u);
    CHECK(pot_line("pot4.tadah", "WEIGHTS") ==
          pot_line("pot5.tadah", "WEIGHTS"));
  }
}

/* Pins: beside a FITMODE block, a retrain refuses a potential of an earlier
 * version with the key lines of the run settings of the run that wrote it
 * (TaskFactory and TrainEngine::run): old.tadah is the Ta pair potential
 * without the format line, with the key lines VERBOSE 2, NUMERIC 12,
 * OUTFILE old_out.tadah, AUDIT warn, AUDIT_SAMPLE 256 (its default) and
 * HEALTH_LOG full; run.train is "CONFIG old.tadah" and a FITMODE block of
 * "DBFILE db.tadah", which is refused at its CONFIG line, naming tadah
 * upgrade, and writes no potential. The file that tadah upgrade writes from
 * old.tadah, whose training record holds the six lines, included in its
 * place:
 *   - `tadah train -c run_up.train`: writes pot_single.tadah, not
 *     old_out.tadah, sets no Logger level of the potential, and prints
 *     nothing that calls the file a potential or names a run setting of
 *     it;
 *   - `tadah train -c own.train -o mine.tadah`, own.train being run_up.train
 *     with "NUMERIC 17" directly in FITMODE: writes mine.tadah.
 * Before the fix: no WARNING named a line of a potential beside a FITMODE
 * block. Before the refusal of a potential without the format line: the
 * retrain read old.tadah itself, and a WARNING named its VERBOSE 2, NUMERIC
 * 12, OUTFILE old_out.tadah and AUDIT warn as settings of the run that
 * wrote it, which this run does not read, with the place of the run's own
 * lines of them. */
TEST_CASE("Beside a FITMODE block, a retrain refuses a potential with the "
          "run settings of an earlier version, and its upgrade retrains",
          "[train][potential_content][retrain][run_settings][fitmode]"
          "[potential_format]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  auto &log = tadah::core::Logger::instance();
  write_ta_dataset(cwd.dir / "db.tadah", -1.0);
  write_potential_with("old.tadah", "VERBOSE 2\n"
                                    "NUMERIC 12\n"
                                    "OUTFILE old_out.tadah\n"
                                    "AUDIT warn\n"
                                    "AUDIT_SAMPLE 256\n"
                                    "HEALTH_LOG full\n");
  write_upgrade("old.tadah", "old.upgraded.tadah");
  std::string printed;
  {
    std::ofstream("run.train") << "CONFIG old.tadah\n"
                               << fitmode_block("db.tadah");
    const CommandInput input("TRAIN", {{"config", {"run.train"}}});
    const std::string what = train_input_error(input, printed);
    INFO("run.train: thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what == earlier_config_refusal("old.tadah", "run.train"));
    CHECK_FALSE(fs::exists("old_out.tadah"));
    CHECK_FALSE(fs::exists("pot_single.tadah"));
  }
  SECTION("none of the block's own") {
    std::ofstream("run_up.train") << "CONFIG old.upgraded.tadah\n"
                                  << fitmode_block("db.tadah");
    const CommandInput input("TRAIN", {{"config", {"run_up.train"}}});
    const std::string what = train_input_error(input, printed);
    log.setLogLevel(tadah::core::LogLevel::WARNING);
    INFO("run_up.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK_FALSE(fs::exists("old_out.tadah"));
    CHECK(fs::exists("pot_single.tadah"));
    CHECK(printed.find("is a potential") == std::string::npos);
    CHECK(printed.find("old_out.tadah") == std::string::npos);
  }
  SECTION("the block's NUMERIC and -o") {
    std::ofstream("own.train") << "CONFIG old.upgraded.tadah\n"
                               << fitmode_block("db.tadah",
                                                "    NUMERIC 17\n");
    const CommandInput input("TRAIN", {{"config", {"own.train"}},
                                       {"outfile", {"mine.tadah"}}});
    const std::string what = train_input_error(input, printed);
    log.setLogLevel(tadah::core::LogLevel::WARNING);
    INFO("own.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(fs::exists("mine.tadah"));
    CHECK(printed.find("is a potential") == std::string::npos);
  }
}

namespace {

/* What TaskFactory, and TrainEngine::validate and the run of each task it
 * makes (as tadah runs a task; tadah_tests::run_plain_fit()), throw for
 * @p input, "" when they do not throw; std::cout goes to @p printed. */
std::string validated_train_input_error(const tadah::mlip::ITaskInput &input,
                                        std::string &printed) {
  std::ostringstream captured;
  std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
  std::string what;
  try {
    std::vector<Task> tasks =
        tadah::mlip::TaskFactory().createTasksFromInput(input);
    for (Task &t : tasks) {
      TrainEngine().validate(t);
      tadah_tests::run_plain_fit(t);
    }
  } catch (const std::exception &e) {
    what = e.what();
  }
  std::cout.rdbuf(old_buf);
  printed = captured.str();
  return what;
}

/* Whether the configuration file @p file of tadah train holds a FITMODE
 * block and no line of a key of the block outside it: TaskFactory reads
 * the block into a tree, and fit::fitmode_input(), which refuses such a
 * line, takes the tree. With @p potential, the text of @p file whose first
 * line, a CONFIG line, includes @p potential in place of its file (a
 * potential that tadah train refuses), written as block_check.train, is
 * read so. */
bool holds_fitmode_block(const std::string &file,
                         const std::string &potential = "") {
  std::string path = file;
  if (!potential.empty()) {
    const std::string text = slurp(file);
    path = "block_check.train";
    std::ofstream(path) << "CONFIG " + potential + text.substr(text.find('\n'));
  }
  const std::vector<Task> tasks =
      tadah::mlip::TaskFactory().createTasksFromInput(
          CommandInput("TRAIN", {{"config", {path}}}));
  if (tasks.size() != 1 || tasks[0].getTrees().empty()) return false;
  (void)tadah::mlip::fit::fitmode_input(tasks[0].getTrees(),
                                        tasks[0].getContext(),
                                        tasks[0].getKeyProvenance());
  return true;
}

}  // namespace

/* Pins: a retrain refuses an UNCERTAINTY line (a retired key: Tadah! 1.5.0
 * wrote one, true or false, into every potential), wherever it is, naming
 * the line and its conversion (the deletion of the line), and writes no
 * potential and no weights.tadah; with
 * the line deleted the retrain runs. db.tadah is one dataset of three
 * structures; old.tadah is the Ta pair potential (2 WEIGHTS) as an earlier
 * version wrote it, without the format line, with "UNCERTAINTY true"
 * appended, which a retrain refuses at its CONFIG line, naming tadah
 * upgrade; lined.tadah the potential with the format line and the same
 * line, refused at that line, a retired key; plain.tadah and old3.tadah
 * the potential as tadah writes it (TaskFactory, then TrainEngine::validate
 * and run, as tadah runs a command). Each configuration includes a
 * potential with CONFIG and holds a FITMODE block with a DATA block of
 * "DBFILE db.tadah", and no key of the block outside it
 * (holds_fitmode_block()):
 *   - `tadah train -c run.train`, run.train being "CONFIG old.tadah" and
 *     the block with "OUTFILE pot2.tadah": refused, "old.tadah (CONFIG on
 *     line 1 of run.train) has WEIGHTS and no POTENTIAL_FORMAT line. ...";
 *     with "CONFIG lined.tadah" (lined.train): "Key UNCERTAINTY on line N
 *     of lined.tadah (CONFIG on line 1 of lined.train) is not accepted
 *     here: UNCERTAINTY is a retired key, ...";
 *   - `tadah train -c outer.train`, outer.train being "CONFIG old3.tadah"
 *     (the potential, without the line), "UNCERTAINTY true"
 *     and the block with "OUTFILE pot3.tadah" and the solver of OALGO 3
 *     (ALGO SVD_EVIDENCE): refused, "UNCERTAINTY true (line 2 of
 *     outer.train; converted by deleting the line)";
 *   - `tadah train -c retrain.train -o pot4.tadah`, retrain.train being
 *     "CONFIG old.tadah" and the block: refused at the CONFIG line; with
 *     --uncertainty the option is refused first ("--uncertainty:
 *     UNCERTAINTY is a retired key"); converted.train, "CONFIG plain.tadah"
 *     (the potential without the UNCERTAINTY line: the conversion) and the
 *     block, trains, no WARNING names UNCERTAINTY and the record of
 *     pot4.tadah is the completed block, of DBFILE db.tadah and OUTFILE
 *     pot4.tadah, every other setting at its default.
 * Before the fix: the potential's line was not read (a WARNING said that
 * it asked the run that wrote it for weights.tadah) and the retrains ran;
 * the run's own line and --uncertainty were requests for weights.tadah,
 * which an OALGO 3 fit wrote; then the refusal did not mark the line.
 * Before the configurations held a FITMODE block: they were of today's
 * form, the DBFILE and OUTFILE lines at the top level and the third
 * old.tadah with "DBFILE db.tadah" itself, and the record of pot4.tadah was
 * "DBFILE db.tadah", "OUTFILE pot4.tadah": the checks of the block and of
 * the record fail. Before the refusal of a potential without the format
 * line: run.train and retrain.train were refused at the UNCERTAINTY line
 * of old.tadah, "UNCERTAINTY true (line N of old.tadah; converted by
 * deleting the line)". */
TEST_CASE("A retrain refuses an UNCERTAINTY line, of a potential or of the "
          "run",
          "[train][potential_content][retrain][uncertainty]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  tadah::core::IgnoredKeyNoticeCapture quiet;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0);
  write_clean_potential("plain.tadah");
  write_potential_with("old.tadah", "UNCERTAINTY true\n");
  std::ofstream("lined.tadah") << slurp("plain.tadah") << "UNCERTAINTY true\n";
  const std::string lined_text = slurp("lined.tadah");
  const std::size_t lined_at = static_cast<std::size_t>(
      std::count(lined_text.begin(), lined_text.end(), '\n'));
  write_clean_potential("old3.tadah");
  std::string printed;
  auto refused = [](const std::string &what, const std::string &where) {
    return what.find("UNCERTAINTY true (line ") != std::string::npos &&
           what.find(where) != std::string::npos &&
           what.find("Deleting the option, or the UNCERTAINTY line, "
                     "converts it") != std::string::npos;
  };
  SECTION("a configuration file that includes the potential") {
    std::ofstream("run.train")
        << "CONFIG old.tadah\n\n" +
               fitmode_block("db.tadah", "    OUTFILE pot2.tadah\n");
    CHECK(holds_fitmode_block("run.train", "plain.tadah"));
    const CommandInput input("TRAIN", {{"config", {"run.train"}}});
    const std::string what = validated_train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what == earlier_config_refusal("old.tadah", "run.train"));
    CHECK_FALSE(fs::exists("pot2.tadah"));
    CHECK_FALSE(fs::exists("weights.tadah"));
    std::ofstream("lined.train")
        << "CONFIG lined.tadah\n\n" +
               fitmode_block("db.tadah", "    OUTFILE pot2.tadah\n");
    const CommandInput lined("TRAIN", {{"config", {"lined.train"}}});
    const std::string at_line = validated_train_input_error(lined, printed);
    INFO("lined.train: thrown: " << at_line);
    CHECK(at_line.rfind("Key UNCERTAINTY on line " + std::to_string(lined_at) +
                            " of lined.tadah (CONFIG on line 1 of "
                            "lined.train) is not accepted here: UNCERTAINTY "
                            "is a retired key",
                        0) == 0);
    CHECK_FALSE(fs::exists("pot2.tadah"));
  }
  SECTION("the run's own line in a file that includes the potential") {
    std::ofstream("outer.train")
        << "CONFIG old3.tadah\nUNCERTAINTY true\n\n" +
               fitmode_block("db.tadah", "    OUTFILE pot3.tadah\n",
                             "        SOLVER\n"
                             "            LIB TADAH\n"
                             "            ALGO SVD_EVIDENCE\n"
                             "        ENDSOLVER\n");
    CHECK(holds_fitmode_block("outer.train"));
    const CommandInput input("TRAIN", {{"config", {"outer.train"}}});
    const std::string what = validated_train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    CHECK(refused(what, "(line 2 of outer.train; converted by deleting the "
                        "line)"));
    CHECK_FALSE(fs::exists("pot3.tadah"));
    CHECK_FALSE(fs::exists("weights.tadah"));
  }
  SECTION("a retrain of the potential with the line") {
    std::ofstream("retrain.train")
        << "CONFIG old.tadah\n\n" + fitmode_block("db.tadah");
    CHECK(holds_fitmode_block("retrain.train", "plain.tadah"));
    {
      const CommandInput input("TRAIN", {{"config", {"retrain.train"}},
                                         {"outfile", {"pot4.tadah"}}});
      const std::string what = validated_train_input_error(input, printed);
      INFO("thrown: " << what << "\nprinted:\n" << printed);
      CHECK(what == earlier_config_refusal("old.tadah", "retrain.train"));
      CHECK_FALSE(fs::exists("pot4.tadah"));
    }
    {
      const CommandInput input("TRAIN", {{"config", {"retrain.train"}},
                                         {"uncertainty", {"true"}},
                                         {"outfile", {"pot5.tadah"}}});
      const std::string what = validated_train_input_error(input, printed);
      INFO("--uncertainty: thrown: " << what << "\nprinted:\n" << printed);
      CHECK(what.find("--uncertainty: UNCERTAINTY is a retired key") !=
            std::string::npos);
      CHECK_FALSE(fs::exists("pot5.tadah"));
    }
    std::ofstream("converted.train")
        << "CONFIG plain.tadah\n\n" + fitmode_block("db.tadah");
    const CommandInput input("TRAIN", {{"config", {"converted.train"}},
                                       {"outfile", {"pot4.tadah"}}});
    const std::string what = validated_train_input_error(input, printed);
    INFO("converted: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find("UNCERTAINTY") == std::string::npos);
    CHECK_FALSE(fs::exists("weights.tadah"));
    CHECK(read_record("pot4.tadah").lines ==
          default_block_record("db.tadah", "pot4.tadah"));
  }
}

/* Pins: a potential with the format line holds the keys of its model
 * alone, and no FITMODE block: tadah train refuses blocked.tadah, the Ta
 * pair potential as tadah writes it with a FITMODE block appended, at the
 * line FITMODE ("Key FITMODE on line N of blocked.tadah (CONFIG on line 1
 * of run.train) is not accepted here: FITMODE opens the block of a fit, and
 * a potential with the line POTENTIAL_FORMAT 1 holds the keys of its model
 * alone. ..."), as a CONFIG include beside a FITMODE block and as the
 * configuration itself, and writes no potential.
 * Before the fix: the block of the potential was read as a block of the
 * run, and both trained. */
TEST_CASE("A potential with the format line that holds a FITMODE block is "
          "refused at the line of the block",
          "[train][potential_content][potential_format]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  tadah::core::IgnoredKeyNoticeCapture quiet;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0);
  write_clean_potential("plain.tadah");
  const std::string plain = slurp("plain.tadah");
  REQUIRE_FALSE(plain.empty());
  REQUIRE(plain.back() == '\n');
  const std::size_t at =
      static_cast<std::size_t>(std::count(plain.begin(), plain.end(), '\n')) +
      1;
  std::ofstream("blocked.tadah") << plain << fitmode_block("db.tadah");
  const std::string refusal_end =
      " is not accepted here: FITMODE opens the block of a fit, and a "
      "potential with the line POTENTIAL_FORMAT 1 holds the keys of its "
      "model alone.";
  std::string printed;
  SECTION("included with CONFIG beside a FITMODE block") {
    std::ofstream("run.train")
        << "CONFIG blocked.tadah\n\n" +
               fitmode_block("db.tadah", "    OUTFILE pot2.tadah\n");
    const CommandInput input("TRAIN", {{"config", {"run.train"}}});
    const std::string what = validated_train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what.rfind("Key FITMODE on line " + std::to_string(at) +
                         " of blocked.tadah (CONFIG on line 1 of "
                         "run.train)" +
                         refusal_end,
                     0) == 0);
    CHECK_FALSE(fs::exists("pot2.tadah"));
  }
  SECTION("as the configuration") {
    const CommandInput input("TRAIN", {{"config", {"blocked.tadah"}},
                                       {"outfile", {"pot3.tadah"}}});
    const std::string what = validated_train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what.rfind("Key FITMODE on line " + std::to_string(at) +
                         " of blocked.tadah" + refusal_end,
                     0) == 0);
    CHECK_FALSE(fs::exists("pot3.tadah"));
  }
}

/* Pins: TrainEngine::run refuses a DBFILE that lists one dataset twice
 * (the Ta pair training configuration with "DBFILE db.tadah db.tadah")
 * with exactly "DBFILE lists one dataset twice: entry 1 (db.tadah) and
 * entry 2 (db.tadah) are one file, so each of its structures would be
 * fitted twice. List each dataset once; to give a dataset a higher
 * priority, use WDBFILE. An M_BLR potential written by an earlier version
 * of Tadah! records the DBFILE it was trained on: remove that line from a
 * potential used as the training configuration.", and writes no pot.tadah.
 * Before the fix: the advice named a development stage, "An M_BLR
 * potential written by Tadah! 1.5.x or earlier, or by a 2.0.0 development
 * build, records the DBFILE it was trained on: ...": the CHECK fails.
 * Before the priority wording: "to give a dataset more weight". */
TEST_CASE("TrainEngine::run refuses a DBFILE that lists one dataset twice, "
          "naming an earlier version's DBFILE line",
          "[train][potential_content][dbfile]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  write_ta_dataset(cwd.dir / "db.tadah");
  Context c = training_context_of("M_BLR BF_Linear");
  c.add("DBFILE", "db.tadah");
  c.add("DBFILE", "db.tadah");
  c.add("OUTFILE", "pot.tadah");
  std::string printed;
  const std::string what = train_error(c, printed);
  INFO("printed:\n" << printed);
  CHECK(what ==
        "DBFILE lists one dataset twice: entry 1 (db.tadah) and entry 2 "
        "(db.tadah) are one file, so each of its structures would be fitted "
        "twice. List each dataset once; to give a dataset a higher priority, "
        "use WDBFILE. An M_BLR potential written by an earlier version of "
        "Tadah! records the DBFILE it was trained on: remove that line from "
        "a potential used as the training configuration.");
  CHECK_FALSE(fs::exists("pot.tadah"));
}

/* ---- the run settings of a potential (completing the rule of the
 * training record): VALIDATION, HPOTARGET, VERBOSE, NUMERIC, OUTFILE, AUDIT,
 * AUDIT_SAMPLE and HEALTH_LOG were settings of the run that wrote it; a
 * potential of an earlier version has them as key lines (a 1.5.x
 * best_pot.tadah has HPOTARGET, VERBOSE and NUMERIC, and VALIDATION when
 * its run had a validation file). */

namespace {

/* The key lines of the run settings of a potential of an earlier version,
 * one of each. */
const char *const kOldRunSettings = "VALIDATION config.val\n"
                                    "HPOTARGET config.hpo\n"
                                    "VERBOSE 2\n"
                                    "NUMERIC 12\n"
                                    "OUTFILE old_out.tadah\n"
                                    "AUDIT warn\n"
                                    "AUDIT_SAMPLE 2\n"
                                    "HEALTH_LOG full\n";

/* The Ta pair potential (WEIGHTS) with DBFILE db.tadah, written to @p path,
 * followed by @p extra (key lines). */
void write_retrain_copy(const fs::path &path, const std::string &extra) {
  Context c = potential_context("M_BLR BF_Linear");
  c.add("DBFILE", "db.tadah");
  write_pot_file(path, c);
  std::ofstream(path, std::ios::app) << extra;
}

}  // namespace

/* Pins: a retrain reads none of a potential's run settings; the run's own
 * apply and are recorded (TaskFactory, then TrainEngine::run, the Logger at
 * WARNING before each run). db.tadah is one dataset; old.train is the Ta
 * pair potential with "DBFILE db.tadah" and the key lines VALIDATION
 * config.val, HPOTARGET config.hpo, VERBOSE 2, NUMERIC 12, OUTFILE
 * old_out.tadah, AUDIT warn, AUDIT_SAMPLE 2, HEALTH_LOG full; base.train the
 * same without the eight lines:
 *   - `tadah train -c old.train`: writes pot_single.tadah (the default
 *     OUTFILE), not old_out.tadah; the Logger is at WARNING after the run
 *     (where it was: the run gives no VERBOSE) and printed no INFO line; no
 *     NUMERIC WARNING ("NUMERIC 12 limits"); pot_single.tadah's WEIGHTS are
 *     those of `tadah train -c base.train -o base.tadah`, token for token
 *     (18 digits); its record is
 *     "DBFILE db.tadah" alone; and the one WARNING is "tadah train: the
 *     configuration file old.train is a potential (it has WEIGHTS): its
 *     VERBOSE 2, NUMERIC 12, OUTFILE old_out.tadah, AUDIT warn and
 *     AUDIT_SAMPLE 2 were settings of the run that wrote it, not of this run,
 *     and are ignored (tadah keeps such keys in a potential's training
 *     record, not as key lines). This run takes its own VERBOSE, NUMERIC,
 *     OUTFILE, AUDIT or AUDIT_SAMPLE from a VERBOSE, NUMERIC, OUTFILE, AUDIT
 *     or AUDIT_SAMPLE line in a configuration file that includes the
 *     potential with CONFIG, or VERBOSE or OUTFILE from --verbose or
 *     --outfile on the command line (the Training page of the documentation,
 *     Retraining from a potential)." -- VALIDATION, HPOTARGET and
 *     HEALTH_LOG, which tadah train does not read, are not named; the
 *     options are paired with the keys they set (tadah train has no
 *     --numeric, --audit or --audit-sample);
 *   - `tadah train -c outer.train`, outer.train being "VERBOSE 1", "CONFIG
 *     old.train", "NUMERIC 17", "OUTFILE mine.tadah", "AUDIT_SAMPLE 3": the
 *     run's own apply (mine.tadah, the Logger at WARNING after the run) and
 *     are recorded ("DBFILE db.tadah", "VERBOSE 1", "NUMERIC 17", "OUTFILE
 *     mine.tadah", "AUDIT_SAMPLE 3"); the potential's AUDIT warn alone is
 *     named: "tadah train: old.train, which the configuration file
 *     outer.train includes with CONFIG, is a potential (it has WEIGHTS): its
 *     AUDIT warn was a setting of the run that wrote it, not of this run, and
 *     is ignored (...). This run takes its own AUDIT from an AUDIT line in
 *     outer.train (...).";
 *   - `tadah train -c v1.train`, the potential with the "VERBOSE 1" every
 *     1.5.x best_pot.tadah of a run at the default verbosity has: no
 *     WARNING calls it a potential (VERBOSE 1 is the default) and the
 *     record is "DBFILE db.tadah" (the line is not the run's).
 * Before the fix: the eight lines were read as the run's: old.train wrote
 * old_out.tadah at VERBOSE 2 (the REQUIRE on pot_single.tadah stops the
 * first section); outer.train's run wrote old_out.tadah too (the CONFIG line put
 * the potential's OUTFILE first and the run's own line was appended after
 * it), its VERBOSE 1 replaced by the potential's VERBOSE 2 (INFO lines
 * printed; the REQUIRE on mine.tadah stops the section); and v1.train's
 * record listed "VERBOSE 1" as the run's: the record check fails.
 * Before the fix that states the advice in the impersonal voice: it read
 * "Give --verbose or --outfile on the command line, or a VERBOSE, ...
 * line in a configuration file that includes the potential with CONFIG, to
 * apply one to this run" and "Give an AUDIT line in outer.train to apply it
 * to this run": the WARNING checks fail.
 * Before the fix that pairs the options with their keys: "This run takes
 * its own VERBOSE, NUMERIC, OUTFILE, AUDIT or AUDIT_SAMPLE from --verbose
 * or --outfile on the command line, or from ...", which offered an option
 * for NUMERIC, AUDIT and AUDIT_SAMPLE: the first WARNING check fails. */
TEST_CASE("A retrain reads none of a potential's run settings; the run's own "
          "apply",
          "[train][potential_content][retrain][run_settings]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  auto &log = tadah::core::Logger::instance();
  write_ta_dataset(cwd.dir / "db.tadah", -1.0);
  write_retrain_copy("old.train", kOldRunSettings);
  std::string printed;
  SECTION("the potential as the configuration") {
    write_retrain_copy("base.train", "");
    {
      const CommandInput input("TRAIN", {{"config", {"base.train"}},
                                         {"outfile", {"base.tadah"}}});
      const std::string what = train_input_error(input, printed);
      INFO("base.train: thrown: " << what << "\nprinted:\n" << printed);
      REQUIRE(what.empty());
    }
    log.setLogLevel(tadah::core::LogLevel::WARNING);
    const CommandInput input("TRAIN", {{"config", {"old.train"}}});
    const std::string what = train_input_error(input, printed);
    const auto level = log.getLogLevel();
    log.setLogLevel(tadah::core::LogLevel::WARNING);
    INFO("old.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK_FALSE(fs::exists("old_out.tadah"));
    REQUIRE(fs::exists("pot_single.tadah"));
    INFO("pot_single.tadah:\n" << slurp("pot_single.tadah"));
    CHECK(level == tadah::core::LogLevel::WARNING);
    CHECK(printed.find("INFO:") == std::string::npos);
    CHECK(printed.find("NUMERIC 12 limits") == std::string::npos);
    REQUIRE(pot_line("pot_single.tadah", "WEIGHTS").size() == 2u);
    CHECK(pot_line("pot_single.tadah", "WEIGHTS") ==
          pot_line("base.tadah", "WEIGHTS"));
    CHECK(read_record("pot_single.tadah").lines ==
          std::vector<std::string>{"DBFILE db.tadah"});
    const std::string warning =
        "WARNING: tadah train: the configuration file old.train is a "
        "potential (it has WEIGHTS): its VERBOSE 2, NUMERIC 12, OUTFILE "
        "old_out.tadah, AUDIT warn and AUDIT_SAMPLE 2 were settings of the "
        "run that wrote it, not of this run, and are ignored (tadah keeps "
        "such keys in a potential's training record, not as key lines). This "
        "run takes its own VERBOSE, NUMERIC, OUTFILE, AUDIT or AUDIT_SAMPLE "
        "from a VERBOSE, NUMERIC, OUTFILE, AUDIT or AUDIT_SAMPLE line in a "
        "configuration file that includes the potential with CONFIG, or "
        "VERBOSE or OUTFILE from --verbose or --outfile on the command line "
        "(the Training page of the documentation, Retraining from a "
        "potential).";
    CHECK(printed.find(warning) != std::string::npos);
    CHECK(printed.find("VALIDATION") == std::string::npos);
    CHECK(printed.find("HPOTARGET") == std::string::npos);
    CHECK(printed.find("HEALTH_LOG") == std::string::npos);
  }
  SECTION("the run's own in a file that includes the potential") {
    std::ofstream("outer.train") << "VERBOSE 1\n"
                                    "CONFIG old.train\n"
                                    "NUMERIC 17\n"
                                    "OUTFILE mine.tadah\n"
                                    "AUDIT_SAMPLE 3\n";
    const CommandInput input("TRAIN", {{"config", {"outer.train"}}});
    const std::string what = train_input_error(input, printed);
    const auto level = log.getLogLevel();
    log.setLogLevel(tadah::core::LogLevel::WARNING);
    INFO("outer.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    REQUIRE(fs::exists("mine.tadah"));
    INFO("mine.tadah:\n" << slurp("mine.tadah"));
    CHECK(level == tadah::core::LogLevel::WARNING);
    CHECK(read_record("mine.tadah").lines ==
          std::vector<std::string>{"DBFILE db.tadah", "VERBOSE 1",
                                   "NUMERIC 17", "OUTFILE mine.tadah",
                                   "AUDIT_SAMPLE 3"});
    CHECK(printed.find(
              "WARNING: tadah train: old.train, which the configuration file "
              "outer.train includes with CONFIG, is a potential (it has "
              "WEIGHTS): its AUDIT warn was a setting of the run that wrote "
              "it, not of this run, and is ignored (tadah keeps such keys in "
              "a potential's training record, not as key lines). This run "
              "takes its own AUDIT from an AUDIT line in outer.train (the "
              "Training page of the documentation, Retraining from a "
              "potential).") != std::string::npos);
  }
  SECTION("an earlier version's VERBOSE at its default") {
    write_retrain_copy("v1.train", "VERBOSE 1\n");
    const CommandInput input("TRAIN", {{"config", {"v1.train"}},
                                       {"outfile", {"v1.tadah"}}});
    const std::string what = train_input_error(input, printed);
    INFO("v1.train: thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find("is a potential") == std::string::npos);
    CHECK(read_record("v1.tadah").lines ==
          std::vector<std::string>{"DBFILE db.tadah", "OUTFILE v1.tadah"});
  }
}

/* Pins: the WARNING naming a potential's ESHIFT toggle words its advice by
 * where the run's ESHIFT came from (TaskFactory, then TrainEngine::run;
 * copy.train is the Ta pair potential with "ESHIFT_DBATOM true" and
 * "DBFILE db.tadah", no ESHIFT line; copy2.train the same with "ESHIFT
 * 0.02"):
 *   - `tadah train -c copy.train --eshift 0.01 -o e1.tadah`: e1.tadah's
 *     ESHIFT is 0.01 and the WARNING names ESHIFT_DBATOM true and ends "This
 *     run takes its own ESHIFT_DBATOM from --eshift-dbatom on the command
 *     line, or from an ESHIFT_DBATOM line in a configuration file that
 *     includes the potential with CONFIG. The ESHIFT given with --eshift, the
 *     energy reference of the model, overrules ESHIFT_ATOM and ESHIFT_DBATOM:
 *     ESHIFT is derived from the data of this run when --eshift is left out
 *     and the run is given one of them (the Training page of the
 *     documentation, Retraining from a potential)." (there is no ESHIFT line
 *     to delete);
 *   - `tadah train -c copy2.train --eshift 0.01 -o e2.tadah`: ESHIFT 0.01 and
 *     the sentence "... ESHIFT is derived from the data of this run when
 *     --eshift is left out, the ESHIFT line is deleted and the run is given
 *     one of them (...)": both set the shift;
 *   - `tadah train -c copy2.train -o e3.tadah`: ESHIFT 0.02 and the sentence
 *     as it was: "The ESHIFT of the configuration, the energy reference of
 *     the model, overrules ESHIFT_ATOM and ESHIFT_DBATOM: ESHIFT is derived
 *     from the data of this run when the ESHIFT line is deleted and the run
 *     is given one of them (...)" (a pin).
 * Before the fix: both --eshift runs said "The ESHIFT of the configuration
 * ... delete the ESHIFT line and give the run one of them", though copy.train
 * has no ESHIFT line and --eshift would still set the shift: the first two
 * CHECKs of the sentence fail.
 * Before the fix that states the advice in the impersonal voice: the
 * sentence read "to derive ESHIFT from the data of this run, leave out
 * --eshift and give the run one of them" (", leave out --eshift, delete
 * the ESHIFT line and give ...", ", delete the ESHIFT line and give ..."),
 * after "Give --eshift-dbatom on the command line, or ..., to apply it to
 * this run.": the checks fail. */
TEST_CASE("The WARNING naming a potential's ESHIFT toggle says how to drop "
          "the run's ESHIFT by where it came from",
          "[train][potential_content][retrain][dataset_keys][eshift]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0);
  write_retrain_copy("copy.train", "ESHIFT_DBATOM true\n");
  write_retrain_copy("copy2.train", "ESHIFT 0.02\nESHIFT_DBATOM true\n");
  const std::string named =
      "its ESHIFT_DBATOM true prepared the training data of the fit that "
      "wrote it, not of this run, and is ignored (tadah keeps such keys in a "
      "potential's training record, not as key lines). This run takes its own "
      "ESHIFT_DBATOM from --eshift-dbatom on the command line, or from an "
      "ESHIFT_DBATOM line in a configuration file that includes the potential "
      "with CONFIG. ";
  const std::string tail =
      " (the Training page of the documentation, Retraining from a "
      "potential).";
  std::string printed;
  SECTION("--eshift, no ESHIFT line") {
    const CommandInput input("TRAIN", {{"config", {"copy.train"}},
                                       {"eshift", {"0.01"}},
                                       {"outfile", {"e1.tadah"}}});
    const std::string what = train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    REQUIRE(pot_line("e1.tadah", "ESHIFT").size() == 2u);
    CHECK(pot_line("e1.tadah", "ESHIFT")[0] == "Ta");
    CHECK(std::stod(pot_line("e1.tadah", "ESHIFT")[1]) == 0.01);
    CHECK(printed.find(named +
                       "The ESHIFT given with --eshift, the energy reference "
                       "of the model, overrules ESHIFT_ATOM and "
                       "ESHIFT_DBATOM: ESHIFT is derived from the data of "
                       "this run when --eshift is left out and the run is "
                       "given one of them" +
                       tail) != std::string::npos);
  }
  SECTION("--eshift over an ESHIFT line") {
    const CommandInput input("TRAIN", {{"config", {"copy2.train"}},
                                       {"eshift", {"0.01"}},
                                       {"outfile", {"e2.tadah"}}});
    const std::string what = train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    REQUIRE(pot_line("e2.tadah", "ESHIFT").size() == 2u);
    CHECK(pot_line("e2.tadah", "ESHIFT")[0] == "Ta");
    CHECK(std::stod(pot_line("e2.tadah", "ESHIFT")[1]) == 0.01);
    CHECK(printed.find(named +
                       "The ESHIFT given with --eshift, the energy reference "
                       "of the model, overrules ESHIFT_ATOM and "
                       "ESHIFT_DBATOM: ESHIFT is derived from the data of "
                       "this run when --eshift is left out, the ESHIFT line "
                       "is deleted and the run is given one of them" +
                       tail) != std::string::npos);
  }
  SECTION("an ESHIFT line") {
    const CommandInput input("TRAIN", {{"config", {"copy2.train"}},
                                       {"outfile", {"e3.tadah"}}});
    const std::string what = train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    REQUIRE(pot_line("e3.tadah", "ESHIFT").size() == 2u);
    CHECK(pot_line("e3.tadah", "ESHIFT")[0] == "Ta");
    CHECK(std::stod(pot_line("e3.tadah", "ESHIFT")[1]) == 0.02);
    CHECK(printed.find(named +
                       "The ESHIFT of the configuration, the energy reference "
                       "of the model, overrules ESHIFT_ATOM and "
                       "ESHIFT_DBATOM: ESHIFT is derived from the data of "
                       "this run when the ESHIFT line is deleted and the run "
                       "is given one of them" +
                       tail) != std::string::npos);
  }
}

namespace {

/* The notice ignore_configuration_potential_lines gives the tadah hpo task
 * TaskFactory makes of `tadah hpo -c @p config --hpotarget config.hpo`. */
std::string nfp_notice_of(const std::string &config) {
  const CommandInput input("HPO", {{"config", {config}},
                                   {"hpotarget", {"config.hpo"}}});
  std::vector<Task> tasks =
      tadah::mlip::TaskFactory().createTasksFromInput(input);
  REQUIRE(tasks.size() == 1u);
  return tadah::mlip::ignore_configuration_potential_lines(
      tasks[0].getContext(), tasks[0].getKeyProvenance(), "hpo");
}

}  // namespace

/* Pins: the WARNING of a potential's run settings reads a key that begins
 * with a consonant and a vowel as a word ("a NUMERIC", "a HEALTH_LOG"), and
 * tadah hpo, which reads AUDIT, AUDIT_SAMPLE and HEALTH_LOG from any
 * configuration (its pre-flight audit and the health monitor of its
 * evaluations) though it has no option of them, names them (TaskFactory;
 * each file is the Ta pair potential with "DBFILE db.tadah" and the lines
 * named):
 *   - `tadah train -c n12.train -o n12.tadah` (TrainEngine::run), n12.train
 *     with "NUMERIC 12" and "HEALTH_LOG full": the WARNING "tadah train: the
 *     configuration file n12.train is a potential (it has WEIGHTS): its
 *     NUMERIC 12 was a setting of the run that wrote it, not of this run, and
 *     is ignored (tadah keeps such keys in a potential's training record, not
 *     as key lines). This run takes its own NUMERIC from a NUMERIC line in a
 *     configuration file that includes the potential with CONFIG (the
 *     Training page of the documentation, Retraining from a potential)."
 *     (tadah train has no --numeric and reads no HEALTH_LOG, which is not
 *     named);
 *   - the tadah hpo task of `-c hl.tadah --hpotarget config.hpo`, hl.tadah
 *     with "HEALTH_LOG full": ignore_configuration_potential_lines gives
 *     "tadah hpo: the configuration file hl.tadah is a potential (it has
 *     WEIGHTS): its HEALTH_LOG full was a setting ... This run takes its own
 *     HEALTH_LOG from a HEALTH_LOG line in a configuration file that includes
 *     the potential with CONFIG (...).";
 *   - the same of ha.tadah, with "AUDIT warn", "AUDIT_SAMPLE 2" and
 *     "HEALTH_LOG full": "... its AUDIT warn, AUDIT_SAMPLE 2 and HEALTH_LOG
 *     full were settings ... This run takes its own AUDIT, AUDIT_SAMPLE or
 *     HEALTH_LOG from an AUDIT, AUDIT_SAMPLE or HEALTH_LOG line in a
 *     configuration file that includes the potential with CONFIG (...).".
 * Before the fix: the run settings were not among the keys of a potential
 * whose lines a run does not read: the lines were the run's, no WARNING
 * called n12.train a potential and the hpo notices were empty, so every
 * CHECK of a notice fails. Each part of the fix this case pins, taken back
 * alone (shown by mutation): the earlier article() table, "an" before every
 * key that begins with A, E, F, H, I, L, M, N, O, R, S or X, gave "Give an
 * NUMERIC line" and "Give an HEALTH_LOG line" (the CHECKs of those two
 * notices fail); the keys tadah train and tadah hpo read without NUMERIC,
 * AUDIT, AUDIT_SAMPLE and HEALTH_LOG (the task's keys and its groups'
 * alone) gave no WARNING for n12.train and empty hpo notices (the three
 * CHECKs of a notice fail).
 * Before the fix that states the advice in the impersonal voice: it read
 * "Give a NUMERIC line in a configuration file that includes the potential
 * with CONFIG to apply it to this run" (and so on): the checks fail. */
TEST_CASE("The WARNING of a potential's run settings says 'a NUMERIC' and 'a "
          "HEALTH_LOG', and tadah hpo names AUDIT, AUDIT_SAMPLE and "
          "HEALTH_LOG",
          "[train][solvers][potential_content][retrain][run_settings]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0);
  const std::string record_note =
      " (tadah keeps such keys in a potential's training record, not as key "
      "lines). ";
  const std::string tail =
      " (the Training page of the documentation, Retraining from a "
      "potential).";
  SECTION("tadah train: a NUMERIC") {
    write_retrain_copy("n12.train", "NUMERIC 12\nHEALTH_LOG full\n");
    const CommandInput input("TRAIN", {{"config", {"n12.train"}},
                                       {"outfile", {"n12.tadah"}}});
    std::string printed;
    const std::string what = train_input_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    CHECK(printed.find(
              "WARNING: tadah train: the configuration file n12.train is a "
              "potential (it has WEIGHTS): its NUMERIC 12 was a setting of "
              "the run that wrote it, not of this run, and is ignored" +
              record_note +
              "This run takes its own NUMERIC from a NUMERIC line in a "
              "configuration file that includes the potential with "
              "CONFIG" + tail) !=
          std::string::npos);
    CHECK(printed.find("HEALTH_LOG") == std::string::npos);
  }
  SECTION("tadah hpo: a HEALTH_LOG") {
    write_retrain_copy("hl.tadah", "HEALTH_LOG full\n");
    CHECK(nfp_notice_of("hl.tadah") ==
          "tadah hpo: the configuration file hl.tadah is a potential (it has "
          "WEIGHTS): its HEALTH_LOG full was a setting of the run that wrote "
          "it, not of this run, and is ignored" + record_note +
          "This run takes its own HEALTH_LOG from a HEALTH_LOG line in a "
          "configuration file that includes the potential with CONFIG" + tail);
  }
  SECTION("tadah hpo: AUDIT, AUDIT_SAMPLE and HEALTH_LOG") {
    write_retrain_copy("ha.tadah",
                       "AUDIT warn\nAUDIT_SAMPLE 2\nHEALTH_LOG full\n");
    CHECK(nfp_notice_of("ha.tadah") ==
          "tadah hpo: the configuration file ha.tadah is a potential (it has "
          "WEIGHTS): its AUDIT warn, AUDIT_SAMPLE 2 and HEALTH_LOG full were "
          "settings of the run that wrote it, not of this run, and are "
          "ignored" + record_note +
          "This run takes its own AUDIT, AUDIT_SAMPLE or HEALTH_LOG from an "
          "AUDIT, AUDIT_SAMPLE or HEALTH_LOG line in a configuration file "
          "that includes the potential with CONFIG" + tail);
  }
}

namespace {

/* What TaskFactory, and AnalysisCheckBoundsEngine::run of each task it
 * makes, throw for @p input, "" when they do not throw; std::cout goes to
 * @p printed. */
std::string check_bounds_error(const tadah::mlip::ITaskInput &input,
                               std::string &printed) {
  std::ostringstream captured;
  std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
  std::string what;
  try {
    std::vector<Task> tasks =
        tadah::mlip::TaskFactory().createTasksFromInput(input);
    for (Task &t : tasks)
      (void)tadah::mlip::engines::AnalysisCheckBoundsEngine().run(t);
  } catch (const std::exception &e) {
    what = e.what();
  }
  std::cout.rdbuf(old_buf);
  printed = captured.str();
  tadah::core::Logger::instance().setLogLevel(tadah::core::LogLevel::WARNING);
  return what;
}

}  // namespace

/* Pins: tadah analysis check_bounds refuses a seed potential of an earlier
 * version, and reads the one that tadah upgrade writes from it, whose run
 * settings are lines of its training record (TaskFactory, then
 * AnalysisCheckBoundsEngine::run; old_best.tadah is the Ta pair potential
 * without the format line, with "DBFILE db.tadah" and the key lines
 * HPOTARGET config.hpo, VALIDATION config.val, VERBOSE 2 and NUMERIC 12 of
 * a 1.5.x tadah hpo seed):
 *   - `tadah analysis check_bounds -c old_best.tadah`, with or without
 *     --hpotarget config.hpo, throws "old_best.tadah has WEIGHTS and no
 *     POTENTIAL_FORMAT line. tadah upgrade -p old_best.tadah -o
 *     old_best.upgraded.tadah writes it with the line.";
 *   - `-c run.cfg`, run.cfg being "CONFIG old_best.tadah", throws the text
 *     of the CONFIG line, "old_best.tadah (CONFIG on line 1 of run.cfg) has
 *     WEIGHTS and no POTENTIAL_FORMAT line. ... and the CONFIG line then
 *     names the new file.";
 *   - its upgrade, given with -c, a configuration without a FITMODE block,
 *     throws "tadah analysis check_bounds: old_best.upgraded.tadah has no
 *     FITMODE block: it describes a potential and no fit. ..." (the
 *     HPOTARGET and DBFILE of the record are not read), and prints nothing;
 *     a configuration that includes it with "DBFILE db.tadah", the data of
 *     the record, with --hpotarget config.hpo (one OPTIM line), a retired
 *     option, throws its refusal and prints the configuration of the two
 *     files with a FITMODE block, which runs (nothing printed names a line
 *     of the potential);
 *   - `-c plain.tadah`, a configuration without WEIGHTS and without
 *     HPOTARGET: refused as a configuration without a FITMODE block, which
 *     is printed with the block (no potential, no sentence on one).
 * Before the fix: no WARNING named a line of old_best.tadah, and every run
 * without HPOTARGET threw "analysis check_bounds: HPOTARGET is required
 * (set HPOTARGET in config or pass via the CLI).". Before the refusal of a
 * potential without the format line: check_bounds read old_best.tadah, its
 * refusal said "old_best.tadah is a potential (it has WEIGHTS): its
 * HPOTARGET config.hpo line was a setting of the run that wrote it and is
 * not read.", and a WARNING named its HPOTARGET and VERBOSE lines. Before
 * --hpotarget of check_bounds was retired: a run without HPOTARGET threw
 * "tadah analysis check_bounds: no HPOTARGET: the target file is given
 * with --hpotarget, or with an HPOTARGET line in a configuration file
 * without WEIGHTS.", and the run with --hpotarget config.hpo read it. */
TEST_CASE("tadah analysis check_bounds refuses a seed potential of an "
          "earlier version, and reads its upgrade",
          "[check_bounds][potential_content][run_settings]"
          "[potential_format]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0);
  write_retrain_copy("old_best.tadah",
                     "HPOTARGET config.hpo\nVALIDATION config.val\n"
                     "VERBOSE 2\nNUMERIC 12\n");
  write_upgrade("old_best.tadah", "old_best.upgraded.tadah");
  std::ofstream("config.hpo") << "OPTIM CGRID2B (1) 2.5 2.7\n";
  const std::string without_block =
      "tadah analysis check_bounds: old_best.upgraded.tadah has no FITMODE "
      "block: it describes a potential and no fit. A fit names its data: the "
      "lines FITMODE, DATA, DBFILE with the datasets, ENDDATA, ENDFITMODE";
  const std::string refused =
      "old_best.tadah has WEIGHTS and no POTENTIAL_FORMAT line. "
      "tadah upgrade -p old_best.tadah -o old_best.upgraded.tadah writes it "
      "with the line.";
  std::string printed;
  SECTION("-c old_best.tadah") {
    const CommandInput input("ANALYSIS.check_bounds",
                             {{"config", {"old_best.tadah"}}});
    const std::string what = check_bounds_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what == refused);
  }
  SECTION("-c old_best.tadah --hpotarget config.hpo") {
    const CommandInput input("ANALYSIS.check_bounds",
                             {{"config", {"old_best.tadah"}},
                              {"hpotarget", {"config.hpo"}}});
    const std::string what = check_bounds_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what == refused);
  }
  SECTION("a configuration file that includes the potential") {
    std::ofstream("run.cfg") << "CONFIG old_best.tadah\n";
    const CommandInput input("ANALYSIS.check_bounds",
                             {{"config", {"run.cfg"}}});
    const std::string what = check_bounds_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what == earlier_config_refusal("old_best.tadah", "run.cfg"));
  }
  SECTION("-c of the upgrade") {
    const CommandInput input("ANALYSIS.check_bounds",
                             {{"config", {"old_best.upgraded.tadah"}}});
    const std::string what = check_bounds_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what == without_block);
    CHECK(printed.empty());
  }
  SECTION("a configuration that includes the upgrade, with its data, "
          "--hpotarget config.hpo") {
    // The DBFILE line of the old file is a line of the record of its
    // upgrade, from which no key is read.
    std::ofstream("run.check")
        << "CONFIG old_best.upgraded.tadah\nDBFILE db.tadah\n";
    const CommandInput input("ANALYSIS.check_bounds",
                             {{"config", {"run.check"}},
                              {"hpotarget", {"config.hpo"}}});
    const std::string what = check_bounds_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what.rfind("--hpotarget of tadah analysis check_bounds is "
                     "retired: ",
                     0) == 0);
    REQUIRE(printed.find("\nFITMODE\n") != std::string::npos);
    CHECK(printed.find("CONFIG old_best.upgraded.tadah\n") !=
          std::string::npos);
    std::ofstream("run.fit") << printed;
    const CommandInput saved("ANALYSIS.check_bounds",
                             {{"config", {"run.fit"}}});
    const std::string run = check_bounds_error(saved, printed);
    INFO("run.fit: thrown: " << run << "\nprinted:\n" << printed);
    CHECK(run.empty());
    CHECK(printed.find("is a potential") == std::string::npos);
    CHECK(printed.find("VERBOSE") == std::string::npos);
  }
  SECTION("a configuration without WEIGHTS") {
    Context plain = training_context_of("M_BLR BF_Linear");
    plain.add("DBFILE", "db.tadah");
    write_pot_file("plain.tadah", plain);
    const CommandInput input("ANALYSIS.check_bounds",
                             {{"config", {"plain.tadah"}}});
    const std::string what = check_bounds_error(input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    CHECK(what.rfind("tadah analysis check_bounds: plain.tadah has no "
                     "FITMODE block, and ",
                     0) == 0);
    CHECK(what.find("it is checked with: tadah analysis check_bounds -c "
                    "fit.train") != std::string::npos);
    CHECK(what.find("is a potential") == std::string::npos);
    CHECK(printed.find("\nFITMODE\n") != std::string::npos);
  }
}

/* Pins: CHECK, the check instruction of tadah hpo (`tadah hpo --check`), is
 * a setting of the run, as HPOTARGET is (TaskFactory, then TrainEngine::run;
 * plain.train is the Ta pair configuration, no WEIGHTS, with "DBFILE
 * db.tadah"; db.tadah one dataset):
 *   - `tadah train -c chk.train -o chk.tadah`, chk.train plain.train with
 *     "CHECK true": the train runs, chk.tadah has no CHECK key line, and its
 *     training record lists the run's CHECK: "DBFILE db.tadah", "CHECK
 *     true", "OUTFILE chk.tadah" (tadah train does not read CHECK);
 *   - the same from a configuration file with CHECK true above or below
 *     the line CONFIG plain.train (OUTFILE g.tadah and t.tadah);
 *   - the tadah hpo task of `-c seed.tadah --hpotarget config.hpo`,
 *     seed.tadah the Ta pair potential (WEIGHTS) with "DBFILE db.tadah" and a
 *     CHECK true line: TaskFactory does not read the line, so the task's
 *     CHECK is false, its default (the run is a run, not a check), and the
 *     notice of ignore_configuration_potential_lines names it: "tadah hpo:
 *     the configuration file seed.tadah is a potential (it has WEIGHTS): its
 *     CHECK true was a setting of the run that wrote it, not of this run, and
 *     is ignored (...). This run takes its own CHECK from --check on the
 *     command line, or from a CHECK line in a configuration file that
 *     includes the potential with CONFIG (...).".
 * Before the fix: CHECK was a key of the model: tadah train wrote "CHECK
 * true" as a key line and no record line, the potential's line was the
 * hpo task's CHECK true (the run became a check) and the notice was empty:
 * the key line, record, CHECK and notice checks fail.
 * Before the fix that states the advice in the impersonal voice: it read
 * "Give --check on the command line, or a CHECK line in a configuration
 * file that includes the potential with CONFIG, to apply it to this run":
 * the check fails. */
TEST_CASE("CHECK is a setting of tadah hpo: the plain fit writes no "
          "CHECK line, and no run reads a potential's",
          "[train][solvers][potential_content][run_settings][check]") {
  tadah::core::PeriodicTable::initialize();
  ScratchCwd cwd;
  LoggerAtWarning at_warning;
  write_ta_dataset(cwd.dir / "db.tadah", -1.0);
  Context plain = training_context_of("M_BLR BF_Linear");
  plain.add("DBFILE", "db.tadah");
  // The Gaussians of D2_BP do not vanish at RCUT2B: Cut_PT, C^3 there,
  // which a fit takes.
  plain.remove("RCTYPE2B");
  plain.add("RCTYPE2B", "Cut_PT");
  write_pot_file("plain.train", plain);
  std::ofstream("chk.train") << slurp("plain.train") << "CHECK true\n";
  struct Run {
    const char *name;
    CommandInput input;
    const char *potential;
  };
  std::ofstream("g.train") << "CHECK true\nCONFIG plain.train\n"
                              "OUTFILE g.tadah\n";
  std::ofstream("t.train") << "CONFIG plain.train\nOUTFILE t.tadah\n"
                              "CHECK true\n";
  const Run runs[] = {
      {"-c chk.train", CommandInput("TRAIN", {{"config", {"chk.train"}},
                                              {"outfile", {"chk.tadah"}}}),
       "chk.tadah"},
      {"CHECK above CONFIG",
       CommandInput("TRAIN", {{"config", {"g.train"}}}), "g.tadah"},
      {"CHECK below CONFIG",
       CommandInput("TRAIN", {{"config", {"t.train"}}}), "t.tadah"},
  };
  for (const Run &run : runs) {
    INFO(run.name);
    std::string printed;
    const std::string what = train_input_error(run.input, printed);
    INFO("thrown: " << what << "\nprinted:\n" << printed);
    REQUIRE(what.empty());
    REQUIRE(fs::exists(run.potential));
    INFO(run.potential << ":\n" << slurp(run.potential));
    CHECK(pot_line(run.potential, "CHECK").empty());
    CHECK(pot_line(run.potential, "WEIGHTS").size() == 2u);
    CHECK(read_record(run.potential).lines ==
          std::vector<std::string>{"DBFILE db.tadah", "CHECK true",
                                   std::string("OUTFILE ") + run.potential});
  }

  write_retrain_copy("seed.tadah", "CHECK true\n");
  const CommandInput input("HPO", {{"config", {"seed.tadah"}},
                                   {"hpotarget", {"config.hpo"}}});
  std::vector<Task> tasks =
      tadah::mlip::TaskFactory().createTasksFromInput(input);
  REQUIRE(tasks.size() == 1u);
  const Context &c = tasks[0].getContext();
  CHECK(c("CHECK") == std::vector<std::string>{"false"});
  CHECK(tasks[0].getKeyProvenance()->origin("CHECK").kind ==
        tadah::mlip::KeyOrigin::Kind::Default);
  CHECK(tadah::mlip::ignore_configuration_potential_lines(
            tasks[0].getContext(), tasks[0].getKeyProvenance(), "hpo") ==
        "tadah hpo: the configuration file seed.tadah is a potential (it has "
        "WEIGHTS): its CHECK true was a setting of the run that wrote it, not "
        "of this run, and is ignored (tadah keeps such keys in a potential's "
        "training record, not as key lines). This run takes its own CHECK "
        "from --check on the command line, or from a CHECK line in a "
        "configuration file that includes the potential with CONFIG (the "
        "Training page of the documentation, Retraining from a potential).");
}
