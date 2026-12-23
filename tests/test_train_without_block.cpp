// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train refuses a configuration without a FITMODE block
// (tadah/mlip/fit/without_block.h): the message on standard error, and on
// standard output the configuration with the block, written from the
// user's lines (the writer, tadah/mlip/fit/writer.h). One that names
// datasets: the message names the lines of its own files that are keys of
// the block. One that names none describes a potential and no fit, and
// nothing is printed.
// - Each configuration of today's form kept as a fixture
//   (fitmode_writer/without_block): the standard output of its refusal,
//   saved as a file, passes tadah train --dry-run and gives the potential
//   of the form without the block (fit_without_block.h), key line for key
//   line.
// - The message word for word: of the Quick Start's configuration, of the
//   retrain configuration of the training page, which includes the Quick
//   Start's potential (the potential's lines that the block holds are not
//   lines of the configuration), and of a configuration that includes the
//   Quick Start's configuration with CONFIG.
// - A copy of the Quick Start's potential with a DBFILE line appended (a
//   retrain from the potential's own file): the message names its own
//   lines; the text includes it with CONFIG, and its run gives the
//   potential of the copy's fit.
// - An option of the command line that sets a key (-o, -v) is the line of
//   its key in the text, and no line of the file in the message; a line of
//   the file that the option replaces is named, and so is a continued line,
//   by its first line.
// - The Quick Start's potential, which names no datasets: the message of a
//   file that describes no fit. The Quick Start's configuration without its
//   DBFILE line: the message names its lines of the block and the lines
//   that give the block its data, and the text with them runs.
// - --dry-run is refused as a run is, and no file is written.
// - The retired options of tadah train that set a key (--zero-com-force, -F,
//   --efilter, -S) are named with their lines, which the text holds; it
//   gives the fit of the form without the block with the options.
// - A line of a retired key (EWEIGHT) is named; the text holds it as it
//   stands, and a run of the text refuses it.
// - At VERBOSE 2 (-v 2, a VERBOSE line) the standard output is the text
//   alone, without a line of the log.
// - The notice of the retired keys of the configuration, of its own file or
//   of a potential that it includes, is on standard error once.
// Before the fix: tadah train ran the plain fit of such a file, with
// status 0 and nothing on standard output.
#include "catch2/catch.hpp"
#include "earlier_quickstart_potential.h"
#include "fit_without_block.h"
#include <tadah.mlip/cli/cli_task.h>
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/potential_format.h>
#include <tadah/mlip/fit/without_block.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>

#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_QUICKSTART_DIR
#error "TADAH_QUICKSTART_DIR must name docs/source/quickstart of the source tree"
#endif
#ifndef TADAH_CLI_EXAMPLES_DIR
#error "TADAH_CLI_EXAMPLES_DIR must name examples/CLI of the source tree"
#endif
#ifndef TADAH_WITHOUT_BLOCK_DIR
#error "TADAH_WITHOUT_BLOCK_DIR must name tests/fitmode_writer/without_block"
#endif

