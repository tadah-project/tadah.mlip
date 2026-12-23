// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah analysis check_bounds, suggest_bounds and dataset_stats of a
// configuration with a FITMODE block, in every build:
// - The nested fit of tutorial unit 1 written as one configuration, an
//   architecture file and a FITMODE block, gives under check_bounds what the
//   three files of unit 1 give, with the FIT line of its stage 2 in place of
//   the OPTIM line of the target file: the same corners, findings and exit
//   status, for the box of the tutorial and for one with a failing corner,
//   and the refusal of a line, which names its line in the configuration, as
//   tadah train --dry-run names it. The option --hpotarget, which gave
//   check_bounds the target file, is retired: the run of the three files is
//   the configuration that its refusal prints, run with -c; a line that
//   check_bounds refused in the target file is refused as it was. A
//   configuration without a FIT line with bounds is checked with a warning;
//   --hpotarget and an HPOTARGET line beside it are refused as retired.
//   check_bounds reads neither the OBJECTIVE nor the SOLVER of stage 2, and
//   refuses what tadah train refuses of the data and of the FIT lines.
// - check_bounds refuses --hpotarget and an HPOTARGET line of a
//   configuration without a FITMODE block as retired, and prints the
//   configuration of the two files with the block, whose STAGE2 holds the
//   OPTIM and FIT lines of the target file as FIT lines: run with -c, it
//   gives what the hand-written nested fit of unit 1 gives; a line of the
//   target file that the printed configuration cannot carry over is named,
//   a continued line once, by its key and all its physical lines. Without
//   them the configuration is refused as tadah train refuses it, and the
//   configuration with the block that tadah train prints is printed. For a
//   target file of several lines in any order, continued lines, lines
//   inside blocks and comments between lines, the printed configuration
//   gives the boxes, corners and findings that the C++ library's reader of
//   the target file gives.
// - suggest_bounds reads the DATA blocks that a stage reads as training
//   data, and writes the FIT lines of the OPTIM lines that it writes for the
//   training configuration of unit 1. An OUTFILE line in the block, the
//   potential of tadah train, is not its output; one outside it is refused.
// - dataset_stats reports each DATA block under its ID, as it reports the
//   datasets of the block given with -d, each of its counts after its name
//   and the structures a count lists after the count; the one DATA block of
//   a plain fit, which has no ID, as it reports the DBFILE of unit 1; the
//   datasets of -d in place of the blocks. A STRUCTURE line beside the block
//   is refused.
// - A nested fit whose stage 1 reads no training data (TRAINING NONE):
//   check_bounds and suggest_bounds, which read the training data, are
//   refused, naming the line, and the help of each lists the refusal (it
//   did not before); dataset_stats reports its one DATA block under
//   its ID, and refuses a FITMODE block of none.
// - The pre-flight audit of tadah train (AUDIT) judges the training data of
//   stage 1 alone: a cutoff that holds a pair of atoms of the training data
//   and none of the other DATA block passes, and fails when the roles of
//   the two blocks are swapped, in a nested fit; in a plain fit the one
//   DATA block of the training data passes, and that of the other data
//   fails (a block that no stage reads beside it is refused).
// Before the change: each analysis command refused the configuration at its
// FITMODE line, an invalid key; TRAINING NONE was refused at its line (no
// DATA block has the ID NONE), and a FITMODE block of no DATA block at its
// FITMODE line.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/context.h>
#include <tadah/core/logger.h>
#include <tadah/mlip/check_bounds.h>
#include <tadah/mlip/engines/analysis_check_bounds_engine.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>

#include <cstdio>
#include <exception>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif
#ifndef TADAH_THREE_FILES_DIR
#error "TADAH_THREE_FILES_DIR must name tests/fitmode_writer/three_files"
#endif

