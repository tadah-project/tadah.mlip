// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with a FITMODE block: the run settings of the evaluations of a
// stage, OUTPUT, BOUTPUT, QFLUSH, DIGITS, DUMP and BDUMP. A stage restates
// one, and KEY NONE there switches the value of the run off: DUMP NONE in
// STAGE2 under a DUMP of the run writes no archive, a DUMP of the stage
// writes the stage's, DIGITS NONE writes the tables of the default digits,
// and the record of the potential holds the line. Such a line where no
// stage makes evaluations is refused at its line: directly in FITMODE under
// STRATEGY SINGLE, and in a stage of a closed-form algorithm (STAGE1 of a
// nest too), each with what the run would not write; a dry run meets the
// refusal too. So is a line of a run setting that only the evaluations
// read, WORKERS, PC_ISOLATION, PC_WORKER_TIMEOUT and HEALTH_LOG, directly
// in FITMODE under STRATEGY SINGLE, each with what the run would not do;
// under STRATEGY NFP the same lines pass a dry run. The environment
// variables that set a key of a nested fit are refused when set and not
// empty, each with the line of its key to
// write where FITMODE takes it, in place of a line of the key that the file
// holds; a plain fit reads none of them.
// Before the fix: DUMP NONE in a stage is refused ("DUMP takes 2 values"),
// a DUMP under STRATEGY SINGLE is accepted and writes nothing, and a nested
// fit with TADAH_BUMPGATE set runs under BUMPGATE STRICT. Before the fix of
// the other run settings: WORKERS, PC_ISOLATION, PC_WORKER_TIMEOUT and
// HEALTH_LOG under STRATEGY SINGLE are accepted and read by nothing.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/mlip/training_record.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif

namespace {

namespace fs = std::filesystem;

/* The datasets of tutorial unit 1 in data/ of a scratch directory, and the
 * working directories of a case beside each other under tutorial/, from
 * which the configurations name the data as ../../data/. Restored and
 * removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_train_stage_settings_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    in("case");
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
  /* Makes tutorial/@p name the working directory, with ta.arch. */
  void in(const std::string &name) const {
    fs::create_directories(root / "tutorial" / name);
    fs::current_path(root / "tutorial" / name);
    std::ofstream("ta.arch") << std::string("INIT2B     true\n") +
                                    "TYPE2B     D2_Blip5 9 9 Ta Ta\n" +
                                    "RCTYPE2B   Cut_PT\n" +
                                    "RCUT2B     5.3\n" +
                                    "CGRID2B    LIN 9 2.0 4.0\n" +
                                    "SGRID2B    LIN 9 2.25 2.25\n" +
                                    "MODEL      M_BLR BF_Linear\n";
  }
};

/* The variable @p name set to @p value (unset for none) while this lives. */
class Env {
public:
  Env(std::string name, const std::optional<std::string> &value)
      : name_(std::move(name)) {
    if (const char *e = std::getenv(name_.c_str()))
      saved_ = e;
    if (value)
      ::setenv(name_.c_str(), value->c_str(), 1);
    else
      ::unsetenv(name_.c_str());
  }
  ~Env() {
    if (saved_)
      ::setenv(name_.c_str(), saved_->c_str(), 1);
    else
      ::unsetenv(name_.c_str());
  }
  Env(const Env &) = delete;
  Env &operator=(const Env &) = delete;

private:
  std::string name_;
  std::optional<std::string> saved_;
};