namespace {

namespace fs = std::filesystem;

/* The files of the directory @p source, as links in a scratch directory,
 * which is the working directory; with @p inputs, a directory of
 * configurations, its files in place of those of the same name. Restored
 * and removed on exit. */
struct Shipped {
  fs::path root, old;
  Shipped(const fs::path &source, const std::string &name,
          const fs::path &inputs = fs::path())
      : root(fs::temp_directory_path() /
             ("tadah_without_block_" + name + "_" +
              std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root);
    for (const auto &e : fs::directory_iterator(source))
      if (e.is_regular_file())
        fs::create_symlink(fs::absolute(e.path()),
                           root / e.path().filename());
    if (!inputs.empty())
      for (const auto &e : fs::directory_iterator(inputs)) {
        fs::remove(root / e.path().filename());
        fs::create_symlink(fs::absolute(e.path()),
                           root / e.path().filename());
      }
    fs::current_path(root);
  }
  ~Shipped() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

struct CliRun {
  int status = 0;
  std::string out;    // standard output
  std::string error;  // the refusal, without "ERROR: " and the line break
  std::string err;    // standard error, without a refusal that escapes
};

/* Runs `tadah <args...>` in process, in the working directory, with its
 * standard output and error in files. main() maps an escaping exception to
 * status 1, and so does this. */
CliRun run_tadah(std::vector<std::string> args) {
  std::vector<char *> argv;
  for (auto &a : args)
    argv.push_back(&a[0]);
  argv.push_back(nullptr);
  CliRun r;
  std::string what;
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const int saved_out = ::dup(STDOUT_FILENO), saved_err = ::dup(STDERR_FILENO);
  const int fo = ::open("run.stdout", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int fe = ::open("run.stderr", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  ::dup2(fo, STDOUT_FILENO);
  ::dup2(fe, STDERR_FILENO);
  ::close(fo);
  ::close(fe);
  {
    tadah::mlip::cli::TadahCLI cli;
    try {
      r.status = cli.run(static_cast<int>(args.size()), argv.data());
    } catch (const std::exception &e) {
      r.status = 1;
      what = e.what();
    }
  }
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  ::dup2(saved_out, STDOUT_FILENO);
  ::dup2(saved_err, STDERR_FILENO);
  ::close(saved_out);
  ::close(saved_err);
  r.out = slurp("run.stdout");
  r.err = slurp("run.stderr");
  r.error = what.empty() ? r.err : what;
  std::remove("run.stdout");
  std::remove("run.stderr");
  if (r.error.rfind("ERROR: ", 0) == 0)
    r.error = r.error.substr(7);
  while (!r.error.empty() && r.error.back() == '\n')
    r.error.pop_back();
  return r;
}

/* The key lines of the potential file @p path: its lines that are no
 * comment and not blank, in order. */
std::vector<std::string> key_lines(const std::string &path) {
  std::vector<std::string> out;
  std::istringstream in(slurp(path));
  std::string line;
  while (std::getline(in, line))
    if (!line.empty() && line[0] != '#' &&
        line.find_first_not_of(" \t") != std::string::npos)
      out.push_back(line);
  return out;
}

/* The refusal by tadah train of the configuration @p file without a
 * FITMODE block, with the further words @p args of the command line
 * (options), in the working directory: its message in @c error, its
 * standard output, the configuration with the block, in @c out. */
CliRun refuse(const std::string &file,
              const std::vector<std::string> &args = {}) {
  std::vector<std::string> command{"tadah", "train", "-c", file};
  command.insert(command.end(), args.begin(), args.end());
  CliRun r = run_tadah(command);
  CHECK(r.status == 1);
  return r;
}

/* The refusal of @p file, in the working directory: its text, saved as
 * fit.train, passes tadah train --dry-run and gives the potential of
 * @p file without the block, key line for key line, once tadah upgrade has
 * written the file of each potential of @p upgraded (potentials of an
 * earlier release that the text includes by those files). Returns the
 * refusal. */
CliRun require_printed_fit(const std::string &file,
                           const std::vector<std::string> &upgraded = {}) {
  tadah_tests::fit_without_block(file, "today.tadah");
  const CliRun refused = refuse(file);
  INFO(refused.error);
  CHECK(refused.error.rfind("tadah train: " + file +
                                " has no FITMODE block, and ",
                            0) == 0);
  REQUIRE(refused.out.find("\nFITMODE\n") != std::string::npos);
  for (const std::string &old : upgraded) {
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", old, "-o",
                                tadah::core::upgraded_path(old)});
    INFO(u.error);
    REQUIRE(u.status == 0);
  }
  std::ofstream("fit.train") << refused.out;
  const CliRun dry = run_tadah({"tadah", "train", "-c", "fit.train",
                                "--dry-run"});
  INFO(refused.out + dry.error);
  CHECK(dry.status == 0);
  CHECK(dry.out.find("tadah train --dry-run: fit.train passed the checks "
                     "before a run") != std::string::npos);
  const CliRun run = run_tadah({"tadah", "train", "-c", "fit.train", "-o",
                                "fit.tadah", "-v", "0"});
  INFO(run.error);
  REQUIRE(run.status == 0);
  CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
  return refused;
}

const char *const kPrinted =
    ". The same fit with the block is printed on standard output. Saved as "
    "a file, for example fit.train, it runs with: tadah train -c fit.train";

}  // namespace

TEST_CASE("The refusal of each configuration of today's form kept as a "
          "fixture prints the configuration that passes --dry-run and gives "
          "its potential",
          "[train_without_block]") {
  const fs::path fixtures(TADAH_WITHOUT_BLOCK_DIR);
  SECTION("examples/CLI/train_predict") {
    Shipped dir(fs::path(TADAH_CLI_EXAMPLES_DIR) / "train_predict",
                "train_predict", fixtures / "train_predict");
    require_printed_fit("config.train");
  }
  SECTION("examples/CLI/blip_embedding") {
    Shipped dir(fs::path(TADAH_CLI_EXAMPLES_DIR) / "blip_embedding",
                "blip_embedding", fixtures / "blip_embedding");
    require_printed_fit("config.train");
  }
  SECTION("examples/CLI/balance_table, config.train and esigma.train, "
          "which includes it") {
    Shipped dir(fs::path(TADAH_CLI_EXAMPLES_DIR) / "balance_table",
                "balance_table", fixtures / "balance_table");
    require_printed_fit("config.train");
    require_printed_fit("esigma.train");
  }
  SECTION("the Quick Start's configuration: the message word for word") {
    Shipped dir(TADAH_QUICKSTART_DIR, "quickstart", fixtures / "quickstart");
    const CliRun r = require_printed_fit("config.train");
    CHECK(r.error == std::string("tadah train: config.train has no FITMODE "
                                 "block, and 3 of its lines are keys of "
                                 "that block (DBFILE on line 1, STRESS on "
                                 "line 2, LAMBDA on line 34)") +
                         kPrinted);
  }
  SECTION("the retrain configuration of the training page: the lines of "
          "the potential it includes are no lines of it") {
    // Its datasets are those of the Quick Start, by the names of its page.
    Shipped dir(TADAH_QUICKSTART_DIR, "retrain", fixtures / "quickstart");
    // The form without the block includes the potential of its release,
    // which held the settings of its fit as key lines and has no format
    // line: the printed configuration includes the file that tadah upgrade
    // writes from it, which the message names with the command.
    tadah_tests::write_earlier_quickstart_potential("pot.tadah");
    const CliRun r = require_printed_fit("retrain.train", {"pot.tadah"});
    CHECK(r.error == std::string("tadah train: retrain.train has no FITMODE "
                                 "block, and 3 of its lines are keys of "
                                 "that block (DBFILE on line 2, WDBFILE on "
                                 "line 3, EFILTER on line 4)") +
                         kPrinted +
                         ". The printed configuration includes "
                         "pot.upgraded.tadah in place of pot.tadah, a "
                         "potential without the POTENTIAL_FORMAT line, which "
                         "tadah upgrade -p pot.tadah -o pot.upgraded.tadah "
                         "writes first");
    CHECK(r.out.rfind("CONFIG pot.upgraded.tadah\n", 0) == 0);
  }
}

TEST_CASE("The refusal of a configuration without a FITMODE block names the "
          "lines of an included file with the CONFIG line that includes it",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "included",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  std::ofstream("outer.train") << "# the Quick Start's fit\n"
                                  "CONFIG config.train\n";
  const CliRun r = require_printed_fit("outer.train");
  const std::string by = " of config.train (CONFIG on line 2 of outer.train)";
  CHECK(r.error == "tadah train: outer.train has no FITMODE block, and 3 of "
                   "its lines are keys of that block (DBFILE on line 1" +
                       by + ", STRESS on line 2" + by + ", LAMBDA on line 34" +
                       by + ")" + kPrinted);
}

/* The copy of a potential with DBFILE lines that a retrain of an earlier
 * release used is a potential of that release, without the format line: the
 * refusal names its DBFILE line, and the configuration printed includes the
 * file that tadah upgrade writes from it, which the message names with the
 * command. A copy of a potential of the current format with a DBFILE line
 * is refused at that line: such a potential holds the keys of its model
 * alone. */
TEST_CASE("The refusal of a copy of a potential with a DBFILE line names "
          "its own lines, and the configuration printed includes it",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "copy",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  const auto with_dbfile = [](std::string copy) {
    if (!copy.empty() && copy.back() != '\n')
      copy += "\n";
    std::size_t lines = 0;
    for (char c : copy)
      lines += c == '\n';
    std::ofstream("copy.tadah") << copy << "DBFILE db.train\n";
    return lines + 1;
  };
  SECTION("a copy of a potential of an earlier release") {
    const std::size_t at = with_dbfile(
        tadah_tests::earlier_quickstart_potential(slurp("pot.tadah")));
    const CliRun r = require_printed_fit("copy.tadah", {"copy.tadah"});
    CHECK(r.error.find("DBFILE on line " + std::to_string(at)) !=
          std::string::npos);
    CHECK(r.error.find(". The printed configuration includes "
                       "copy.upgraded.tadah in place of copy.tadah, a "
                       "potential without the POTENTIAL_FORMAT line, which "
                       "tadah upgrade -p copy.tadah -o copy.upgraded.tadah "
                       "writes first") != std::string::npos);
    CHECK(r.out.find("CONFIG copy.upgraded.tadah\n") != std::string::npos);
  }
  SECTION("a copy of a potential with the format line") {
    const std::size_t at = with_dbfile(slurp("pot.tadah"));
    const CliRun r = refuse("copy.tadah");
    CHECK(r.error == "Key DBFILE on line " + std::to_string(at) +
                         " of copy.tadah is not accepted here: DBFILE is a "
                         "setting of a fit, and a potential with the line "
                         "POTENTIAL_FORMAT 1 holds the keys of its model "
                         "alone. A potential of an earlier release, a file "
                         "without the POTENTIAL_FORMAT line, is written in "
                         "this format by tadah upgrade");
    CHECK(r.out.empty());
  }
}

TEST_CASE("The refusal of a configuration without a FITMODE block that "
          "names no datasets says that it describes a potential and no fit",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "potential");
  const CliRun r = refuse("pot.tadah");
  CHECK(r.error ==
        "tadah train: pot.tadah has no FITMODE block: it describes a "
        "potential and no fit. A fit names its data: the lines FITMODE, "
        "DATA, DBFILE with the datasets, ENDDATA, ENDFITMODE");
  CHECK(r.out.empty());
}