namespace {

namespace fs = std::filesystem;

/* The layout of the tutorial in a scratch directory: data/ with the
 * datasets of unit 1, and the working directories of a case beside each
 * other under tutorial/, where the configurations name the data as
 * ../../data/. Restored and removed on exit. */
struct Tutorial {
  fs::path root, old;
  Tutorial()
      : root(fs::temp_directory_path() /
             ("tadah_analysis_fitmode_" + std::to_string(::getpid()))),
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
  /* Makes tutorial/@p name the working directory. */
  void in(const std::string &name) const {
    fs::create_directories(root / "tutorial" / name);
    fs::current_path(root / "tutorial" / name);
  }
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

/* A file of tutorial unit 1 in today's three files of a nested fit
 * (fitmode_writer/three_files). */
std::string unit1(const std::string &name) {
  return slurp(fs::path(TADAH_THREE_FILES_DIR) / "tutorial" / "unit1" / name);
}

/* @p text with every @p from replaced by @p to. */
std::string replaced(std::string text, const std::string &from,
                     const std::string &to) {
  for (std::size_t at = text.find(from); at != std::string::npos;
       at = text.find(from, at + to.size()))
    text.replace(at, from.size(), to);
  return text;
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

/* @p text without the time at the start of each line that the log writes
 * ("[Fri Nov 27 12:00:00 2026] INFO: ..." to "INFO: ..."). */
std::string untimed(const std::string &text) {
  std::istringstream in(text);
  std::string out;
  for (std::string line; std::getline(in, line);) {
    const std::size_t end = line.find("] ");
    if (!line.empty() && line[0] == '[' && end != std::string::npos)
      line = line.substr(end + 2);
    out += line + "\n";
  }
  return out;
}

/* The refusal of a run: what it prints after "ERROR: ", without the end of
 * its last line; "" for a run that is not refused. */
std::string refusal(const CliRun &r) {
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

/* @p text with each run of blanks and line ends as one blank: the help of
 * a command as one line, whatever the width it was wrapped to. */
std::string one_line(const std::string &text) {
  std::istringstream in(text);
  std::string out;
  for (std::string word; in >> word;)
    out += (out.empty() ? "" : " ") + word;
  return out;
}

/* The seven architecture lines of unit1/config.train. */
const char *const kArch = "INIT2B     true\n"
                          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                          "RCTYPE2B   Cut_PT\n"
                          "RCUT2B     5.3\n"
                          "CGRID2B    LIN 9 2.0 4.0\n"
                          "SGRID2B    LIN 9 2.25 2.25\n"
                          "MODEL      M_BLR BF_Linear\n";

/* The nested fit of unit 1 as one configuration: CONFIG ta.arch and a
 * FITMODE block of two DATA blocks, whose STAGE2 holds the FIT line of the
 * target file of unit 1 on line 17, @p fit in its place, its OBJECTIVE and
 * its SOLVER, @p solver after the lines of the SOLVER. @p data stands in place of the two DATA
 * blocks, @p stage1 in place of the TRAINING line of STAGE1. Its lines are
 * joined from parts, so that no literal of this file reads as a target
 * file. */
std::string nested(const std::string &fit = "        FIT  RCUT2B (1) 4.0 6.5\n",
                   const std::string &solver = "",
                   const std::string &data = "",
                   const std::string &stage1 = "        TRAINING  train\n") {
  const std::string blocks =
      !data.empty() ? data
                    : std::string("    DATA\n") + "        ID      train\n" +
                          "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
                          "    ENDDATA\n" + "    DATA\n" +
                          "        ID      val\n" +
                          "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
                          "    ENDDATA\n";
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
         "    STRATEGY  NFP\n" + blocks + "    STAGE1\n" + stage1 +
         "    ENDSTAGE1\n" + "    STAGE2\n" + "        VALIDATION  val\n" + fit +
         "        OBJECTIVE\n" + "            PC_ERMSE  0 1\n" +
         "        ENDOBJECTIVE\n" + "        SOLVER\n" +
         "            LIB    TADAH\n" + "            ALGO   GRID\n" +
         "            PARAM  GRID_POINTS 11\n" + solver +
         "        ENDSOLVER\n" + "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* The plain fit of unit 1 with a FITMODE block: the seven
 * architecture lines and the one DATA block, without an ID. */
std::string plain() {
  return std::string(kArch) + "FITMODE\n" + "    DATA\n" +
         "        DBFILE  ../../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n" +
         "ENDFITMODE\n";
}

/* check_bounds -c @p config --hpotarget config.hpo -v 2, which is
 * retired, as it runs now: its refusal, which names the option and prints
 * the configuration of the two files with a FITMODE block, saved as
 * nested.train and run with check_bounds -c at -v 2; the refusal itself
 * when it prints none (a line that check_bounds refused in the target
 * file). */
CliRun three_files_run(const std::string &config = "config.train") {
  const CliRun refused =
      run_tadah({"tadah", "analysis", "check_bounds", "-c", config,
                 "--hpotarget", "config.hpo", "-v", "2"});
  INFO(refused.what + refused.err + refused.out);
  REQUIRE(refused.status == 1);
  if (refused.out.empty())
    return refused;
  REQUIRE(refused.what.rfind("--hpotarget of tadah analysis check_bounds is "
                             "retired: ",
                             0) == 0);
  write("nested.train", refused.out);
  return run_tadah({"tadah", "analysis", "check_bounds", "-c", "nested.train",
                    "-v", "2"});
}

/* Runs check_bounds on the three files of unit 1 in tutorial/three_files,
 * the OPTIM line of the target file replaced by @p optim, as it runs now
 * (three_files_run()), and on ta.arch and nested.train in tutorial/train,
 * its FIT line @p fit; @p nfp and @p train get the runs. */
void check_both(const Tutorial &t, const std::string &optim,
                const std::string &fit, CliRun &nfp, CliRun &train) {
  t.in("three_files");
  write("config.train", unit1("config.train"));
  write("config.hpo", replaced(unit1("config.hpo"),
                               "OPTIM      RCUT2B (1) 4.0 6.5\n", optim));
  nfp = three_files_run();
  t.in("train");
  write("ta.arch", kArch);
  write("nested.train", nested(fit));
  train = run_tadah(
      {"tadah", "analysis", "check_bounds", "-c", "nested.train", "-v", "2"});
}

/* The lines of @p text that are no comment and not blank, in order. */
std::vector<std::string> key_lines(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);)
    if (!line.empty() && line[0] != '#' &&
        line.find_first_not_of(" \t") != std::string::npos)
      out.push_back(line);
  return out;
}

/* @p text with @p prefix before each of its lines that does not begin with
 * a blank. */
std::string headed(const std::string &prefix, const std::string &text) {
  std::istringstream in(text);
  std::string out;
  for (std::string line; std::getline(in, line);)
    out += (line.empty() || line[0] == ' ' ? "" : prefix) + line + "\n";
  return out;
}

/* A fit under AUDIT error of the data of unit 1 with a cutoff, RCUT2B
 * 2.335, that holds a pair of atoms of its training data (2.3296 A apart)
 * and none of its validation data (2.3383 A): STAGE1 reads the DATA block
 * @p training; with @p validation, a nested fit whose STAGE2 reads that
 * block. Joined from parts, so that no literal reads as a target file. */
std::string audited(const std::string &training,
                    const std::string &validation = "") {
  std::string text = std::string("INIT2B     true\n") +
                     "TYPE2B     D2_Blip5 9 9 Ta Ta\n" +
                     "RCTYPE2B   Cut_PT\n" + "RCUT2B     2.335\n" +
                     "CGRID2B    LIN 9 1.0 2.0\n" +
                     "SGRID2B    LIN 9 2.25 2.25\n" +
                     "MODEL      M_BLR BF_Linear\n" + "FITMODE\n";
  if (!validation.empty())
    text += "    STRATEGY  NFP\n";
  text += std::string("    AUDIT  error\n") + "    DATA\n" +
          "        ID      train\n" +
          "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
          "    ENDDATA\n" + "    DATA\n" + "        ID      val\n" +
          "        DBFILE  ../../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n" +
          "    STAGE1\n" + "        TRAINING  " + training + "\n" +
          "    ENDSTAGE1\n";
  if (!validation.empty())
    text += std::string("    STAGE2\n") + "        VALIDATION  " + validation +
            "\n" + "        FIT  RCUT2B (1) 2.33 2.4\n" +
            "        OBJECTIVE\n" + "            PC_ERMSE  0 1\n" +
            "        ENDOBJECTIVE\n" + "        SOLVER\n" +
            "            LIB    TADAH\n" + "            ALGO   GRID\n" +
            "            PARAM  GRID_POINTS 3\n" + "        ENDSOLVER\n" +
            "    ENDSTAGE2\n";
  return text + "ENDFITMODE\n";
}

/* The nested fit of unit 1 whose stage 1 holds every coefficient and reads
 * no training data (TRAINING NONE on line 9), with the DATA block val
 * alone; without a DATA block (@p data false), stage 2 scores a script
 * alone. */
std::string without_training(bool data = true) {
  const std::string val = std::string("    DATA\n") + "        ID      val\n" +
                          "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
                          "    ENDDATA\n";
  const std::string text =
      nested("        FIT  RCUT2B (1) 4.0 6.5\n", "", val,
             std::string("        TRAINING  NONE\n") +
                 "        FIX  WEIGHTS (1-9) 1 2 3 4 5 6 7 8 9\n");
  if (data)
    return text;
  return replaced(replaced(replaced(text, val, ""), "        VALIDATION  val\n",
                           ""),
                  "            PC_ERMSE  0 1\n",
                  "            PC_LAMMPS  --script e.in --varloss E -11 1\n");
}

/* The comment lines of @p text, in order. */
std::vector<std::string> comment_lines(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);)
    if (!line.empty() && line[0] == '#')
      out.push_back(line);
  return out;
}

/* The input of the parse of tadah analysis check_bounds: the keys of its
 * command line, each with its values (CONFIG for -c). */
class BoundsInput : public tadah::mlip::ITaskInput {
public:
  explicit BoundsInput(
      std::unordered_map<std::string, std::vector<std::string>> data)
      : data_(std::move(data)) {}
  std::string getTaskName() const override { return "ANALYSIS.check_bounds"; }
  std::unordered_map<std::string, std::vector<std::string>>
  getKeyValueData() const override {
    return data_;
  }

private:
  std::unordered_map<std::string, std::vector<std::string>> data_;
};

/* The boxes @p bounds, each as "KEY slot low high index", in order: what a
 * corner of check_bounds sets. */
std::vector<std::string> boxes(const std::vector<tadah::mlip::Bound> &bounds) {
  std::vector<std::string> out;
  for (const tadah::mlip::Bound &b : bounds) {
    std::ostringstream s;
    s << b.key << " " << b.arg_pos << " " << b.lo << " " << b.hi << " "
      << b.index;
    out.push_back(s.str());
  }
  return out;
}

/* While it lives, std::cout writes into @p into and the log is at INFO;
 * both are restored as they were when it ends, also by a throw. */
class Captured {
public:
  explicit Captured(std::ostringstream &into)
      : level_(tadah::core::Logger::instance().getLogLevel()),
        out_(std::cout.rdbuf(into.rdbuf())) {
    tadah::core::Logger::instance().setLogLevel(tadah::core::LogLevel::INFO);
  }
  ~Captured() {
    std::cout.rdbuf(out_);
    tadah::core::Logger::instance().setLogLevel(level_);
  }
  Captured(const Captured &) = delete;
  Captured &operator=(const Captured &) = delete;

private:
  tadah::core::LogLevel level_;
  std::streambuf *out_;
};

/* The run of tadah analysis check_bounds -c config.train --hpotarget
 * @p target as it ran before the option was retired, which the C++ library
 * keeps for a program: the context of the parse of the command of the two
 * files given to the engine as the context of a program, of no file, whose
 * target file the library reads (parse_nfp_target_bounds()). Its status,
 * its refusal and its log at INFO in CliRun::out; in @p bounds the boxes
 * that it reads. */
CliRun library_run(const std::string &target,
                   std::vector<tadah::mlip::Bound> &bounds) {
  const std::vector<tadah::mlip::Task> parsed =
      tadah::mlip::TaskFactory().createTasksFromInput(
          BoundsInput({{"CONFIG", {"config.train"}}, {"HPOTARGET", {target}}}));
  tadah::mlip::Task task("analysis", parsed.front().getContext());
  {
    tadah::core::Context seed = task.getContext();
    bounds = tadah::mlip::parse_nfp_target_bounds(target, seed);
  }
  CliRun r;
  std::ostringstream captured;
  {
    const Captured capture(captured);
    try {
      tadah::mlip::engines::AnalysisCheckBoundsEngine engine;
      engine.validate(task);
      r.status = engine.run(task);
    } catch (const std::exception &e) {
      r.status = 1;
      r.what = e.what();
    }
  }
  r.out = captured.str();
  return r;
}

/* The boxes that tadah analysis check_bounds -c @p file reads of the
 * FITMODE block of the configuration file @p file, in order. */
std::vector<tadah::mlip::Bound> block_bounds(const std::string &file) {
  const std::vector<tadah::mlip::Task> parsed =
      tadah::mlip::TaskFactory().createTasksFromInput(
          BoundsInput({{"CONFIG", {file}}}));
  const tadah::mlip::Task &task = parsed.front();
  tadah::mlip::fit::FitModeReading reading = tadah::mlip::fit::fitmode_reading(
      task.getTrees(), task.getContext(), task.getKeyProvenance(),
      "ANALYSIS.check_bounds", tadah::mlip::fit::program_registry());
  return tadah::mlip::parse_nfp_target_bounds(reading.bounds, reading.context);
}

/* The report of the corners in the log @p text of check_bounds: its lines
 * of check_bounds, without their times, the file of the bounds left out. */
std::vector<std::string> corner_report(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(untimed(text));
  for (std::string line; std::getline(in, line);) {
    if (line.find("check_bounds: ") == std::string::npos)
      continue;
    const std::size_t from = line.find(" bound entries from ");
    if (from != std::string::npos)
      line = line.substr(0, from) + " bound entries";
    out.push_back(line);
  }
  return out;
}

/* A target file of each form of its OPTIM and FIT lines, by its name, on
 * the data and the configuration of unit 1. The box RCUT2B (1) 2.0 6.5 of
 * each has corners below the shortest distance (2.33 A), which fail: the
 * corners that fail give its place among the boxes. */
struct TargetForm {
  std::string name;
  std::string text;
};
std::vector<TargetForm> target_forms() {
  return {
      {"several OPTIM and FIT lines, in another order than a stage writes",
       std::string("FIT        ESIGMA (1) 0.001 0.1\n") +
           "OPTIM      SGRID2B (2,1) 1.0 2.0\n" +
           "fit        CGRID2B (9) 3.5 4.5\n" +
           "OPTIM      RCUT2B (1) 2.0 6.5\n" +
           "Optim      LAMBDA (1) 0.001 1\n"},
      {"continued lines",
       std::string("optim      rcut2b (1) \\\n") +
           "           2.0 6.5            # on two lines\n" +
           "OPTIM      SGRID\\\n" + "2B (1) 1.0 2.0\n" +
           "FIT        CGRID2B (9) \\      # before the break\n" +
           "           3.5 \\\n" + "           4.5\n"},
      {"lines inside blocks",
       std::string("PC_ERMSE   0 1\n") + "OPTIMIZER\n" + "    ALGO   GRID\n" +
           "    OPTIM  RCUT2B (1) 2.0 6.5\n" + "ENDOPTIMIZER\n" +
           "OBJECTIVE\n" + "    fit    SGRID2B (1) 1.0 2.0\n" +
           "ENDOBJECTIVE\n" + "OPTIM      CGRID2B (9) 3.5 4.5\n"},
      {"comments between lines",
       std::string("# The file.\n") +
           "OPTIM      RCUT2B (1) 2.0 6.5   # its corner at 2.0 fails\n" +
           "                                # (2.33 A is the shortest)\n" +
           "# Right above the widths.\n" +
           "OPTIM      SGRID2B (1-2) 1.0 2.0\n" +
           "# Above a line that gives no box.\n" + "PC_ERMSE   0 1\n" +
           "# Apart from the line by a blank line.\n" + "\n" +
           "# Right above the centre.\n" +
           "OPTIM      CGRID2B (9) 3.5 4.5  # the last centre\n" +
           "# The end of the file.\n"}};
}

}  // namespace

