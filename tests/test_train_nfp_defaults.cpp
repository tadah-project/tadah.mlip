// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with STRATEGY NFP: the defaults of stage 2. The nested fit of
// tutorial unit 1 written as one configuration, two DATA blocks and one FIT
// line in STAGE2, without an OBJECTIVE or a SOLVER block, runs
// NLOPT:LN_BOBYQA for 25 evaluations with STEP 0.25 against PC_ERMSE 0 1,
// and gives the tables, the potential and the record that those lines give
// when the configuration writes them. The default terms follow the
// quantities of stage 1 and the weight of each is one over the square of
// its error scale as stage 1 states it: a candidate of a fitted FSIGMA does
// not change it. The start report gives the source of each default, and says
// where written lines replace the default terms or the default algorithm.
// The default loss is refused under ENORM SQRT, the default algorithm
// without a FIT line, and a nested fit whose data are not laid out is
// refused once, with the whole layout.
// Before the fix: a STAGE2 without a SOLVER block is refused ("STAGE2 names
// no algorithm, and the objective of stage 2 is the loss, which has no
// default one").
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/mlip/training_record.h>

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif

#ifdef TADAH_ENABLE_SOLVERS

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
             ("tadah_train_nfp_defaults_" + std::to_string(::getpid()))),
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

/* The refusal of tadah train -c @p config @p options: what it prints after
 * "ERROR: ", "" when it is not refused. */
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

/* The key lines of the potential file @p path: its lines that are no
 * comment and not blank, in order. */
std::vector<std::string> key_lines(const fs::path &path) {
  std::vector<std::string> out;
  std::istringstream in(slurp(path));
  std::string line;
  while (std::getline(in, line))
    if (!line.empty() && line[0] != '#' &&
        line.find_first_not_of(" \t") != std::string::npos)
      out.push_back(line);
  return out;
}

/* The rows of the table @p path, each as its words one blank apart,
 * without the column IT-TIME/ms (the time of each evaluation, which no two
 * runs share) and with the number of each evaluation counted from the
 * first of its run: the runs of one process number their evaluations on
 * from those of the runs before, and @p before is the number of those. A
 * comment line after the heading is a row as it stands. */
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

/* The number of the evaluations before the first of the run that wrote
 * the tables of @p dir. */
long evaluations_before(const fs::path &dir) {
  std::istringstream in(slurp(dir / "stage2_loss.tadah"));
  std::string line;
  while (std::getline(in, line))
    if (!line.empty() && line[0] != '#')
      return std::stol(line) - 1;
  return 0;
}

/* The number of the evaluations of the run that wrote the tables of
 * @p dir: the rows of its loss table that are no comment. */
std::size_t evaluations(const fs::path &dir) {
  std::istringstream in(slurp(dir / "stage2_loss.tadah"));
  std::size_t n = 0;
  for (std::string line; std::getline(in, line);)
    if (!line.empty() && line[0] != '#')
      ++n;
  return n;
}

/* The calls of the solver that the run in @p dir answered with the loss of
 * an earlier evaluation, as the end of its journal counts them: MAXEVAL
 * counts them, and the tables have no row for them. */
std::size_t reused_points(const fs::path &dir) {
  std::istringstream in(slurp(dir / "train.log"));
  const std::string label = "Repeated points reused";
  for (std::string line; std::getline(in, line);)
    if (line.find(label) != std::string::npos)
      return std::stoul(line.substr(line.find(':') + 1));
  return 0;
}

/* The tables that a nested fit writes. */
const char *const kTables[] = {
    "stage2_loss.tadah",        "stage2_params.tadah",      "stage2_stats.tadah",
    "stage2_outvar.tadah",      "stage2_best_loss.tadah",   "stage2_best_params.tadah",
    "stage2_best_stats.tadah",  "stage2_best_outvar.tadah", "stage2_bounds.tsv"};

