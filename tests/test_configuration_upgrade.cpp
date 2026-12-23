// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah upgrade --config OLD -o NEW writes the training configuration OLD
// with each deprecated and retired item that a rule of its entry converts
// replaced: a deprecated key, value or name whose entry sets rename by its
// replacement, where it stands in its line; the line of a retired key that
// deleting the line converts (by_deletion) and of a deprecated key whose
// value is ignored deleted. Every other line, comment and blank line is
// kept byte for byte, in its order, the lines of the FITMODE block too.
// The report on standard output lists each item converted, by its line of
// OLD; a WARNING on standard error lists each item that NEW keeps (a
// retired key that no rule converts, with its conversion; a deprecated
// item of a file that NEW includes with CONFIG; a renamed key whose
// replacement the configuration sets, in the file or in a file that it
// includes, and a renamed item of a line continued with a word split at
// its backslash, each kept with that reason), and the status is then 1. A
// file with CRLF line ends keeps them.
// tadah train --dry-run reads NEW without the deprecated items that it
// listed for OLD, and refuses it for the retired key kept alone; without
// that line it passes. tadah upgrade -p reads a deprecated key, value and
// name of a potential that its entry renames as its replacement; a
// deprecated key whose replacement the potential has keeps its name. The command refuses,
// writing nothing, a configuration that tadah train refuses as it reads it
// and -o naming the file of --config.
//
// The rules are marked for the test alone (core::DeprecationsOverride, over
// the deprecated items of the blueprint): the key NORM replaced by BIAS, the
// value GEOM of SGRID2B by LIN, the value 5.0 of RCUT2B by 5.5, the cutoff
// Cut_Cos by Cut_PT; MBLOCK (a key
// without effect), QUANTITY (retired, converted by deleting the line) and
// EWEIGHT (retired, converted by a formula) are those of the blueprint.
//
// Before the change: tadah upgrade refuses --config, and the status record
// of a deprecated item has no rule.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/blueprint_parser.h>
#include <tadah/core/deprecations.h>
#include <tadah/core/key_notice.h>

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif
#ifndef TADAH_LAMMPS_POTS_DIR
#error "TADAH_LAMMPS_POTS_DIR must name lammps/tests/tests_data/pots"
#endif