/* The five variables, unset while this lives: a case sets its own. */
struct NoVariables {
  Env scale{"TADAH_OPTIM_SCALE", std::nullopt};
  Env grading{"TADAH_FAILSCORE_GRADING", std::nullopt};
  Env bump{"TADAH_BUMPGATE", std::nullopt};
  Env isolation{"TADAH_PC_ISOLATION", std::nullopt};
  Env timeout{"TADAH_PC_WORKER_TIMEOUT", std::nullopt};
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

void write(const std::string &name, const std::string &text) {
  std::ofstream(name) << text;
}

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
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

/* The refusal of tadah train -c @p config -v 0 @p options: what it prints
 * after "ERROR: ", "" when it is not refused. */
std::string refusal(const std::string &config,
                    std::vector<std::string> options = {}) {
  std::vector<std::string> args{"tadah", "train", "-c", config, "-v", "0"};
  args.insert(args.end(), options.begin(), options.end());
  const CliRun r = run_tadah(args);
  if (r.status == 0)
    return std::string();
  std::string text = r.what.empty() ? r.err : r.what;
  const std::size_t at = text.find("ERROR: ");
  if (at != std::string::npos)
    text = text.substr(at + 7);
  while (!text.empty() && text.back() == '\n')
    text.pop_back();
  return text;
}

/* A plain fit of the one DATA block of the training data of unit 1, with
 * @p run directly in FITMODE and @p stage1 in STAGE1. Lines 1 and 2 are
 * CONFIG ta.arch and FITMODE; @p run starts on line 3. */
std::string plain(const std::string &run, const std::string &stage1) {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" + run +
         "    DATA\n" + "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
         "    ENDDATA\n" + "    STAGE1\n" + stage1 + "    ENDSTAGE1\n" +
         "ENDFITMODE\n";
}

/* The nested fit of unit 1 on 3 grid points, with @p run directly in
 * FITMODE after its STRATEGY line, @p stage1 in STAGE1 after its TRAINING
 * line, @p stage2 in STAGE2 after its FIT line and @p objective in the
 * OBJECTIVE block of STAGE2. Without @p blocks STAGE2 has neither its
 * OBJECTIVE nor its SOLVER block (the default loss and algorithm). With
 * @p run and @p stage1 empty, STAGE2 opens on line 15 and its FIT line is
 * line 17. Its lines are joined from parts, so that no literal of this
 * file reads as a target file. */
std::string nested(const std::string &run = "", const std::string &stage1 = "",
                   const std::string &stage2 = "",
                   const std::string &objective = "",
                   bool blocks = true) {
  std::string text = std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
                     "    STRATEGY  NFP\n" + run + "    DATA\n" +
                     "        ID      train\n" +
                     "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
                     "    ENDDATA\n" + "    DATA\n" + "        ID      val\n" +
                     "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
                     "    ENDDATA\n" + "    STAGE1\n" +
                     "        TRAINING  train\n" + stage1 + "    ENDSTAGE1\n" +
                     "    STAGE2\n" + "        VALIDATION  val\n" +
                     "        FIT  RCUT2B (1) 4.0 6.5\n" + stage2;
  if (blocks)
    text += std::string("        OBJECTIVE\n") + objective +
            "            PC_ERMSE  0 1\n" + "        ENDOBJECTIVE\n" +
            "        SOLVER\n" + "            LIB    TADAH\n" +
            "            ALGO   GRID\n" + "            PARAM  GRID_POINTS 3\n" +
            "        ENDSOLVER\n";
  return text + "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* Writes nested.train, the text @p config, into tutorial/@p name and runs
 * tadah train -c nested.train there; requires status 0. */
void run_train(const Scratch &s, const std::string &name,
               const std::string &config) {
  s.in(name);
  write("nested.train", config);
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train", "-v",
                              "0"});
  INFO(r.what + r.err);
  REQUIRE(r.status == 0);
}

/* The rows of the table @p path, without the column IT-TIME/ms (the time of
 * each evaluation) and with the number of each evaluation counted from the
 * first of its run: the runs of one process number their evaluations on. */
std::vector<std::string> table_rows(const fs::path &path) {
  std::istringstream in(slurp(path));
  std::vector<std::string> out;
  std::size_t drop = std::string::npos;
  long first = -1;
  for (std::string line; std::getline(in, line);) {
    std::istringstream words(line);
    std::vector<std::string> w;
    for (std::string x; words >> x;)
      w.push_back(x);
    if (out.empty()) {
      const auto at = std::find(w.begin(), w.end(), "IT-TIME/ms");
      drop = at == w.end() ? w.size() : static_cast<std::size_t>(at - w.begin());
    } else if (!w.empty() && w.front()[0] != '#') {
      if (first < 0)
        first = std::stol(w.front());
      w.front() = std::to_string(std::stol(w.front()) - first);
    }
    std::string row;
    for (std::size_t k = 0; k < w.size(); ++k)
      if (k != drop)
        row += (row.empty() ? "" : " ") + w[k];
    out.push_back(row);
  }
  return out;
}

/* The number of the evaluations of the table @p path: its rows that are
 * no comment. */
std::size_t evaluations_in(const fs::path &path) {
  std::istringstream in(slurp(path));
  std::size_t n = 0;
  for (std::string line; std::getline(in, line);)
    if (!line.empty() && line[0] != '#')
      ++n;
  return n;
}

/* The number of the files of the directory @p dir; 0 when it does not
 * exist. */
std::size_t files_in(const fs::path &dir) {
  if (!fs::exists(dir))
    return 0;
  std::size_t n = 0;
  for (const auto &e : fs::directory_iterator(dir)) {
    (void)e;
    ++n;
  }
  return n;
}

}  // namespace