TEST_CASE("The refusal of a configuration without a FITMODE block writes "
          "each option of the command line that sets a key as the line of "
          "its key, and names the lines of the file alone",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "options",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  const CliRun r = refuse("config.train", {"-o", "out.tadah", "-v", "0"});
  CHECK(r.error == std::string("tadah train: config.train has no FITMODE "
                               "block, and 3 of its lines are keys of that "
                               "block (DBFILE on line 1, STRESS on line 2, "
                               "LAMBDA on line 34)") +
                       kPrinted);
  INFO(r.out);
  CHECK(r.out.find("\n    OUTFILE out.tadah\n") != std::string::npos);
  CHECK(r.out.find("\n    VERBOSE 0\n") != std::string::npos);
}

TEST_CASE("tadah train --dry-run refuses a configuration without a FITMODE "
          "block as a run does, and writes no file",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "dry_run",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  const CliRun run = refuse("config.train");
  const CliRun dry = refuse("config.train", {"--dry-run"});
  CHECK(dry.error == run.error);
  CHECK(dry.out == run.out);
  CHECK(dry.out.find("\nFITMODE\n") != std::string::npos);
  CHECK_FALSE(fs::exists("pot_single.tadah"));
}

TEST_CASE("The refusal of a configuration without a FITMODE block that "
          "names no datasets and holds keys of the block names its lines, "
          "and the configuration printed runs once its DATA block is added",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "no_data",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  // The Quick Start's configuration without its DBFILE line, line 1.
  const std::string whole = slurp("config.train");
  std::ofstream("nodata.train") << whole.substr(whole.find('\n') + 1);
  const CliRun r = refuse("nodata.train");
  CHECK(r.error ==
        "tadah train: nodata.train has no FITMODE block, and 2 of its lines "
        "are keys of that block (STRESS on line 1, LAMBDA on line 33). It "
        "names no datasets, so it describes no fit: the configuration with "
        "the block is printed on standard output, and a fit names its data "
        "inside FITMODE with the lines DATA, DBFILE with the datasets, "
        "ENDDATA. Saved as a file with those lines, for example fit.train, "
        "it runs with: tadah train -c fit.train");
  INFO(r.out);
  const std::size_t at = r.out.find("\nFITMODE\n");
  REQUIRE(at != std::string::npos);
  CHECK(r.out.find("DATA") == std::string::npos);
  // The text with the DATA block of the dataset of line 1 gives the fit of
  // the configuration with that line.
  std::string text = r.out;
  text.insert(at + 9, "    DATA\n        DBFILE db.train\n    ENDDATA\n");
  std::ofstream("fit.train") << text;
  tadah_tests::fit_without_block("config.train", "today.tadah");
  const CliRun dry = run_tadah({"tadah", "train", "-c", "fit.train",
                                "--dry-run"});
  INFO(dry.error);
  CHECK(dry.status == 0);
  const CliRun fit = run_tadah({"tadah", "train", "-c", "fit.train", "-o",
                                "fit.tadah", "-v", "0"});
  INFO(fit.error);
  REQUIRE(fit.status == 0);
  CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
}

