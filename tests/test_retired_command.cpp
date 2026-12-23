// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah hpo is retired: tadah refuses it with one message on standard
// error, and when its command line names its training configuration and
// its target file (and its validation configuration) it prints on standard
// output the configuration of those files in the current form, with its
// FITMODE block, which runs under tadah train.
//  - For the three files of tutorial unit 1 the printed configuration,
//    saved as a file, runs under tadah train and gives the tables and the
//    best loss of the nested fit of those files (that of tadah hpo, run
//    without the command), and the best loss and RCUT2B that the page
//    quotes.
//  - With --check, or a line CHECK true in the training configuration, the
//    message names tadah train --dry-run.
//  - Without the files, with -h, and in tadah explain hpo: the message
//    alone, which names what replaces the command; tadah -h lists no
//    tadah hpo.
//  - A file that the parse of tadah hpo refuses gets that refusal, and
//    nothing is printed on standard output.
//  - A target file with OPTIM ALPHA or OPTIM BETA, which no stage fits: the
//    message names that line, which the printed configuration cannot carry
//    over, and the refusal of tadah train of the saved text; a line
//    continued with a backslash once, by its key and all its physical
//    lines.
//  - PARAM REPLICAS AUTO beside THREADS in an EXPLORE block of
//    TADAH:ANNEAL_PT: the printed configuration has the number of replicas
//    that AUTO takes, runs under tadah train and gives the tables of the
//    nested fit of the three files.
// Before the fix: tadah hpo runs the nested fit, and tadah explain hpo
// prints the help of the command.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>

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
#ifndef TADAH_THREE_FILES_DIR
#error "TADAH_THREE_FILES_DIR must name tests/fitmode_writer/three_files"
#endif

#ifdef TADAH_ENABLE_SOLVERS

#include "nested_without_command.h"

