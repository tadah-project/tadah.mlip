// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with STRATEGY NFP: the nested fit of tutorial unit 1 written
// as one configuration, an architecture file and a FITMODE block whose
// STAGE2 holds the FIT line, the OBJECTIVE and the SOLVER of the target
// file, gives the tables, the potential and the DUMP archives of the nested
// fit of the three files of unit 1 (nested_without_command.h, the fit of
// tadah hpo); its dry run prints the start report
// and writes nothing. A setting of stage 1 fitted by its path is today's
// OPTIM line of its key. The stage lines that a nested fit cannot run are
// refused, each with the line to write.
// Before the fix: tadah train refuses STRATEGY NFP ("STRATEGY NFP is no
// strategy that tadah train runs; it runs STRATEGY SINGLE").
// A nest whose stage 1 holds every coefficient and reads no training data
// (TRAINING NONE) reads its DATA block as validation data alone, or runs
// without one against a script, and gives the tables of the nested fit of
// today's files without training data; its start report says so; what the
// line cannot stand beside, and what acts on training data, is refused at
// its line. Before that change: TRAINING NONE is refused (no DATA block has
// the ID NONE), and so is a FITMODE block without a DATA block.
// The record of the potential of such a nest says that the FIX lines hold
// its WEIGHTS, and the refusals of the startup checks of a nest name the
// lines of its block. Before that fix: they named FIXWEIGHT, OPTIM, DBFILE
// and --validation, which the block does not take.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/mlip/fit_balance.h>
#include <tadah/mlip/training_record.h>

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <set>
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

/* The layout of the tutorial in a scratch directory: data/ with the
 * datasets of unit 1, and the working directories of a case beside each
 * other under tutorial/, where the configurations name the data as
 * ../../data/. Restored and removed on exit. */