TEST_CASE("The refusal of a configuration without a FITMODE block names a "
          "continued line by its first line, and a line of the file whose "
          "key an option sets",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "continued",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  // The Quick Start's configuration with its DBFILE line continued on a
  // second line, and a VERBOSE line, a run setting of the block, that the
  // option -v replaces.
  const std::string whole = slurp("config.train");
  std::ofstream("continued.train")
      << "DBFILE \\\n    db.train\nVERBOSE 2\n"
      << whole.substr(whole.find('\n') + 1);
  const CliRun r = refuse("continued.train", {"-v", "0"});
  CHECK(r.error == std::string("tadah train: continued.train has no "
                               "FITMODE block, and 4 of its lines are keys "
                               "of that block (DBFILE on line 1, VERBOSE on "
                               "line 3, STRESS on line 4, LAMBDA on line "
                               "36)") +
                       kPrinted);
  INFO(r.out);
  CHECK(r.out.find("\n    VERBOSE 0\n") != std::string::npos);
  CHECK(r.out.find("VERBOSE 2") == std::string::npos);
}

TEST_CASE("The refusal of a configuration without a FITMODE block with "
          "retired options names them and their lines, which the "
          "configuration printed holds, and it gives the fit of the "
          "options",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "retired",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  SECTION("one option") {
    const CliRun r = refuse("config.train", {"--zero-com-force"});
    CHECK(r.error == std::string("tadah train: config.train has no FITMODE "
                                 "block, and 3 of its lines are keys of "
                                 "that block (DBFILE on line 1, STRESS on "
                                 "line 2, LAMBDA on line 34)") +
                         kPrinted +
                         ". The option --zero-com-force is retired; its "
                         "line, ZERO_COM_FORCE true, is in the printed "
                         "configuration");
    INFO(r.out);
    CHECK(r.out.find("\n        ZERO_COM_FORCE true\n") != std::string::npos);
  }
  SECTION("two options, of the objective and of the data") {
    const CliRun r = refuse("config.train",
                            {"-F", "--efilter", "-8.05", "-8"});
    CHECK(r.error == std::string("tadah train: config.train has no FITMODE "
                                 "block, and 3 of its lines are keys of "
                                 "that block (DBFILE on line 1, STRESS on "
                                 "line 2, LAMBDA on line 34)") +
                         kPrinted +
                         ". The options --force and --efilter are retired; "
                         "their lines, FORCE true and EFILTER -8.05 -8, are "
                         "in the printed configuration");
    std::ofstream("fit.train") << r.out;
    tadah_tests::fit_without_block("config.train", "today.tadah",
                                   {{"FORCE", {"true"}},
                                    {"EFILTER", {"-8.05", "-8"}}});
    const CliRun fit = run_tadah({"tadah", "train", "-c", "fit.train", "-o",
                                  "fit.tadah", "-v", "0"});
    INFO(r.out + fit.error);
    REQUIRE(fit.status == 0);
    CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
  }
  SECTION("a potential, which names no datasets: its own lines of keys "
          "of the block are named") {
    // A potential of an earlier release, which held the settings of its
    // fit as key lines.
    tadah_tests::write_earlier_quickstart_potential("pot.tadah");
    const CliRun r = refuse("pot.tadah", {"-S"});
    CHECK(r.error.rfind("tadah train: pot.tadah has no FITMODE block, and 2 "
                        "of its lines are keys of that block (LAMBDA on line "
                        "38, STRESS on line 47). It names no datasets, so it "
                        "describes no fit: ",
                        0) == 0);
    CHECK(r.error.find(". The option --stress is retired; its line, STRESS "
                       "true, is in the printed configuration") !=
          std::string::npos);
    CHECK(r.out.find("STRESS true") != std::string::npos);
  }
}