TEST_CASE("tadah analysis check_bounds of the nested fit of unit 1 as one "
          "configuration reports what it reports for the three files of "
          "unit 1",
          "[TadahCLI][analysis][check_bounds][fitmode]") {
  Tutorial t;
  CliRun nfp, train;
  SECTION("the box of the tutorial") {
    check_both(t, "OPTIM      RCUT2B (1) 4.0 6.5\n",
               "        FIT  RCUT2B (1) 4.0 6.5\n", nfp, train);
    INFO(nfp.what + nfp.err + nfp.out);
    INFO(train.what + train.err + train.out);
    REQUIRE(nfp.status == 0);
    CHECK(train.status == 0);
    CHECK(train.what.empty());
    CHECK(untimed(train.out) ==
          untimed(replaced(nfp.out, "config.hpo", "nested.train")));
    CHECK(untimed(train.err) ==
          untimed(replaced(nfp.err, "config.hpo", "nested.train")));
  }
  SECTION("a box with a corner below the shortest distance") {
    check_both(t, "OPTIM      RCUT2B (1) 2.0 6.5\n",
               "        FIT  RCUT2B (1) 2.0 6.5\n", nfp, train);
    INFO(nfp.what + nfp.err + nfp.out);
    INFO(train.what + train.err + train.out);
    REQUIRE(nfp.status == 1);
    REQUIRE(nfp.out.find("the first that fails: ") != std::string::npos);
    CHECK(train.status == 1);
    CHECK(train.what.empty());
    CHECK(untimed(train.out) ==
          untimed(replaced(nfp.out, "config.hpo", "nested.train")));
    CHECK(untimed(train.err) ==
          untimed(replaced(nfp.err, "config.hpo", "nested.train")));
  }
  SECTION("a line that tadah hpo refuses, at the line tadah train names") {
    check_both(t, "OPTIM      CGRID2B (10) 2 3\n",
               "        FIT  CGRID2B (10) 2 3\n", nfp, train);
    const std::string old = refusal(nfp), now = refusal(train);
    INFO(old);
    INFO(now);
    const std::string head_old =
        "tadah analysis check_bounds: line 5 of config.hpo: ";
    const std::string head_now =
        "tadah analysis check_bounds: line 17 of nested.train: ";
    REQUIRE(old.compare(0, head_old.size(), head_old) == 0);
    REQUIRE(now.compare(0, head_now.size(), head_now) == 0);
    // The reason is tadah hpo's, named by the word of each line; the line
    // is that of each file (it named the FIT line OPTIM).
    const std::string reason = old.substr(head_old.size(),
                                          old.find("\nLine: ") - head_old.size());
    CHECK(reason == "OPTIM CGRID2B (10): CGRID2B has 9 values in the training "
                    "configuration, so the indices of OPTIM CGRID2B run from "
                    "1 to 9");
    const std::string fit_reason =
        "FIT CGRID2B (10): CGRID2B has 9 values in the training "
        "configuration, so the indices of FIT CGRID2B run from 1 to 9";
    CHECK(now == head_now + fit_reason + "\nLine: " + std::string(8, ' ') +
                     "FIT CGRID2B (10) 2 3");
#ifdef TADAH_ENABLE_SOLVERS
    // tadah train names the line so too.
    const CliRun dry =
        run_tadah({"tadah", "train", "-c", "nested.train", "--dry-run"});
    INFO(dry.what + dry.err + dry.out);
    CHECK(refusal(dry).find("line 17 of nested.train: " + fit_reason) !=
          std::string::npos);
#endif
  }
}