TEST_CASE("tadah train: a setting of the evaluations of a stage is refused "
          "at its line where no stage makes evaluations",
          "[TadahCLI][train][fitmode]") {
  Scratch s;
  // Directly in FITMODE under STRATEGY SINGLE, and in STAGE1, of the
  // closed-form TADAH:SVD: both lines, the line of the run first.
  write("t.train", plain("    DUMP  1 pots\n", "        BDUMP  1 best\n"));
  const std::string both =
      "Key DUMP on line 3 of t.train is not accepted here: no stage of this "
      "run makes evaluations (STRATEGY SINGLE, TADAH:SVD), so no potential "
      "of an evaluation is written; the line is left out\n"
      "Key BDUMP on line 8 of t.train is not accepted here: stage 1 makes no "
      "evaluations (TADAH:SVD), so no potential of a best evaluation is "
      "written; the line is left out";
  CHECK(refusal("t.train") == both);
  CHECK(refusal("t.train", {"--dry-run"}) == both);
  CHECK_FALSE(fs::exists("pots"));
  CHECK_FALSE(fs::exists("pot_single.tadah"));

  // Each of the six, in the order of the file, with what the run would
  // not write; the algorithm the stage has.
  write("t.train",
        plain(std::string("    QFLUSH  100\n") + "    OUTPUT  10\n" +
                  "    BOUTPUT  5\n" + "    DIGITS  10\n" +
                  "    BDUMP  1 best\n" + "    DUMP  1 pots\n",
              std::string("        SOLVER\n") + "            LIB   TADAH\n" +
                  "            ALGO  QR\n" + "        ENDSOLVER\n"));
  const std::string head = " is not accepted here: no stage of this run "
                           "makes evaluations (STRATEGY SINGLE, TADAH:QR), so ";
  CHECK(refusal("t.train") ==
        "Key QFLUSH on line 3 of t.train" + head +
            "no row of an evaluation is written; the line is left out\n" +
            "Key OUTPUT on line 4 of t.train" + head +
            "no row of an evaluation is written; the line is left out\n" +
            "Key BOUTPUT on line 5 of t.train" + head +
            "no row of a best evaluation is written; the line is left out\n" +
            "Key DIGITS on line 6 of t.train" + head +
            "no row of an evaluation is written; the line is left out\n" +
            "Key BDUMP on line 7 of t.train" + head +
            "no potential of a best evaluation is written; the line is left "
            "out\n" +
            "Key DUMP on line 8 of t.train" + head +
            "no potential of an evaluation is written; the line is left out");

  // KEY NONE stands in a stage; directly in FITMODE its value is refused.
  write("t.train", plain("    OUTPUT  NONE\n", ""));
  CHECK(refusal("t.train") ==
        "Invalid value for key OUTPUT on line 3 of t.train: 'NONE'; OUTPUT "
        "takes a whole number of 1 or more");
  // A plain fit reads none of the variables that set a key of a nested
  // fit.
  NoVariables none;
  Env bump("TADAH_BUMPGATE", std::string("STRICT"));
  write("t.train", plain("", ""));
  CHECK(refusal("t.train", {"--dry-run"}) == "");
}

TEST_CASE("tadah train: a run setting that only the evaluations read is "
          "refused at its line under STRATEGY SINGLE",
          "[TadahCLI][train][fitmode]") {
  Scratch s;
  // Each of the four directly in FITMODE, in the order of the file, with
  // what the run would not do; a line of the six among them.
  write("t.train", plain(std::string("    STRATEGY  SINGLE\n") +
                             "    HEALTH_LOG  full\n" + "    WORKERS  8\n" +
                             "    DUMP  1 pots\n" +
                             "    PC_WORKER_TIMEOUT  60\n" +
                             "    PC_ISOLATION  PROCESS\n",
                         ""));
  const std::string head = " is not accepted here: no stage of this run "
                           "makes evaluations (STRATEGY SINGLE, TADAH:SVD), "
                           "so ";
  const std::string tail = "; the line is left out";
  const std::string expected =
      "Key HEALTH_LOG on line 4 of t.train" + head +
      "no coefficients of an evaluation are checked" + tail + "\n" +
      "Key WORKERS on line 5 of t.train" + head +
      "no evaluation runs on a worker" + tail + "\n" +
      "Key DUMP on line 6 of t.train" + head +
      "no potential of an evaluation is written" + tail + "\n" +
      "Key PC_WORKER_TIMEOUT on line 7 of t.train" + head +
      "no script of an evaluation runs" + tail + "\n" +
      "Key PC_ISOLATION on line 8 of t.train" + head +
      "no script of an evaluation runs" + tail;
  CHECK(refusal("t.train") == expected);
  CHECK(refusal("t.train", {"--dry-run"}) == expected);
  CHECK_FALSE(fs::exists("pot_single.tadah"));
  // One line alone, of a stage of another closed-form algorithm.
  write("t.train", plain("    WORKERS  2\n",
                         std::string("        SOLVER\n") +
                             "            LIB   TADAH\n" +
                             "            ALGO  QR\n" + "        ENDSOLVER\n"));
  CHECK(refusal("t.train") ==
        "Key WORKERS on line 3 of t.train is not accepted here: no stage of "
        "this run makes evaluations (STRATEGY SINGLE, TADAH:QR), so no "
        "evaluation runs on a worker; the line is left out");
}