TEST_CASE("The refusal of a configuration without a FITMODE block names its "
          "lines of retired keys, which the configuration printed holds as "
          "they stand, and a run of it refuses them",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "retired_key",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  std::ofstream("weights.train") << slurp("config.train")
                                 << "EWEIGHT    1.0\n";
  const CliRun r = refuse("weights.train");
  CHECK(r.error ==
        std::string("tadah train: weights.train has no FITMODE block, and 3 "
                    "of its lines are keys of that block (DBFILE on line 1, "
                    "STRESS on line 2, LAMBDA on line 34)") +
            kPrinted +
            ". Its line of a retired key (EWEIGHT on line 35) stands in the "
            "printed configuration as it is, under its reason and "
            "conversion, and a run refuses it until it is converted");
  INFO(r.out);
  CHECK(r.out.find("\nEWEIGHT    1.0\n") != std::string::npos);
  std::ofstream("fit.train") << r.out;
  const CliRun run = run_tadah({"tadah", "train", "-c", "fit.train", "-o",
                                "fit.tadah", "-v", "0"});
  CHECK(run.status == 1);
  CHECK(run.error.find("EWEIGHT 1.0 (line ") != std::string::npos);
  CHECK_FALSE(fs::exists("fit.tadah"));
}

/* Pins: at VERBOSE 2, given by -v 2 or by a VERBOSE 2 line of the file, the
 * standard output of the refusal is the configuration alone: saved as a
 * file, it passes --dry-run and gives the potential of the form without
 * the block.
 * Before the fix: it began with the log line "INFO: Running tadah train",
 * and tadah train refused the saved file at its line 1. */