TEST_CASE("tadah analysis check_bounds reads the data and the FIT lines of a "
          "FITMODE block, and not the solver or the objective of stage 2",
          "[TadahCLI][analysis][check_bounds][fitmode]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  SECTION("a key of the solver of stage 2 that no solver takes") {
    write("nested.train", nested("        FIT  RCUT2B (1) 4.0 6.5\n",
                                 "            MAXEVL  10\n"));
    const CliRun r = run_tadah(
        {"tadah", "analysis", "check_bounds", "-c", "nested.train", "-v", "0"});
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 0);
#ifdef TADAH_ENABLE_SOLVERS
    const CliRun dry =
        run_tadah({"tadah", "train", "-c", "nested.train", "--dry-run"});
    const std::string text = refusal(dry);
    INFO(text);
    CHECK(text.find("MAXEVL") != std::string::npos);
    CHECK(text.find("line 25 of nested.train") != std::string::npos);
#endif
  }
  SECTION("a TRAINING line that names no DATA block, refused as tadah train "
          "refuses it") {
    write("nested.train", nested("        FIT  RCUT2B (1) 4.0 6.5\n", "", "",
                                 "        TRAINING  trian\n"));
    const CliRun r = run_tadah(
        {"tadah", "analysis", "check_bounds", "-c", "nested.train", "-v", "0"});
    const std::string text = refusal(r);
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 1);
    CHECK(text.find("Key TRAINING on line 13 of nested.train is not accepted "
                    "here: no DATA block has the ID trian") !=
          std::string::npos);
#ifdef TADAH_ENABLE_SOLVERS
    const CliRun dry =
        run_tadah({"tadah", "train", "-c", "nested.train", "--dry-run"});
    CHECK(refusal(dry) == text);
#endif
  }
  SECTION("--hpotarget beside the FITMODE block, refused as retired") {
    write("nested.train", nested());
    write("config.hpo", unit1("config.hpo"));
    const CliRun r =
        run_tadah({"tadah", "analysis", "check_bounds", "-c", "nested.train",
                   "--hpotarget", "config.hpo", "-v", "0"});
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 1);
    CHECK(refusal(r) ==
          "--hpotarget of tadah analysis check_bounds is retired: the lines "
          "of that file stand in the STAGE2 block of FITMODE. Replaced by: "
          "the lines of config.hpo in STAGE2, which opens on line 15 of "
          "nested.train");
    CHECK(r.out.empty());
  }
  SECTION("an HPOTARGET line beside the FITMODE block, refused as tadah "
          "train refuses it") {
    write("nested.train", "HPOTARGET  config.hpo\n" + nested());
    write("config.hpo", unit1("config.hpo"));
    const CliRun r = run_tadah(
        {"tadah", "analysis", "check_bounds", "-c", "nested.train", "-v", "0"});
    const std::string text = refusal(r);
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 1);
    CHECK(text == "Key HPOTARGET on line 1 of nested.train is not accepted "
                  "here: HPOTARGET is retired. Replaced by: the lines of "
                  "config.hpo in STAGE2, which opens on line 16 of "
                  "nested.train");
#ifdef TADAH_ENABLE_SOLVERS
    const CliRun dry =
        run_tadah({"tadah", "train", "-c", "nested.train", "--dry-run"});
    CHECK(refusal(dry) == text);
#endif
  }
  SECTION("a plain fit, which has no FIT line with bounds") {
    write("plain.train", plain());
    const CliRun r = run_tadah(
        {"tadah", "analysis", "check_bounds", "-c", "plain.train", "-v", "1"});
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 0);
    CHECK((r.out + r.err).find("analysis check_bounds: the FITMODE block of "
                               "plain.train has no FIT line with bounds") !=
          std::string::npos);
  }
  SECTION("a VALIDATION line beside the FITMODE block, refused as tadah "
          "train refuses it") {
    write("nested.train", "VALIDATION  config.val\n" + nested());
    const CliRun r = run_tadah(
        {"tadah", "analysis", "check_bounds", "-c", "nested.train", "-v", "0"});
    const std::string text = refusal(r);
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 1);
    CHECK(text == "Key VALIDATION on line 1 of nested.train is not accepted "
                  "here: VALIDATION with a file is retired. Replaced by: a "
                  "DATA block with the datasets of config.val and an ID, "
                  "named by the VALIDATION line of the stage that scores "
                  "them");
#ifdef TADAH_ENABLE_SOLVERS
    const CliRun dry =
        run_tadah({"tadah", "train", "-c", "nested.train", "--dry-run"});
    CHECK(refusal(dry) == text);
#endif
  }
}