/* Requires that the runs in tutorial/@p a and tutorial/@p b wrote the same
 * tables, a potential of the same key lines and, when @p archive names the
 * directory of DUMP 1, the potential of each evaluation, of the same key
 * lines and the same record. */
void same_runs(const Tutorial &t, const std::string &a, const std::string &b,
               const std::string &archive = "") {
  const fs::path x = t.root / "tutorial" / a, y = t.root / "tutorial" / b;
  const long bx = evaluations_before(x), by = evaluations_before(y);
  for (const char *table : kTables) {
    INFO(table);
    REQUIRE(fs::exists(x / table));
    CHECK(table_rows(x / table, bx) == table_rows(y / table, by));
  }
  REQUIRE(fs::exists(x / "pot_nfp.tadah"));
  CHECK(key_lines(x / "pot_nfp.tadah") == key_lines(y / "pot_nfp.tadah"));
  if (archive.empty())
    return;
  std::size_t n = 0;
  for (const auto &e : fs::directory_iterator(x / archive)) {
    (void)e;
    ++n;
  }
  CHECK(n > 0);
  for (std::size_t k = 1; k <= n; ++k) {
    const std::string px = "pot_" + std::to_string(bx + long(k)) + ".tadah";
    const std::string py = "pot_" + std::to_string(by + long(k)) + ".tadah";
    INFO(px + " and " + py);
    REQUIRE(fs::exists(x / archive / px));
    REQUIRE(fs::exists(y / archive / py));
    CHECK(key_lines(x / archive / px) == key_lines(y / archive / py));
    CHECK(tadah::mlip::read_training_record((x / archive / px).string())
              .lines ==
          tadah::mlip::read_training_record((y / archive / py).string())
              .lines);
  }
}

/* The seven architecture lines of unit1/config.train. */
const char *const kArch = "INIT2B     true\n"
                          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                          "RCTYPE2B   Cut_PT\n"
                          "RCUT2B     5.3\n"
                          "CGRID2B    LIN 9 2.0 4.0\n"
                          "SGRID2B    LIN 9 2.25 2.25\n"
                          "MODEL      M_BLR BF_Linear\n";

/* The nested fit of unit 1 as one configuration, without its
 * OBJECTIVE and SOLVER blocks: CONFIG ta.arch and a FITMODE block, with
 * @p run directly in FITMODE after its STRATEGY line, @p stage1 in STAGE1
 * after its TRAINING line, @p fit in place of the FIT line of STAGE2, on
 * line 17 with the defaults, and @p stage2 after it. Its lines are joined
 * from parts, so that no literal of this file reads as a target file. */
std::string nested(const std::string &run = "", const std::string &stage1 = "",
                   const std::string &fit = "        FIT  RCUT2B (1) 4.0 6.5\n",
                   const std::string &stage2 = "") {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
         "    STRATEGY  NFP\n" + run + "    DATA\n" + "        ID      train\n" +
         "        DBFILE  ../../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n" +
         "    DATA\n" + "        ID      val\n" +
         "        DBFILE  ../../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n" +
         "    STAGE1\n" + "        TRAINING  train\n" + stage1 +
         "    ENDSTAGE1\n" + "    STAGE2\n" + "        VALIDATION  val\n" + fit +
         stage2 + "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* An OBJECTIVE block of a stage with the lines @p lines, each indented as
 * a line of the block. */
std::string objective(const std::vector<std::string> &lines) {
  std::string out = "        OBJECTIVE\n";
  for (const std::string &l : lines)
    out += "            " + l + "\n";
  return out + "        ENDOBJECTIVE\n";
}

/* A SOLVER block of a stage of NLOPT:LN_BOBYQA with MAXEVAL @p maxeval and
 * STEP 0.25. */
std::string bobyqa(const std::string &maxeval) {
  return std::string("        SOLVER\n") + "            LIB      NLOPT\n" +
         "            ALGO     LN_BOBYQA\n" + "            MAXEVAL  " +
         maxeval + "\n" + "            STEP     0.25\n" +
         "        ENDSOLVER\n";
}

/* Writes ta.arch and nested.train, the text @p config, into tutorial/@p
 * name and runs tadah train -c nested.train there. */
void run_train(const Tutorial &t, const std::string &name,
               const std::string &config) {
  t.in(name);
  write("ta.arch", kArch);
  write("nested.train", config);
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train", "-v",
                              "0"});
  INFO(r.what + r.err);
  REQUIRE(r.status == 0);
}