#ifdef TADAH_ENABLE_SOLVERS

TEST_CASE("tadah train: a run setting that only the evaluations read is "
          "accepted under STRATEGY NFP",
          "[TadahCLI][train][fitmode][nfp]") {
  Scratch s;
  NoVariables none;
  // The lines that STRATEGY SINGLE refuses (the test above). The MPI build
  // runs the scripts inside the tadah process alone, without a deadline.
#ifdef TADAH_SOLVERS_MPI
  const std::string isolation = "    PC_ISOLATION  THREAD\n";
#else
  const std::string isolation = std::string("    PC_WORKER_TIMEOUT  60\n") +
                                "    PC_ISOLATION  PROCESS\n";
#endif
  write("nested.train",
        nested(std::string("    HEALTH_LOG  full\n") + "    WORKERS  2\n" +
               isolation));
  CHECK(refusal("nested.train", {"--dry-run"}) == "");
}

TEST_CASE("tadah train: DUMP NONE in STAGE2 under a DUMP of the run writes "
          "no archive, and a stage restates a setting of its evaluations",
          "[TadahCLI][train][fitmode][nfp]") {
  Scratch s;
  NoVariables none;
  // The DUMP of the run: an archive of each evaluation.
  run_train(s, "run", nested("    DUMP  1 dump\n"));
  const std::size_t evaluations = evaluations_in("stage2_loss.tadah");
  CHECK(evaluations > 0u);
  CHECK(files_in("dump") == evaluations);
  // DUMP NONE in STAGE2: no archive, and the same tables.
  run_train(s, "none",
            nested("    DUMP  1 dump\n", "", "        DUMP  NONE\n"));
  CHECK_FALSE(fs::exists("dump"));
  REQUIRE(fs::exists("pot_nfp.tadah"));
  CHECK(table_rows("stage2_loss.tadah") == table_rows("../run/stage2_loss.tadah"));
  // The record of the potential holds the line of the stage.
  const std::vector<std::string> record =
      tadah::mlip::read_training_record("pot_nfp.tadah").lines;
  CHECK(std::find(record.begin(), record.end(), "        DUMP NONE") !=
        record.end());
  CHECK(std::find(record.begin(), record.end(), "    DUMP 1 dump") !=
        record.end());
  // A DUMP of the stage replaces that of the run, and BDUMP NONE switches
  // the BDUMP of the run off.
  run_train(s, "stage",
            nested(std::string("    DUMP  1 dump\n") + "    BDUMP  1 best\n",
                   "",
                   std::string("        DUMP  1 mine\n") +
                       "        BDUMP  none\n"));
  CHECK(files_in("mine") == evaluations);
  CHECK_FALSE(fs::exists("dump"));
  CHECK_FALSE(fs::exists("best"));
  // DIGITS NONE in STAGE2 under DIGITS 10 of the run: the default digits,
  // the tables of a run without a DIGITS line; DIGITS 10 alone gives others.
  run_train(s, "digits", nested("    DIGITS  10\n"));
  run_train(s, "default_digits",
            nested("    DIGITS  10\n", "", "        DIGITS  NONE\n"));
  CHECK(table_rows("stage2_loss.tadah") == table_rows("../run/stage2_loss.tadah"));
  CHECK(table_rows("stage2_loss.tadah") != table_rows("../digits/stage2_loss.tadah"));
}