/* Pins: tadah analysis check_bounds -c config.train --hpotarget config.hpo,
 * the three files of unit 1 but the validation configuration, is refused:
 * "--hpotarget of tadah analysis check_bounds is retired: the lines of that
 * file stand in the STAGE2 block of FITMODE. Replaced by: the configuration
 * printed on standard output, which is config.train in the current format
 * with the OPTIM and FIT lines of config.hpo in STAGE2. Saved as a file,
 * for example nested.train, it is given with -c, without the option: tadah
 * analysis check_bounds -c nested.train", and prints config.train with a
 * FITMODE block whose STAGE2 holds the FIT line of the OPTIM line of
 * config.hpo; so is config.train with the line HPOTARGET config.hpo, at
 * that line ("Key HPOTARGET on line 12 of lined.train is not accepted here:
 * HPOTARGET is retired. Replaced by: ..., it is given with -c: ..."), which
 * prints the same configuration. Saved as nested.train and run with
 * check_bounds -c, it gives what the hand-written nested fit of unit 1
 * gives (that of the case above, which gives what the three files gave),
 * every corner passing (exit 0). A target file of OPTIM ALPHA, a setting
 * of the objective that no stage fits, gives the FIT line of its path,
 * which check_bounds -c of the saved text refuses: the message names the
 * line that it cannot carry over and that refusal. config.train alone is
 * refused as tadah
 * train refuses it: "tadah analysis check_bounds: config.train has no
 * FITMODE block, and 1 of its lines is a key of that block (DBFILE on line
 * 2). ... it is checked with: tadah analysis check_bounds -c fit.train",
 * and the configuration that tadah train prints for it is printed.
 * Before the change: --hpotarget and the line were read (exit 0, nothing
 * printed), and config.train alone was refused "tadah analysis
 * check_bounds: no HPOTARGET: the target file is given with --hpotarget,
 * or with an HPOTARGET line in a configuration file without WEIGHTS." */
TEST_CASE("tadah analysis check_bounds refuses --hpotarget and an HPOTARGET "
          "line of a configuration without a FITMODE block as retired, and "
          "the configuration it prints gives the result of the two files",
          "[TadahCLI][analysis][check_bounds][fitmode][retired]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  write("nested.train", nested());
  const CliRun written = run_tadah(
      {"tadah", "analysis", "check_bounds", "-c", "nested.train", "-v", "2"});
  INFO(written.what + written.err + written.out);
  REQUIRE(written.status == 0);
  REQUIRE(written.out.find("analysis check_bounds: all 2 corners pass") !=
          std::string::npos);
  t.in("three_files");
  write("config.train", unit1("config.train"));
  write("config.hpo", unit1("config.hpo"));
  write("lined.train", unit1("config.train") + "HPOTARGET  config.hpo\n");
  const std::string printed = "the configuration printed on standard output, "
                              "which is ";
  const std::string with =
      " in the current format with the OPTIM and FIT lines of config.hpo in "
      "STAGE2. Saved as a file, for example nested.train, it is given with "
      "-c";
  const std::string command = ": tadah analysis check_bounds -c nested.train";
  struct Case {
    std::vector<std::string> args;
    std::string message;
  };
  const std::vector<Case> cases{
      {{"-c", "config.train", "--hpotarget", "config.hpo"},
       "--hpotarget of tadah analysis check_bounds is retired: the lines of "
       "that file stand in the STAGE2 block of FITMODE. Replaced by: " +
           printed + "config.train" + with + ", without the option" +
           command},
      {{"-c", "lined.train"},
       "Key HPOTARGET on line 12 of lined.train is not accepted here: "
       "HPOTARGET is retired. Replaced by: " +
           printed + "lined.train" + with + command}};
  std::string first;
  for (const Case &c : cases) {
    INFO(c.args[1]);
    std::vector<std::string> args{"tadah", "analysis", "check_bounds"};
    args.insert(args.end(), c.args.begin(), c.args.end());
    args.insert(args.end(), {"-v", "2"});
    const CliRun r = run_tadah(args);
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 1);
    CHECK(r.what == c.message);
    CHECK(r.out.find("\n    STAGE2\n        FIT        RCUT2B (1) 4.0 6.5\n"
                     "    ENDSTAGE2\nENDFITMODE\n") != std::string::npos);
    if (first.empty())
      first = r.out;
    CHECK(r.out == first);
    write("nested.train", r.out);
    const CliRun run = run_tadah(
        {"tadah", "analysis", "check_bounds", "-c", "nested.train", "-v", "2"});
    INFO(run.what + run.err + run.out);
    CHECK(run.status == written.status);
    CHECK(run.what.empty());
    CHECK(untimed(run.out) == untimed(written.out));
    CHECK(untimed(run.err) == untimed(written.err));
  }
  // A line that the printed configuration cannot carry over: a setting
  // of the objective that no stage fits.
  write("alpha.hpo", "OPTIM      ALPHA (1) 0.5 2.0\n");
  const CliRun alpha =
      run_tadah({"tadah", "analysis", "check_bounds", "-c", "config.train",
                 "--hpotarget", "alpha.hpo"});
  INFO(alpha.what + alpha.err + alpha.out);
  CHECK(alpha.status == 1);
  REQUIRE(alpha.out.find("FIT        STAGE1.OBJECTIVE.ALPHA (1) 0.5 2.0\n") !=
          std::string::npos);
  write("nested.train", alpha.out);
  const CliRun saved =
      run_tadah({"tadah", "analysis", "check_bounds", "-c", "nested.train"});
  INFO(saved.what + saved.err + saved.out);
  CHECK(saved.status == 1);
  CHECK(saved.what.rfind("Key FIT on line ", 0) == 0);
  CHECK(alpha.what ==
        "--hpotarget of tadah analysis check_bounds is retired: the lines of "
        "that file stand in the STAGE2 block of FITMODE. Replaced by: " +
            printed + "config.train in the current format with the OPTIM "
            "and FIT lines of alpha.hpo in STAGE2. It cannot carry over OPTIM "
            "on line 1 of alpha.hpo. Saved as a file, for example "
            "nested.train, it is refused by tadah analysis check_bounds -c "
            "nested.train: " + saved.what);
  // Without them: as tadah train refuses it.
  const CliRun alone = run_tadah(
      {"tadah", "analysis", "check_bounds", "-c", "config.train", "-v", "2"});
  INFO(alone.what + alone.err + alone.out);
  CHECK(alone.status == 1);
  CHECK(alone.what ==
        "tadah analysis check_bounds: config.train has no FITMODE block, and "
        "1 of its lines is a key of that block (DBFILE on line 2). The same "
        "fit with the block is printed on standard output, and check_bounds "
        "checks the FIT lines with bounds of its stages. Saved as a file with "
        "those lines, for example fit.train, it is checked with: tadah "
        "analysis check_bounds -c fit.train");
  const CliRun train = run_tadah({"tadah", "train", "-c", "config.train"});
  INFO(train.what + train.err + train.out);
  REQUIRE(train.status == 1);
  CHECK(train.out.find("\nFITMODE\n") != std::string::npos);
  CHECK(alone.out == train.out);
}