namespace {

namespace fs = std::filesystem;
using namespace tadah::core;

/* A scratch directory: work/data/ holds the training dataset of unit 1 of
 * the tutorial and work/case/, the working directory while it lives, a
 * copy of ta_blip_1.5.0.tadah; the standard output and error of a run go
 * to files beside work/. Restored and removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_configuration_upgrade_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "work" / "data");
    fs::create_directories(root / "work" / "case");
    fs::copy_file(fs::path(TADAH_TUTORIAL_DIR) / "data" /
                      "ta_eos_train.tadahdb",
                  root / "work" / "data" / "ta_eos_train.tadahdb");
    fs::copy_file(fs::path(TADAH_LAMMPS_POTS_DIR) / "ta_blip_1.5.0.tadah",
                  root / "work" / "case" / "old.tadah");
    fs::current_path(root / "work" / "case");
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
  Scratch(const Scratch &) = delete;
  Scratch &operator=(const Scratch &) = delete;
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

void write(const std::string &name, const std::string &text) {
  std::ofstream(name, std::ios::binary) << text;
}

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
  std::vector<std::string> notices;  // the notices of its reads
};

/* Runs `tadah <args...>` in process, in the working directory, with its
 * standard output and error in files beside work/ and the notices of its
 * reads in a capture of its own (each deprecated item is listed once per
 * capture). main() maps an escaping exception to status 1, and so does
 * this. */
CliRun run_tadah(std::vector<std::string> args) {
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  argv.push_back(nullptr);
  CliRun r;
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const int saved_out = ::dup(STDOUT_FILENO), saved_err = ::dup(STDERR_FILENO);
  const int fo = ::open("../../run.stdout", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int fe = ::open("../../run.stderr", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  ::dup2(fo, STDOUT_FILENO);
  ::dup2(fe, STDERR_FILENO);
  ::close(fo);
  ::close(fe);
  {
    IgnoredKeyNoticeCapture notices;
    {
      tadah::mlip::cli::TadahCLI cli;
      try {
        r.status = cli.run(static_cast<int>(args.size()), argv.data());
      } catch (const std::exception &e) {
        r.status = 1;
        r.what = e.what();
      }
    }
    r.notices = notices.notices();
  }
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  ::dup2(saved_out, STDOUT_FILENO);
  ::dup2(saved_err, STDERR_FILENO);
  ::close(saved_out);
  ::close(saved_err);
  r.out = slurp("../../run.stdout");
  r.err = slurp("../../run.stderr");
  return r;
}

/* The deprecated items of the blueprint, with the rules of the test: the
 * key NORM replaced by BIAS, the value GEOM of SGRID2B by LIN, the value 5.0
 * of RCUT2B by 5.5, the cutoff Cut_Cos by Cut_PT, each renamed
 * (Deprecation::rename). */
Deprecations marked_for_test() {
  Deprecations d = Deprecations::from_blueprint();
  d.add(DeprecatedItem{DeprecatedKind::Key, "NORM", "",
                       Deprecation{"A test key.", "BIAS", "", false, true}});
  d.add(DeprecatedItem{DeprecatedKind::Value, "GEOM", "SGRID2B",
                       Deprecation{"A test value.", "LIN", "", false, true}});
  d.add(DeprecatedItem{DeprecatedKind::Value, "5.0", "RCUT2B",
                       Deprecation{"A test value.", "5.5", "", false, true}});
  d.add(DeprecatedItem{DeprecatedKind::Name, "Cut_Cos", "",
                       Deprecation{"A test name.", "Cut_PT", "", false, true}});
  return d;
}

/* The architecture of unit 1 of the tutorial with the items of an earlier
 * release, and its plain fit. */
const std::string kOld =
    "# Unit 1 with the items of an earlier release.\n"
    "INIT2B     true\n"
    "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
    "RCTYPE2B   Cut_Cos    # a deprecated name\n"
    "RCUT2B     5.3\n"
    "\n"
    "CGRID2B    LIN 9 2.0 4.0\n"
    "SGRID2B    GEOM 9 2.25 \\\n"
    "           2.25       # a deprecated value, on a continued line\n"
    "MODEL      M_BLR BF_Linear\n"
    "NORM       false      # a deprecated key\n"
    "MBLOCK     64         # a deprecated key without effect\n"
    "QUANTITY   energy     # retired: deleting the line converts it\n"
    "EWEIGHT    1.0        # retired: a formula converts it\n"
    "FITMODE\n"
    "    # NORM false, in a comment of the block\n"
    "    DATA\n"
    "        DBFILE  ../data/ta_eos_train.tadahdb\n"
    "    ENDDATA\n"
    "ENDFITMODE\n";

/* kOld as tadah upgrade --config writes it. */
const std::string kNew =
    "# Unit 1 with the items of an earlier release.\n"
    "INIT2B     true\n"
    "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
    "RCTYPE2B   Cut_PT    # a deprecated name\n"
    "RCUT2B     5.3\n"
    "\n"
    "CGRID2B    LIN 9 2.0 4.0\n"
    "SGRID2B    LIN 9 2.25 \\\n"
    "           2.25       # a deprecated value, on a continued line\n"
    "MODEL      M_BLR BF_Linear\n"
    "BIAS       false      # a deprecated key\n"
    "EWEIGHT    1.0        # retired: a formula converts it\n"
    "FITMODE\n"
    "    # NORM false, in a comment of the block\n"
    "    DATA\n"
    "        DBFILE  ../data/ta_eos_train.tadahdb\n"
    "    ENDDATA\n"
    "ENDFITMODE\n";

/* The conversion of the retired key @p key in its blueprint entry. */
std::string conversion(const std::string &key) {
  return BlueprintParser::getKeysMapRef().at(key).retired.conversion;
}

/* Whether a notice of @p notices holds @p text. */
bool noticed(const std::vector<std::string> &notices,
             const std::string &text) {
  for (const std::string &n : notices)
    if (n.find(text) != std::string::npos) return true;
  return false;
}

}  // namespace

TEST_CASE("tadah upgrade --config: a configuration with a deprecated key, "
          "value and name, a key without effect and two retired keys is "
          "written with each item that a rule converts replaced and every "
          "other line kept byte for byte, and tadah train --dry-run reads "
          "it without the deprecated items",
          "[upgrade][TadahCLI][deprecations]") {
  const DeprecationsOverride marked(marked_for_test());
  Scratch s;
  write("old.train", kOld);

  const CliRun r = run_tadah(
      {"tadah", "upgrade", "--config", "old.train", "-o", "new.train"});
  INFO(r.what + r.err + r.out);
  CHECK(r.status == 1);
  CHECK(r.what.empty());
  CHECK(slurp("new.train") == kNew);
  CHECK(slurp("old.train") == kOld);
  CHECK(r.out ==
        "Items of old.train that new.train converts:\n"
        "  name Cut_Cos (line 4): replaced by Cut_PT\n"
        "  value GEOM of SGRID2B (lines 8 to 9): replaced by LIN\n"
        "  key NORM (line 11): replaced by BIAS\n"
        "  key MBLOCK (line 12): line deleted; its value is ignored\n"
        "  key QUANTITY (line 13): line deleted; no replacement\n"
        "Wrote new.train\n");
  CHECK(r.err == "WARNING: new.train keeps 1 deprecated or retired item:\n"
                 "  key EWEIGHT (line 12 of new.train): retired. " +
                     conversion("EWEIGHT") + "\n");

  // The dry run of OLD lists its deprecated items; that of NEW lists none,
  // and refuses the retired key that NEW keeps, alone.
  const CliRun before = run_tadah({"tadah", "train", "-c", "old.train", "-o",
                                   "pot.tadah", "--dry-run"});
  INFO(before.what + before.err + before.out);
  CHECK(noticed(before.notices, "4 deprecated items:"));
  CHECK(before.status == 1);

  const CliRun after = run_tadah({"tadah", "train", "-c", "new.train", "-o",
                                  "pot.tadah", "--dry-run"});
  INFO(after.what + after.err + after.out);
  CHECK_FALSE(noticed(after.notices, "deprecated"));
  CHECK(after.status == 1);
  const std::string refusal = after.what + after.err;
  CHECK(refusal.find("EWEIGHT 1.0 (line 12 of new.train)") !=
        std::string::npos);
  for (const std::string gone : {"NORM", "MBLOCK", "QUANTITY", "Cut_Cos",
                                 "GEOM"}) {
    INFO(gone);
    CHECK(refusal.find(gone) == std::string::npos);
  }

  // Without the line of the retired key, the dry run passes, with no
  // notice.
  std::string current = kNew;
  current.erase(current.find("EWEIGHT"),
                current.find("FITMODE") - current.find("EWEIGHT"));
  write("current.train", current);
  const CliRun passed = run_tadah({"tadah", "train", "-c", "current.train",
                                   "-o", "pot.tadah", "--dry-run"});
  INFO(passed.what + passed.err + passed.out);
  CHECK(passed.status == 0);
  CHECK(passed.notices.empty());
  CHECK_FALSE(fs::exists("pot.tadah"));
}

TEST_CASE("tadah upgrade --config: a configuration without an item to "
          "convert is written byte for byte, without a line break at its "
          "end too, with the status 0",
          "[upgrade][TadahCLI][deprecations]") {
  Scratch s;
  const std::string text =
      "INIT2B     true   # the pair term\n"
      "\tTYPE2B D2_Blip5 9 9 Ta Ta\n"
      "RCTYPE2B   Cut_PT\n"
      "   \n"
      "RCUT2B     5.3\n"
      "CGRID2B    LIN 9 2.0 4.0\n"
      "SGRID2B    LIN 9 2.25 2.25\n"
      "MODEL      M_BLR BF_Linear";
  write("old.train", text);
  const CliRun r = run_tadah(
      {"tadah", "upgrade", "--config", "old.train", "-o", "new.train"});
  INFO(r.what + r.err + r.out);
  CHECK(r.status == 0);
  CHECK(slurp("new.train") == text);
  CHECK(r.out == "Wrote new.train\n");
  CHECK(r.err.empty());
}

TEST_CASE("tadah upgrade --config: a deprecated item of a file that the "
          "configuration includes with CONFIG is kept and listed, and the "
          "file is not changed",
          "[upgrade][TadahCLI][deprecations]") {
  const DeprecationsOverride marked(marked_for_test());
  Scratch s;
  const std::string arch = "INIT2B     true\n"
                           "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                           "RCTYPE2B   Cut_Cos\n"
                           "RCUT2B     5.3\n"
                           "CGRID2B    LIN 9 2.0 4.0\n"
                           "SGRID2B    LIN 9 2.25 2.25\n"
                           "MODEL      M_BLR BF_Linear\n";
  write("ta.arch", arch);
  write("old.train", "CONFIG ta.arch\nQUANTITY energy\n");
  const CliRun r = run_tadah(
      {"tadah", "upgrade", "--config", "old.train", "-o", "new.train"});
  INFO(r.what + r.err + r.out);
  CHECK(r.status == 1);
  CHECK(slurp("new.train") == "CONFIG ta.arch\n");
  CHECK(slurp("ta.arch") == arch);
  CHECK(r.out == "Items of old.train that new.train converts:\n"
                 "  key QUANTITY (line 2): line deleted; no replacement\n"
                 "Wrote new.train\n");
  CHECK(r.err == "WARNING: new.train keeps 1 deprecated or retired item:\n"
                 "  name Cut_Cos (line 3 of ta.arch): replaced by Cut_PT\n");
}

TEST_CASE("tadah upgrade --config: a deprecated key whose replacement is "
          "the key of another line of the configuration keeps its name, and "
          "is listed",
          "[upgrade][TadahCLI][deprecations]") {
  const DeprecationsOverride marked(marked_for_test());
  Scratch s;
  const std::string text = "BIAS true\nNORM false\n";
  write("old.train", text);
  const CliRun r = run_tadah(
      {"tadah", "upgrade", "--config", "old.train", "-o", "new.train"});
  INFO(r.what + r.err + r.out);
  CHECK(r.status == 1);
  CHECK(slurp("new.train") == text);
  CHECK(r.out == "Wrote new.train\n");
  CHECK(r.err == "WARNING: new.train keeps 1 deprecated or retired item:\n"
                 "  key NORM (line 2 of new.train): replaced by BIAS; kept, "
                 "as the configuration sets BIAS\n");
}

TEST_CASE("tadah upgrade --config: a deprecated key whose replacement a "
          "file that the configuration includes sets keeps its name, and is "
          "listed; the configuration is not refused",
          "[upgrade][TadahCLI][deprecations]") {
  const DeprecationsOverride marked(marked_for_test());
  Scratch s;
  write("ta.arch", "BIAS true\n");
  const std::string text = "CONFIG ta.arch\nNORM false\n";
  write("old.train", text);
  const CliRun r = run_tadah(
      {"tadah", "upgrade", "--config", "old.train", "-o", "new.train"});
  INFO(r.what + r.err + r.out);
  CHECK(r.status == 1);
  CHECK(r.what.empty());
  CHECK(slurp("new.train") == text);
  CHECK(r.out == "Wrote new.train\n");
  CHECK(r.err == "WARNING: new.train keeps 1 deprecated or retired item:\n"
                 "  key NORM (line 2 of new.train): replaced by BIAS; kept, "
                 "as the configuration sets BIAS\n");
}

TEST_CASE("tadah upgrade --config: a renamed item of a line continued with "
          "a word split at its backslash is kept with the line, its comments "
          "and its continuation, and listed",
          "[upgrade][TadahCLI][deprecations]") {
  const DeprecationsOverride marked(marked_for_test());
  Scratch s;
  const std::string text = "MBLOCK 64\n"
                           "RCTYPE2B   Cut_\\\n"
                           "Cos       # the cutoff, split\n"
                           "INIT2B true\n";
  write("old.train", text);
  const CliRun r = run_tadah(
      {"tadah", "upgrade", "--config", "old.train", "-o", "new.train"});
  INFO(r.what + r.err + r.out);
  CHECK(r.status == 1);
  CHECK(slurp("new.train") == text.substr(text.find('\n') + 1));
  CHECK(r.out == "Items of old.train that new.train converts:\n"
                 "  key MBLOCK (line 1): line deleted; its value is ignored\n"
                 "Wrote new.train\n");
  CHECK(r.err == "WARNING: new.train keeps 1 deprecated or retired item:\n"
                 "  name Cut_Cos (lines 1 to 2 of new.train): replaced by "
                 "Cut_PT; kept, as a word of its line is split at a "
                 "backslash\n");
}

TEST_CASE("tadah upgrade --config: a configuration with CRLF line ends "
          "keeps them",
          "[upgrade][TadahCLI][deprecations]") {
  const DeprecationsOverride marked(marked_for_test());
  Scratch s;
  write("old.train", "INIT2B     true\r\n"
                     "MBLOCK     64\r\n"
                     "RCTYPE2B   Cut_Cos    # the cutoff\r\n"
                     "NORM       false\r\n");
  const CliRun r = run_tadah(
      {"tadah", "upgrade", "--config", "old.train", "-o", "new.train"});
  INFO(r.what + r.err + r.out);
  CHECK(r.status == 0);
  CHECK(slurp("new.train") == "INIT2B     true\r\n"
                              "RCTYPE2B   Cut_PT    # the cutoff\r\n"
                              "BIAS       false\r\n");
  CHECK(r.err.empty());
}

TEST_CASE("tadah upgrade --config refuses, and writes nothing for, a "
          "configuration that tadah train refuses as it reads it and an "
          "output that is its input",
          "[upgrade][TadahCLI]") {
  Scratch s;
  SECTION("a key of no release") {
    write("old.train", "INIT2B true\nFOOBAR 1\n");
    const CliRun r = run_tadah(
        {"tadah", "upgrade", "--config", "old.train", "-o", "new.train"});
    CHECK(r.status == 1);
    CHECK(r.what.rfind("Invalid key FOOBAR on line 2 of old.train", 0) == 0);
    CHECK_FALSE(fs::exists("new.train"));
  }
  SECTION("-o naming the file of --config") {
    write("old.train", kOld);
    const CliRun r = run_tadah(
        {"tadah", "upgrade", "--config", "old.train", "-o", "./old.train"});
    CHECK(r.status == 1);
    CHECK(r.what == "tadah upgrade: -o ./old.train names the configuration "
                    "that --config reads, which the command does not write "
                    "over: -o names another file");
    CHECK(slurp("old.train") == kOld);
  }
}

/* The words of the key line of @p key of the potential @p text, among its
 * lines that are no comment; empty for none. */
static std::vector<std::string> key_line(const std::string &text,
                                         const std::string &key) {
  std::istringstream lines(text);
  for (std::string l; std::getline(lines, l);) {
    std::istringstream words(l);
    std::vector<std::string> w;
    for (std::string word; words >> word;) w.push_back(word);
    if (!w.empty() && w[0] == key) return w;
  }
  return {};
}

/* The line, from 1, of the first line of @p text that begins with @p key. */
static std::size_t line_of(const std::string &text,
                           const std::string &key) {
  const std::size_t at = text.find("\n" + key);
  REQUIRE(at != std::string::npos);
  return 2 + static_cast<std::size_t>(
                 std::count(text.begin(), text.begin() + at, '\n'));
}

TEST_CASE("tadah upgrade -p: a deprecated key, value and name of a "
          "potential that their entries rename are written as their "
          "replacements, and the report names each by its line; a key whose "
          "replacement the potential has keeps its name",
          "[upgrade][TadahCLI][deprecations]") {
  const DeprecationsOverride marked(marked_for_test());
  Scratch s;
  SECTION("without BIAS: NORM is replaced by BIAS") {
    std::string old = slurp("old.tadah");
    const std::size_t bias = old.find("\nBIAS");
    REQUIRE(bias != std::string::npos);
    old.erase(bias + 1, old.find('\n', bias + 1) - bias);
    write("old.tadah", old);
    const CliRun r =
        run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o", "new.tadah"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    CHECK(r.out.find(
              "Items of old.tadah that new.tadah converts:\n"
              "  key NORM (line " + std::to_string(line_of(old, "NORM")) +
              "): replaced by BIAS\n"
              "  name Cut_Cos (line " +
              std::to_string(line_of(old, "RCTYPE2B")) +
              "): replaced by Cut_PT\n"
              "  value 5.0 of RCUT2B (line " +
              std::to_string(line_of(old, "RCUT2B")) +
              "): replaced by 5.5\nWrote new.tadah\n") != std::string::npos);
    const std::string upgraded = slurp("new.tadah");
    CHECK(key_line(upgraded, "BIAS") ==
          std::vector<std::string>{"BIAS", "false"});
    CHECK(key_line(upgraded, "RCTYPE2B") ==
          std::vector<std::string>{"RCTYPE2B", "Cut_PT"});
    const std::vector<std::string> rcut = key_line(upgraded, "RCUT2B");
    REQUIRE(rcut.size() == 2u);
    CHECK(std::stod(rcut[1]) == 5.5);
  }
  SECTION("with BIAS: NORM keeps its name, and BIAS its value") {
    const std::string old = slurp("old.tadah");
    const CliRun r =
        run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o", "new.tadah"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    CHECK(r.out.find("  key NORM") == std::string::npos);
    CHECK(r.out.find("  name Cut_Cos (line " +
                     std::to_string(line_of(old, "RCTYPE2B")) +
                     "): replaced by Cut_PT\n") != std::string::npos);
    CHECK(key_line(slurp("new.tadah"), "RCTYPE2B") ==
          std::vector<std::string>{"RCTYPE2B", "Cut_PT"});
  }
}