/* The lines of the record of the potential @p path from @p first to the
 * line @p last, both included; empty when it has none of them. */
std::vector<std::string> record_part(const fs::path &path,
                                     const std::string &first,
                                     const std::string &last) {
  const std::vector<std::string> record =
      tadah::mlip::read_training_record(path.string()).lines;
  const auto from = std::find(record.begin(), record.end(), first);
  const auto to = std::find(from, record.end(), last);
  if (from == record.end() || to == record.end())
    return {};
  return std::vector<std::string>(from, to + 1);
}

/* The dry run of @p config, written as nested.train beside ta.arch in
 * tutorial/@p name: its standard output from the line that opens its start
 * report. */
std::string dry_run(const Tutorial &t, const std::string &name,
                    const std::string &config) {
  t.in(name);
  write("ta.arch", kArch);
  write("nested.train", config);
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train",
                              "--dry-run"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::size_t from = r.out.find("tadah train: nested.train\n");
  REQUIRE(from != std::string::npos);
  return r.out.substr(from);
}

/* The lines of the report @p report from its line "Stage 2" to the line
 * before the next part, a line that does not start with a blank. */
std::string stage2_part(const std::string &report) {
  const std::size_t from = report.find("Stage 2\n");
  if (from == std::string::npos)
    return std::string();
  std::size_t to = from;
  do {
    to = report.find('\n', to);
    if (to == std::string::npos)
      return report.substr(from);
    ++to;
  } while (to < report.size() && report[to] == ' ');
  return report.substr(from, to - from);
}

/* The configuration @p config with the layout that its refusal @p refusal
 * prints written in: the DATA blocks of its FITMODE block replaced by the
 * lines that the refusal lists after "Inside FITMODE, which opens on line
 * N of ...:", which stand after line N, and the lines of each part "In
 * STAGEk, which opens on line L of ...:" after line L. A block of the
 * validation data that the refusal leaves to the user gets the validation
 * dataset of unit 1. */
std::string with_layout(const std::string &config,
                        const std::string &refusal) {
  const auto line_of = [](const std::string &l) {
    const std::string mark = "which opens on line ";
    const std::size_t at = l.find(mark);
    return at == std::string::npos ? 0 : std::stoul(l.substr(at + mark.size()));
  };
  std::vector<std::string> lines;
  std::istringstream in(refusal);
  for (std::string l; std::getline(in, l);)
    lines.push_back(l);
  std::size_t fitmode = 0;
  std::vector<std::string> listing;
  std::vector<std::pair<std::size_t, std::vector<std::string>>> parts;
  for (std::size_t k = 0; k < lines.size(); ++k) {
    const std::string &l = lines[k];
    if (l.find("Inside FITMODE, which opens on line ") != std::string::npos) {
      fitmode = line_of(l);
      for (++k; k < lines.size() && lines[k].rfind("    ", 0) == 0; ++k)
        listing.push_back(
            lines[k] == "        DBFILE with the validation datasets"
                ? "        DBFILE  ../../data/ta_eos_val.tadahdb"
                : lines[k]);
      --k;
    } else if (l.rfind("In STAGE", 0) == 0) {
      parts.emplace_back(line_of(l), std::vector<std::string>());
      for (++k; k < lines.size() && lines[k].rfind("        ", 0) == 0; ++k)
        parts.back().second.push_back(lines[k]);
      --k;
    }
  }
  std::string out;
  std::istringstream text(config);
  bool data = false;
  std::size_t n = 0;
  for (std::string l; std::getline(text, l);) {
    ++n;
    const std::string word =
        l.substr(std::min(l.find_first_not_of(' '), l.size()));
    if (word == "DATA")
      data = true;
    if (!data)
      out += l + "\n";
    if (word == "ENDDATA")
      data = false;
    if (n == fitmode)
      for (const std::string &x : listing)
        out += x + "\n";
    for (const auto &p : parts)
      if (p.first == n)
        for (const std::string &x : p.second)
          out += x + "\n";
  }
  return out;
}

}  // namespace