/* Pins: a target file whose OPTIM ALPHA line, which the configuration that
 * check_bounds prints cannot carry over (a setting of the objective that
 * no stage fits), is continued with a backslash on two or on three
 * physical lines, below an OPTIM line that it carries over: the refusal of
 * --hpotarget names the line once, by its key and all its physical lines
 * ("It cannot carry over OPTIM on lines 2 to 3 of alpha.hpo"); a line of
 * one physical line is named by that line ("line 2"), as before.
 * Before the fix: each physical line was named apart, by its first word
 * ("OPTIM on line 2 of alpha.hpo and 0.5 on line 3 of alpha.hpo"). */
TEST_CASE("tadah analysis check_bounds names a continued line that the "
          "printed configuration cannot carry over once, by its key and all "
          "its physical lines",
          "[TadahCLI][analysis][check_bounds][fitmode][retired]") {
  Tutorial t;
  struct Form {
    std::string name;
    std::string line;  // the OPTIM ALPHA line, on its physical lines
    std::string place;
  };
  const std::vector<Form> forms{
      {"one physical line", "OPTIM      ALPHA (1) 0.5 2.0\n", "line 2"},
      {"two physical lines",
       std::string("OPTIM      ALPHA (1) \\\n") + "           0.5 2.0\n",
       "lines 2 to 3"},
      {"three physical lines",
       std::string("OPTIM      \\\n") + "           ALPHA (1) \\\n" +
           "           0.5 2.0\n",
       "lines 2 to 4"}};
  for (const Form &f : forms) {
    INFO(f.name);
    t.in("continued");
    write("config.train", unit1("config.train"));
    write("alpha.hpo", std::string("OPTIM      RCUT2B (1) 4.0 6.5\n") + f.line);
    const CliRun alpha =
        run_tadah({"tadah", "analysis", "check_bounds", "-c", "config.train",
                   "--hpotarget", "alpha.hpo"});
    INFO(alpha.what + alpha.err + alpha.out);
    CHECK(alpha.status == 1);
    write("nested.train", alpha.out);
    const CliRun saved =
        run_tadah({"tadah", "analysis", "check_bounds", "-c", "nested.train"});
    INFO(saved.what + saved.err + saved.out);
    REQUIRE(saved.status == 1);
    REQUIRE(saved.what.find("STAGE1.OBJECTIVE.ALPHA") != std::string::npos);
    CHECK(alpha.what ==
          "--hpotarget of tadah analysis check_bounds is retired: the lines "
          "of that file stand in the STAGE2 block of FITMODE. Replaced by: "
          "the configuration printed on standard output, which is "
          "config.train in the current format with the OPTIM and FIT lines "
          "of alpha.hpo in STAGE2. It cannot carry over OPTIM on " +
              f.place +
              " of alpha.hpo. Saved as a file, for example nested.train, it "
              "is refused by tadah analysis check_bounds -c nested.train: " +
              saved.what);
  }
}

/* Pins: the configuration that tadah analysis check_bounds -c config.train
 * --hpotarget t.hpo prints as it refuses the retired option, saved as
 * nested.train and run with check_bounds -c, gives what check_bounds gave
 * for the two files before the option was retired, for a target file of
 * each form of its lines (target_forms()): several OPTIM and FIT lines in
 * another order than a stage writes them, lines continued with a backslash
 * (one with a word split between two physical lines), lines inside blocks
 * of the target file, and comment lines between lines. That run is the one
 * of the C++ library's reader of a target file, which reads the file as the
 * command read it (library_run()). The boxes are the same, in the same
 * order (6, 3, 3 and 4 of them), the same corners fail (those with RCUT2B
 * at 2.0), with the same findings, and the exit status is 1. The comment of
 * each line and the comment lines right above it stand in the printed
 * configuration.
 * Not tested before: the printed configuration was tested for target files
 * of single lines alone. Each form gave this result before the test. */
TEST_CASE("tadah analysis check_bounds: the configuration printed for a "
          "target file of several lines, continued lines, lines inside blocks "
          "and comments between lines gives the result of the target file",
          "[TadahCLI][analysis][check_bounds][fitmode][retired]") {
  Tutorial t;
  t.in("three_files");
  write("config.train", unit1("config.train"));
  const std::vector<std::size_t> count{6, 3, 3, 4};
  const std::vector<TargetForm> forms = target_forms();
  for (std::size_t f = 0; f < forms.size(); ++f) {
    INFO(forms[f].name);
    write("t.hpo", forms[f].text);
    const CliRun refused =
        run_tadah({"tadah", "analysis", "check_bounds", "-c", "config.train",
                   "--hpotarget", "t.hpo"});
    INFO(refused.what + refused.err + refused.out);
    REQUIRE(refused.status == 1);
    REQUIRE(refused.out.find("\n    STAGE2\n") != std::string::npos);
    write("nested.train", refused.out);
    const CliRun printed = run_tadah(
        {"tadah", "analysis", "check_bounds", "-c", "nested.train", "-v", "2"});
    INFO(printed.what + printed.err + printed.out);
    std::vector<tadah::mlip::Bound> read;
    const CliRun before = library_run("t.hpo", read);
    INFO(before.what + before.out);
    CHECK(read.size() == count[f]);
    CHECK(before.status == 1);
    CHECK(before.what.empty());
    CHECK(printed.status == before.status);
    CHECK(printed.what.empty());
    CHECK(boxes(block_bounds("nested.train")) == boxes(read));
    const std::vector<std::string> report = corner_report(before.out);
    CHECK(report.size() > 4);
    CHECK(corner_report(printed.out) == report);
  }
  // The comments of the lines and the comment lines right above them.
  const std::string printed = [] {
    write("t.hpo", target_forms().back().text);
    return run_tadah({"tadah", "analysis", "check_bounds", "-c",
                      "config.train", "--hpotarget", "t.hpo"})
        .out;
  }();
  for (const char *comment :
       {"# its corner at 2.0 fails", "        # Right above the widths.\n",
        "        # Right above the centre.\n", "# the last centre"})
    CHECK(printed.find(comment) != std::string::npos);
}