struct Tutorial {
  fs::path root, old;
  Tutorial()
      : root(fs::temp_directory_path() /
             ("tadah_train_nfp_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb",
                          "ta_elastic.tadahdb"})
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

/* @p text with its first @p from replaced by @p to. */
std::string replaced(std::string text, const std::string &from,
                     const std::string &to) {
  const std::size_t at = text.find(from);
  REQUIRE(at != std::string::npos);
  return text.replace(at, from.size(), to);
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

/* Runs `tadah <args...>` and requires status 0. */
void run_ok(const std::vector<std::string> &args) {
  const CliRun r = run_tadah(args);
  INFO(r.what + r.err);
  REQUIRE(r.status == 0);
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

/* The number of the files of the directory @p dir. */
std::size_t files_in(const fs::path &dir) {
  std::size_t n = 0;
  for (const auto &e : fs::directory_iterator(dir)) {
    (void)e;
    ++n;
  }
  return n;
}

/* The names of the files in the working directory. */
std::set<std::string> files_here() {
  std::set<std::string> out;
  for (const auto &e : fs::directory_iterator(fs::current_path()))
    out.insert(e.path().filename().string());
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

/* The nested fit of unit 1 as one configuration: CONFIG ta.arch and a FITMODE
 * block, with @p run directly in FITMODE after its STRATEGY line, @p stage1
 * in STAGE1 after its TRAINING line, @p fit in place of the FIT line of
 * STAGE2 and @p points grid points. Its lines are joined from parts, so
 * that no literal of this file reads as a target file. */
std::string nested(const std::string &run = "", const std::string &stage1 = "",
                   const std::string &fit = "        FIT  RCUT2B (1) 4.0 6.5\n",
                   const std::string &points = "11") {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
         "    STRATEGY  NFP\n" + run + "    DATA\n" + "        ID      train\n" +
         "        DBFILE  ../../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n" +
         "    DATA\n" + "        ID      val\n" +
         "        DBFILE  ../../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n" +
         "    STAGE1\n" + "        TRAINING  train\n" + stage1 +
         "    ENDSTAGE1\n" + "    STAGE2\n" + "        VALIDATION  val\n" + fit +
         "        OBJECTIVE\n" + "            PC_ERMSE  0 1\n" +
         "        ENDOBJECTIVE\n" + "        SOLVER\n" +
         "            LIB    TADAH\n" + "            ALGO   GRID\n" +
         "            PARAM  GRID_POINTS " + points + "\n" +
         "        ENDSOLVER\n" + "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* The tables that a nested fit writes. */
const char *const kTables[] = {
    "stage2_loss.tadah",        "stage2_params.tadah",      "stage2_stats.tadah",
    "stage2_outvar.tadah",      "stage2_best_loss.tadah",   "stage2_best_params.tadah",
    "stage2_best_stats.tadah",  "stage2_best_outvar.tadah", "stage2_bounds.tsv"};

/* The key lines of the potential @p path but those of LAMBDA, OALGO and
 * FIXINDEX. A potential of tadah train holds the settings of the fit of its
 * stage 1, LAMBDA 0 and OALGO 1 by default, and FIXINDEX one value for each
 * index; tadah hpo without training data, which fits nothing, writes those
 * of its training configuration, FIXINDEX 1-9 alone. */
std::vector<std::string> held_key_lines(const fs::path &path) {
  std::vector<std::string> out;
  for (const std::string &l : key_lines(path))
    if (l.rfind("LAMBDA ", 0) != 0 && l.rfind("OALGO ", 0) != 0 &&
        l.rfind("FIXINDEX ", 0) != 0)
      out.push_back(l);
  return out;
}

/* The potential of the run in tutorial/@p name: best_pot.tadah of tadah hpo,
 * whose runs are made in tutorial/three_files, else pot_nfp.tadah, the default
 * output of a nested fit of tadah train. */
std::string potential_of(const std::string &name) {
  return name == "three_files" ? "best_pot.tadah" : "pot_nfp.tadah";
}

/* Why the potential of the run in tutorial/@p name has no fit balance, as
 * its record says it: "Fit balance: none (<why>)"; "" for a balance. */
std::string no_balance_why(const Tutorial &t, const std::string &name) {
  const std::optional<tadah::mlip::FitBalance> b =
      tadah::mlip::read_fit_balance(tadah::mlip::read_training_record(
          (t.root / "tutorial" / name / potential_of(name)).string()));
  REQUIRE(b);
  return b->none;
}

/* Requires that the runs in tutorial/@p a and tutorial/@p b wrote the same
 * tables, a potential of the same key lines (@p lines) and, when @p archive
 * names the directory of DUMP 1, the potential of each evaluation, of the
 * same key lines. The tables of the run of three files, @p a hpo, have the
 * legend lines of a FITMODE block (fitmode_legend()). Each text of @p names,
 * in order, is replaced by its second in every row of the tables of @p a:
 * the names that a run of @p b writes in their place. */
void same_runs(const Tutorial &t, const std::string &a, const std::string &b,
               const std::string &archive = "",
               std::vector<std::string> (*lines)(const fs::path &) = key_lines,
               const std::vector<std::pair<std::string, std::string>> &names =
                   {}) {
  const fs::path x = t.root / "tutorial" / a, y = t.root / "tutorial" / b;
  const long bx = evaluations_before(x), by = evaluations_before(y);
  for (const char *table : kTables) {
    INFO(table);
    REQUIRE(fs::exists(x / table));
    std::vector<std::string> rows = table_rows(x / table, bx);
    if (a == "three_files")
      rows = tadah_tests::fitmode_legend(rows);
    for (std::string &row : rows)
      for (const auto &[from, to] : names)
        for (std::size_t at = row.find(from); at != std::string::npos;
             at = row.find(from, at + to.size()))
          row.replace(at, from.size(), to);
    CHECK(rows == table_rows(y / table, by));
  }
  REQUIRE(fs::exists(x / potential_of(a)));
  REQUIRE(fs::exists(y / potential_of(b)));
  CHECK(lines(x / potential_of(a)) == lines(y / potential_of(b)));
  if (archive.empty())
    return;
  const std::size_t n = files_in(x / archive);
  CHECK(n > 0);
  REQUIRE(files_in(y / archive) == n);
  for (std::size_t k = 1; k <= n; ++k) {
    const std::string px = "pot_" + std::to_string(bx + long(k)) + ".tadah";
    const std::string py = "pot_" + std::to_string(by + long(k)) + ".tadah";
    INFO(px + " and " + py);
    REQUIRE(fs::exists(x / archive / px));
    REQUIRE(fs::exists(y / archive / py));
    CHECK(lines(x / archive / px) == lines(y / archive / py));
  }
}

/* Writes the three files of unit 1 into tutorial/@p name, the target file
 * with @p target in place of its OPTIM line, @p points grid points and
 * @p more at its end, and the training configuration with @p train at its
 * end, and runs their nested fit there (fit_three_files()). */
void run_three_files(const Tutorial &t, const std::string &name,
             const std::string &target = "", const std::string &more = "",
             const std::string &train = "",
             const std::string &points = "11") {
  t.in(name);
  write("config.train", unit1("config.train") + train);
  write("config.val", unit1("config.val"));
  std::string nfp = unit1("config.hpo");
  if (!target.empty())
    nfp = replaced(nfp, "OPTIM      RCUT2B (1) 4.0 6.5\n", target);
  nfp = replaced(nfp, "GRID_POINTS 11", "GRID_POINTS " + points);
  write("config.hpo", nfp + more);
  tadah_tests::fit_three_files("config.train", "config.hpo", "config.val",
                               {{"VERBOSE", {"0"}}});
}

/* Writes ta.arch and nested.train, the text @p config, into tutorial/@p
 * name and runs tadah train -c nested.train there. */
void run_train(const Tutorial &t, const std::string &name,
               const std::string &config) {
  t.in(name);
  write("ta.arch", kArch);
  write("nested.train", config);
  run_ok({"tadah", "train", "-c", "nested.train", "-v", "0"});
}

/* The nine coefficients that a fit of the training data of unit 1 gave
 * under ESHIFT_DBATOM true, to five digits, with an earlier pair term:
 * those that stage 1 of a nest without training data holds. */
const char *const kHeld = "0.051829 0.029913 -0.021823 -0.033456 "
                          "0.00029555 0.057209 -0.040476 -0.036984 0.045806";

/* The DATA block of the validation dataset of unit 1. */
const std::string kVal = std::string("    DATA\n") + "        ID      val\n" +
                         "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
                         "    ENDDATA\n";

/* A nest of unit 1 whose stage 1 holds every coefficient at kHeld:
 * CONFIG ta.arch, ATOM Ta and a FITMODE block with @p run directly in
 * FITMODE after its STRATEGY line, @p data in place of its DATA blocks,
 * @p stage1 in STAGE1 before its FIX line, @p stage2 in STAGE2 before its
 * FIT line, @p fit in place of that line, @p loss in the OBJECTIVE of
 * stage 2 and 3 grid points. Its lines are joined from parts, so that no
 * literal of this file reads as a target file. With the defaults, lines 9
 * to 12 are STAGE1, TRAINING NONE, the FIX line and ENDSTAGE1. */
std::string held(const std::string &run = "", const std::string &data = kVal,
                 const std::string &stage1 = "        TRAINING  NONE\n",
                 const std::string &stage2 = "        VALIDATION  val\n",
                 const std::string &loss = "            PC_ERMSE  0 1\n",
                 const std::string &fit = "        FIT  RCUT2B (1) 4.0 6.5\n") {
  return std::string("CONFIG  ta.arch\n") + "ATOM    Ta\n" + "FITMODE\n" +
         "    STRATEGY  NFP\n" + run + data + "    STAGE1\n" + stage1 +
         "        FIX  WEIGHTS (1-9) " + kHeld + "\n" + "    ENDSTAGE1\n" +
         "    STAGE2\n" + stage2 + fit + "        OBJECTIVE\n" + loss +
         "        ENDOBJECTIVE\n" + "        SOLVER\n" +
         "            LIB    TADAH\n" + "            ALGO   GRID\n" +
         "            PARAM  GRID_POINTS 3\n" + "        ENDSOLVER\n" +
         "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* Writes the files of unit 1 into tutorial/@p name as a nest of today
 * without training data and runs their nested fit there
 * (fit_three_files()): the training
 * configuration without its DBFILE line, with ATOM Ta, FIXINDEX and
 * FIXWEIGHT that hold every coefficient at kHeld and @p train; the
 * validation configuration, with --validation, when @p validation; the
 * target file with @p loss in place of its PC_ERMSE line, @p fit in place
 * of its OPTIM line, @p more at its end and 3 grid points. */
void run_three_files_held(const Tutorial &t, const std::string &name,
                  const std::string &train, bool validation,
                  const std::string &loss, const std::string &fit,
                  const std::string &more) {
  t.in(name);
  write("config.train",
        replaced(unit1("config.train"),
                 "DBFILE     ../../data/ta_eos_train.tadahdb  # 40 cells, a "
                 "from 2.70 to 3.48 A\n",
                 "ATOM       Ta\n") +
            "FIXINDEX   1-9\n" + "FIXWEIGHT  " + kHeld + "\n" + train);
  std::string nfp = replaced(unit1("config.hpo"), "PC_ERMSE   0 1\n", loss);
  nfp = replaced(nfp, "OPTIM      RCUT2B (1) 4.0 6.5\n", fit);
  write("config.hpo", replaced(nfp, "GRID_POINTS 11", "GRID_POINTS 3") + more);
  if (validation)
    write("config.val", unit1("config.val"));
  tadah_tests::fit_three_files("config.train", "config.hpo",
                               validation ? "config.val" : "",
                               {{"VERBOSE", {"0"}}});
}

/* The rows of the loss table of the run in tutorial/@p name, without the
 * column of the time of each evaluation. */
std::vector<std::string> loss_rows(const Tutorial &t, const std::string &name) {
  const fs::path dir = t.root / "tutorial" / name;
  return table_rows(dir / "stage2_loss.tadah", evaluations_before(dir));
}

/* A LAMMPS script of the energy per atom E of a bcc cell of Ta, a = 3.3 A,
 * under the potential of an evaluation. */
const char *const kScript = "units metal\n"
                            "boundary p p p\n"
                            "atom_style atomic\n"
                            "lattice bcc 3.3\n"
                            "region box block 0 2 0 2 0 2 units lattice\n"
                            "create_box 1 box\n"
                            "create_atoms 1 region box\n"
                            "pair_style tadah\n"
                            "pair_coeff * * EXTERN Ta\n"
                            "mass 1 180.95\n"
                            "compute eng all pe/atom\n"
                            "compute eatoms all reduce sum c_eng\n"
                            "run 0\n"
                            "variable E_i internal $(c_eatoms/atoms)\n"
                            "variable E equal v_E_i\n";

}  // namespace

TEST_CASE("tadah train: the nested fit of unit 1 under STRATEGY NFP gives the "
          "tables, the potential and the DUMP archives of tadah hpo on the "
          "three files of unit 1",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  run_three_files(t, "three_files", "", "DUMP 1 dump\n");
  run_train(t, "train", nested("    DUMP  1 dump\n"));
  same_runs(t, "three_files", "train", "dump");
  // The record of the potential is the FITMODE block as the run resolved
  // it, stage 2 among it.
  const std::vector<std::string> record =
      tadah::mlip::read_training_record("pot_nfp.tadah").lines;
  for (const char *line : {"FITMODE", "    STRATEGY NFP", "    STAGE2",
                           "        FIT RCUT2B (1) 4.0 6.5",
                           "        VALIDATION val", "            ALGO GRID"}) {
    INFO(line);
    CHECK(std::find(record.begin(), record.end(), line) != record.end());
  }
}

TEST_CASE("tadah train --dry-run of the nested fit of unit 1 prints its start "
          "report and writes nothing",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  write("nested.train", nested());
  const std::set<std::string> before = files_here();
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train",
                              "--dry-run"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  CHECK(files_here() == before);
  // The report, from its first line; the run settings stand at its end.
  const std::size_t from = r.out.find("tadah train: nested.train\n");
  REQUIRE(from != std::string::npos);
  const std::string report = r.out.substr(from);
  const std::string expected =
      std::string("tadah train: nested.train\n") +
      "Strategy  NFP [line 3]: stage 1 inside every evaluation of stage 2\n" +
      "Data\n" +
      "  train [line 4]: 1 file, 40 structures; training data of stage 1\n" +
      "    ID train                                     [line 5]\n" +
      "    DBFILE ../../data/ta_eos_train.tadahdb       [line 6]\n" +
      "    WDBFILE 1  ZERO_COM_FORCE false              [default]\n" +
      "  val [line 8]: 1 file, 40 structures; validation data of stage 2\n" +
      "    ID val                                       [line 9]\n" +
      "    DBFILE ../../data/ta_eos_val.tadahdb         [line 10]\n" +
      "Transforms\n" + "  LSCALE 1 [default]; ESHIFT none\n" + "Parameters\n" +
      "  key      number  class      stage 1  stage 2\n" +
      "  WEIGHTS       9  linear     fitted   fitted by stage 1 in each "
      "evaluation\n" +
      "  RCUT2B        1  nonlinear  fixed    fitted, 4.0 to 6.5 [line 17]\n" +
      "  CGRID2B       9  nonlinear  fixed    fixed [line 5 of ta.arch]\n" +
      "  SGRID2B       9  nonlinear  fixed    fixed [line 6 of ta.arch]\n" +
      "  WATOM         1  nonlinear  fixed    fixed at 73 [default: the "
      "atomic number]\n" +
      "Stage 1\n" +
      "  FIT        LINEAR                              [default]\n" +
      "  TRAINING   train                               [line 13]\n" +
      "  OBJECTIVE  FORM SUM  ENERGY true  FORCE false  STRESS false  "
      "[default]\n" +
      "             ESIGMA 1  ENORM ATOM  LAMBDA 0                    "
      "[default]\n" +
      "  SOLVER     LIB TADAH  ALGO SVD  RANK_TOL 1e-8  [default]\n" +
      "Stage 2\n" +
      "  FIT        RCUT2B (1) 4.0 6.5                  [line 17]\n" +
      "  VALIDATION val                                 [line 16]\n" +
      "  OBJECTIVE  FORM LOSS                           [default]\n" +
      "             PC_ERMSE 0 1                        [line 19]\n" +
      "             (the default terms are replaced by the line of the "
      "block)\n" +
      "  SOLVER     LIB TADAH                           [line 22]\n" +
      "             ALGO GRID                           [line 23]\n" +
      "             PARAM GRID_POINTS 11                [line 24]\n" +
      "             (LIB and ALGO replace the default algorithm, "
      "NLOPT:LN_BOBYQA)\n" +
      "Design matrix of one evaluation\n" +
      "  49 rows x 9 columns, 7.06 kB: the matrix and its copy, 3.53 kB "
      "each\n" +
      "  rows: 40 energies, 9 for LAMBDA\n" +
      "  Evaluations that run at the same time on several workers hold one "
      "each.\n" +
      "Run\n";
  CHECK(report.substr(0, expected.size()) == expected);
  /* A model of C^3 forms: no warning. */
  const std::string end =
      "tadah train --dry-run: nested.train passed the checks before a run.\n"
      "No stage was executed and no file was written.\n";
  CHECK(report.size() >= end.size());
  CHECK(report.substr(report.size() - std::min(report.size(), end.size())) ==
        end);
  for (const std::string &line : {std::string("  WORKERS 1"),
                                  std::string("PC_ISOLATION ")})
    CHECK(report.find(line) != std::string::npos);
  // FIX lines that hold every linear parameter: no evaluation builds a
  // design matrix.
  write("held.train",
        nested("", std::string("        FIX  WEIGHTS (1-9) ") + kHeld + "\n"));
  const CliRun held_run =
      run_tadah({"tadah", "train", "-c", "held.train", "--dry-run"});
  INFO(held_run.what + held_run.err + held_run.out);
  REQUIRE(held_run.status == 0);
  CHECK(held_run.out.find("\nDesign matrix of one evaluation\n"
                          "  none: the fit of stage 1 builds none\n"
                          "Run\n") != std::string::npos);
}

/* Pins: N_STARTS in the SOLVER block of STAGE2 with an algorithm that does
 * not run from each start is refused at the line N_STARTS, in the terms of
 * the block: for TADAH:ANNEAL_PT, a global solver of one starting point,
 * "Key N_STARTS on line 25 of nested.train is not accepted here:
 * TADAH:ANNEAL_PT is a global solver that takes one starting point, so
 * N_STARTS cannot restart it from each starting point. A local algorithm
 * (...) runs from each start; without the line N_STARTS the SOLVER block
 * runs TADAH:ANNEAL_PT once"; for DLIB:GFS, which takes every starting
 * point in one run, "... DLIB:GFS: it takes every starting point of the
 * INIT block in one run, so it would run once, whatever N_STARTS; without
 * the line N_STARTS the SOLVER block runs DLIB:GFS once from every
 * starting point"; and N_STARTS 2 of NLOPT:LN_SBPLX beside an INIT block of
 * one starting point says that "one start is a SOLVER block without the
 * line N_STARTS" (it said "one start is STRATEGY TYPE PLAIN").
 * Before the wording of tadah train: "line 29 of nested.train: STRATEGY
 * TYPE MULTISTART cannot run TADAH:ANNEAL_PT: ... STRATEGY TYPE PLAIN runs
 * TADAH:ANNEAL_PT once", at the line ENDSOLVER, in the words of a target
 * file. */
TEST_CASE("tadah train: N_STARTS with an algorithm that does not run from "
          "each start is refused at its line in the terms of the SOLVER "
          "block",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  const auto with = [](const std::string &algo) {
    return replaced(nested(),
                    std::string("            ALGO   GRID\n") +
                        "            PARAM  GRID_POINTS 11\n",
                    "            ALGO   " + algo + "\n" +
                        "            MAXEVAL  8\n" +
                        "            N_STARTS  2\n" +
                        "            INIT\n" +
                        "                METHOD  LHS 2\n" +
                        "            ENDINIT\n");
  };
  const std::string head =
      "Key N_STARTS on line 25 of nested.train is not accepted here: ";
  write("nested.train", with("ANNEAL_PT"));
  const std::string global = refusal("nested.train", {"--dry-run"});
  CHECK(global.rfind(head + "TADAH:ANNEAL_PT is a global solver that takes "
                            "one starting point, so N_STARTS cannot restart "
                            "it from each starting point. A local algorithm "
                            "(",
                     0) == 0);
  const std::string end = "runs from each start; without the line N_STARTS "
                          "the SOLVER block runs TADAH:ANNEAL_PT once";
  CHECK(global.size() > end.size());
  CHECK(global.substr(global.size() - std::min(global.size(), end.size())) ==
        end);
  CHECK(global.find("STRATEGY") == std::string::npos);
  write("nested.train", replaced(with("GFS"), "LIB    TADAH", "LIB    DLIB"));
  CHECK(refusal("nested.train", {"--dry-run"}) ==
        head + "N_STARTS cannot run DLIB:GFS: it takes every starting point "
               "of the INIT block in one run, so it would run once, whatever "
               "N_STARTS; without the line N_STARTS the SOLVER block runs "
               "DLIB:GFS once from every starting point");
  write("nested.train",
        replaced(replaced(with("LN_SBPLX"), "LIB    TADAH", "LIB    NLOPT"),
                 "METHOD  LHS 2", "METHOD  CONFIG"));
  const std::string one = refusal("nested.train", {"--dry-run"});
  CHECK(one.find("N_STARTS 2 needs 2 starting points, and the INIT chain "
                 "gives 1 (") != std::string::npos);
  CHECK(one.find("); one start is a SOLVER block without the line N_STARTS, "
                 "and a chain of 2 or more starting points") !=
        std::string::npos);
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

/* Pins: a SOLVER block whose EXPLORE block forwards TOPK 2 candidates to a
 * global solver of one starting point is refused in the terms of the
 * block: "TOPK 2 cannot refine with TADAH:ANNEAL_PT: the SOLVER block runs
 * its algorithm once from each of the TOPK candidates that its EXPLORE
 * block forwards, and TADAH:ANNEAL_PT is a global solver that takes one
 * starting point. A local or multi-seed algorithm (...) refines each
 * candidate, and TOPK 1 refines the best candidate once".
 * Before the wording of tadah train: "STRATEGY TYPE PRESTAGE with TOPK 2
 * cannot refine with TADAH:ANNEAL_PT: ...". */
TEST_CASE("tadah train: TOPK of a SOLVER block whose algorithm cannot refine "
          "each candidate is refused in the terms of the block",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  write("nested.train",
        replaced(nested(),
                 std::string("            ALGO   GRID\n") +
                     "            PARAM  GRID_POINTS 11\n",
                 std::string("            ALGO   ANNEAL_PT\n") +
                     "            MAXEVAL  8\n" + "            TOPK  2\n" +
                     "            EXPLORE\n" +
                     "                LIB      TADAH\n" +
                     "                ALGO     RANDOM\n" +
                     "                MAXEVAL  4\n" +
                     "            ENDEXPLORE\n"));
  const std::string r = refusal("nested.train", {"--dry-run"});
  CHECK(r.find("TOPK 2 cannot refine with TADAH:ANNEAL_PT: the SOLVER block "
               "runs its algorithm once from each of the TOPK candidates that "
               "its EXPLORE block forwards, and TADAH:ANNEAL_PT is a global "
               "solver that takes one starting point. A local or multi-seed "
               "algorithm (") != std::string::npos);
  CHECK(r.find(") refines each candidate, and TOPK 1 refines the best "
               "candidate once") != std::string::npos);
  CHECK(r.find("STRATEGY") == std::string::npos);
}

/* Pins: the dry run of a nested fit whose density component has REFERENCE
 * ZERO, without BIAS or ESHIFT, gives the hint of the plain fit, which
 * names the numbers of a FIX WEIGHTS line: "HINT     REFERENCE ZERO fixes
 * the DM_Embed isolated-atom energy at 0 ... precede the descriptor weights
 * (the numbers of a FIX WEIGHTS line shift).".
 * Before the wording of tadah train: "(FIXINDEX/FIXWEIGHT indices shift)",
 * keys that a FITMODE block does not take. */
TEST_CASE("tadah train --dry-run of a nested fit with REFERENCE ZERO gives "
          "the hint of the per-atom constant in the terms of FITMODE",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", std::string(kArch) +
                       "DESCRIPTOR ta DM_Embed\n"
                       "  PAIRS Ta Ta\n"
                       "  DENSITY\n"
                       "    BASIS Blip5\n"
                       "    FORM NONNEG\n"
                       "    CENTRES 1.0 2.5 4.0\n"
                       "    ETA 1.5 1.5 1.5\n"
                       "    AMPLITUDES 0.4 0.2 0.1\n"
                       "    CUTOFF\n"
                       "      TYPE Cut_Poly7\n"
                       "      RADIUS 5.3\n"
                       "    ENDCUTOFF\n"
                       "  ENDDENSITY\n"
                       "  EMBEDDING\n"
                       "    BASIS Gaussian\n"
                       "    CENTRES 0.0 0.5 1.0 1.5\n"
                       "    WIDTHS 0.5 0.5 0.5 0.5\n"
                       "    REFERENCE ZERO\n"
                       "  ENDEMBEDDING\n"
                       "ENDDESCRIPTOR\n");
  write("nested.train", nested());
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train",
                              "--dry-run"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  CHECK(r.out.find(
            "HINT     REFERENCE ZERO fixes the DM_Embed isolated-atom energy "
            "at 0 and the model has no other per-atom constant (BIAS false, "
            "no ESHIFT). For absolute reference energies, such as DFT "
            "totals, ESHIFT, or ESHIFT_ATOM true or ESHIFT_DBATOM true "
            "directly in FITMODE (a potential's own line of them is not "
            "read), gives that constant. BIAS true also adds a per-atom "
            "constant, but its intercept columns, one per ATOM species, "
            "precede the descriptor weights (the numbers of a FIX WEIGHTS "
            "line shift).\n") != std::string::npos);
  CHECK(r.out.find("FIXINDEX") == std::string::npos);
}

TEST_CASE("tadah train --dry-run of a nested fit: the table of parameters "
          "gives what each stage does with the coefficients that stage 1 "
          "holds and stage 2 fits, and with a part of a grid",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  write("nested.train",
        nested("", "        FIX  WEIGHTS (7-9) 0.1 0.2 0.3\n",
               std::string("        FIT  RCUT2B (1) 4.0 6.5\n") +
                   "        FIT  WEIGHTS (8) 0 20\n" +
                   "        FIT  CGRID2B (2-3) 2.1 2.6 LOG\n",
               "2"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train",
                              "--dry-run"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::string table =
      std::string("Parameters\n") +
      "  key      number  class      stage 1              stage 2\n" +
      "  WEIGHTS       9  linear     1-6 fitted           1-6 fitted by stage "
      "1 in each\n" +
      "                              7-9 fixed [line 14]  evaluation\n" +
      "                                                   8 fitted, 0 to 20 "
      "[line 19]\n" +
      "                                                   7, 9 fixed\n" +
      "  RCUT2B        1  nonlinear  fixed                fitted, 4.0 to 6.5 "
      "[line 18]\n" +
      "  CGRID2B       9  nonlinear  fixed                2-3 fitted, 2.1 to "
      "2.6 LOG\n" +
      "                                                   [line 20]\n" +
      "                                                   1, 4-9 fixed\n" +
      "  SGRID2B       9  nonlinear  fixed                fixed [line 6 of "
      "ta.arch]\n" +
      "  WATOM         1  nonlinear  fixed                fixed at 73\n" +
      "                                                   [default: the "
      "atomic number]\n" +
      "Stage 1\n";
  CHECK(r.out.find(table) != std::string::npos);
}

TEST_CASE("tadah train: FIT STAGE1.OBJECTIVE.FSIGMA (1), FIT train.WDBFILE "
          "(1) and FIT STAGE1.SOLVER.RANK_TOL (1) are today's OPTIM FSIGMA "
          "(1), OPTIM WDBFILE (1) and OPTIM OALGO (2)",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  // A priority changes the fit against a penalty: LAMBDA above 0.
  run_three_files(t, "three_files",
          std::string("OPTIM FSIGMA (1) 0.05 0.2\n") +
              "OPTIM WDBFILE (1) 0.5 2\n" +
              "OPTIM OALGO (2) 1e-10 1e-6 LOG\n",
          "", std::string("FORCE true\n") + "LAMBDA 1e-3\n" + "WDBFILE 1\n" +
                  "OALGO 1 1e-8\n",
          "2");
  run_train(t, "train",
            nested("",
                   std::string("        OBJECTIVE\n") +
                       "            FORCE   true\n" +
                       "            LAMBDA  1e-3\n" + "        ENDOBJECTIVE\n",
                   std::string("        FIT  STAGE1.OBJECTIVE.FSIGMA (1) "
                               "0.05 0.2\n") +
                       "        FIT  train.WDBFILE (1) 0.5 2\n" +
                       "        FIT  STAGE1.SOLVER.RANK_TOL (1) 1e-10 1e-6 "
                       "LOG\n",
                   "2"));
  // Their RANK_TOL is OALGO[2] of tadah hpo, and their priority of the
  // block train WDBFILE, which the tables of a FITMODE block name as their
  // FIT lines write them: RANK_TOL and train.WDBFILE[1], in the column
  // titles of the history tables and the rows of stage2_bounds.tsv.
  same_runs(t, "three_files", "train", "", key_lines,
            {{"OALGO[2]", "RANK_TOL"},
             {"RANK_TOL WDBFILE", "RANK_TOL train.WDBFILE[1]"},
             {"WDBFILE 0.5 2", "train.WDBFILE[1] 0.5 2"}});
  // The record holds the priority and the error scale of the best
  // evaluation at their lines.
  const std::vector<std::string> record =
      tadah::mlip::read_training_record("pot_nfp.tadah").lines;
  t.in("three_files");
  const std::vector<std::string> today =
      tadah::mlip::read_training_record("best_pot.tadah").lines;
  const auto value_of = [](const std::vector<std::string> &lines,
                           const std::string &key) {
    for (const std::string &l : lines) {
      const std::size_t at = l.find_first_not_of(' ');
      if (at != std::string::npos && l.compare(at, key.size() + 1,
                                               key + " ") == 0)
        return l.substr(at);
    }
    return std::string();
  };
  CHECK(value_of(record, "WDBFILE") == value_of(today, "WDBFILE"));
  CHECK(std::find(record.begin(), record.end(),
                  "        " + value_of(today, "WDBFILE")) != record.end());
}

/* -o and an OUTFILE line are taken by a nested fit, whose potential is
 * OUTFILE (reversed on purpose: they were refused, the potential being
 * best_pot.tadah). */
TEST_CASE("tadah train: -o and an OUTFILE line are taken by a nested fit; "
          "the lines of its stage 2 that it cannot run are refused with the "
          "line to write",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  write("nested.train", nested());
  CHECK(refusal("nested.train", {"-o", "x.tadah", "--dry-run"}).empty());
  write("t.train", nested("    OUTFILE  x.tadah\n"));
  CHECK(refusal("t.train", {"--dry-run"}).empty());
  CHECK_FALSE(fs::exists("x.tadah"));
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
  struct Case {
    std::string text;
    std::string refusal;
  };
  const std::string fit = "        FIT  RCUT2B (1) 4.0 6.5\n";
  const std::vector<Case> cases{
      {nested("", "", fit + "        FIT  LINEAR\n"),
       "Key FIT on line 18 of t.train is not accepted here: FIT LINEAR fits "
       "the linear parameters to training data, and the objective of stage 2 "
       "is the loss, which reads validation data; stage 1 fits them; the "
       "line is left out"},
      {nested("", "", fit + "        FIT  STAGE1.OBJECTIVE.LAMDA (1) 0 1\n"),
       "Key FIT on line 18 of t.train is not accepted here: "
       "STAGE1.OBJECTIVE.LAMDA names no objective setting of stage 1 "
       "(closest: LAMBDA)"},
      {nested("", "", fit + "        FIT  STAGE1.SOLVER.SEED (1) 0 1\n"),
       "Key FIT on line 18 of t.train is not accepted here: "
       "STAGE1.SOLVER.SEED is a solver setting that no stage fits; a stage "
       "fits ESIGMA, FSIGMA, SSIGMA and LAMBDA of an OBJECTIVE block, "
       "RANK_TOL of a SOLVER block and WDBFILE of a DATA block"},
      {nested("", "", fit + "        FIT  FSIGMA (1) 0.05 0.2\n"),
       "Key FIT on line 18 of t.train is not accepted here: FSIGMA is an "
       "objective setting of stage 1, named by its path: FIT "
       "STAGE1.OBJECTIVE.FSIGMA (1) 0.05 0.2"},
      {nested("", "", fit + "        FIT  WDBFILE (1) 0.5 2\n"),
       "Key FIT on line 18 of t.train is not accepted here: WDBFILE is the "
       "priority of an entry of a DATA block, named by its path: FIT "
       "train.WDBFILE (1) 0.5 2"},
      {nested("", "", fit + "        FIT  OALGO (2) 1e-10 1e-6\n"),
       "Key FIT on line 18 of t.train is not accepted here: OALGO is "
       "retired; the rank tolerance of stage 1 is named by its path: FIT "
       "STAGE1.SOLVER.RANK_TOL (1) 1e-10 1e-6"},
      {nested("", "", fit + "        FIT  val.WDBFILE (1) 0.5 2\n"),
       "Key FIT on line 18 of t.train is not accepted here: val.WDBFILE is "
       "the priority of an entry of the DATA block val, which acts on its "
       "training data, and stage 1 does not read val as training data: the "
       "TRAINING line of STAGE1 names the blocks it reads"},
      {nested("", "", fit + "        FIT  STAGE2.SOLVER.MAXEVAL (1) 1 2\n"),
       "Key FIT on line 18 of t.train is not accepted here: "
       "STAGE2.SOLVER.MAXEVAL names a setting of stage 2 itself, and a stage "
       "fits between bounds the settings of a stage inside it: STAGE1"},
      {nested("", "", fit + "        FIT  LAMBDA\n"),
       "Key FIT on line 18 of t.train is not accepted here: FIT LAMBDA fits "
       "LAMBDA for a fit that minimises the sum, and the "
       "objective of stage 2 is the loss; stage 2 fits the LAMBDA of stage 1 "
       "between bounds, by its path: FIT STAGE1.OBJECTIVE.LAMBDA (1) low "
       "high"},
      {replaced(nested(), "            PC_ERMSE  0 1\n",
                std::string("            PC_ERMSE  0 1\n") +
                    "            INIT\n" + "                METHOD  CONFIG\n" +
                    "            ENDINIT\n"),
       "INIT on line 20 of t.train stands in the OBJECTIVE block of STAGE2, "
       "and an INIT block stands in a SOLVER block or in an EXPLORE block: "
       "the lines INIT, its lines, ENDINIT in the SOLVER block of STAGE2, "
       "which opens on line 24 of t.train"},
      {nested("", "", fit + "        FIX  WEIGHTS (1) 0.5\n"),
       "Key FIX on line 18 of t.train is not accepted here: a FIX line holds "
       "linear parameters of a stage that fits them to training data, and "
       "the objective of stage 2 is the loss; the FIX line stands in "
       "STAGE1"},
      // A validation dataset listed twice, in one block or in two.
      {replaced(nested(), "        DBFILE  ../../data/ta_eos_val.tadahdb\n",
                "        DBFILE  ../../data/ta_eos_val.tadahdb "
                "../../data/ta_eos_val.tadahdb\n"),
       "Key VALIDATION on line 16 of t.train is not accepted here: the DATA "
       "blocks it names list one dataset twice: entry 1 "
       "(../../data/ta_eos_val.tadahdb) and entry 2 "
       "(../../data/ta_eos_val.tadahdb), both of the block val, are one "
       "file, so it would count twice in the average over the validation "
       "datasets of every validation metric. Each dataset is listed once, "
       "and indexed PC_ERMSE (i) and PC_FRMSE (i) lines weight the "
       "datasets"},
      {replaced(replaced(nested(), "        ID      val\n",
                         std::string("        ID      val\n") +
                             "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
                             "    ENDDATA\n" + "    DATA\n" +
                             "        ID      again\n"),
                "        VALIDATION  val\n", "        VALIDATION  val again\n"),
       "Key VALIDATION on line 20 of t.train is not accepted here: the DATA "
       "blocks it names list one dataset twice: entry 1 "
       "(../../data/ta_eos_val.tadahdb) and entry 2 "
       "(../../data/ta_eos_val.tadahdb), of the blocks val and again, are "
       "one file, so it would count twice in the average over the validation "
       "datasets of every validation metric. Each dataset is listed once, "
       "and indexed PC_ERMSE (i) and PC_FRMSE (i) lines weight the "
       "datasets"}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    CHECK(refusal("t.train") == c.refusal);
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

TEST_CASE("tadah train: a list of indices with blanks inside its brackets "
          "is lowered as the list without them, in a FIT line of a priority "
          "of a second training block and of RANK_TOL",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  // Two blocks of training data: the priority of the entry of the second
  // is entry 2 of the DBFILE of stage 1.
  const auto config = [](const std::string &list) {
    return replaced(
        replaced(nested("",
                        std::string("        OBJECTIVE\n") +
                            "            LAMBDA  1e-3\n" +
                            "        ENDOBJECTIVE\n",
                        "        FIT  elastic.WDBFILE " + list +
                            " 0.5 2\n" + "        FIT  STAGE1.SOLVER.RANK_TOL " +
                            list + " 1e-10 1e-6 LOG\n",
                        "2"),
                 "        ID      val\n",
                 std::string("        ID      elastic\n") +
                     "        DBFILE  ../../data/ta_elastic.tadahdb\n" +
                     "    ENDDATA\n" + "    DATA\n" + "        ID      val\n"),
        "        TRAINING  train\n", "        TRAINING  train elastic\n");
  };
  run_train(t, "compact", config("(1)"));
  run_train(t, "spaced", config("( 1 )"));
  same_runs(t, "compact", "spaced");
  const std::string header =
      slurp(t.root / "tutorial" / "spaced" / "stage2_params.tadah");
  CHECK(slurp(t.root / "tutorial" / "spaced" / "stage2_bounds.tsv")
            .find("elastic.WDBFILE[1]") != std::string::npos);
  CHECK(header.find("RANK_TOL") != std::string::npos);
}

/* Pins: the legend of stage2_bounds.tsv of a FITMODE block names the
 * label of a fitted RANK_TOL as the block writes it also when the run fits
 * none, and no line of the file names OALGO, which the block refuses.
 * Before the change the legend of such a run named OALGO[2]. */
TEST_CASE("tadah train: the legend of stage2_bounds.tsv of a nested fit "
          "that fits no RANK_TOL names RANK_TOL, not OALGO[2]",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  run_train(t, "train", nested("", "", "        FIT  RCUT2B (1) 4.0 6.5\n", "2"));
  const std::string bounds =
      slurp(t.root / "tutorial" / "train" / "stage2_bounds.tsv");
  CHECK(bounds.find("#                <ID>.WDBFILE[n] is <ID>.WDBFILE (n), "
                    "RANK_TOL is STAGE1.SOLVER.RANK_TOL (1);\n") !=
        std::string::npos);
  CHECK(bounds.find("OALGO") == std::string::npos);
}

/* Pins: under a FITMODE block, the journal and the tables name a fitted
 * RANK_TOL of stage 1 as its FIT line writes the key, RANK_TOL, a key of
 * one value: the column of stage2_params.tadah and stage2_best_params.tadah,
 * the row and the legend of stage2_bounds.tsv, and the lines of the
 * journal. Before the change each named it OALGO[2], the key the block
 * lowers the line into, which the block refuses. */
TEST_CASE("tadah train: the journal and the tables of a nested fit name a "
          "fitted RANK_TOL of stage 1 RANK_TOL",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  run_train(t, "train",
            nested("",
                   std::string("        OBJECTIVE\n") +
                       "            LAMBDA  1e-3\n" +
                       "        ENDOBJECTIVE\n",
                   "        FIT  STAGE1.SOLVER.RANK_TOL (1) 1e-10 1e-6 LOG\n",
                   "2"));
  const fs::path dir = t.root / "tutorial" / "train";
  // The words of the first line of @p path, the names of its columns.
  const auto columns = [](const fs::path &path) {
    std::istringstream in(slurp(path));
    std::string line;
    std::getline(in, line);
    std::istringstream words(line);
    std::vector<std::string> out;
    for (std::string w; words >> w;)
      out.push_back(w);
    return out;
  };
  for (const char *table : {"stage2_params.tadah", "stage2_best_params.tadah"}) {
    INFO(table);
    const std::vector<std::string> head = columns(dir / table);
    CHECK(std::count(head.begin(), head.end(), "RANK_TOL") == 1);
  }
  const std::string bounds = slurp(dir / "stage2_bounds.tsv");
  CHECK(bounds.find("#                <ID>.WDBFILE[n] is <ID>.WDBFILE (n), "
                    "RANK_TOL is STAGE1.SOLVER.RANK_TOL (1);\n") !=
        std::string::npos);
  CHECK(bounds.find("\tRANK_TOL\t") != std::string::npos);
  const std::string journal = slurp(dir / "train.log");
  CHECK(journal.find("width min 1 (RANK_TOL) max 1 (RANK_TOL)") !=
        std::string::npos);
  CHECK(journal.find("(min RANK_TOL ") != std::string::npos);
  CHECK(journal.find("   1   RANK_TOL ") != std::string::npos);
  for (const fs::path &p :
       {dir / "stage2_params.tadah", dir / "stage2_best_params.tadah",
        dir / "stage2_bounds.tsv", dir / "train.log"}) {
    INFO(p.filename().string());
    CHECK(slurp(p).find("OALGO") == std::string::npos);
  }
}

namespace {

/* The words of the first line of @p path: the names of the columns of a
 * history table. */
std::vector<std::string> column_names(const fs::path &path) {
  std::istringstream in(slurp(path));
  std::string line;
  std::getline(in, line);
  std::istringstream words(line);
  std::vector<std::string> out;
  for (std::string w; words >> w;)
    out.push_back(w);
  return out;
}

/* The labels of the rows of stage2_bounds.tsv in @p dir, in order: the
 * second field of each line that is no comment, without its padding, the
 * heading aside. */
std::vector<std::string> bounds_labels(const fs::path &dir) {
  std::istringstream in(slurp(dir / "stage2_bounds.tsv"));
  std::vector<std::string> labels;
  for (std::string line; std::getline(in, line);) {
    if (line.empty() || line[0] == '#')
      continue;
    std::istringstream fields(line);
    std::string dim, label;
    std::getline(fields, dim, '\t');
    std::getline(fields, label, '\t');
    std::istringstream word(label);
    word >> label;
    if (label != "label")
      labels.push_back(label);
  }
  return labels;
}

/* The nest of unit 1 whose stage 1 holds the linear parameters 7 to 9 and
 * reads as training data the block train and then the DATA blocks
 * @p blocks, each its ID and the files of its DBFILE line, and whose stage
 * 2 fits @p fit on a grid of two points for each value. */
std::string nest_of_blocks(
    const std::vector<std::pair<std::string, std::string>> &blocks,
    const std::string &fit) {
  std::string data, ids;
  for (const auto &[id, files] : blocks) {
    data += "    DATA\n        ID      " + id + "\n        DBFILE  " + files +
            "\n    ENDDATA\n";
    ids += " " + id;
  }
  return replaced(
      replaced(nested("",
                      std::string("        FIX  WEIGHTS (7-9) 0.1 0.2 0.3\n") +
                          "        OBJECTIVE\n" + "            LAMBDA  1e-3\n" +
                          "        ENDOBJECTIVE\n",
                      fit, "2"),
               "    DATA\n        ID      val\n",
               data + "    DATA\n        ID      val\n"),
      "        TRAINING  train\n", "        TRAINING  train" + ids + "\n");
}

/* Copies the datasets @p names of the tutorial into the data of @p t. */
void add_data(const Tutorial &t, std::initializer_list<const char *> names) {
  for (const char *name : names)
    fs::copy_file(fs::path(TADAH_TUTORIAL_DIR) / "data" / name,
                  t.root / "data" / name);
}

}  // namespace

/* Pins: under a FITMODE block, the journal and the tables name a fitted
 * linear parameter and the fitted priorities of a DATA block as their FIT
 * lines write them, the key, the block and the index: FIT WEIGHTS (8) is
 * WEIGHTS[8] and FIT elastic.WDBFILE (1-2), of the two datasets of the
 * second DATA block of stage 1, elastic.WDBFILE[1] and elastic.WDBFILE[2];
 * in the columns of stage2_params.tadah and stage2_best_params.tadah,
 * which hold the labels whole, the rows and the legend of
 * stage2_bounds.tsv, the lines of the journal and the bounds in the header
 * of the potential, whose column holds the longest label whole. Before the
 * change the tables and the journal named them FIXWEIGHT[8], WDBFILE[2]
 * and WDBFILE[3], the key and the entries of the joined DBFILE lines that
 * the block lowers the lines into, which it refuses; before the fixes of
 * the header and of the history tables, these cut both priorities to
 * elastic.WDBF* and to elastic*[1] and elastic*[2]. */
TEST_CASE("tadah train: the journal and the tables of a nested fit name a "
          "fitted linear parameter WEIGHTS[n] and the fitted priorities of a "
          "DATA block <ID>.WDBFILE[n], and the header of its potential gives "
          "their bounds by those labels whole",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  add_data(t, {"ta_strain_max20.tadahdb"});
  run_train(t, "train",
            nest_of_blocks({{"elastic", "../../data/ta_elastic.tadahdb "
                                        "../../data/ta_strain_max20.tadahdb"}},
                           std::string("        FIT  WEIGHTS (8) 0 20\n") +
                               "        FIT  elastic.WDBFILE (1-2) 0.5 2\n"));
  const fs::path dir = t.root / "tutorial" / "train";
  const std::vector<std::string> fitted = {
      "WEIGHTS[8]", "elastic.WDBFILE[1]", "elastic.WDBFILE[2]"};
  for (const char *table : {"stage2_params.tadah", "stage2_best_params.tadah"}) {
    INFO(table);
    const std::vector<std::string> head = column_names(dir / table);
    REQUIRE(head.size() >= 3);
    CHECK(std::vector<std::string>(head.end() - 3, head.end()) == fitted);
  }
  CHECK(bounds_labels(dir) == fitted);
  const std::string bounds = slurp(dir / "stage2_bounds.tsv");
  CHECK(bounds.find(
            "#   label        KEY[n]: the value n (1-based) of the key KEY; "
            "WEIGHTS[n] is WEIGHTS (n),\n"
            "#                <ID>.WDBFILE[n] is <ID>.WDBFILE (n), RANK_TOL is "
            "STAGE1.SOLVER.RANK_TOL (1);\n"
            "#                a key of one value other than WEIGHTS and "
            "WDBFILE carries no index\n") != std::string::npos);
  const std::string journal = slurp(dir / "train.log");
  CHECK(journal.find("width min 1 (WEIGHTS[8]) max 1 (WEIGHTS[8])") !=
        std::string::npos);
  CHECK(journal.find("(min elastic.WDBFILE[1] 1.500e+00, max WEIGHTS[8] "
                     "2.000e+01)") != std::string::npos);
  CHECK(journal.find("   1   WEIGHTS[8] ") != std::string::npos);
  CHECK(journal.find("   2   elastic.WDBFILE[1] ") != std::string::npos);
  CHECK(journal.find("   3   elastic.WDBFILE[2] ") != std::string::npos);
  // The bounds in the header of the potential: each label whole, in a
  // column as wide as the longest and a blank, in two columns.
  const std::string potential = slurp(dir / "pot_nfp.tadah");
  CHECK(potential.find("#   Bounds:\n"
                       "#   WEIGHTS[8]         [0.000e+00, 2.000e+01]"
                       "    elastic.WDBFILE[1] [5.000e-01, 2.000e+00]"
                       "  \n"
                       "#   elastic.WDBFILE[2] [5.000e-01, 2.000e+00]"
                       "  \n") != std::string::npos);
  CHECK(potential.find("WDBF*") == std::string::npos);
  // No file names a fitted value by the key that the block lowers its line
  // into: FIXWEIGHT, or WDBFILE[n] of the joined DBFILE lines; WDBFILE[ is
  // that of a label, elastic., or of the legend, <ID>.
  for (const fs::path &p :
       {dir / "stage2_params.tadah", dir / "stage2_best_params.tadah",
        dir / "stage2_bounds.tsv", dir / "train.log", dir / "pot_nfp.tadah"}) {
    INFO(p.filename().string());
    const std::string text = slurp(p);
    CHECK(text.find("FIXWEIGHT") == std::string::npos);
    for (std::size_t at = text.find("WDBFILE["); at != std::string::npos;
         at = text.find("WDBFILE[", at + 1))
      CHECK(((at >= 8 && text.compare(at - 8, 8, "elastic.") == 0) ||
             (at >= 5 && text.compare(at - 5, 5, "<ID>.") == 0)));
  }
  // The values of elastic.WDBFILE[1] and elastic.WDBFILE[2] are the
  // priorities of the block elastic: the record of the potential holds the
  // best of the two columns at the WDBFILE line of that block.
  std::string last;
  {
    std::istringstream in(slurp(dir / "stage2_best_params.tadah"));
    for (std::string line; std::getline(in, line);)
      if (!line.empty() && line[0] != '#')
        last = line;
  }
  std::istringstream row(last);
  std::vector<std::string> values;
  for (std::string w; row >> w;)
    values.push_back(w);
  REQUIRE(values.size() >= 2);
  const std::vector<std::string> record =
      tadah::mlip::read_training_record((dir / "pot_nfp.tadah").string())
          .lines;
  const auto block =
      std::find(record.begin(), record.end(), "        ID elastic");
  REQUIRE(block != record.end());
  const auto priority =
      std::find_if(block, record.end(), [](const std::string &l) {
        return l.rfind("        WDBFILE ", 0) == 0;
      });
  REQUIRE(priority != record.end());
  std::istringstream held(priority->substr(16));
  double first = 0, second = 0;
  REQUIRE(held >> first >> second);
  CHECK(first == Approx(std::stod(values[values.size() - 2])).epsilon(1e-12));
  CHECK(second == Approx(std::stod(values.back())).epsilon(1e-12));
}

/* Pins: a FIT WEIGHTS line and a FIT <ID>.WDBFILE line of a FITMODE block
 * label each value by the index that the line writes, whatever the form of
 * its list that the grammar of a FIT line accepts (one that names an index
 * twice, or a descending range, is refused): not ascending, a range and an
 * index mixed, a range of one index; the block elastic of three datasets
 * is the second of stage 1. And the columns of the history tables hold
 * the labels whole at the default DIGITS, so that the priorities of two
 * blocks whose IDs begin alike have two titles that name them. Before the
 * fix the labels of a list that does not ascend were shifted by the first
 * index of its list as written, not the least: (3,1-2) gave
 * elastic.WDBFILE[3], [4] and [5]; and the history tables cut each label
 * of a priority to eleven characters: elastic*[3] for elastic.WDBFILE[3],
 * elastic*[1] and elastic*[~2 for the priorities of elastic_bcc and
 * elastic_fcc. */
TEST_CASE("tadah train: the labels of the values of a FIT line of a nested "
          "fit name each by the index the line writes, whatever the form of "
          "its list, and the history tables give them whole",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  add_data(t, {"ta_strain_max20.tadahdb", "ta_strain.tadahdb"});
  const std::string three = "../../data/ta_elastic.tadahdb "
                            "../../data/ta_strain_max20.tadahdb "
                            "../../data/ta_strain.tadahdb";
  struct Case {
    std::string name;
    std::vector<std::pair<std::string, std::string>> blocks;
    std::string fit;
    std::vector<std::string> labels;
  };
  const std::vector<Case> cases{
      {"descending",
       {{"elastic", three}},
       std::string("        FIT  WEIGHTS (9,8) 0 20\n") +
           "        FIT  elastic.WDBFILE (3,1) 0.5 2\n",
       {"WEIGHTS[8]", "WEIGHTS[9]", "elastic.WDBFILE[1]",
        "elastic.WDBFILE[3]"}},
      {"mixed",
       {{"elastic", three}},
       std::string("        FIT  WEIGHTS (9,7-8) 0 20\n") +
           "        FIT  elastic.WDBFILE (3,1-2) 0.5 2\n",
       {"WEIGHTS[7]", "WEIGHTS[8]", "WEIGHTS[9]", "elastic.WDBFILE[1]",
        "elastic.WDBFILE[2]", "elastic.WDBFILE[3]"}},
      {"range_of_one",
       {{"elastic", three}},
       std::string("        FIT  WEIGHTS (8-8) 0 20\n") +
           "        FIT  elastic.WDBFILE (3,2-2) 0.5 2\n",
       {"WEIGHTS[8]", "elastic.WDBFILE[2]", "elastic.WDBFILE[3]"}},
      {"one_prefix",
       {{"elastic_bcc", "../../data/ta_elastic.tadahdb"},
        {"elastic_fcc", "../../data/ta_strain_max20.tadahdb"}},
       std::string("        FIT  WEIGHTS (8) 0 20\n") +
           "        FIT  elastic_bcc.WDBFILE (1) 0.5 2\n" +
           "        FIT  elastic_fcc.WDBFILE (1) 0.5 2\n",
       {"WEIGHTS[8]", "elastic_bcc.WDBFILE[1]", "elastic_fcc.WDBFILE[1]"}}};
  for (const Case &c : cases) {
    INFO(c.name);
    run_train(t, c.name, nest_of_blocks(c.blocks, c.fit));
    const fs::path dir = t.root / "tutorial" / c.name;
    CHECK(bounds_labels(dir) == c.labels);
    for (const char *table :
         {"stage2_params.tadah", "stage2_best_params.tadah"}) {
      INFO(table);
      const std::vector<std::string> head = column_names(dir / table);
      REQUIRE(head.size() >= c.labels.size());
      CHECK(std::vector<std::string>(head.end() - c.labels.size(),
                                     head.end()) == c.labels);
    }
  }
}

/* Pins: a FIT line of STAGE2 that the reader of the fitted values refuses
 * is named as the configuration writes it, the path of a setting of stage
 * 1 included (FIT STAGE1.OBJECTIVE.LAMBDA (1), FIT STAGE1.SOLVER.RANK_TOL
 * (1), FIT train.WDBFILE (2)), with the index it writes, and the line under
 * "Line:" as written; what the refusal says names the lines of the
 * FITMODE block: its FIX lines, its FIT LAMBDA, the algorithm of stage 1
 * and its RANK_TOL, its DM_Embed path, the priority of a dataset of its
 * second DATA block, and the grammar of a FIT line. A key that a stage
 * cannot fit "cannot be fitted"; FIXINDEX, which the block sets by its FIX
 * lines.
 * Before the change: "OPTIM WEIGHTS ...", "OPTIM FIXWEIGHT requires
 * FIXINDEX and FIXWEIGHT in the training configuration", "OPTIM RHOFORM is
 * not a valid search target", "the grammar is OPTIM <KEY> ...", "OPTIM
 * LAMBDA: the training configuration has LAMBDA -1", "OPTIM OALGO (2):
 * OALGO has 1 value in the training configuration", "the second value of
 * OALGO is the rank threshold M of OALGO 1 and 3", and a line under
 * "Line:" lowered to the key of the stage (FIT LAMBDA (1) for FIT
 * STAGE1.OBJECTIVE.LAMBDA (1), FIT OALGO (2) for FIT STAGE1.SOLVER.RANK_TOL
 * (1)); and "more.WDBFILE has no value 7" for FIT more.WDBFILE (4,1) of a
 * block of three datasets, the lowered index named with the shift of the
 * first index of the list as written, not of the least. */
TEST_CASE("tadah train: the refusals of a FIT line name it as the "
          "configuration writes it, in the lines of the FITMODE block",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  add_data(t, {"ta_strain_max20.tadahdb", "ta_strain.tadahdb"});
  t.in("train");
  write("ta.arch", kArch);
  const auto stage1 = [](const std::string &lines) {
    return "        OBJECTIVE\n" + lines + "        ENDOBJECTIVE\n";
  };
  const auto solver1 = [](const std::string &algo) {
    return "        SOLVER\n            LIB  TADAH\n            ALGO " + algo +
           "\n        ENDSOLVER\n";
  };
  struct Case {
    std::string stage1;
    std::vector<std::string> fit;  // the FIT lines; the last is refused
    std::string refusal;
  };
  const std::vector<Case> cases{
      {"", {"FIT WEIGHTS (1) 0 1"},
       "FIT WEIGHTS: no FIX line of STAGE1 holds a linear parameter, and FIT "
       "WEIGHTS fits the values of those that the FIX lines hold"},
      {"        FIX  WEIGHTS (1) 0.5\n", {"FIT WEIGHTS (5) 0 1"},
       "FIT WEIGHTS (5): no FIX line of STAGE1 holds linear parameter 5 "
       "(they hold 1); the indices of FIT WEIGHTS name linear parameters "
       "that a FIX line holds"},
      {"", {"FIT EMBF0 (1) 0 1"},
       "FIT EMBF0: EMBF0 (ZERO or FREE) chooses the embedding reference of a "
       "DM_REAM many-body term, a choice and not a number to fit; the "
       "training configuration sets it"},
      {"", {"FIT RHOFORM (1) 0 1"},
       "FIT RHOFORM cannot be fitted: RHOFORM (SIGNED|NONNEG|MONOTONE) "
       "selects the DM_REAM density form"},
      {"", {"FIT DSIZE (1) 0 1"},
       "FIT DSIZE cannot be fitted: DSIZE is an internal key"},
      {"", {"FIT EWEIGHT (1) 0 1"},
       "FIT EWEIGHT cannot be fitted: EWEIGHT is a retired key: "},
      {"", {"FIT LSCALE (1) 0 1"},
       "FIT LSCALE cannot be fitted: LSCALE prepares the data and is applied "
       "once"},
      {"", {"FIT FOOBAR (1) 0 1"},
       "FIT FOOBAR: FOOBAR is not a key of the training configuration"},
      {"", {"FIT SBASIS (1) 1 4"},
       "FIT SBASIS: the training configuration has no SBASIS line, and FIT "
       "SBASIS fits the values the training configuration gives"},
      {"", {"FIT RCUT2B (1) AUTO"},
       "FIT RCUT2B: a cutoff key takes explicit bounds, FIT RCUT2B (indices) "
       "<low> <high>, and no AUTO bounds"},
      {"", {"FIT CGRID2B 2 3"},
       "FIT CGRID2B: the key is followed by its indices in parentheses, such "
       "as FIT CGRID2B (1)"},
      {"", {"FIT CGRID2B (0) 2 3"},
       "FIT CGRID2B: bad index list (0): FIT indices start at 1"},
      {"", {"FIT CGRID2B (3) 2 3 FOO"},
       "FIT CGRID2B: unexpected token(s) '2 3 FOO' -- the grammar is FIT "
       "<KEY> (indices) <low> <high> [LIN | LOG | ASINH <c>] or FIT <KEY> "
       "(indices) AUTO [RATIO <f> | FRAC <p>] [FLOOR <a>] [GROUP_FLOOR <r>] "
       "[LIN | LOG | ASINH <c>]"},
      {"", {"FIT CGRID2B (99) 2 3"},
       "FIT CGRID2B (99): CGRID2B has 9 values in the training "
       "configuration, so the indices of FIT CGRID2B run from 1 to 9"},
      {"", {"FIT CGRID2B (3) 2 3", "FIT CGRID2B (3) 2.5 3.5"},
       "FIT CGRID2B (3): the FIT CGRID2B line on line 17 selects this index "
       "as well; one FIT line selects each index (FIT keys match in any "
       "case)"},
      {"        FIT  LAMBDA\n", {"FIT STAGE1.OBJECTIVE.LAMBDA (1) 1e-6 1e-2"},
       "FIT STAGE1.OBJECTIVE.LAMBDA: stage 1 fits its LAMBDA by the evidence "
       "approximation, the line FIT LAMBDA, which finds the penalty in each "
       "fit, and FIT STAGE1.OBJECTIVE.LAMBDA would replace it with the "
       "values between its bounds. A LAMBDA line of 0 or more in the "
       "OBJECTIVE block of STAGE1, in place of FIT LAMBDA, is the starting "
       "point of a fit of LAMBDA."},
      {std::string("        FIT  LAMBDA\n") + "        SOLVER\n" +
           "            LAMBDA_CRITERION  LOO\n" + "        ENDSOLVER\n",
       {"FIT STAGE1.OBJECTIVE.LAMBDA (1) 1e-6 1e-2"},
       "FIT STAGE1.OBJECTIVE.LAMBDA: stage 1 fits its LAMBDA by leave-one-out "
       "cross-validation (LAMBDA_CRITERION LOO), the line FIT LAMBDA, which "
       "finds the penalty in each fit, and FIT STAGE1.OBJECTIVE.LAMBDA would "
       "replace it with the values between its bounds. A LAMBDA line of 0 or "
       "more in the OBJECTIVE block of STAGE1, in place of FIT LAMBDA, is the "
       "starting point of a fit of LAMBDA."},
      {"", {"FIT STAGE1.OBJECTIVE.LAMBDA (1) -1 2"},
       "FIT STAGE1.OBJECTIVE.LAMBDA (1): the low bound -1 is negative"},
      {solver1("CHOLESKY"), {"FIT STAGE1.SOLVER.RANK_TOL (1) 1e-8 1e-4"},
       "FIT STAGE1.SOLVER.RANK_TOL (1): the algorithm of STAGE1 takes no "
       "RANK_TOL (TADAH:SVD and TADAH:SVD_EVIDENCE take it)"},
      {solver1("SVD"), {"FIT STAGE1.SOLVER.RANK_TOL (2) 0.1 0.5"},
       "FIT STAGE1.SOLVER.RANK_TOL (2): RANK_TOL has 1 value, so the index "
       "of FIT STAGE1.SOLVER.RANK_TOL is 1"},
      {solver1("SVD"), {"FIT STAGE1.SOLVER.RANK_TOL (1) 0.5 2"},
       "FIT STAGE1.SOLVER.RANK_TOL (1): the bounds [0.5, 2] are not inside "
       "(0, 1), but RANK_TOL is the rank threshold of TADAH:SVD and "
       "TADAH:SVD_EVIDENCE, which only a value between 0 and 1 sets: "
       "TADAH:SVD takes a RANK_TOL below 0 as the machine precision, "
       "TADAH:SVD_EVIDENCE leaves out only a singular value of 0 at a "
       "RANK_TOL of 0 or below, and a fit refuses a RANK_TOL of 1 or more, "
       "so the bounds of a fitted RANK_TOL are inside (0, 1)"},
      {"", {"FIT train.WDBFILE (2) 0.5 2"},
       "FIT train.WDBFILE (2): train.WDBFILE has 1 value in the training "
       "configuration, so the index of FIT train.WDBFILE is 1"},
      {stage1("            FORCE  true\n"),
       {"FIT STAGE1.OBJECTIVE.FSIGMA (1) AUTO RATIO 2 FLOOR 0.1"},
       "FIT STAGE1.OBJECTIVE.FSIGMA: FLOOR and GROUP_FLOOR set the smallest "
       "half-width of AUTO FRAC bounds"},
      {"", {"FIT FIXINDEX (1) 0 1"},
       "FIT FIXINDEX cannot be fitted: FIXINDEX names the linear parameters "
       "that the FIX lines of STAGE1 hold (FIT WEIGHTS fits their values), "
       "structure data rather than a continuous parameter; the FIX lines of "
       "STAGE1 set it."},
      // With the DM_Embed component of embed.arch.
      {"embed", {"FIT CGRIDMB (1) 1 2"},
       "FIT CGRIDMB: the potential has no CGRIDMB key: its many-body term is "
       "DM_Embed component(s) (DESCRIPTOR blocks), whose density parameter "
       "is the named path TA.DENSITY.CENTRES; a FIT line names the path, "
       "FIT <path> (indices) <low> <high>"},
      // With a second DATA block of training data, more, after train: its
      // WDBFILE (1) is that of the second dataset of stage 1.
      {"more", {"FIT more.WDBFILE (2) 0.5 2"},
       "FIT more.WDBFILE (2): more.WDBFILE has no value 2"},
      // The block more of three datasets holds the priorities 2 to 4 of
      // stage 1, so 4 is a value of it and 5 is not (it is lowered to 5
      // and 6): the refusal names the index the line writes, whatever
      // the order of its list.
      {"more3", {"FIT more.WDBFILE (4,1) 0.5 2"},
       "FIT more.WDBFILE (4): more.WDBFILE has no value 4"},
      {"more3", {"FIT more.WDBFILE (1,4) 0.5 2"},
       "FIT more.WDBFILE (4): more.WDBFILE has no value 4"},
      {"more3", {"FIT more.WDBFILE (4,1-2) 0.5 2"},
       "FIT more.WDBFILE (4): more.WDBFILE has no value 4"},
      {"more3", {"FIT more.WDBFILE (1-2,5) 0.5 2"},
       "FIT more.WDBFILE (5): more.WDBFILE has no value 5"}};
  write("embed.arch", std::string(kArch) +
                          "DESCRIPTOR ta DM_Embed\n"
                          "  PAIRS Ta Ta\n"
                          "  DENSITY\n"
                          "    BASIS Blip5\n"
                          "    FORM NONNEG\n"
                          "    CENTRES 1.0 2.5 4.0\n"
                          "    ETA 1.5 1.5 1.5\n"
                          "    AMPLITUDES 0.4 0.2 0.1\n"
                          "    CUTOFF\n"
                          "      TYPE Cut_Poly7\n"
                          "      RADIUS 5.3\n"
                          "    ENDCUTOFF\n"
                          "  ENDDENSITY\n"
                          "  EMBEDDING\n"
                          "    BASIS Gaussian\n"
                          "    CENTRES 0.0 0.5 1.0 1.5\n"
                          "    WIDTHS 0.5 0.5 0.5 0.5\n"
                          "  ENDEMBEDDING\n"
                          "ENDDESCRIPTOR\n");
  const std::string train_block =
      std::string("        DBFILE  ../../data/ta_eos_train.tadahdb\n") +
      "    ENDDATA\n";
  for (const Case &c : cases) {
    std::string fit;
    for (const std::string &l : c.fit)
      fit += "        " + l + "\n";
    std::string text = nested("", c.stage1 == "embed" || c.stage1 == "more" ||
                                              c.stage1 == "more3"
                                      ? std::string()
                                      : c.stage1,
                              fit);
    if (c.stage1 == "embed")
      text = replaced(text, "CONFIG  ta.arch", "CONFIG  embed.arch");
    if (c.stage1 == "more" || c.stage1 == "more3")
      text = replaced(
          replaced(text, train_block,
                   train_block + "    DATA\n" + "        ID      more\n" +
                       "        DBFILE  ../../data/ta_elastic.tadahdb\n" +
                       (c.stage1 == "more3"
                            ? "        DBFILE  ../../data/ta_strain_max20.tadahdb\n"
                              "        DBFILE  ../../data/ta_strain.tadahdb\n"
                            : "") +
                       "    ENDDATA\n"),
          "        TRAINING  train\n", "        TRAINING  train more\n");
    INFO(text);
    write("t.train", text);
    const std::string r = refusal("t.train", {"--dry-run"});
    INFO(r);
    CHECK(r.find(": " + c.refusal) != std::string::npos);
    CHECK(r.find("\nLine:         " + c.fit.back()) != std::string::npos);
    CHECK(r.find("OPTIM") == std::string::npos);
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

/* Pins: the record of each potential of a nested fit (the DUMP archives)
 * holds the RANK_TOL that its evaluation fitted and the coefficients that
 * it held, at their lines of the FITMODE block, and with FORM LOSS in
 * stage 2 the block runs as a configuration.
 * Reversed on purpose when the key lines became the keys of the
 * architecture alone: the case compared the record with the lines OALGO,
 * FIXINDEX and FIXWEIGHT of each potential; it compares it with
 * stage2_params.tadah and with the WEIGHTS, and the potential has none of those
 * lines. */
TEST_CASE("tadah train: the record of a nested fit holds the fitted RANK_TOL "
          "and held coefficients of each potential at their lines, and with "
          "FORM LOSS in stage 2 is a configuration that runs",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  run_train(t, "train",
            replaced(nested("    DUMP  1 dump\n",
                            "        FIX  WEIGHTS (7-9) 0.1 0.2 0.3\n",
                            std::string("        FIT  WEIGHTS (8) 0 20\n") +
                                "        FIT  STAGE1.SOLVER.RANK_TOL (1) "
                                "1e-10 1e-6 LOG\n",
                            "2"),
                     "            PC_ERMSE  0 1\n",
                     std::string("            FORM      LOSS\n") +
                         "            PC_ERMSE  0 1\n"));
  // The values of a key line of @p path, its words after the key.
  const auto values = [](const fs::path &path, const std::string &key) {
    for (const std::string &l : key_lines(path)) {
      std::istringstream words(l);
      std::string k;
      words >> k;
      if (k != key)
        continue;
      std::vector<double> out;
      for (std::string w; words >> w;)
        out.push_back(std::stod(w));
      return out;
    }
    return std::vector<double>();
  };
  // The values of the record line that starts with @p head.
  const auto record_values = [](const fs::path &path,
                                const std::string &head) {
    for (const std::string &l :
         tadah::mlip::read_training_record(path.string()).lines)
      if (l.compare(0, head.size(), head) == 0) {
        std::istringstream words(l.substr(head.size()));
        std::vector<double> out;
        for (std::string w; words >> w;)
          out.push_back(std::stod(w));
        return out;
      }
    return std::vector<double>();
  };
  // Values a key line writes with the digits of a potential.
  const auto same = [](const std::vector<double> &a,
                       const std::vector<double> &b) {
    if (a.size() != b.size())
      return false;
    for (std::size_t k = 0; k < a.size(); ++k)
      if (!(a[k] == Approx(b[k]).epsilon(1e-12)))
        return false;
    return true;
  };
  // The value of the column @p column of stage2_params.tadah of the run for the
  // evaluation @p eval.
  const fs::path params = t.root / "tutorial" / "train" / "stage2_params.tadah";
  const auto param = [&](std::size_t eval, const std::string &column) {
    std::istringstream in(slurp(params));
    std::string line;
    REQUIRE(std::getline(in, line));
    std::istringstream head(line);
    std::vector<std::string> names;
    for (std::string w; head >> w;)
      names.push_back(w);
    const auto at = std::find(names.begin(), names.end(), column);
    REQUIRE(at != names.end());
    while (std::getline(in, line)) {
      std::istringstream row(line);
      std::vector<std::string> w;
      for (std::string x; row >> x;)
        w.push_back(x);
      if (w.size() == names.size() && w.front() == std::to_string(eval))
        return std::stod(w[at - names.begin()]);
    }
    FAIL("stage2_params.tadah has no row of evaluation " << eval);
    return 0.0;
  };
  // A potential has no OALGO, FIXINDEX or FIXWEIGHT line, settings of the
  // fit: its record holds the RANK_TOL of its evaluation, which
  // stage2_params.tadah gives at the digits of that file, and the held
  // coefficients, which are its WEIGHTS 7 to 9.
  const fs::path dump = t.root / "tutorial" / "train" / "dump";
  std::size_t n = 0;
  for (const auto &e : fs::directory_iterator(dump)) {
    ++n;
    const std::string name = e.path().filename().string();
    INFO(name);
    REQUIRE(name.rfind("pot_", 0) == 0);
    const std::size_t eval = std::stoul(name.substr(4));
    for (const char *key : {"OALGO", "FIXINDEX", "FIXWEIGHT"})
      CHECK(values(e.path(), key).empty());
    const std::vector<double> tol =
        record_values(e.path(), "            RANK_TOL ");
    REQUIRE(tol.size() == 1);
    CHECK(tol[0] == Approx(param(eval, "RANK_TOL")).epsilon(1e-5));
    const std::vector<double> weights = values(e.path(), "WEIGHTS");
    REQUIRE(weights.size() >= 9);
    CHECK(same(record_values(e.path(), "        FIX WEIGHTS (7-9) "),
               {weights[6], weights[7], weights[8]}));
  }
  CHECK(n == 5);
  // The block of the record, with the architecture, runs as it is.
  const std::vector<std::string> record =
      tadah::mlip::read_training_record("pot_nfp.tadah").lines;
  const auto from = std::find(record.begin(), record.end(), "FITMODE");
  const auto to = std::find(record.begin(), record.end(), "ENDFITMODE");
  REQUIRE(from != record.end());
  REQUIRE(to != record.end());
  CHECK(std::find(from, to, "            FORM LOSS") != to);
  std::string block = "CONFIG  ta.arch\n";
  for (auto l = from; l != to + 1; ++l)
    block += *l + "\n";
  write("record.train", block);
  const CliRun r = run_tadah({"tadah", "train", "-c", "record.train",
                              "--dry-run", "-v", "0"});
  INFO(block + r.what + r.err);
  CHECK(r.status == 0);
}

TEST_CASE("tadah train: a closed-form solver takes no block of starting "
          "points, noise, exploration, local solver or restarts",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  for (const char *name : {"INIT", "NOISE", "EXPLORE", "INNER", "RESTART"}) {
    const std::string b = name;
    write("t.train", std::string(kArch) + "FITMODE\n" + "    DATA\n" +
                         "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
                         "    ENDDATA\n" + "    STAGE1\n" +
                         "        SOLVER\n" + "            " + b + "\n" +
                         "            END" + b + "\n" + "        ENDSOLVER\n" +
                         "    ENDSTAGE1\n" + "ENDFITMODE\n");
    CHECK(refusal("t.train") ==
          "Key " + b + " on line 14 of t.train is not accepted here: "
          "TADAH:SVD takes no " + b + " block; the lines " + b + " to END" +
          b + " are left out");
  }
}

/* FIX LINEAR holds each linear parameter of the model at its value in the
 * WEIGHTS of the configuration: a copy of a potential whose WEIGHTS give
 * fewer values than its model has linear parameters (BIAS true: an
 * intercept more), or more, is refused at the FIX line with the two
 * numbers, in a nest with training data and in one without, and in their
 * dry runs. Before the fix: under BIAS true the nest with training data
 * held the first nine linear parameters at the nine values in order and
 * fitted the tenth, though its start report says that FIX LINEAR holds
 * all ten, and the nest without was refused at its TRAINING line for the
 * tenth; the copy of more values was refused in the name FIXINDEX. */
TEST_CASE("tadah train: FIX LINEAR of WEIGHTS whose number of values is not "
          "that of the linear parameters of the model is refused at its line",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  // Copies of unit 1 with the format line: WEIGHTS on line 10 of
  // bias.tadah, nine values for ten linear parameters; on line 9 of
  // ten.tadah, ten values for nine.
  write("bias.tadah", "POTENTIAL_FORMAT 1\n" + std::string(kArch) +
                          "BIAS       true\n" + "WEIGHTS    " + kHeld + "\n");
  write("ten.tadah", "POTENTIAL_FORMAT 1\n" + std::string(kArch) +
                         "WEIGHTS    " + kHeld + " 0.1\n");
  const auto refused = [](const std::string &fix, const std::string &copy) {
    const bool bias = copy == "bias.tadah";
    return "Key FIX on line " + fix + " of t.train is not accepted here: "
           "FIX LINEAR holds each of the " + (bias ? "10" : "9") +
           " linear parameters of the model at its value in WEIGHTS, and "
           "WEIGHTS on line " + (bias ? "10" : "9") + " of " + copy +
           " (CONFIG on line 1 of t.train) gives " + (bias ? "9" : "10") +
           " values; a WEIGHTS line of " + (bias ? "10" : "9") +
           " values gives one for each";
  };
  const std::string fix =
      std::string("        FIX  WEIGHTS (1-9) ") + kHeld + "\n";
  for (const std::string copy : {"bias.tadah", "ten.tadah"}) {
    const std::string config = "CONFIG  " + copy + "\n";
    struct Case {
      std::string text;
      std::string refusal;
    };
    const std::vector<Case> cases{
        // Training data: the FIX line is line 14.
        {replaced(nested("", "        FIX  LINEAR\n"), "CONFIG  ta.arch\n",
                  config),
         refused("14", copy)},
        // No training data (TRAINING NONE): the FIX line is line 11.
        {replaced(replaced(held(), "CONFIG  ta.arch\n", config), fix,
                  "        FIX  LINEAR\n"),
         refused("11", copy)}};
    for (const Case &c : cases) {
      INFO(c.text);
      write("t.train", c.text);
      CHECK(refusal("t.train") == c.refusal);
      CHECK(refusal("t.train", {"--dry-run"}) == c.refusal);
    }
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

/* FIX WEIGHTS with a list and no values holds each linear parameter it
 * lists at its value in the WEIGHTS of the configuration: of the copies of
 * the test above, whose WEIGHTS give fewer values than their model has
 * linear parameters, or more, FIX WEIGHTS (1-9) is refused at its line
 * with the two numbers, as FIX LINEAR is, in a nest with training data and
 * in one without, and in their dry runs. Before the fix: under BIAS true
 * the nest with training data held the nine values one parameter off (the
 * intercept at the first) and the nest without was refused at its
 * TRAINING line for the tenth; the copy of more values was held at its
 * first nine values; neither with a message at the FIX line. */
TEST_CASE("tadah train: FIX WEIGHTS without values, of WEIGHTS whose number "
          "of values is not that of the linear parameters of the model, is "
          "refused at its line",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("bias.tadah", "POTENTIAL_FORMAT 1\n" + std::string(kArch) +
                          "BIAS       true\n" + "WEIGHTS    " + kHeld + "\n");
  write("ten.tadah", "POTENTIAL_FORMAT 1\n" + std::string(kArch) +
                         "WEIGHTS    " + kHeld + " 0.1\n");
  const auto refused = [](const std::string &fix, const std::string &copy) {
    const bool bias = copy == "bias.tadah";
    return "Key FIX on line " + fix + " of t.train is not accepted here: "
           "FIX WEIGHTS (1-9) holds each linear parameter it lists at its "
           "value in WEIGHTS, and WEIGHTS on line " + (bias ? "10" : "9") +
           " of " + copy + " (CONFIG on line 1 of t.train) gives " +
           (bias ? "9" : "10") + " values for the " + (bias ? "10" : "9") +
           " linear parameters of the model; a WEIGHTS line of " +
           (bias ? "10" : "9") + " values gives one for each";
  };
  const std::string given =
      std::string("        FIX  WEIGHTS (1-9) ") + kHeld + "\n";
  const std::string bare = "        FIX  WEIGHTS (1-9)\n";
  for (const std::string copy : {"bias.tadah", "ten.tadah"}) {
    const std::string config = "CONFIG  " + copy + "\n";
    struct Case {
      std::string text;
      std::string refusal;
    };
    const std::vector<Case> cases{
        // Training data: the FIX line is line 14.
        {replaced(nested("", bare), "CONFIG  ta.arch\n", config),
         refused("14", copy)},
        // No training data (TRAINING NONE): the FIX line is line 11.
        {replaced(replaced(held(), "CONFIG  ta.arch\n", config), given, bare),
         refused("11", copy)}};
    for (const Case &c : cases) {
      INFO(c.text);
      write("t.train", c.text);
      CHECK(refusal("t.train") == c.refusal);
      CHECK(refusal("t.train", {"--dry-run"}) == c.refusal);
    }
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

TEST_CASE("tadah train: a nest whose stage 1 holds every coefficient and "
          "reads no training data (TRAINING NONE) reads its one DATA block "
          "as validation data alone and gives the tables of tadah hpo "
          "without training data; without the line the block is stage 1's "
          "training data too, and the nest, in which a file has one role, is "
          "refused",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  // Today's files: a training configuration without DBFILE, whose
  // ESHIFT_DBATOM true derives no shift, and a validation configuration.
  run_three_files_held(t, "three_files", "ESHIFT_DBATOM  true\n", true,
               "PC_ERMSE   0 1\n", "OPTIM      RCUT2B (1) 4.0 6.5\n", "");
  run_train(t, "train", held());
  same_runs(t, "three_files", "train", "", held_key_lines);
  // The record of each potential says why it has no fit balance, in the
  // lines of its command: the FIX lines of the block, FIXWEIGHT of the
  // training configuration.
  CHECK(no_balance_why(t, "train") ==
        "stage 1 reads no training data: the WEIGHTS of the potential are "
        "the values that its FIX lines hold");
  CHECK(no_balance_why(t, "three_files") ==
        "the run has no training data: the coefficients are those of "
        "FIXWEIGHT");
  // Without the line the one block is the training data of stage 1, by the
  // rule of one block, and the validation data of stage 2: the VALIDATION
  // line, line 14, is refused.
  t.in("one_block");
  write("ta.arch", kArch);
  write("nested.train", held("    ESHIFT_DBATOM  true\n", kVal, ""));
  CHECK(refusal("nested.train") ==
        "Key VALIDATION on line 14 of nested.train is not accepted here: the "
        "block val is training data of stage 1, as the one DATA block, and "
        "in a nest a file has one role; the line names a DATA block of other "
        "data");
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

TEST_CASE("tadah train: a nest of no DATA block whose stage 1 reads no "
          "training data searches against a script and gives the tables of "
          "tadah hpo without data",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  const std::string loss = "PC_LAMMPS  --script e.in --varloss E -11.0 1\n";
  // The scripts run inside the process: test_tadah runs no worker process.
  t.in("three_files");
  write("e.in", kScript);
  run_three_files_held(t, "three_files", "", false, loss, "OPTIM      RCUT2B (1) 5.0 6.5\n",
               "PC_ISOLATION THREAD\n");
  t.in("train");
  write("e.in", kScript);
  run_train(t, "train",
            held("    PC_ISOLATION  THREAD\n", "", "        TRAINING  NONE\n",
                 "", "            " + loss,
                 "        FIT  RCUT2B (1) 5.0 6.5\n"));
  same_runs(t, "three_files", "train", "", held_key_lines);
  CHECK(loss_rows(t, "train").size() == 5);
}

TEST_CASE("tadah train --dry-run of a nest whose stage 1 reads no training "
          "data says so in its start report and writes nothing",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  write("nested.train", held());
  const std::set<std::string> before = files_here();
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train",
                              "--dry-run"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  CHECK(files_here() == before);
  for (const std::string &part :
       {std::string("Data\n"
                    "  val [line 5]: 1 file, 40 structures; validation data "
                    "of stage 2\n"
                    "    ID val                                       [line "
                    "6]\n"
                    "    DBFILE ../../data/ta_eos_val.tadahdb         [line "
                    "7]\n"
                    "Transforms\n"
                    "  LSCALE 1 [default]; ESHIFT none\n"),
        std::string("  TRAINING   NONE: the stage reads no training data  "
                    "[line 10]\n"),
        // D2_Blip5 under Cut_PT is C^3: no warning
        std::string("tadah train --dry-run: nested.train passed the checks "
                    "before a run.\nNo stage was executed and no file was "
                    "written.\n")}) {
    INFO(part);
    CHECK(r.out.find(part) != std::string::npos);
  }
  // Without a DATA block the report has no part of the data.
  write("e.in", kScript);
  write("nested.train",
        held("    PC_ISOLATION  THREAD\n", "", "        TRAINING  NONE\n", "",
             "            PC_LAMMPS  --script e.in --varloss E -11.0 1\n"));
  const CliRun s = run_tadah({"tadah", "train", "-c", "nested.train",
                              "--dry-run"});
  INFO(s.what + s.err + s.out);
  REQUIRE(s.status == 0);
  CHECK(s.out.find("\nData\n") == std::string::npos);
  CHECK(s.out.find("  TRAINING   NONE: the stage reads no training data  "
                   "[line 7]\n") != std::string::npos);
  // Without training data stage 1 fits nothing: the report has no part of
  // a design matrix.
  CHECK(r.out.find("Design matrix") == std::string::npos);
  CHECK(s.out.find("Design matrix") == std::string::npos);
}

TEST_CASE("tadah train: what TRAINING NONE cannot stand beside is refused at "
          "its line, and so is what acts on the training data of a run "
          "without them",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  // A kernel model whose fit draws its basis from the training data.
  write("krr.arch", replaced(kArch, "M_BLR BF_Linear\n",
                             std::string("M_KRR Kern_RBF\n") +
                                 "MPARAMS    1.0\n" + "SBASIS     10\n"));
  // A potential of nine WEIGHTS whose model has ten linear parameters.
  write("bias.tadah", "POTENTIAL_FORMAT 1\n" + std::string(kArch) +
                          "BIAS       true\n" + "WEIGHTS    " + kHeld + "\n");
  struct Case {
    std::string text;
    std::string refusal;
  };
  const std::string fix = std::string("        FIX  WEIGHTS (1-9) ") + kHeld +
                          "\n";
  const std::vector<Case> cases{
      // A stage that fits linear parameters: no FIX line holds them, or
      // some of them.
      {replaced(held(), fix, ""),
       "Key TRAINING on line 10 of t.train is not accepted here: stage 1 "
       "reads no training data, and no FIX line of STAGE1 holds its linear "
       "parameters, so it would fit them to none; FIX LINEAR holds those of "
       "an included potential, and FIX WEIGHTS (indices) values holds them "
       "at the values given"},
      {replaced(held(), fix,
                "        FIX  WEIGHTS (1-6) 0.051829 0.029913 -0.021823 "
                "-0.033456 0.00029555 0.057209\n"),
       "Key TRAINING on line 10 of t.train is not accepted here: stage 1 "
       "reads no training data, and the FIX lines of STAGE1 hold WEIGHTS "
       "(1-6) of its 9 linear parameters, so it would fit WEIGHTS (7-9) to "
       "none; a FIX line holds them"},
      // FIX LINEAR holds the WEIGHTS of the included potential, which are
      // fewer than the linear parameters of its model: BIAS true gives an
      // intercept more. The FIX line is refused first, with the two
      // numbers: FIX LINEAR holds one value of WEIGHTS for each linear
      // parameter. Before that fix: refused at the TRAINING line, for the
      // tenth linear parameter, which the FIX line left to fit.
      {replaced(replaced(held(), "CONFIG  ta.arch\n", "CONFIG  bias.tadah\n"),
                fix, "        FIX  LINEAR\n"),
       "Key FIX on line 11 of t.train is not accepted here: FIX LINEAR holds "
       "each of the 10 linear parameters of the model at its value in "
       "WEIGHTS, and WEIGHTS on line 10 of bias.tadah (CONFIG on line 1 of "
       "t.train) gives 9 values; a WEIGHTS line of 10 values gives one for "
       "each"},
      {replaced(held(), "CONFIG  ta.arch\n", "CONFIG  krr.arch\n"),
       "Key TRAINING on line 10 of t.train is not accepted here: stage 1 "
       "reads no training data, and a fit of MODEL M_KRR Kern_RBF draws from "
       "the training data the basis that its linear parameters belong to; "
       "the line is left out"},
      // NONE beside a block, and a second TRAINING line.
      {held("", kVal, "        TRAINING  NONE val\n"),
       "Key TRAINING on line 10 of t.train is not accepted here: NONE says "
       "that stage 1 reads no training data, and the line names the block "
       "val beside it; a TRAINING line gives NONE alone or the IDs of the "
       "blocks that its stage reads"},
      {held("", kVal,
            std::string("        TRAINING  NONE\n") +
                "        TRAINING  val\n"),
       "Key TRAINING on line 11 of t.train is not accepted here: STAGE1 has "
       "a TRAINING line already, on line 10 of t.train; the key is given "
       "once in its block"},
      // Stage 2 reads no training data whatever its lines say.
      {held("", kVal, "        TRAINING  NONE\n",
            std::string("        VALIDATION  val\n") +
                "        TRAINING  NONE\n"),
       "Key TRAINING on line 15 of t.train is not accepted here: the "
       "objective of stage 2 is the loss, which reads its validation data "
       "only; the line is left out"},
      // An ID that is the word of the line.
      {held("", replaced(kVal, "ID      val", "ID      none"), "",
            "        VALIDATION  none\n"),
       "Key ID on line 6 of t.train is not accepted here: none is the word "
       "of the line TRAINING NONE, which says that a stage reads no training "
       "data (letter case does not count); the block takes another ID"},
      // What acts on the training data of the run.
      {held("    ESHIFT_DBATOM  true\n"),
       "Key ESHIFT_DBATOM on line 5 of t.train is not accepted here: "
       "ESHIFT_DBATOM true derives the energy shift from the training data "
       "of the run, and the run reads none (TRAINING NONE on line 11 of "
       "t.train); the line is left out, and an ESHIFT line of the "
       "architecture gives a shift"},
      {held("    ESHIFT_ATOM  true\n"),
       "Key ESHIFT_ATOM on line 5 of t.train is not accepted here: "
       "ESHIFT_ATOM true derives the energy shift from the training data of "
       "the run, and the run reads none (TRAINING NONE on line 11 of "
       "t.train); the line is left out, and an ESHIFT line of the "
       "architecture gives a shift"},
      {held("    AUDIT  warn\n"),
       "Key AUDIT on line 5 of t.train is not accepted here: AUDIT warn "
       "judges the training data of the run, and the run reads none "
       "(TRAINING NONE on line 11 of t.train); the line is left out"},
      {held("", replaced(kVal, "    ENDDATA\n",
                         "        WDBFILE  2\n    ENDDATA\n")),
       "Key WDBFILE on line 8 of t.train is not accepted here: the block val "
       "is read as validation data only, and priorities act on training "
       "data; the line is left out"},
      {held("", replaced(kVal, "    ENDDATA\n",
                         "        ZERO_COM_FORCE  true\n    ENDDATA\n")),
       "Key ZERO_COM_FORCE on line 8 of t.train is not accepted here: the "
       "block val is read as validation data only, and ZERO_COM_FORCE acts "
       "on training data; the line is left out"},
      {held("", kVal, "        TRAINING  NONE\n",
            "        VALIDATION  val\n",
            "            PC_ERMSE  0 1\n",
            std::string("        FIT  RCUT2B (1) 4.0 6.5\n") +
                "        FIT  val.WDBFILE (1) 0.5 2\n"),
       "Key FIT on line 16 of t.train is not accepted here: val.WDBFILE is "
       "the priority of an entry of the DATA block val, which acts on its "
       "training data, and stage 1 reads none (TRAINING NONE on line 10 of "
       "t.train)"},
      // The elements of a run without training data.
      {replaced(held(), "ATOM    Ta\n", ""),
       "tadah train: the run reads no training data (TRAINING NONE on line 9 "
       "of t.train), which would give its elements, and the configuration "
       "has no ATOM line; the line ATOM with the elements of the run, such "
       "as ATOM Ta, before FITMODE or after ENDFITMODE, names them"},
      // Without the line, a nest without data is refused as before, and the
      // refusal names the line.
      {held("", "", ""),
       "FITMODE on line 3 of t.train has no DATA block, so the fit has no "
       "data: the lines DATA, DBFILE with the datasets, ENDDATA inside "
       "FITMODE. When the FIX lines of STAGE1 hold every linear parameter, "
       "the line TRAINING NONE in STAGE1 says that stage 1 reads no training "
       "data\n"
       "Key VALIDATION on line 9 of t.train is not accepted here: no DATA "
       "block has the ID val, and no DATA block has an ID: the line ID in a "
       "DATA block names it"}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    CHECK(refusal("t.train") == c.refusal);
    CHECK(refusal("t.train", {"--dry-run"}) == c.refusal);
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

/* The refusals of a nested fit that its startup checks make name the lines
 * of its FITMODE block, with and without training data: a loss term of
 * validation data in a stage without a VALIDATION line, and a FIT line of
 * an error scale or a priority of stage 1 whose FIX lines hold every linear
 * parameter. Before the fix: "... but no --validation file was given" and
 * "OPTIM ESIGMA: ... (there is no training DBFILE)", "OPTIM WDBFILE: ...
 * (FIXINDEX fixes every coefficient)", an option of tadah hpo and keys
 * that the block does not take. */
TEST_CASE("tadah train: the startup refusals of a nested fit name the "
          "VALIDATION, FIT and FIX lines of its FITMODE block",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  const std::string train = std::string("    DATA\n") +
                            "        ID      train\n" +
                            "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
                            "    ENDDATA\n";
  struct Case {
    std::string text;
    std::string refusal;
  };
  const std::vector<Case> cases{
      // A loss term of validation data, and no VALIDATION line: without
      // data, and beside training data.
      {held("", "", "        TRAINING  NONE\n", ""),
       "tadah train: PC_ERMSE in the OBJECTIVE of STAGE2 scores validation "
       "data, and STAGE2 reads none: the line VALIDATION in STAGE2, with the "
       "ID of a DATA block, names the validation data that it reads"},
      {replaced(replaced(replaced(nested(), kVal, ""),
                         "        VALIDATION  val\n", ""),
                "            PC_ERMSE  0 1\n",
                std::string("            PC_ERMSE  0 1\n") +
                    "            PC_FRMSE  0 1\n"),
       "tadah train: PC_ERMSE and PC_FRMSE in the OBJECTIVE of STAGE2 score "
       "validation data, and STAGE2 reads none: the line VALIDATION in "
       "STAGE2, with the ID of a DATA block, names the validation data that "
       "it reads"},
      // A FIT line of an error scale beside TRAINING NONE, and of a
      // priority beside training data.
      {held("", kVal, "        TRAINING  NONE\n", "        VALIDATION  val\n",
            "            PC_ERMSE  0 1\n",
            std::string("        FIT  RCUT2B (1) 4.0 6.5\n") +
                "        FIT  STAGE1.OBJECTIVE.ESIGMA (1) 1 10\n"),
       "Key FIT on line 16 of t.train is not accepted here: the FIX lines of "
       "STAGE1 hold every linear parameter, so stage 1 fits none, and "
       "STAGE1.OBJECTIVE.ESIGMA would change nothing: every candidate would "
       "give the same potential"},
      {held("", train + kVal, "        TRAINING  train\n",
            "        VALIDATION  val\n", "            PC_ERMSE  0 1\n",
            std::string("        FIT  RCUT2B (1) 4.0 6.5\n") +
                "        FIT  train.WDBFILE (1) 0.5 2\n"),
       "Key FIT on line 20 of t.train is not accepted here: the FIX lines of "
       "STAGE1 hold every linear parameter, so stage 1 fits none, and "
       "train.WDBFILE would change nothing: every candidate would give the "
       "same potential"}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    CHECK(refusal("t.train") == c.refusal);
    CHECK(refusal("t.train", {"--dry-run"}) == c.refusal);
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

/* Pins: a FIT line of stage 2 that cannot change the fit of stage 1 is
 * refused at its line, in the terms of the block: an error scale of a
 * quantity that stage 1 does not fit, the error scale of its only quantity
 * or the priority of its only dataset beside LAMBDA 0, and MPARAMS that
 * the function of the model does not read, reads as an integer, or reads
 * as positive beside bounds that are not. A fitted error scale or priority
 * that can change the fit only beside a fitted LAMBDA is warned about,
 * naming the FIT lines. LAMBDA is named as the lines of stage 1 give it:
 * its value, or the line FIT LAMBDA, whose evidence approximation the fit
 * holds as LAMBDA -1, a value that the block does not take (the first
 * wording of tadah train said "LAMBDA is -1"); a fitted LAMBDA beside
 * TADAH:SVD_EVIDENCE in stage 1 and an intercept, and a fitted FSIGMA that
 * the kernel form of stage 1 ignores, are refused at their FIT lines too
 * (they said "OPTIM LAMBDA: OALGO 3 penalises ..." and "OPTIM FSIGMA would
 * be ignored").
 * Before the wording of tadah train: "OPTIM ESIGMA: ENERGY is false: ...",
 * "OPTIM MPARAMS (1) is not a valid search target: ..." and "OPTIM: the
 * WDBFILE value of every training dataset is searched (WDBFILE (1)) and so
 * is LAMBDA (OPTIM LAMBDA): ...", lines that a FITMODE block does not
 * take. */
TEST_CASE("tadah train: the startup checks of a fitted error scale, "
          "priority and MPARAMS name the FIT lines",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  const auto arch = [](const std::string &model, const std::string &mparams) {
    return replaced(kArch, "M_BLR BF_Linear\n",
                    model + "\n" + "MPARAMS    " + mparams + "\n" +
                        "SBASIS     10\n");
  };
  write("rbf.arch", arch("M_KRR Kern_RBF", "1.0 2.0"));
  write("poly.arch", arch("M_KRR Kern_Polynomial", "2 0.5 1.0"));
  write("lin.arch",
        replaced(kArch, "M_BLR BF_Linear\n",
                 std::string("M_BLR BF_Linear\n") + "MPARAMS    1.0\n"));
  write("bias.arch", kArch + std::string("BIAS       true\n") +
                         "ATOM       Ta\n");
  write("rbf1.arch", arch("M_KRR Kern_RBF", "1.0"));
  const std::string rcut = "        FIT  RCUT2B (1) 4.0 6.5\n";
  const auto solver1 = [](const std::string &algo) {
    return "        SOLVER\n            LIB  TADAH\n            ALGO " + algo +
           "\n        ENDSOLVER\n";
  };
  const auto stage1 = [](const std::string &lines) {
    return "        OBJECTIVE\n" + lines + "        ENDOBJECTIVE\n";
  };
  const auto with_arch = [](const std::string &text, const std::string &a) {
    return replaced(text, "CONFIG  ta.arch", "CONFIG  " + a);
  };
  const std::string head = "Key FIT on line 18 of t.train is not accepted "
                           "here: ";
  struct Case {
    std::string text;
    std::string refusal;
  };
  const std::vector<Case> cases{
      {nested("",
              stage1(std::string("            ENERGY  false\n") +
                     "            FORCE   true\n"),
              rcut + "        FIT  STAGE1.OBJECTIVE.ESIGMA (1) 0.5 2\n"),
       "Key FIT on line 22 of t.train is not accepted here: ENERGY is false "
       "in the objective of stage 1, which fits no energies, so "
       "STAGE1.OBJECTIVE.ESIGMA would change nothing and every candidate "
       "would give the same fit. ENERGY true in the OBJECTIVE block of "
       "STAGE1 fits the energies"},
      {nested("", "", rcut + "        FIT  STAGE1.OBJECTIVE.ESIGMA (1) 0.5 2\n"),
       head + "the energies are the only quantity that stage 1 fits, and its "
              "LAMBDA is 0: the error scale of the only quantity scales "
              "every row of the fit alike, which changes no coefficient, so "
              "every candidate would give the same fit. With a LAMBDA > 0 "
              "the error scale weighs the data against the penalty, and with "
              "forces or stresses in the fit, the energies against them"},
      // FIT LAMBDA in STAGE1, the evidence approximation, gives the fit
      // LAMBDA -1, a value that the block does not take: its line is named.
      {nested("", "        FIT  LAMBDA\n",
              rcut + "        FIT  STAGE1.OBJECTIVE.ESIGMA (1) 0.5 2\n"),
       "Key FIT on line 19 of t.train is not accepted here: the energies are "
       "the only quantity that stage 1 fits, and it fits its LAMBDA by the "
       "evidence approximation (FIT LAMBDA on line 14 of t.train): the error "
       "scale of the only quantity scales every row of the fit alike, which "
       "changes no coefficient, so every candidate would give the same fit. "
       "With a LAMBDA > 0 the error scale weighs the data against the "
       "penalty, and with forces or stresses in the fit, the energies against "
       "them"},
      // FIT LAMBDA by LAMBDA_CRITERION LOO: the criterion is named.
      {nested("",
              std::string("        FIT  LAMBDA\n") + "        SOLVER\n" +
                  "            LAMBDA_CRITERION  LOO\n" +
                  "        ENDSOLVER\n",
              rcut + "        FIT  STAGE1.OBJECTIVE.ESIGMA (1) 0.5 2\n"),
       "Key FIT on line 22 of t.train is not accepted here: the energies are "
       "the only quantity that stage 1 fits, and it fits its LAMBDA by "
       "leave-one-out cross-validation (FIT LAMBDA on line 14 of t.train with "
       "LAMBDA_CRITERION LOO): the error scale of the only quantity scales "
       "every row of the fit alike, which changes no coefficient, so every "
       "candidate would give the same fit. With a LAMBDA > 0 the error scale "
       "weighs the data against the penalty, and with forces or stresses in "
       "the fit, the energies against them"},
      {nested("", "", rcut + "        FIT  train.WDBFILE (1) 0.5 2\n"),
       head + "stage 1 reads one training dataset, and its LAMBDA is 0: "
              "train.WDBFILE multiplies the priority of every row of the fit "
              "alike, which changes no coefficient, so every candidate would "
              "give the same fit. With a LAMBDA > 0 the priority weighs the "
              "data against the penalty, and with more training datasets, the "
              "dataset against the others"},
      {with_arch(nested("", "", rcut + "        FIT  MPARAMS (1) 0.5 3\n"),
                 "lin.arch"),
       head + "MPARAMS (1): BF_Linear reads no MPARAMS, so every evaluation "
              "would train the same model"},
      {with_arch(nested("", "", rcut + "        FIT  MPARAMS (2) 0.5 3\n"),
                 "rbf.arch"),
       head + "MPARAMS (2): Kern_RBF reads 1 MPARAMS value (sigma), so "
              "MPARAMS (2) changes nothing"},
      {with_arch(nested("", "", rcut + "        FIT  MPARAMS (1) -1 2\n"),
                 "rbf.arch"),
       head + "MPARAMS (1): the bounds [-1, 2] of Kern_RBF's sigma must be "
              "positive (sigma > 0)"},
      {with_arch(nested("", "", rcut + "        FIT  MPARAMS (1) 1 4\n"),
                 "poly.arch"),
       head + "MPARAMS (1): Kern_Polynomial's d is an integer, a discrete "
              "value rather than a continuous parameter; the MPARAMS line of "
              "the architecture sets it"},
      // A fitted LAMBDA beside the evidence approximation of stage 1 and
      // an intercept; an error scale that the kernel form ignores.
      {with_arch(nested("", solver1("SVD_EVIDENCE"),
                        rcut + "        FIT  STAGE1.OBJECTIVE.LAMBDA (1) "
                               "1e-6 1e-2\n"),
                 "bias.arch"),
       "Key FIT on line 22 of t.train is not accepted here: the algorithm "
       "of STAGE1, TADAH:SVD_EVIDENCE, penalises every linear parameter "
       "alike, also the intercept of BIAS true, which the penalty of every "
       "other algorithm leaves out, so every fit refuses a LAMBDA other "
       "than 0: each candidate between the bounds but 0 would fail its "
       "evaluation. TADAH:SVD, TADAH:QR or TADAH:CHOLESKY in STAGE1 fits a "
       "positive LAMBDA with the intercepts unpenalised"},
      {with_arch(nested("",
                        stage1("            FORM  KERNEL\n") +
                            solver1("CHOLESKY"),
                        rcut + "        FIT  STAGE1.OBJECTIVE.FSIGMA (1) "
                               "0.05 0.2\n"),
                 "rbf1.arch"),
       "Key FIT on line 25 of t.train is not accepted here: the kernel "
       "form of STAGE1 (FORM KERNEL) fits the energies per atom of whole "
       "structures over ESIGMA, without forces, stresses or priorities, so "
       "FSIGMA would change nothing and every candidate would give the same "
       "fit. FORM SUM, the default, applies it"}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    CHECK(refusal("t.train", {"--dry-run"}) == c.refusal);
  }
  const std::string lambda = "        FIT  STAGE1.OBJECTIVE.LAMBDA (1) 1e-6 "
                             "1e-2\n";
  const std::string tail = ", so one direction among the fitted values "
                           "changes nothing; with one of them fixed the "
                           "stage reaches the same fits.";
  const std::vector<Case> warned{
      {nested("", stage1("            LAMBDA  1e-3\n"),
              rcut + "        FIT  train.WDBFILE (1) 0.5 2\n" + lambda),
       "the WDBFILE value of every training dataset is fitted (FIT "
       "train.WDBFILE (1)), and so is LAMBDA (FIT STAGE1.OBJECTIVE.LAMBDA "
       "(1)): the WDBFILE values times c with LAMBDA times c give the same "
       "fit" +
           tail},
      {nested("", stage1("            LAMBDA  1e-3\n"),
              rcut + "        FIT  STAGE1.OBJECTIVE.ESIGMA (1) 0.5 2\n" +
                  lambda),
       "every error scale of the fit of stage 1 is fitted (FIT "
       "STAGE1.OBJECTIVE.ESIGMA (1)), and so is LAMBDA (FIT "
       "STAGE1.OBJECTIVE.LAMBDA (1)): the error scales times c with LAMBDA "
       "divided by c^2 give the same fit" +
           tail},
      // Beside a LAMBDA of stage 1 that is not fitted: 0, or the evidence
      // approximation of FIT LAMBDA, whose LAMBDA -1 is not named. Two
      // training datasets: with one, the priority is refused.
      {replaced(nested("", "", rcut + "        FIT  train.WDBFILE (1-2) 0.5 "
                                      "2\n"),
                "        DBFILE  ../../data/ta_eos_train.tadahdb\n",
                std::string("        DBFILE  ../../data/ta_eos_train.tadahdb\n") +
                    "        DBFILE  ../../data/ta_elastic.tadahdb\n"),
       "the WDBFILE value of every training dataset is fitted (FIT "
       "train.WDBFILE (1-2)), and the LAMBDA of stage 1 is 0: the same factor "
       "on all of them gives the same fit" +
           tail},
      {replaced(nested("", "        FIT  LAMBDA\n",
                       rcut + "        FIT  train.WDBFILE (1-2) 0.5 2\n"),
                "        DBFILE  ../../data/ta_eos_train.tadahdb\n",
                std::string("        DBFILE  ../../data/ta_eos_train.tadahdb\n") +
                    "        DBFILE  ../../data/ta_elastic.tadahdb\n"),
       "the WDBFILE value of every training dataset is fitted (FIT "
       "train.WDBFILE (1-2)), and stage 1 fits its LAMBDA by the evidence "
       "approximation (FIT LAMBDA on line 15 of t.train): the same factor on "
       "all of them gives the same fit" +
           tail},
      {replaced(nested("",
                       std::string("        FIT  LAMBDA\n") +
                           "        SOLVER\n" +
                           "            LAMBDA_CRITERION  GCV\n" +
                           "        ENDSOLVER\n",
                       rcut + "        FIT  train.WDBFILE (1-2) 0.5 2\n"),
                "        DBFILE  ../../data/ta_eos_train.tadahdb\n",
                std::string("        DBFILE  ../../data/ta_eos_train.tadahdb\n") +
                    "        DBFILE  ../../data/ta_elastic.tadahdb\n"),
       "the WDBFILE value of every training dataset is fitted (FIT "
       "train.WDBFILE (1-2)), and stage 1 fits its LAMBDA by generalised "
       "cross-validation (FIT LAMBDA on line 15 of t.train with "
       "LAMBDA_CRITERION GCV): the same factor on all of them gives the same fit" +
           tail},
      {nested("", stage1("            FORCE  true\n"),
              rcut + "        FIT  STAGE1.OBJECTIVE.ESIGMA (1) 0.5 2\n" +
                  "        FIT  STAGE1.OBJECTIVE.FSIGMA (1) 0.05 0.2\n"),
       "every error scale of the fit of stage 1 is fitted (FIT "
       "STAGE1.OBJECTIVE.ESIGMA (1), FIT STAGE1.OBJECTIVE.FSIGMA (1)), and the "
       "LAMBDA of stage 1 is 0: the same factor on all of them gives the same "
       "fit" +
           tail}};
  for (const Case &c : warned) {
    INFO(c.text);
    write("t.train", c.text);
    const CliRun r = run_tadah({"tadah", "train", "-c", "t.train", "-v", "0",
                                "--dry-run"});
    INFO(r.what + r.err);
    CHECK(r.status == 0);
    CHECK(r.err.find("[stage 2] WARNING: " + c.refusal + "\n") !=
          std::string::npos);
    CHECK(r.err.find("LAMBDA is -1") == std::string::npos);
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

/* Pins: a nested fit whose stage 1 asks for the evidence approximation
 * (FIT LAMBDA), or runs its algorithm TADAH:SVD_EVIDENCE at a LAMBDA other
 * than 0, beside an intercept of BIAS true that no FIX line holds, is
 * refused at that line, with the text of a plain fit of the same lines:
 * the FIX WEIGHTS line that holds the intercept, and what fits with BIAS
 * true. With the intercept held by a FIX WEIGHTS line, FIT LAMBDA passes
 * the dry run.
 * Before the fix: both were refused in the terms of a configuration
 * without the block, "LAMBDA -1 requests the evidence approximation, which
 * only OALGO 3 runs; ... every intercept coefficient fixed with FIXINDEX
 * and FIXWEIGHT. ..." and "OALGO 3 (SVD with a uniform ridge) penalises
 * ... OALGO 1, 2 or 4 fits such a model with a LAMBDA other than 0.",
 * lines that the block refuses. */
TEST_CASE("tadah train: a nested fit refuses the evidence approximation of "
          "stage 1 beside an intercept at its line, as a plain fit does",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch + std::string("BIAS       true\n") +
                       "ATOM       Ta\n");
  const std::string evidence =
      "Key FIT on line 14 of t.train is not accepted here: FIT LAMBDA fits "
      "LAMBDA by the evidence approximation with TADAH:SVD_EVIDENCE, which "
      "penalises every linear parameter alike, also the intercept of BIAS "
      "true, WEIGHTS (1), which the penalty of every other algorithm leaves "
      "out. FIT LAMBDA needs BIAS false, or the line FIX WEIGHTS (1) with its "
      "value in STAGE1; with BIAS true, the line LAMBDA with a value of 0 or "
      "more, in the OBJECTIVE block of STAGE1, takes the place of FIT LAMBDA";
  const std::string ridge =
      "Key ALGO on line 19 of t.train is not accepted here: "
      "TADAH:SVD_EVIDENCE penalises every linear parameter alike, also the "
      "intercept of BIAS true, WEIGHTS (1), which the penalty of every other "
      "algorithm leaves out, so with BIAS true it takes LAMBDA 0 alone; "
      "TADAH:SVD, TADAH:QR or TADAH:CHOLESKY fits with LAMBDA 1e-3";
  struct Case {
    std::string text;
    std::string refusal;
  };
  const std::vector<Case> cases{
      {nested("", "        FIT  LAMBDA\n"), evidence},
      {nested("", std::string("        OBJECTIVE\n") +
                      "            LAMBDA  1e-3\n" + "        ENDOBJECTIVE\n" +
                      "        SOLVER\n" + "            LIB  TADAH\n" +
                      "            ALGO SVD_EVIDENCE\n" +
                      "        ENDSOLVER\n"),
       ridge}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    CHECK(refusal("t.train", {"--dry-run"}) == c.refusal);
  }
  write("t.train", nested("", std::string("        FIT  LAMBDA\n") +
                                  "        FIX  WEIGHTS (1) 0.0\n"));
  CHECK(refusal("t.train", {"--dry-run"}).empty());
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

/* Pins: the refusal of GRADIENT ANALYTICAL says why the analytical
 * gradient cannot be formed in the lines of the FITMODE block: the
 * algorithm of stage 1 (TADAH:SVD by default), the line FIT LAMBDA of
 * stage 1, whose evidence approximation TADAH:SVD_EVIDENCE runs, a FIX line
 * of STAGE1, the kernel form of stage 1 (FORM KERNEL), and TRAINING NONE;
 * each beside the line GRADIENT HYBRID that takes finite differences.
 * Before the change: "the algorithm of STAGE1 is TADAH:SVD_EVIDENCE",
 * which did not name the line FIT LAMBDA, "FIXINDEX fixes coefficients of
 * the model", "the model is MODEL M_KRR Kern_Linear 2, implementation 2
 * (...)" and "there is no training DBFILE", keys and values that the block
 * does not take: those cases fail; the first passes as well (it said
 * "OALGO is 1 (it needs OALGO 4, ...)" before the text check of the
 * module's messages refused OALGO). */
TEST_CASE("tadah train: the refusal of GRADIENT ANALYTICAL names the lines "
          "of stage 1 that keep the analytical gradient from forming",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  write("kernel.arch", replaced(kArch, "M_BLR BF_Linear\n",
                                std::string("M_KRR Kern_Linear\n") +
                                    "SBASIS     5\n"));
  const std::string grid = std::string("            LIB    TADAH\n") +
                           "            ALGO   GRID\n" +
                           "            PARAM  GRID_POINTS 11\n";
  const std::string analytical = std::string("            LIB    NLOPT\n") +
                                 "            ALGO   LD_MMA\n" +
                                 "            MAXEVAL  4\n" +
                                 "            GRADIENT  ANALYTICAL\n";
  const std::string cholesky = std::string("        SOLVER\n") +
                               "            LIB   TADAH\n" +
                               "            ALGO  CHOLESKY\n" +
                               "        ENDSOLVER\n";
  const std::string fit = "        FIT  CGRID2B (3) 2.5 3.5\n";
  /* The nested fit with @p stage1 in STAGE1 and an analytical solver. */
  const auto nest = [&](const std::string &stage1) {
    return replaced(nested("", stage1, fit), grid, analytical);
  };
  const auto with_arch = [](const std::string &text, const std::string &a) {
    return replaced(text, "CONFIG  ta.arch", "CONFIG  " + a);
  };
  struct Case {
    std::string text;
    std::string why;
  };
  const std::vector<Case> cases{
      {nest(""),
       "the algorithm of STAGE1 is TADAH:SVD (it needs TADAH:CHOLESKY, the "
       "Cholesky normal equations)"},
      {nest("        FIT  LAMBDA\n"),
       "stage 1 fits its LAMBDA by the evidence approximation, FIT LAMBDA, "
       "which TADAH:SVD_EVIDENCE runs (it needs TADAH:CHOLESKY, the "
       "Cholesky normal equations, with a LAMBDA of 0 or more)"},
      {nest(std::string("        FIT  LAMBDA\n") + "        SOLVER\n" +
            "            LAMBDA_CRITERION  GCV\n" + "        ENDSOLVER\n"),
       "stage 1 fits its LAMBDA by generalised cross-validation "
       "(LAMBDA_CRITERION GCV), FIT LAMBDA, which TADAH:SVD_EVIDENCE runs "
       "(it needs TADAH:CHOLESKY, the Cholesky normal equations, with a "
       "LAMBDA of 0 or more)"},
      {nest(cholesky + "        FIX  WEIGHTS (1) 0.5\n"),
       "a FIX line of STAGE1 holds linear parameters of the model (it "
       "assumes that stage 1 fits every linear parameter)"},
      {with_arch(nest(std::string("        OBJECTIVE\n") +
                      "            FORM  KERNEL\n" +
                      "        ENDOBJECTIVE\n" + cholesky),
                 "kernel.arch"),
       "stage 1 fits the kernel form, FORM KERNEL, which solves (K + LAMBDA "
       "sigma^2 I) w = t over its basis vectors (it differentiates the "
       "least-squares fit of the training rows, that of FORM SUM, the "
       "default, with TADAH:CHOLESKY)"},
      {replaced(held("", kVal, "        TRAINING  NONE\n",
                     "        VALIDATION  val\n",
                     "            PC_ERMSE  0 1\n", fit),
                std::string("            LIB    TADAH\n") +
                    "            ALGO   GRID\n" +
                    "            PARAM  GRID_POINTS 3\n",
                analytical),
       "stage 1 reads no training data, TRAINING NONE (it differentiates "
       "the least-squares fit of the linear parameters)"}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    const std::string r = refusal("t.train", {"--dry-run"});
    INFO(r);
    CHECK(r.find("the solver: GRADIENT ANALYTICAL needs the analytical "
                 "gradient of the loss, which this setup cannot form: " +
                 c.why + "; GRADIENT HYBRID takes finite differences where "
                 "no analytical gradient exists.\nLine: ENDSOLVER") !=
          std::string::npos);
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

/* Pins: a line CHECK beside a FITMODE block, a setting of the retired tadah
 * hpo, is refused at its line, with or without --dry-run, and names
 * --dry-run, the check of the setup of tadah train; no file is written.
 * Before the change: the line was accepted and ignored, and the run fitted. */
TEST_CASE("tadah train: a CHECK line beside a FITMODE block is refused at its "
          "line, naming --dry-run",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  const std::string block = nested();
  const std::size_t block_lines =
      static_cast<std::size_t>(std::count(block.begin(), block.end(), '\n'));
  const std::string tail = " is refused: a configuration with a FITMODE "
                           "block does not read CHECK, and its run would "
                           "fit; tadah train --dry-run checks the setup "
                           "without a run";
  struct Case {
    std::string text;
    std::string line;
  };
  const std::vector<Case> cases{
      {"CHECK true\n" + block, "CHECK true on line 1 of t.train"},
      {block + "CHECK true\n",
       "CHECK true on line " + std::to_string(block_lines + 1) +
           " of t.train"},
      {"CHECK false\n" + block, "CHECK false on line 1 of t.train"}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    for (const std::vector<std::string> &options :
         {std::vector<std::string>{},
          std::vector<std::string>{"--dry-run"}}) {
      const std::string r = refusal("t.train", options);
      INFO(r);
      CHECK(r == "tadah train: " + c.line + tail);
    }
    CHECK_FALSE(fs::exists("pot_nfp.tadah"));
    CHECK_FALSE(fs::exists("stage2_loss.tadah"));
  }
  // Without the line, the same configuration passes the check, and the
  // option --check of the retired command is no option of tadah train.
  write("t.train", block);
  CHECK(refusal("t.train", {"--dry-run"}).empty());
  CHECK(refusal("t.train", {"--check"}).find("--check") != std::string::npos);
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

/* Pins: a line HPOTARGET or VALIDATION beside a FITMODE block, a file of
 * the retired tadah hpo, is refused at its line, with or without
 * --dry-run, before the block, after it and in a file that the
 * configuration includes with CONFIG, naming what replaces it: the lines
 * of the file in STAGE2, under STRATEGY NFP in a block that is no nested
 * fit; a DATA block of the datasets of a VALIDATION file. A VALIDATION line
 * of the ID of a DATA block is named with the stage that scores its data. A
 * refused run writes no file. The configuration that the refusal of a file
 * without the block prints holds neither line, and runs.
 * Before the change: the lines were accepted and ignored, and the run
 * fitted without the OPTIM lines of config.hpo and the datasets of
 * config.val; the printed configuration held both lines. Before the
 * wording of the plain fit and of an ID: a plain fit was sent to STAGE2
 * without STRATEGY NFP, and VALIDATION val was refused as a line of a
 * file. */
TEST_CASE("tadah train: an HPOTARGET or VALIDATION line beside a FITMODE "
          "block is refused at its line, naming what replaces it",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  write("config.hpo", unit1("config.hpo"));
  write("config.val", unit1("config.val"));
  const std::string block = nested();
  const std::size_t block_lines =
      static_cast<std::size_t>(std::count(block.begin(), block.end(), '\n'));
  /* The refusals of the line of @p key at @p where, STAGE2 opening on
   * line @p stage2 of t.train. */
  const auto refused = [](const std::string &key, const std::string &where,
                          const std::string &stage2) {
    const std::string head = "Key " + key + " on " + where +
                             " is not accepted here: ";
    if (key == "VALIDATION")
      return head + "VALIDATION with a file is retired. Replaced by: a DATA "
                    "block with the datasets of config.val and an ID, named "
                    "by the VALIDATION line of the stage that scores them";
    return head + "HPOTARGET is retired. Replaced by: the lines of "
                  "config.hpo in STAGE2, which opens on line " +
           stage2 + " of t.train";
  };
  const std::string after = "line " + std::to_string(block_lines + 1) +
                            " of t.train";
  // The lines of a file that the configuration includes with CONFIG, the
  // architecture: lines 8 and 9 of old.arch.
  write("old.arch", std::string(kArch) + "HPOTARGET   config.hpo\n" +
                        "VALIDATION  config.val\n");
  const std::string included = " of old.arch (CONFIG on line 1 of t.train)";
  // The end of a block without stages: a DATA block of the ID val.
  const std::string data = std::string("    DATA\n") + "        ID      val\n" +
                           "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
                           "    ENDDATA\n" + "ENDFITMODE\n";
  struct Case {
    std::string text;
    std::string refusal;
  };
  const std::vector<Case> cases{
      {"HPOTARGET   config.hpo\n" + block,
       refused("HPOTARGET", "line 1 of t.train", "16")},
      {block + "HPOTARGET   config.hpo\n",
       refused("HPOTARGET", after, "15")},
      {"VALIDATION  config.val\n" + block,
       refused("VALIDATION", "line 1 of t.train", "16")},
      {block + "VALIDATION  config.val\n",
       refused("VALIDATION", after, "15")},
      {replaced(block, "CONFIG  ta.arch\n", "CONFIG  old.arch\n"),
       refused("HPOTARGET", "line 8" + included, "15") + "\n" +
           refused("VALIDATION", "line 9" + included, "15")},
      // A nested fit without STAGE2: the lines of the block are named.
      {std::string("HPOTARGET   config.hpo\n") + "CONFIG  ta.arch\n" +
           "FITMODE\n" + "    STRATEGY  NFP\n" + data,
       "Key HPOTARGET on line 1 of t.train is not accepted here: HPOTARGET "
       "is retired. Replaced by: the lines STAGE2, the lines of config.hpo, "
       "ENDSTAGE2 inside FITMODE, which opens on line 3 of t.train"},
      // A plain fit: the nested fit that has STAGE2 is named.
      {std::string("HPOTARGET   config.hpo\n") + "CONFIG  ta.arch\n" +
           "FITMODE\n" + data,
       "Key HPOTARGET on line 1 of t.train is not accepted here: HPOTARGET "
       "is retired. Replaced by: the lines of config.hpo in STAGE2 of a "
       "nested fit, whose FITMODE block holds the line STRATEGY NFP"},
      // A VALIDATION line of the ID of a DATA block, which stands in the
      // stage that scores its data.
      {"VALIDATION  val\n" + block,
       "Key VALIDATION on line 1 of t.train is not accepted here: the "
       "configuration has a FITMODE block, and a VALIDATION line stands in "
       "the stage that scores its data, written as the line VALIDATION val "
       "in STAGE2, which opens on line 16 of t.train"},
      // An ID is read in any letter case: VAL names the block of ID val,
      // and val the block of ID VAL.
      {"VALIDATION  VAL\n" + block,
       "Key VALIDATION on line 1 of t.train is not accepted here: the "
       "configuration has a FITMODE block, and a VALIDATION line stands in "
       "the stage that scores its data, written as the line VALIDATION VAL "
       "in STAGE2, which opens on line 16 of t.train"},
      {std::string("VALIDATION  val\n") + "CONFIG  ta.arch\n" + "FITMODE\n" +
           replaced(data, "ID      val", "ID      VAL"),
       "Key VALIDATION on line 1 of t.train is not accepted here: the "
       "configuration has a FITMODE block, and a VALIDATION line stands in "
       "the stage that scores its data, written as the line VALIDATION val "
       "in STAGE2 of a nested fit, whose FITMODE block holds the line "
       "STRATEGY NFP"},
      {std::string("VALIDATION  val\n") + "CONFIG  ta.arch\n" + "FITMODE\n" +
           data,
       "Key VALIDATION on line 1 of t.train is not accepted here: the "
       "configuration has a FITMODE block, and a VALIDATION line stands in "
       "the stage that scores its data, written as the line VALIDATION val "
       "in STAGE2 of a nested fit, whose FITMODE block holds the line "
       "STRATEGY NFP"}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    for (const std::vector<std::string> &options :
         {std::vector<std::string>{},
          std::vector<std::string>{"--dry-run"}}) {
      const std::set<std::string> before = files_here();
      const std::string r = refusal("t.train", options);
      INFO(r);
      CHECK(r == c.refusal);
      CHECK(files_here() == before);
    }
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
  // Without the lines, the same configuration passes the check.
  write("t.train", block);
  CHECK(refusal("t.train", {"--dry-run"}).empty());
  // A configuration without the block that has the lines is refused, and
  // the configuration it prints holds neither line: its dry run passes.
  write("old.train", std::string(kArch) + "HPOTARGET   config.hpo\n" +
                         "VALIDATION  config.val\n" +
                         "DBFILE      ../../data/ta_eos_train.tadahdb\n");
  const CliRun printed =
      run_tadah({"tadah", "train", "-c", "old.train", "-v", "0"});
  INFO(printed.what + printed.err + printed.out);
  CHECK(printed.status == 1);
  CHECK(printed.out.find("\nFITMODE\n") != std::string::npos);
  CHECK(printed.out.find("HPOTARGET") == std::string::npos);
  CHECK(printed.out.find("VALIDATION") == std::string::npos);
  write("fit.train", printed.out);
  CHECK(refusal("fit.train", {"--dry-run"}).empty());
}

/* Pins: the startup checks of a SOLVER block name its lines and the bounds
 * of the FIT lines: the INIT points that the solver, N_STARTS or the
 * exploration does not take (N_STARTS and an EXPLORE block are what takes
 * them), the gradient of its solver (GRADIENT), a STEP that names no fitted
 * key, PARAM Sequential_Parameters of ASA:ASA, a starting point outside
 * the bounds, a STEP above 0.5 and the start of a search that does not
 * start at its point.
 * Before the wording of tadah train: "STRATEGY TYPE MULTISTART with
 * N_STARTS 3 starts ...", "the PRESTAGE exploration (EXPLORE block) ...",
 * "GRAD_STRATEGY never takes effect", "STEP override names OPTIM key
 * 'CGRID2B' which is not optimised (no OPTIM line for it)", "the number of
 * OPTIM dimensions", "lies outside its OPTIM box", "a fraction of the
 * OPTIM width" and "the centre of the OPTIM box". */
TEST_CASE("tadah train --dry-run: the startup checks of a SOLVER block name "
          "its lines and the bounds",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  t.in("train");
  write("ta.arch", kArch);
  const std::string grid = std::string("            LIB    TADAH\n") +
                           "            ALGO   GRID\n" +
                           "            PARAM  GRID_POINTS 11\n";
  /* The nested fit with the SOLVER block of the lines @p solver. */
  const auto solver = [&](const std::string &lines,
                          const std::string &fit =
                              "        FIT  RCUT2B (1) 4.0 6.5\n") {
    return replaced(nested("", "", fit), grid, lines);
  };
  const auto lines = [](std::initializer_list<const char *> ls) {
    std::string out;
    for (const char *l : ls)
      out += std::string("            ") + l + "\n";
    return out;
  };
  const std::string lhs3 = lines({"INIT", "    METHOD LHS 3", "ENDINIT"});
  /* The WARNING lines of the dry run of t.train, as standard error gives
   * them, after "[stage 2] WARNING: ". */
  const auto warnings = [](const std::string &text) {
    write("t.train", text);
    const CliRun r = run_tadah({"tadah", "train", "-c", "t.train", "-v", "0",
                                "--dry-run"});
    INFO(r.what + r.err);
    CHECK(r.status == 0);
    return r.err;
  };
  const auto warned = [](const std::string &err, const std::string &w) {
    return err.find("[stage 2] WARNING: " + w + "\n") != std::string::npos;
  };
  CHECK(warned(
      warnings(solver(lines({"LIB    NLOPT", "ALGO   LN_SBPLX", "MAXEVAL 10"}) +
                      lhs3)),
      "the INIT block on line 25 gives 3 starting points, and the solver "
      "NLOPT:LN_SBPLX starts from the first only: the other 2 are not "
      "evaluated. N_STARTS 3 in the SOLVER block starts NLOPT:LN_SBPLX from "
      "each of them, and an algorithm that takes several starting points in "
      "one run (DLIB:GFS) takes them all, also as the algorithm of an "
      "EXPLORE block."));
  CHECK(warned(
      warnings(solver(lines({"LIB    NLOPT", "ALGO   LN_SBPLX", "MAXEVAL 10",
                             "N_STARTS 2"}) +
                      lines({"INIT", "    METHOD LHS 3", "ENDINIT"}))),
      "the INIT block on line 26 gives 3 starting points, and N_STARTS 2 runs "
      "NLOPT:LN_SBPLX from 2 of them: the other 1 is not evaluated. N_STARTS "
      "3 starts it from each of them."));
  const std::string explored = warnings(solver(
      lines({"LIB    NLOPT", "ALGO   LN_SBPLX", "MAXEVAL 10"}) + lhs3 +
      lines({"EXPLORE", "    LIB NLOPT", "    ALGO LN_SBPLX", "    MAXEVAL 5",
             "    INIT", "        METHOD LHS 2", "    ENDINIT",
             "ENDEXPLORE"})));
  CHECK(warned(explored,
               "the INIT block on line 25 gives 3 starting points, and the "
               "exploration (EXPLORE block) starts from those of its own "
               "INIT block, on line 32, so the run evaluates them only in "
               "the refinement, when no evaluation of the exploration has a "
               "usable loss. Without an INIT block of its own, the "
               "exploration takes them."));
  CHECK(warned(explored,
               "the INIT block on line 32 gives 2 starting points, and the "
               "exploration (EXPLORE block) NLOPT:LN_SBPLX starts from the "
               "first only: the other 1 is not evaluated. An exploration "
               "algorithm that takes several starting points in one run "
               "(DLIB:GFS) takes them all."));
  const std::string direct =
      "(DIRECT evaluates the midpoint of the bounds first and then divides "
      "the whole region between them; NLopt never reads the point it is given)";
  const std::string restarted = warnings(solver(
      lines({"LIB    NLOPT", "ALGO   GN_DIRECT_L_RAND", "MAXEVAL 10",
             "RESTART", "    AFTER_STAGNATION 3", "    MAX 2",
             "ENDRESTART"})));
  CHECK(restarted.find("[stage 2] WARNING: the RESTART block on line 25: "
                       "the solver NLOPT:GN_DIRECT_L_RAND does not start at "
                       "the point it is given " + direct + " and, in one dimension, draws no random numbers (it draws them only to choose between equally long sides of a hyperrectangle), so every RESTART round") != std::string::npos);
  CHECK(warned(
      warnings(solver(lines({"LIB    NLOPT", "ALGO   LD_MMA", "MAXEVAL 1"}))),
      "the solver NLOPT:LD_MMA: MAXEVAL 1 takes no step: the algorithm "
      "evaluates the loss at a starting point (1 evaluation) and the "
      "gradient there (2 evaluations: central differences in 1 dimension, "
      "GRADIENT NUMERICAL) before it evaluates a point it steps to, which "
      "needs MAXEVAL 4 or more"));
  struct Case {
    std::string text;
    std::string refusal;
  };
  const std::vector<Case> cases{
      {solver(lines({"LIB    NLOPT", "ALGO   G_MLSL_LDS", "MAXEVAL 10",
                     "GRADIENT NUMERICAL", "INNER", "    LIB NLOPT",
                     "    ALGO LN_BOBYQA", "ENDINNER"})),
       "line 30 of t.train: the solver NLOPT:G_MLSL_LDS: GRADIENT never takes "
       "effect: NLOPT:G_MLSL_LDS takes no gradient: NLopt's MLSL and AUGLAG "
       "take a gradient only for their local search, and the INNER block's "
       "NLOPT:LN_BOBYQA takes none."},
      {solver(lines({"LIB    NLOPT", "ALGO   LN_BOBYQA", "MAXEVAL 10",
                     "STEP CGRID2B 0.1"})),
       "line 25 of t.train: STEP CGRID2B names a key that the stage does not "
       "fit: no FIT line names CGRID2B"},
      {solver(lines({"LIB    ASA", "ALGO   ASA", "MAXEVAL 10",
                     "PARAM Sequential_Parameters 3"})),
       "line 26 of t.train: the solver: ASA:ASA: PARAM Sequential_Parameters "
       "must be < the number of fitted values (1)"},
      {solver(lines({"LIB    NLOPT", "ALGO   LN_BOBYQA", "MAXEVAL 10"}),
              "        FIT  RCUT2B (1) 4.0 5.0\n"),
       "the starting point 1 of the solver, the value of the configuration "
       "(no INIT block sets the start): RCUT2B = 5.3 lies outside its bounds "
       "[4, 5]"},
      {solver(lines({"LIB    NLOPT", "ALGO   LN_BOBYQA", "MAXEVAL 10",
                     "STEP 0.6"})),
       "line 25 of t.train: the solver: NLOPT:LN_BOBYQA: STEP must be a "
       "fraction of the width between the bounds in (0, 0.5] (got 0.6); a "
       "STEP above 0.5 cannot meet the rule of NLOPT:LN_BOBYQA that each "
       "width is at least twice the step, and exceeds the 0.25 that NLopt "
       "takes by default"},
      {solver(lines({"LIB    NLOPT", "ALGO   GN_DIRECT", "MAXEVAL 10"}) +
              lhs3),
       "line 26 of t.train: the solver NLOPT:GN_DIRECT does not start at the "
       "point it is given " + direct}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    const std::string r = refusal("t.train", {"--dry-run"});
    CHECK(r.rfind(c.refusal, 0) == 0);
    CHECK(r.find("OPTIM") == std::string::npos);
    CHECK(r.find("GRAD_STRATEGY") == std::string::npos);
  }
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
}

/* Pins: the texts of the linear fit of stage 1 that a worker thread of the
 * pool of the solver of stage 2 makes name the algorithm of the SOLVER
 * block of stage 1 and RANK_TOL, as those of the thread of the run do. The
 * nested fit of unit 1 with stage 1 on TADAH:SVD_EVIDENCE, its RANK_TOL
 * fitted by stage 2 between 1e-8 and 0.9, and stage 2 on TADAH:ANNEAL_PT
 * with 2 replicas on WORKERS 2 and an explicit T_HOT and T_COLD (no
 * calibration of T_HOT, whose probes the thread of the run evaluates): the
 * thread of the run evaluates the starting point, RANK_TOL 1e-8, which
 * keeps every singular direction, and the workers the replicas, whose
 * RANK_TOL leaves some out. The journal's WARNING, said once per run, of
 * the first evaluation that leaves some out reads "eval <n>:
 * TADAH:SVD_EVIDENCE: <k> of 9 singular directions of the design matrix
 * are at or below the rank threshold (RANK_TOL <value> times the largest
 * singular value): ...", and no text names OALGO 3 or OALGO's rcond.
 * Before the fix: the terms reached the fits of the thread of the run
 * alone, and the WARNING read "eval 2: OALGO 3: 6 of 9 singular directions
 * of the design matrix are at or below the rank threshold (OALGO's rcond
 * 0.0395837 times the largest singular value): ...". */
TEST_CASE("tadah train: the stage 1 fits of the workers of a nested fit "
          "name the algorithm of the SOLVER block and RANK_TOL",
          "[train][fitmode][nfp][oalgo]") {
  Tutorial t;
  t.in("workers");
  write("ta.arch", kArch);
  write("nested.train",
        std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
            "    STRATEGY  NFP\n" + "    WORKERS   2\n" + "    DATA\n" +
            "        ID      train\n" +
            "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
            "    ENDDATA\n" + "    DATA\n" + "        ID      val\n" +
            "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
            "    ENDDATA\n" + "    STAGE1\n" + "        TRAINING  train\n" +
            "        SOLVER\n" + "            LIB       TADAH\n" +
            "            ALGO      SVD_EVIDENCE\n" +
            "            RANK_TOL  1e-8\n" + "        ENDSOLVER\n" +
            "    ENDSTAGE1\n" + "    STAGE2\n" + "        VALIDATION  val\n" +
            "        FIT  STAGE1.SOLVER.RANK_TOL (1) 1e-8 0.9\n" +
            "        OBJECTIVE\n" + "            PC_ERMSE  0 1\n" +
            "        ENDOBJECTIVE\n" + "        SOLVER\n" +
            "            LIB      TADAH\n" + "            ALGO     ANNEAL_PT\n" +
            "            SEED     7\n" + "            MAXEVAL  12\n" +
            "            PARAM    REPLICAS 2\n" +
            "            PARAM    T_HOT 1.0\n" +
            "            PARAM    T_COLD 0.01\n" + "        ENDSOLVER\n" +
            "    ENDSTAGE2\n" + "ENDFITMODE\n");
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train"});
  INFO(r.what + r.err);
  CHECK(r.status == 0);
  const std::string log = slurp("train.log");
  INFO(log);
  // The line of the WARNING: "eval <n>: TADAH:SVD_EVIDENCE: <k> of 9 ...".
  const std::size_t at = log.find(" of 9 singular directions of the design "
                                  "matrix are at or below the rank threshold");
  REQUIRE(at != std::string::npos);
  const std::size_t begin = log.rfind('\n', at) + 1;
  const std::string line = log.substr(begin, log.find('\n', at) - begin);
  INFO(line);
  CHECK(line.find("WARNING   eval ") != std::string::npos);
  CHECK(line.find(": TADAH:SVD_EVIDENCE: ") != std::string::npos);
  CHECK(line.find(" of 9 singular directions of the design matrix are at or "
                  "below the rank threshold (RANK_TOL ") != std::string::npos);
  CHECK(line.find(" times the largest singular value): the solve leaves them "
                  "out of the coefficients.") != std::string::npos);
  CHECK(log.find("OALGO 3:") == std::string::npos);
  CHECK(log.find("OALGO's rcond") == std::string::npos);
  CHECK(fs::exists("pot_nfp.tadah"));
}

/* Pins: a nested fit whose stage 1 holds every coefficient (FIX WEIGHTS),
 * without training data (TRAINING NONE) and with them, writes for MODEL
 * M_KRR Kern_Linear the tables of the same fit of MODEL M_BLR BF_Linear,
 * the same linear model, and its potential, with the line MODEL M_KRR
 * Kern_Linear.
 * Before the fix: each evaluation of M_KRR Kern_Linear stopped on "Index 2
 * out of range for key: MODEL" (M_KRR::get_param_file() read a third value
 * of the line), and the run ended with status 1 and no potential. */
TEST_CASE("tadah train: a nested fit that holds every coefficient of M_KRR "
          "Kern_Linear gives the losses and the potential of M_BLR BF_Linear",
          "[TadahCLI][fitmode][nfp]") {
  Tutorial t;
  const std::string fix =
      std::string("        FIX  WEIGHTS (1-9) ") + kHeld + "\n";
  const std::pair<std::string, std::string> cases[] = {
      {"none", held()},
      {"data", nested("", fix, "        FIT  RCUT2B (1) 4.0 6.5\n", "3")}};
  for (const auto &[name, config] : cases) {
    INFO(name << ":\n" << config);
    run_train(t, name + "_blr", config);
    t.in(name + "_krr");
    write("ta.arch",
          replaced(kArch, "M_BLR BF_Linear", "M_KRR Kern_Linear"));
    write("nested.train", config);
    run_ok({"tadah", "train", "-c", "nested.train", "-v", "0"});
    // Three grid points and the first evaluation, under one heading.
    CHECK(loss_rows(t, name + "_krr").size() == 5);
    std::vector<std::string> model;
    for (const std::string &l : key_lines("pot_nfp.tadah"))
      if (l.rfind("MODEL ", 0) == 0) {
        std::istringstream words(l);
        for (std::string w; words >> w;)
          model.push_back(w);
      }
    CHECK(model ==
          std::vector<std::string>{"MODEL", "M_KRR", "Kern_Linear"});
    // The same tables, and the same key lines but MODEL.
    same_runs(t, name + "_blr", name + "_krr", "", [](const fs::path &path) {
      std::vector<std::string> out;
      for (const std::string &l : key_lines(path))
        if (l.rfind("MODEL ", 0) != 0)
          out.push_back(l);
      return out;
    });
  }
}

#endif  // TADAH_ENABLE_SOLVERS