TEST_CASE("tadah train: a setting of the evaluations of a stage in STAGE1 of "
          "a nest is refused at its line",
          "[TadahCLI][train][fitmode][nfp]") {
  Scratch s;
  NoVariables none;
  write("nested.train",
        nested("", std::string("        DUMP  1 dump\n") +
                       "        OUTPUT  NONE\n"));
  const std::string expected =
      "Key DUMP on line 14 of nested.train is not accepted here: stage 1 "
      "makes no evaluations (TADAH:SVD), so no potential of an evaluation is "
      "written; the line is left out\n"
      "Key OUTPUT on line 15 of nested.train is not accepted here: stage 1 "
      "makes no evaluations (TADAH:SVD), so no row of an evaluation is "
      "written; the line is left out";
  CHECK(refusal("nested.train") == expected);
  CHECK(refusal("nested.train", {"--dry-run"}) == expected);
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

TEST_CASE("tadah train: an environment variable that sets a key of a nested "
          "fit is refused when set, with the line of its key to write",
          "[TadahCLI][train][fitmode][nfp]") {
  Scratch s;
  NoVariables none;
  const std::string head = "tadah train: the environment variable ";
  const std::string retired =
      " is set, and it is retired: the file alone states the run. Replaced "
      "by: ";
  const std::string unset = "; the variable is unset";
  write("nested.train", nested());
  {
    Env bump("TADAH_BUMPGATE", std::string("STRICT"));
    const std::string expected =
        head + "TADAH_BUMPGATE" + retired +
        "the line BUMPGATE STRICT in the OBJECTIVE block of STAGE2" + unset;
    CHECK(refusal("nested.train") == expected);
    CHECK(refusal("nested.train", {"--dry-run"}) == expected);
    CHECK_FALSE(fs::exists("pot_nfp.tadah"));
    CHECK_FALSE(fs::exists("stage2_loss.tadah"));
  }
  // Each variable, at the place of its key: a run setting directly in
  // FITMODE, a solver setting in the SOLVER block under its name there.
  {
    Env scale("TADAH_OPTIM_SCALE", std::string("NONE"));
    Env grading("TADAH_FAILSCORE_GRADING", std::string("ON"));
    Env bump("TADAH_BUMPGATE", std::string("CANDIDATE"));
    Env isolation("TADAH_PC_ISOLATION", std::string("THREAD"));
    Env timeout("TADAH_PC_WORKER_TIMEOUT", std::string("60"));
    CHECK(refusal("nested.train") ==
          head + "TADAH_OPTIM_SCALE" + retired +
              "the line SCALE NONE in the SOLVER block of STAGE2" + unset +
              "\n" + head + "TADAH_FAILSCORE_GRADING" + retired +
              "the line FAILSCORE_GRADING ON in the OBJECTIVE block of "
              "STAGE2" +
              unset + "\n" + head + "TADAH_BUMPGATE" + retired +
              "the line BUMPGATE CANDIDATE in the OBJECTIVE block of STAGE2" +
              unset + "\n" + head + "TADAH_PC_ISOLATION" + retired +
              "the line PC_ISOLATION THREAD directly in FITMODE" + unset +
              "\n" + head + "TADAH_PC_WORKER_TIMEOUT" + retired +
              "the line PC_WORKER_TIMEOUT 60 directly in FITMODE" + unset);
  }
  // A stage without the block: the block, with the line, inside STAGE2.
  write("nested.train", nested("", "", "", "", false));
  {
    Env bump("TADAH_BUMPGATE", std::string("STRICT"));
    Env scale("TADAH_OPTIM_SCALE", std::string("none"));
    CHECK(refusal("nested.train") ==
          head + "TADAH_OPTIM_SCALE" + retired +
              "the lines SOLVER, SCALE none, ENDSOLVER inside STAGE2, which "
              "opens on line 15 of nested.train" +
              unset + "\n" + head + "TADAH_BUMPGATE" + retired +
              "the lines OBJECTIVE, BUMPGATE STRICT, ENDOBJECTIVE inside "
              "STAGE2, which opens on line 15 of nested.train" +
              unset);
  }
  // A line of the key that the file holds: the line in its place.
  write("nested.train", nested("    PC_ISOLATION  PROCESS\n", "", "",
                               "            BUMPGATE  CANDIDATE\n"));
  {
    Env bump("TADAH_BUMPGATE", std::string("STRICT"));
    Env isolation("TADAH_PC_ISOLATION", std::string("THREAD"));
    CHECK(refusal("nested.train") ==
          head + "TADAH_BUMPGATE" + retired +
              "the line BUMPGATE STRICT in the OBJECTIVE block of STAGE2, in "
              "place of BUMPGATE CANDIDATE on line 20 of nested.train" +
              unset + "\n" + head + "TADAH_PC_ISOLATION" + retired +
              "the line PC_ISOLATION THREAD directly in FITMODE, in place of "
              "PC_ISOLATION PROCESS on line 4 of nested.train" +
              unset);
  }
  // An empty variable sets nothing.
  {
    Env bump("TADAH_BUMPGATE", std::string());
    CHECK(refusal("nested.train", {"--dry-run"}) == "");
  }
}

#endif  // TADAH_ENABLE_SOLVERS