TEST_CASE("tadah train: a nested fit of two DATA blocks and one FIT line "
          "runs NLOPT:LN_BOBYQA for 25 evaluations against PC_ERMSE 0 1, as "
          "the lines of those defaults do, and its record holds them",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  run_train(t, "default", nested());
  run_train(t, "written",
            nested("", "", "        FIT  RCUT2B (1) 4.0 6.5\n",
                   objective({"PC_ERMSE  0 1"}) + bobyqa("25")));
  same_runs(t, "default", "written");
  // The solver makes 25 calls. How many of them ask for a point evaluated
  // before, which takes no evaluation, depends on the rounding of the build.
  const fs::path run = t.root / "tutorial" / "default";
  REQUIRE(slurp(run / "train.log").find("Total evaluations") !=
          std::string::npos);
  CHECK(evaluations(run) + reused_points(run) == 25);
  // The record holds the defaults that ran, and is a configuration of the
  // same fit.
  const fs::path pot = t.root / "tutorial" / "default" / "pot_nfp.tadah";
  const std::vector<std::string> stage2 =
      record_part(pot, "    STAGE2", "    ENDSTAGE2");
  for (const char *line :
       {"            FORM LOSS", "            PC_ERMSE 0 1",
        "            LIB NLOPT", "            ALGO LN_BOBYQA",
        "            MAXEVAL 25", "            STEP 0.25"}) {
    INFO(line);
    CHECK(std::find(stage2.begin(), stage2.end(), line) != stage2.end());
  }
  const std::vector<std::string> block =
      record_part(pot, "FITMODE", "ENDFITMODE");
  REQUIRE_FALSE(block.empty());
  std::string text = "CONFIG  ta.arch\n";
  for (const std::string &l : block)
    text += l + "\n";
  t.in("default");
  write("record.train", text);
  const CliRun r = run_tadah({"tadah", "train", "-c", "record.train",
                              "--dry-run", "-v", "0"});
  INFO(text + r.what + r.err);
  CHECK(r.status == 0);
}

TEST_CASE("tadah train: the default terms of stage 2 are the quantities "
          "that stage 1 fits, weighted by one over the square of their "
          "error scales as stage 1 states them, which a fitted FSIGMA does "
          "not change; MAXEVAL is 25 for each fitted value",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  const std::string stage1 =
      objective({"FORCE   true", "ESIGMA  2", "FSIGMA  0.1"});
  const std::string fit =
      std::string("        FIT  RCUT2B (1) 4.0 6.5\n") +
      "        FIT  STAGE1.OBJECTIVE.FSIGMA (1) 0.05 0.2\n";
  run_train(t, "default", nested("    DUMP  1 dump\n", stage1, fit));
  run_train(t, "written",
            nested("    DUMP  1 dump\n", stage1, fit,
                   objective({"PC_ERMSE  0 0.25", "PC_FRMSE  0 100"}) +
                       bobyqa("50")));
  same_runs(t, "default", "written", "dump");
  // The budget of two fitted values, which the search may end before: the
  // last bits of a loss, which differ between builds, decide when it
  // converges.
  const std::vector<std::string> budget = record_part(
      t.root / "tutorial" / "default" / "pot_nfp.tadah", "    STAGE2",
      "    ENDSTAGE2");
  CHECK(std::find(budget.begin(), budget.end(), "            MAXEVAL 50") !=
        budget.end());
  CHECK(evaluations(t.root / "tutorial" / "default") <= 50);
  // Each evaluation fits its own FSIGMA, and keeps the weight of the
  // FSIGMA of stage 1.
  std::set<std::string> fsigma;
  const fs::path dump = t.root / "tutorial" / "default" / "dump";
  for (const auto &e : fs::directory_iterator(dump)) {
    INFO(e.path().filename().string());
    const std::vector<std::string> stage1_record =
        record_part(e.path(), "    STAGE1", "    ENDSTAGE1");
    for (const std::string &l : stage1_record)
      if (l.rfind("            FSIGMA ", 0) == 0)
        fsigma.insert(l);
    const std::vector<std::string> stage2 =
        record_part(e.path(), "    STAGE2", "    ENDSTAGE2");
    CHECK(std::find(stage2.begin(), stage2.end(),
                    "            PC_FRMSE 0 100") != stage2.end());
    CHECK(std::find(stage2.begin(), stage2.end(),
                    "            PC_ERMSE 0 0.25") != stage2.end());
  }
  CHECK(fsigma.size() > 1);
}