namespace {

namespace fs = std::filesystem;

/* The datasets of tutorial unit 1 in data/ of a scratch directory, and the
 * working directories of a case beside each other under tutorial/, where
 * the files name the data as ../../data/. Restored and removed on exit. */
struct Tutorial {
  fs::path root, old;
  Tutorial()
      : root(fs::temp_directory_path() /
             ("tadah_retired_command_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
  }
  ~Tutorial() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
  /* Makes tutorial/@p name the working directory, with the three files of
   * unit 1 in it. */
  void in(const std::string &name) const {
    const fs::path dir = root / "tutorial" / name;
    fs::create_directories(dir);
    const fs::path unit1 =
        fs::path(TADAH_THREE_FILES_DIR) / "tutorial" / "unit1";
    for (const char *f : {"config.train", "config.val", "config.hpo"})
      fs::copy_file(unit1 / f, dir / f, fs::copy_options::overwrite_existing);
    fs::current_path(dir);
  }
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
};

/* Runs `tadah <args...>` in process, in the working directory, with its
 * standard output and error in files beside it. main() maps an escaping
 * exception to status 1, and so does this. */
CliRun run_tadah(std::vector<std::string> args) {
  std::vector<char *> argv;
  for (auto &a : args)
    argv.push_back(&a[0]);
  argv.push_back(nullptr);
  CliRun r;
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const int saved_out = ::dup(STDOUT_FILENO), saved_err = ::dup(STDERR_FILENO);
  const int fo = ::open("../run.stdout", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int fe = ::open("../run.stderr", O_WRONLY | O_CREAT | O_TRUNC, 0644);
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
      r.what = e.what();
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
  r.out = slurp("../run.stdout");
  r.err = slurp("../run.stderr");
  return r;
}

/* The rows of the table @p path, each as its words one blank apart,
 * without the column IT-TIME/ms (the time of each evaluation), the number
 * of each evaluation less @p before: the runs of one process number their
 * evaluations on from those of the runs before. */
std::vector<std::string> table_rows(const fs::path &path, long before) {
  std::istringstream in(slurp(path));
  std::vector<std::string> out;
  std::size_t drop = std::string::npos, number = std::string::npos;
  for (std::string line; std::getline(in, line);) {
    std::istringstream words(line);
    std::vector<std::string> w;
    for (std::string x; words >> x;)
      w.push_back(x);
    if (out.empty()) {
      const auto at = std::find(w.begin(), w.end(), "IT-TIME/ms");
      drop = at == w.end() ? w.size() : static_cast<std::size_t>(at - w.begin());
      if (!w.empty() && w.front() == "#ITERATION")
        number = 0;
      if (!w.empty() && w.front() == "#IMPROVEMENT")
        number = 1;
    } else if (number < w.size() && w.front()[0] != '#') {
      w[number] = std::to_string(std::stol(w[number]) - before);
    }
    std::string row;
    for (std::size_t k = 0; k < w.size(); ++k)
      if (k != drop)
        row += (row.empty() ? "" : " ") + w[k];
    out.push_back(row);
  }
  return out;
}

/* The number of the evaluations that the runs of this process made before
 * the run in @p dir: the first of its stage2_loss.tadah, less one. */
long evaluations_before(const fs::path &dir) {
  std::istringstream in(slurp(dir / "stage2_loss.tadah"));
  std::string line;
  while (std::getline(in, line))
    if (!line.empty() && line[0] != '#')
      return std::stol(line) - 1;
  return 0;
}

const std::string kRetired =
    "tadah hpo is retired: tadah train runs nested fitting, from one "
    "configuration. Replaced by: ";
const std::string kAlone =
    kRetired +
    "a configuration with a FITMODE block of STRATEGY NFP, run with tadah "
    "train -c; tadah hpo with -c, --hpotarget and --validation prints it on "
    "standard output from its three files.";

}  // namespace

TEST_CASE("tadah hpo is refused, and the configuration it prints for the "
          "three files of unit 1 runs under tadah train and gives the "
          "tables of their nested fit",
          "[solvers][retired]") {
  const Tutorial t;
  t.in("today");
  tadah_tests::fit_three_files("config.train", "config.hpo", "config.val",
                               {{"VERBOSE", {"0"}}});
  t.in("refused");
  const CliRun r =
      run_tadah({"tadah", "hpo", "-c", "config.train", "--validation",
                 "config.val", "--hpotarget", "config.hpo", "-v", "0"});
  CHECK(r.status == 1);
  CHECK(r.what ==
        kRetired +
            "the configuration printed on standard output, which is "
            "config.train, config.hpo and config.val in the current format. "
            "Saved as a file, for example nested.train, it runs with: tadah "
            "train -c nested.train");
  INFO(r.out);
  REQUIRE(r.out.find("FITMODE\n") != std::string::npos);
  std::ofstream("nested.train") << r.out;
  const CliRun run = run_tadah({"tadah", "train", "-c", "nested.train"});
  INFO(run.what + run.err);
  REQUIRE(run.status == 0);
  const fs::path today = t.root / "tutorial" / "today";
  const fs::path saved = t.root / "tutorial" / "refused";
  const long bt = evaluations_before(today), bs = evaluations_before(saved);
  for (const char *table :
       {"stage2_loss.tadah", "stage2_params.tadah", "stage2_stats.tadah", "stage2_outvar.tadah",
        "stage2_best_loss.tadah", "stage2_best_params.tadah", "stage2_best_stats.tadah",
        "stage2_best_outvar.tadah", "stage2_bounds.tsv"}) {
    INFO(table);
    REQUIRE(fs::exists(today / table));
    REQUIRE(fs::exists(saved / table));
    // The legend of a FITMODE block names RANK_TOL, not OALGO[2].
    CHECK(tadah_tests::fitmode_legend(table_rows(today / table, bt)) ==
          table_rows(saved / table, bs));
  }
  // The best loss of the search: its second improvement, at evaluation 5.
  const std::vector<std::string> best =
      table_rows(saved / "stage2_best_loss.tadah", bs);
  REQUIRE(best.size() == 3);
  CHECK(best.back() == "2 5 1 2.818436e-02 2.818436e-02 2.818436e-02");
}

TEST_CASE("tadah hpo --check, or a line CHECK true, is refused with tadah "
          "train --dry-run",
          "[solvers][retired]") {
  const Tutorial t;
  t.in("check");
  const std::string head =
      kRetired + "the configuration printed on standard output, which is ";
  const std::string tail = " in the current format. Saved as a file, for "
                           "example nested.train, it runs with: tadah train "
                           "--dry-run -c nested.train";
  {
    const CliRun r = run_tadah({"tadah", "hpo", "--check", "-c",
                                "config.train", "--hpotarget", "config.hpo"});
    CHECK(r.status == 1);
    CHECK(r.what == head + "config.train and config.hpo" + tail);
    CHECK(r.out.find("FITMODE\n") != std::string::npos);
  }
  {
    std::ofstream("check.train") << "CONFIG config.train\nCHECK true\n";
    const CliRun r =
        run_tadah({"tadah", "hpo", "-c", "check.train", "--hpotarget",
                   "config.hpo", "--validation", "config.val"});
    CHECK(r.status == 1);
    CHECK(r.what == head + "check.train, config.hpo and config.val" + tail);
    // The printed configuration holds no CHECK line.
    CHECK(r.out.find("CHECK") == std::string::npos);
  }
}

TEST_CASE("tadah hpo without its files, tadah hpo -h and tadah explain hpo "
          "give the message alone, and tadah -h lists no tadah hpo",
          "[solvers][retired]") {
  const Tutorial t;
  t.in("alone");
  for (const std::vector<std::string> &args :
       std::vector<std::vector<std::string>>{
           {"tadah", "hpo"},
           {"tadah", "hpo", "-h"},
           {"tadah", "hpo", "-c", "config.train"},
           {"tadah", "hpo", "--nosuchoption", "-c", "config.train",
            "--hpotarget", "config.hpo"}}) {
    INFO(args.size() << " words, the last " << args.back());
    const CliRun r = run_tadah(args);
    CHECK(r.status == 1);
    CHECK(r.what == kAlone);
    CHECK(r.out.empty());
  }
  {
    const CliRun r = run_tadah({"tadah", "explain", "hpo"});
    CHECK(r.status == 0);
    CHECK(r.out == kAlone + "\n");
  }
  {
    const CliRun r = run_tadah({"tadah", "-h"});
    CHECK(r.status == 0);
    CHECK(r.out.find("hpo") == std::string::npos);
  }
}

/* Pins: a target file that tadah hpo ran, with OPTIM ALPHA or OPTIM BETA,
 * a setting of the objective that no stage fits: the printed configuration
 * has the FIT line of its path, which tadah train refuses, and the message
 * names the line of the target file that it cannot carry over and that
 * refusal, as tadah train --dry-run of the saved text gives it.
 * Before the fix: the message said "it runs with: tadah train -c
 * nested.train". */
TEST_CASE("tadah hpo of a target file with OPTIM ALPHA or OPTIM BETA names "
          "the line that the printed configuration cannot carry over, and "
          "the refusal of tadah train",
          "[solvers][retired]") {
  const Tutorial t;
  for (const std::string key : {"ALPHA", "BETA"}) {
    INFO(key);
    t.in("optim_" + key);
    std::size_t line = 1;
    for (const char c : slurp("config.hpo"))
      line += c == '\n';
    std::ofstream("config.hpo", std::ios::app)
        << "OPTIM      " << key << " (1) 0.5 2.0\n";
    const CliRun r = run_tadah({"tadah", "hpo", "-c", "config.train",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    CHECK(r.status == 1);
    REQUIRE(r.out.find("FIT        STAGE1.OBJECTIVE." + key + " (1) 0.5 2.0") !=
            std::string::npos);
    std::ofstream("nested.train") << r.out;
    const CliRun dry =
        run_tadah({"tadah", "train", "--dry-run", "-c", "nested.train"});
    INFO(dry.what + dry.err);
    CHECK(dry.status == 1);
    CHECK(dry.what.rfind("Key FIT on line ", 0) == 0);
    CHECK(dry.what.find("STAGE1.OBJECTIVE." + key +
                        " is an objective setting that no stage fits") !=
          std::string::npos);
    CHECK(r.what ==
          kRetired +
              "the configuration printed on standard output, which is "
              "config.train, config.hpo and config.val in the current "
              "format. It cannot carry over OPTIM on line " +
              std::to_string(line) +
              " of config.hpo. Saved as a file, for example nested.train, it "
              "is refused by tadah train -c nested.train: " +
              dry.what);
  }
}

/* Pins: a target file that tadah hpo ran, whose OPTIM ALPHA line, which
 * the printed configuration cannot carry over, is continued with a
 * backslash on two or on three physical lines, below the lines of unit 1
 * that it carries over: the message names the line once, by its key and
 * all its physical lines ("It cannot carry over OPTIM on lines 15 to 16 of
 * config.hpo"); a line of one physical line is named by that line, as
 * before.
 * Before the fix: each physical line was named apart, by its first word
 * ("OPTIM on line 15 of config.hpo and 0.5 on line 16 of config.hpo"). */
TEST_CASE("tadah hpo names a continued line that the printed configuration "
          "cannot carry over once, by its key and all its physical lines",
          "[solvers][retired]") {
  const Tutorial t;
  struct Form {
    std::string name;
    std::string line;  // the OPTIM ALPHA line, on its physical lines
    std::size_t lines;
  };
  const std::vector<Form> forms{
      {"one", "OPTIM      ALPHA (1) 0.5 2.0\n", 1},
      {"two",
       std::string("OPTIM      ALPHA (1) \\\n") + "           0.5 2.0\n", 2},
      {"three",
       std::string("OPTIM      \\\n") + "           ALPHA (1) \\\n" +
           "           0.5 2.0\n",
       3}};
  for (const Form &f : forms) {
    INFO(f.name << " physical lines");
    t.in("continued_" + f.name);
    std::size_t line = 1;
    for (const char c : slurp("config.hpo"))
      line += c == '\n';
    std::ofstream("config.hpo", std::ios::app) << f.line;
    const CliRun r = run_tadah({"tadah", "hpo", "-c", "config.train",
                                "--hpotarget", "config.hpo", "--validation",
                                "config.val"});
    CHECK(r.status == 1);
    std::ofstream("nested.train") << r.out;
    const CliRun dry =
        run_tadah({"tadah", "train", "--dry-run", "-c", "nested.train"});
    INFO(dry.what + dry.err);
    REQUIRE(dry.status == 1);
    REQUIRE(dry.what.find("STAGE1.OBJECTIVE.ALPHA") != std::string::npos);
    const std::string place =
        f.lines == 1 ? "line " + std::to_string(line)
                     : "lines " + std::to_string(line) + " to " +
                           std::to_string(line + f.lines - 1);
    CHECK(r.what ==
          kRetired +
              "the configuration printed on standard output, which is "
              "config.train, config.hpo and config.val in the current "
              "format. It cannot carry over OPTIM on " +
              place +
              " of config.hpo. Saved as a file, for example nested.train, it "
              "is refused by tadah train -c nested.train: " +
              dry.what);
  }
}

/* Pins: a target file that tadah hpo ran, with PARAM REPLICAS AUTO and
 * THREADS 3 in an EXPLORE block of TADAH:ANNEAL_PT, whose AUTO takes three
 * replicas: the printed configuration has PARAM REPLICAS 3 and no THREADS
 * line, runs under tadah train and gives the tables of the nested fit of
 * the three files.
 * Before the fix: the THREADS line stayed, and tadah train refused the
 * text ("THREADS is retired"). */
TEST_CASE("tadah hpo of an EXPLORE block with PARAM REPLICAS AUTO and THREADS "
          "prints a configuration that runs under tadah train with that "
          "number of replicas",
          "[solvers][retired]") {
  const Tutorial t;
  // The lines of the target file, joined: no literal of this file reads as
  // a target file (the frozen corpus of target files holds those of the
  // tests, which the parse of tadah hpo reads).
  std::string target;
  for (const char *line :
       {"OPTIM      RCUT2B (1) 4.0 6.5",
        "PC_ERMSE   0 1",
        "OPTIMIZER",
        "    STRATEGY",
        "        TYPE     PRESTAGE",
        "        EXPLORE",
        "            LIB      TADAH",
        "            ALGO     ANNEAL_PT",
        "            MAXEVAL  12",
        "            SEED     1",
        "            PARAM    REPLICAS AUTO",
        "            THREADS  3",
        "        ENDEXPLORE",
        "        REFINE",
        "            LIB      NLOPT",
        "            ALGO     LN_BOBYQA",
        "            MAXEVAL  6",
        "        ENDREFINE",
        "    ENDSTRATEGY",
        "ENDOPTIMIZER"})
    target += std::string(line) + "\n";
  t.in("today");
  std::ofstream("config.hpo") << target;
  tadah_tests::fit_three_files("config.train", "config.hpo", "config.val",
                               {{"VERBOSE", {"0"}}});
  t.in("refused");
  std::ofstream("config.hpo") << target;
  const CliRun r =
      run_tadah({"tadah", "hpo", "-c", "config.train", "--validation",
                 "config.val", "--hpotarget", "config.hpo", "-v", "0"});
  CHECK(r.status == 1);
  CHECK(r.what ==
        kRetired +
            "the configuration printed on standard output, which is "
            "config.train, config.hpo and config.val in the current format. "
            "Saved as a file, for example nested.train, it runs with: tadah "
            "train -c nested.train");
  INFO(r.out);
  CHECK(r.out.find("PARAM    REPLICAS 3\n") != std::string::npos);
  CHECK(r.out.find("THREADS") == std::string::npos);
  std::ofstream("nested.train") << r.out;
  const CliRun run = run_tadah({"tadah", "train", "-c", "nested.train"});
  INFO(run.what + run.err);
  REQUIRE(run.status == 0);
  const fs::path today = t.root / "tutorial" / "today";
  const fs::path saved = t.root / "tutorial" / "refused";
  const long bt = evaluations_before(today), bs = evaluations_before(saved);
  for (const char *table :
       {"stage2_loss.tadah", "stage2_params.tadah", "stage2_best_loss.tadah",
        "stage2_best_params.tadah"}) {
    INFO(table);
    REQUIRE(fs::exists(today / table));
    REQUIRE(fs::exists(saved / table));
    CHECK(table_rows(today / table, bt) == table_rows(saved / table, bs));
  }
}

TEST_CASE("tadah hpo of a file that the parse of tadah hpo refuses gets that "
          "refusal, and prints nothing",
          "[solvers][retired]") {
  const Tutorial t;
  t.in("refused_file");
  std::ofstream("config.hpo", std::ios::app) << "NOSUCHKEY 1\n";
  const CliRun r = run_tadah({"tadah", "hpo", "-c", "config.train",
                              "--hpotarget", "config.hpo", "--validation",
                              "config.val"});
  CHECK(r.status == 1);
  CHECK(r.what.find("NOSUCHKEY") != std::string::npos);
  CHECK(r.what.find("is retired") == std::string::npos);
  CHECK(r.out.empty());
}

#endif  // TADAH_ENABLE_SOLVERS