TEST_CASE("The refusal of a configuration without a FITMODE block prints "
          "the configuration alone at VERBOSE 2, by -v 2 or by a VERBOSE "
          "line",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "verbose",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  std::ofstream("verbose.train") << "VERBOSE 2\n" << slurp("config.train");
  tadah_tests::fit_without_block("config.train", "today.tadah");
  const std::vector<std::pair<std::string, std::vector<std::string>>> runs{
      {"config.train", {"-v", "2"}}, {"verbose.train", {}}};
  for (const auto &run : runs) {
    INFO(run.first);
    const CliRun r = refuse(run.first, run.second);
    INFO(r.out);
    CHECK(r.out.find("INFO:") == std::string::npos);
    CHECK(r.out.find("    VERBOSE 2\n") != std::string::npos);
    std::ofstream("fit.train") << r.out;
    const CliRun dry = run_tadah({"tadah", "train", "-c", "fit.train",
                                  "--dry-run", "-v", "0"});
    INFO(dry.error);
    CHECK(dry.status == 0);
    const CliRun fit = run_tadah({"tadah", "train", "-c", "fit.train", "-o",
                                  "fit.tadah", "-v", "0"});
    INFO(fit.error);
    REQUIRE(fit.status == 0);
    CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
  }
}

/* Pins: the notice of the retired keys of the configuration is on standard
 * error once, before the refusal: of a line of its own file, and of a line
 * of a potential of an earlier release that it includes.
 * Before the fix: the refusal's writer parsed the configuration again, and
 * the notice was on standard error twice. */
TEST_CASE("The refusal of a configuration without a FITMODE block with "
          "lines of retired keys follows one notice of them",
          "[train_without_block]") {
  Shipped dir(TADAH_QUICKSTART_DIR, "retired_notice",
              fs::path(TADAH_WITHOUT_BLOCK_DIR) / "quickstart");
  const std::string notice =
      " is ignored by a prediction, as it changes nothing it gives, and "
      "refused by a fit (tadah explain EWEIGHT gives the reason and the "
      "conversion).\n";
  SECTION("a line of its own file") {
    std::ofstream("weights.train") << slurp("config.train")
                                   << "EWEIGHT    1.0\n";
    const CliRun r = refuse("weights.train");
    CHECK(r.err ==
          "WARNING: Retired key EWEIGHT (line 35 of weights.train)" + notice);
    CHECK(r.error.rfind("tadah train: weights.train has no FITMODE block, ",
                        0) == 0);
  }
  SECTION("a line of a potential of an earlier release that it includes") {
    tadah_tests::write_earlier_quickstart_potential("pot.tadah");
    std::string earlier = slurp("pot.tadah");
    if (!earlier.empty() && earlier.back() != '\n')
      earlier += "\n";
    std::size_t lines = 0;
    for (char c : earlier)
      lines += c == '\n';
    std::ofstream("pot.tadah") << earlier << "EWEIGHT           1\n";
    std::ofstream("include.train") << "CONFIG pot.tadah\nDBFILE db.train\n";
    const CliRun r = refuse("include.train");
    CHECK(r.err == "WARNING: Retired key EWEIGHT (line " +
                       std::to_string(lines + 1) + " of pot.tadah)" + notice);
    CHECK(r.error.rfind("tadah train: include.train has no FITMODE block, ",
                        0) == 0);
  }
}