TEST_CASE("tadah train --dry-run of a nested fit gives the source of each "
          "default of stage 2, and says where written lines replace the "
          "default terms or the default algorithm",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  CHECK(stage2_part(dry_run(t, "default", nested())) ==
        std::string("Stage 2\n") +
            "  FIT        RCUT2B (1) 4.0 6.5                  [line 17]\n" +
            "  VALIDATION val                                 [line 16]\n" +
            "  OBJECTIVE  FORM LOSS                           [default]\n" +
            "             PC_ERMSE 0 1  [default: weight 1/ESIGMA^2, ESIGMA 1 "
            "of stage 1]\n" +
            "  SOLVER     LIB NLOPT  ALGO LN_BOBYQA           [default]\n" +
            "             MAXEVAL 25  STEP 0.25  [default: 25 for each of 1 "
            "fitted value]\n");
  // A written loss line, under FORCE true in stage 1, and a written
  // budget: the default terms, of the energy and the forces, are replaced,
  // and STEP keeps its default.
  CHECK(stage2_part(dry_run(
            t, "written",
            nested("", objective({"FORCE  true"}),
                   "        FIT  RCUT2B (1) 4.0 6.5\n",
                   objective({"PC_ERMSE  0 2"}) + "        SOLVER\n" +
                       "            MAXEVAL  40\n" + "        ENDSOLVER\n"))) ==
        std::string("Stage 2\n") +
            "  FIT        RCUT2B (1) 4.0 6.5                  [line 20]\n" +
            "  VALIDATION val                                 [line 19]\n" +
            "  OBJECTIVE  FORM LOSS                           [default]\n" +
            "             PC_ERMSE 0 2                        [line 22]\n" +
            "             (the default terms are replaced by the line of the "
            "block)\n" +
            "  SOLVER     LIB NLOPT  ALGO LN_BOBYQA           [default]\n" +
            "             MAXEVAL 40                          [line 25]\n" +
            "             STEP 0.25                           [default]\n");
  // A written algorithm takes its own defaults.
  CHECK(stage2_part(dry_run(
            t, "grid",
            nested("", "", "        FIT  RCUT2B (1) 4.0 6.5\n",
                   std::string("        SOLVER\n") +
                       "            LIB    TADAH\n" +
                       "            ALGO   GRID\n" + "        ENDSOLVER\n"))) ==
        std::string("Stage 2\n") +
            "  FIT        RCUT2B (1) 4.0 6.5                  [line 17]\n" +
            "  VALIDATION val                                 [line 16]\n" +
            "  OBJECTIVE  FORM LOSS                           [default]\n" +
            "             PC_ERMSE 0 1  [default: weight 1/ESIGMA^2, ESIGMA 1 "
            "of stage 1]\n" +
            "  SOLVER     LIB TADAH                           [line 19]\n" +
            "             ALGO GRID                           [line 20]\n" +
            "             (LIB and ALGO replace the default algorithm, "
            "NLOPT:LN_BOBYQA)\n");
}