TEST_CASE("tadah analysis suggest_bounds of a FITMODE block reads its "
          "training data and writes FIT lines",
          "[TadahCLI][analysis][suggest_bounds][fitmode]") {
  Tutorial t;
  t.in("three_files");
  write("config.train", unit1("config.train"));
  const CliRun nfp =
      run_tadah({"tadah", "analysis", "suggest_bounds", "-c", "config.train",
                 "-o", "suggested.hpo", "-v", "0"});
  INFO(nfp.what + nfp.err + nfp.out);
  REQUIRE(nfp.status == 0);
  const std::string optim = slurp("suggested.hpo");
  REQUIRE(!key_lines(optim).empty());
  t.in("train");
  write("ta.arch", kArch);
  // The validation data first: the suggestions come from the training data
  // alone.
  write("nested.train",
        nested("        FIT  RCUT2B (1) 4.0 6.5\n", "",
               std::string("    DATA\n") + "        ID      val\n" +
                   "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
                   "    ENDDATA\n" + "    DATA\n" + "        ID      train\n" +
                   "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
                   "    ENDDATA\n"));
  const CliRun r =
      run_tadah({"tadah", "analysis", "suggest_bounds", "-c", "nested.train",
                 "-o", "suggested.fit", "-v", "0"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::string fit = slurp("suggested.fit");
  std::vector<std::string> expected;
  for (const std::string &line : key_lines(optim)) {
    REQUIRE(line.compare(0, 6, "OPTIM ") == 0);
    expected.push_back("FIT " + line.substr(6));
  }
  CHECK(key_lines(fit) == expected);
  // The rationale of each line is the same; the heading names the lines
  // it writes and where they stand.
  std::vector<std::string> rationales = comment_lines(optim);
  REQUIRE(rationales.size() > 3);
  rationales.erase(rationales.begin(), rationales.begin() + 3);
  for (std::string &line : rationales)
    line = replaced(line, "no OPTIM line", "no FIT line");
  std::vector<std::string> written = comment_lines(fit);
  REQUIRE(written.size() == rationales.size() + 3);
  CHECK(std::vector<std::string>(written.begin(), written.begin() + 3) ==
        std::vector<std::string>{
            "# Written by `tadah analysis suggest_bounds`, one rationale",
            "# comment per line, for the STAGE2 block of a nested fit. The",
            "# ranges are suggestions, to be checked before tadah train runs."});
  CHECK(std::vector<std::string>(written.begin() + 3, written.end()) ==
        rationales);
  // The printed table, its rows named as a FIT line numbers the values.
  std::string table = replaced(nfp.out, "# Suggested OPTIM bounds",
                               "# Suggested FIT bounds");
  table = replaced(table, "as an OPTIM line numbers it",
                   "as a FIT line numbers it");
  CHECK(r.out == replaced(table, " no OPTIM line: ", " no FIT line: "));

  // An OUTFILE line in the block names the potential of tadah train, which
  // suggest_bounds does not write; one outside the block is refused, as in
  // a configuration without the block.
  write("plain.train", replaced(plain(), "ENDFITMODE\n",
                                "    OUTFILE  pot.tadah\nENDFITMODE\n"));
  const CliRun in_block =
      run_tadah({"tadah", "analysis", "suggest_bounds", "-c", "plain.train",
                 "-o", "plain.fit", "-v", "0"});
  INFO(in_block.what + in_block.err + in_block.out);
  CHECK(in_block.status == 0);
  CHECK(key_lines(slurp("plain.fit")) == expected);
  CHECK(!fs::exists("pot.tadah"));
  write("outside.train", plain() + "OUTFILE  pot.tadah\n");
  const CliRun outside =
      run_tadah({"tadah", "analysis", "suggest_bounds", "-c", "outside.train",
                 "-o", "outside.fit", "-v", "0"});
  INFO(outside.what + outside.err + outside.out);
  CHECK(outside.status == 1);
  CHECK(refusal(outside).find("Key OUTFILE on line 13 of outside.train is "
                              "not accepted here: OUTFILE is the option "
                              "--outfile (-o)") == 0);
  CHECK(!fs::exists("outside.fit"));
}

TEST_CASE("tadah analysis dataset_stats -c of a FITMODE block reports each "
          "DATA block under its ID",
          "[TadahCLI][analysis][dataset_stats][fitmode]") {
  Tutorial t;
  t.in("three_files");
  write("config.train", unit1("config.train"));
  const CliRun a = run_tadah({"tadah", "analysis", "dataset_stats", "-c",
                              "config.train", "-o", "train.stats", "-v", "0"});
  const CliRun b = run_tadah({"tadah", "analysis", "dataset_stats", "-c",
                              "config.train", "-d",
                              "../../data/ta_eos_val.tadahdb", "-o",
                              "val.stats", "-v", "0"});
  INFO(a.what + a.err + a.out);
  INFO(b.what + b.err + b.out);
  REQUIRE(a.status == 0);
  REQUIRE(b.status == 0);
  const std::string train_stats = slurp("train.stats");
  const std::string val_stats = slurp("val.stats");
  REQUIRE(!train_stats.empty());
  REQUIRE(train_stats != val_stats);
  t.in("train");
  write("ta.arch", kArch);
  SECTION("the two DATA blocks of the nested fit") {
    write("nested.train", nested());
    const CliRun r =
        run_tadah({"tadah", "analysis", "dataset_stats", "-c", "nested.train",
                   "-o", "nested.stats", "-v", "0"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    CHECK(slurp("nested.stats") ==
          "ID train\n" + train_stats + "ID val\n" + val_stats);
    CHECK(r.out == "DATA block train: " + a.out + "DATA block val: " + b.out);
  }
  SECTION("each count of a DATA block after its name, the structures it "
          "lists after it") {
    t.in("three_files");
    const CliRun a2 = run_tadah(
        {"tadah", "analysis", "dataset_stats", "-c", "config.train", "-o",
         "train2.stats", "--close-contact", "2.35", "-v", "0"});
    const CliRun b2 = run_tadah(
        {"tadah", "analysis", "dataset_stats", "-c", "config.train", "-d",
         "../../data/ta_eos_val.tadahdb", "-o", "val2.stats",
         "--close-contact", "2.35", "-v", "0"});
    INFO(a2.what + a2.err + a2.out);
    INFO(b2.what + b2.err + b2.out);
    REQUIRE(a2.status == 0);
    REQUIRE(b2.status == 0);
    // Each lists pairs of atoms under its count.
    REQUIRE(a2.out.find("\n  structure ") != std::string::npos);
    REQUIRE(b2.out.find("\n  structure ") != std::string::npos);
    t.in("train");
    write("nested.train", nested());
    const CliRun r = run_tadah(
        {"tadah", "analysis", "dataset_stats", "-c", "nested.train", "-o",
         "nested.stats", "--close-contact", "2.35", "-v", "0"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    CHECK(r.out == headed("DATA block train: ", a2.out) +
                       headed("DATA block val: ", b2.out));
  }
  SECTION("the one DATA block of a plain fit, which has no ID") {
    write("plain.train", plain());
    const CliRun r =
        run_tadah({"tadah", "analysis", "dataset_stats", "-c", "plain.train",
                   "-o", "plain.stats", "-v", "0"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    CHECK(slurp("plain.stats") == train_stats);
    CHECK(r.out == a.out);
  }
  SECTION("a STRUCTURE line beside the FITMODE block") {
    write("nested.train", "STRUCTURE  crystal.cif\n" + nested());
    const CliRun r =
        run_tadah({"tadah", "analysis", "dataset_stats", "-c", "nested.train",
                   "-o", "nested.stats", "-v", "0"});
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 1);
    CHECK(refusal(r) ==
          "Key STRUCTURE on line 1 of nested.train is not accepted here: the "
          "configuration has a FITMODE block, whose DATA blocks hold its "
          "data; --structure gives structures in their place");
    CHECK(!fs::exists("nested.stats"));
  }
  SECTION("the datasets of -d in place of the DATA blocks") {
    write("nested.train", nested());
    const CliRun r = run_tadah({"tadah", "analysis", "dataset_stats", "-c",
                                "nested.train", "-d",
                                "../../data/ta_eos_val.tadahdb", "-o",
                                "d.stats", "-v", "0"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    CHECK(slurp("d.stats") == val_stats);
    CHECK(r.out == b.out);
  }
}

/* Pins: tadah analysis suggest_bounds and dataset_stats refuse an
 * HPOTARGET or VALIDATION line beside a FITMODE block at its line, as
 * tadah train refuses it, and write no file.
 * Before the change: both read past the line and wrote their file. */
TEST_CASE("tadah analysis suggest_bounds and dataset_stats refuse an "
          "HPOTARGET or VALIDATION line beside a FITMODE block, as tadah "
          "train refuses it",
          "[TadahCLI][analysis][suggest_bounds][dataset_stats][fitmode]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  const std::string head = "on line 1 of nested.train is not accepted here: ";
  struct Case {
    std::string line;
    std::string refusal;
  };
  const std::vector<Case> cases{
      {"HPOTARGET   config.hpo\n",
       "Key HPOTARGET " + head + "HPOTARGET is retired. Replaced by: the "
       "lines of config.hpo in STAGE2, which opens on line 16 of "
       "nested.train"},
      {"VALIDATION  config.val\n",
       "Key VALIDATION " + head + "VALIDATION with a file is retired. "
       "Replaced by: a DATA block with the datasets of config.val and an "
       "ID, named by the VALIDATION line of the stage that scores them"}};
  for (const Case &c : cases) {
    INFO(c.line);
    write("nested.train", c.line + nested());
    for (const char *command : {"suggest_bounds", "dataset_stats"}) {
      INFO(command);
      const CliRun r = run_tadah({"tadah", "analysis", command, "-c",
                                  "nested.train", "-o", "out.txt", "-v",
                                  "0"});
      INFO(r.what + r.err + r.out);
      CHECK(r.status == 1);
      CHECK(refusal(r) == c.refusal);
      CHECK(!fs::exists("out.txt"));
    }
  }
}

TEST_CASE("tadah analysis of a nested fit whose stage 1 reads no training "
          "data: check_bounds and suggest_bounds are refused with the line, "
          "and dataset_stats reports the DATA blocks there are",
          "[TadahCLI][analysis][fitmode]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  write("nested.train", without_training());
  for (const char *command : {"check_bounds", "suggest_bounds"}) {
    const std::string c = command;
    std::vector<std::string> args{"tadah", "analysis", c, "-c",
                                  "nested.train", "-v", "0"};
    if (c == "suggest_bounds")
      args.insert(args.end(), {"-o", "out.fit"});
    const CliRun r = run_tadah(args);
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 1);
    CHECK(refusal(r) ==
          "analysis " + c + ": no structures loaded: the run reads no "
          "training data (TRAINING NONE on line 9 of nested.train), and " +
          c +
          (c == "check_bounds" ? " checks the bounds on"
                               : " proposes the bounds from") +
          " the training data of the stages");
    CHECK(!fs::exists("out.fit"));
    // The help of the command lists the refusal.
    const CliRun h = run_tadah({"tadah", "analysis", c, "-h"});
    INFO(h.what + h.err + h.out);
    CHECK(h.status == 0);
    CHECK(one_line(h.out).find("a nested fit that reads no training data "
                               "(TRAINING NONE)") != std::string::npos);
  }
  // dataset_stats reports the one DATA block, as it reports the dataset of
  // -d.
  t.in("three_files");
  write("config.train", unit1("config.train"));
  const CliRun b = run_tadah({"tadah", "analysis", "dataset_stats", "-c",
                              "config.train", "-d",
                              "../../data/ta_eos_val.tadahdb", "-o",
                              "val.stats", "-v", "0"});
  INFO(b.what + b.err + b.out);
  REQUIRE(b.status == 0);
  const std::string val_stats = slurp("val.stats");
  t.in("train");
  const CliRun r =
      run_tadah({"tadah", "analysis", "dataset_stats", "-c", "nested.train",
                 "-o", "nested.stats", "-v", "0"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  CHECK(slurp("nested.stats") == "ID val\n" + val_stats);
  CHECK(r.out == "DATA block val: " + b.out);
  // Without a DATA block it has nothing to report.
  write("script.train", without_training(false));
  const CliRun none =
      run_tadah({"tadah", "analysis", "dataset_stats", "-c", "script.train",
                 "-o", "script.stats", "-v", "0"});
  INFO(none.what + none.err + none.out);
  CHECK(none.status == 1);
  CHECK(refusal(none) ==
        "analysis dataset_stats: no structures loaded: the FITMODE block on "
        "line 2 of script.train has no DATA block");
  CHECK(!fs::exists("script.stats"));
}

TEST_CASE("tadah train: the pre-flight audit of a FITMODE block reads the "
          "training data of stage 1",
          "[TadahCLI][train][fitmode][audit]") {
  Tutorial t;
  t.in("train");
  const std::string fail =
      "D2_Blip5.RCUT2B: RCUT2B = 2.335: no (Ta, Ta) pair of atoms of the "
      "dataset lies within it";
  SECTION("a plain fit of the one DATA block of stage 1") {
    // A block that no stage reads is refused, before the audit.
    write("both.train", audited("train"));
    const CliRun both = run_tadah(
        {"tadah", "train", "-c", "both.train", "--dry-run", "-v", "0"});
    CHECK(both.status == 1);
    CHECK(refusal(both) ==
          "DATA on line 14 of both.train (ID val) is read by no stage; a "
          "TRAINING or VALIDATION line of a stage names it, or the block is "
          "left out");
    // The block of the other dataset, lines 14 to 17 of the text of
    // audited(), and that of the training data, lines 10 to 13.
    const std::string val_block =
        std::string("    DATA\n") + "        ID      val\n" +
        "        DBFILE  ../../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n";
    const std::string train_block =
        std::string("    DATA\n") + "        ID      train\n" +
        "        DBFILE  ../../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n";
    const std::string train = replaced(audited("train"), val_block, "");
    const std::string val = replaced(audited("val"), train_block, "");
    REQUIRE(train.find("ID      val") == std::string::npos);
    REQUIRE(val.find("ID      train") == std::string::npos);
    write("train.train", train);
    write("val.train", val);
    const CliRun ok = run_tadah(
        {"tadah", "train", "-c", "train.train", "--dry-run", "-v", "0"});
    INFO(ok.what + ok.err + ok.out);
    CHECK(ok.status == 0);
    CHECK((ok.out + ok.err).find(fail) == std::string::npos);
    const CliRun refused = run_tadah(
        {"tadah", "train", "-c", "val.train", "--dry-run", "-v", "0"});
    INFO(refused.what + refused.err + refused.out);
    CHECK(refused.status == 1);
    CHECK((refused.what + refused.out + refused.err).find(fail) !=
          std::string::npos);
  }
#ifdef TADAH_ENABLE_SOLVERS
  SECTION("a nested fit, beside the validation data of stage 2") {
    write("train.train", audited("train", "val"));
    write("val.train", audited("val", "train"));
    const CliRun ok = run_tadah(
        {"tadah", "train", "-c", "train.train", "--dry-run", "-v", "0"});
    INFO(ok.what + ok.err + ok.out);
    CHECK(ok.status == 0);
    CHECK((ok.out + ok.err).find(fail) == std::string::npos);
    const CliRun refused = run_tadah(
        {"tadah", "train", "-c", "val.train", "--dry-run", "-v", "0"});
    INFO(refused.what + refused.err + refused.out);
    CHECK(refused.status == 1);
    CHECK((refused.what + refused.out + refused.err).find(fail) !=
          std::string::npos);
  }
#endif
}