TEST_CASE("tadah train: the default loss of a nested fit is refused under "
          "ENORM SQRT, and a nested fit whose data are not laid out is "
          "refused once, with the whole layout",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  struct Case {
    std::string text;
    std::string refusal;
  };
  const std::vector<Case> cases{
      // The energy scale under ENORM SQRT is not that of PC_ERMSE.
      {nested("", objective({"FORCE  true", "ENORM  SQRT"})),
       "tadah train: stage 2 has no loss term of its own, and its default "
       "loss weights PC_ERMSE by one over the square of ESIGMA of stage 1. "
       "Under ENORM SQRT on line 16 of t.train, ESIGMA is in meV per square "
       "root of an atom, not in the meV/atom of PC_ERMSE. The loss terms are "
       "written with a weight for PC_ERMSE: the lines OBJECTIVE, PC_ERMSE 0 "
       "weight, PC_FRMSE 0 100, ENDOBJECTIVE inside STAGE2, which opens on "
       "line 19 of t.train"},
      // Without a FIT line the default algorithm has nothing to fit.
      {nested("", "", ""),
       "tadah train: stage 2 of NFP fits nothing. What it fits is named by "
       "the line FIT KEY (indices) low high in STAGE2, which opens on line "
       "15 of t.train"},
      // A plain-fit configuration given STRATEGY NFP and a STAGE2: its one
      // DATA block, without an ID, and no validation data for the default
      // loss.
      {std::string(kArch) + "FITMODE\n" + "    STRATEGY  NFP\n" +
           "    DATA\n" + "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
           "    ENDDATA\n" + "    STAGE2\n" +
           "        FIT  RCUT2B (1) 4.0 6.5\n" + "    ENDSTAGE2\n" +
           "ENDFITMODE\n",
       "tadah train: stage 2 of NFP scores each candidate on validation data "
       "(its default loss), and t.train names none. A nested fit declares "
       "its training data and its validation data in DATA blocks, each with "
       "an ID, and each stage names what it reads. Inside FITMODE, which "
       "opens on line 8 of t.train:\n"
       "    DATA\n"
       "        ID  train\n"
       "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
       "    ENDDATA\n"
       "    DATA\n"
       "        ID  val\n"
       "        DBFILE with the validation datasets\n"
       "    ENDDATA\n"
       "    STAGE1\n"
       "        TRAINING  train\n"
       "    ENDSTAGE1\n"
       "In STAGE2, which opens on line 13 of t.train:\n"
       "        VALIDATION  val"},
      // Two blocks of IDs, and a STAGE1 without a TRAINING line: the block
      // of the validation data is no training data.
      {[] {
         const std::string line = "        TRAINING  train\n";
         std::string text = nested();
         return text.erase(text.find(line), line.size());
       }(),
       "tadah train: t.train has 2 DATA blocks and STAGE1 names none on a "
       "TRAINING line. A nested fit declares its training data and its "
       "validation data in DATA blocks, each with an ID, and each stage "
       "names what it reads. Inside FITMODE, which opens on line 2 of "
       "t.train:\n"
       "    DATA\n"
       "        ID  train\n"
       "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
       "    ENDDATA\n"
       "    DATA\n"
       "        ID  val\n"
       "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
       "    ENDDATA\n"
       "In STAGE1, which opens on line 12 of t.train:\n"
       "        TRAINING  train"},
      // A block without an ID beside the block of the validation data: it
      // gets the ID of the training data of stage 1.
      {[] {
         const std::string line = "        ID      train\n";
         std::string text = nested();
         text.erase(text.find(line), line.size());
         const std::string training = "        TRAINING  train\n";
         return text.erase(text.find(training), training.size());
       }(),
       "tadah train: t.train has 2 DATA blocks, 1 of them without an ID, and "
       "STAGE1 names none on a TRAINING line. A nested fit declares its "
       "training data and its validation data in DATA blocks, each with an "
       "ID, and each stage names what it reads. Inside FITMODE, which opens "
       "on line 2 of t.train:\n"
       "    DATA\n"
       "        ID  train\n"
       "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
       "    ENDDATA\n"
       "    DATA\n"
       "        ID  val\n"
       "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
       "    ENDDATA\n"
       "In STAGE1, which opens on line 11 of t.train:\n"
       "        TRAINING  train"}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    CHECK(refusal("t.train") == c.refusal);
    CHECK(refusal("t.train", {"--dry-run"}) == c.refusal);
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

TEST_CASE("tadah train: the layout that the refusal of the default loss "
          "without validation data prints names the block that no stage "
          "reads, or a block of its own, and the configuration with it "
          "written in passes --dry-run; without a STAGE2 block the layout "
          "is the one refusal of the data",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  const auto without = [](std::string text, const std::string &line) {
    return text.erase(text.find(line), line.size());
  };
  // Blocks train and val, TRAINING train, and no VALIDATION line.
  const std::string named = without(nested(), "        VALIDATION  val\n");
  // The same, the second block without its ID.
  const std::string unnamed = without(named, "        ID      val\n");
  // The one DATA block, without an ID, of a configuration of one stage
  // given STRATEGY NFP and a STAGE2.
  const std::string one = std::string(kArch) + "FITMODE\n" +
                          "    STRATEGY  NFP\n" + "    DATA\n" +
                          "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
                          "    ENDDATA\n" + "    STAGE2\n" +
                          "        FIT  RCUT2B (1) 4.0 6.5\n" +
                          "    ENDSTAGE2\n" + "ENDFITMODE\n";
  const std::string head =
      "tadah train: stage 2 of NFP scores each candidate on validation data "
      "(its default loss), and t.train names none. A nested fit declares its "
      "training data and its validation data in DATA blocks, each with an "
      "ID, and each stage names what it reads. Inside FITMODE, which opens "
      "on line ";
  const std::string blocks = std::string("    DATA\n") + "        ID  train\n" +
                             "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
                             "    ENDDATA\n" + "    DATA\n" +
                             "        ID  val\n" +
                             "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
                             "    ENDDATA\n";
  struct Case {
    std::string text;
    std::string refusal;  // empty: not pinned
  };
  const std::vector<Case> cases{
      {named, head + "2 of t.train:\n" + blocks +
                  "In STAGE2, which opens on line 15 of t.train:\n" +
                  "        VALIDATION  val"},
      {unnamed, head + "2 of t.train:\n" + blocks +
                    "In STAGE2, which opens on line 14 of t.train:\n" +
                    "        VALIDATION  val"},
      {one, ""}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    const std::string r = refusal("t.train");
    if (!c.refusal.empty())
      CHECK(r == c.refusal);
    const std::string fixed = with_layout(c.text, r);
    INFO(r + "\n" + fixed);
    write("fixed.train", fixed);
    CHECK(refusal("fixed.train", {"--dry-run"}).empty());
  }
  // Without a STAGE2 block: the FIT line and the layout, which names the
  // block val, and no refusal of a block that no stage reads.
  const std::string stage2 = std::string("    STAGE2\n") +
                             "        FIT  RCUT2B (1) 4.0 6.5\n" +
                             "    ENDSTAGE2\n";
  write("t.train", without(named, stage2));
  CHECK(refusal("t.train") ==
        "tadah train: stage 2 of NFP fits nothing. What it fits is named by "
        "the lines STAGE2, FIT KEY (indices) low high, ENDSTAGE2 inside "
        "FITMODE, which opens on line 2 of t.train\n" +
            head + "2 of t.train:\n" + blocks + "    STAGE2\n" +
            "        VALIDATION  val\n" + "    ENDSTAGE2");
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

#endif  // TADAH_ENABLE_SOLVERS
