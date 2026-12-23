// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train --dry-run: the checks of a run up to its fit, and no fit.
// - The plain fit of tutorial unit 1 written with a FITMODE block prints
//   its start report at VERBOSE 0, 1 and 2, then the two closing lines,
//   "tadah train --dry-run: config.train passed the checks before a run."
//   and "No stage was executed and no file was written."; the directory,
//   which holds the potential of an earlier fit at the -o name, is the same
//   after it, file for file and byte for byte, and an -o file that does not
//   exist is not made.
// - The configuration of unit 1 without a block is refused as a run refuses
//   it, with the configuration with the block on standard output.
// - The warnings and hints of the checks stand after the report, at every
//   VERBOSE, under "Warnings and hints", the closing line counts them, and
//   they are those that a run prints; a warning that a descriptor gives once
//   per process is among them at VERBOSE 0.
// - What a run refuses before its fit, a dry run refuses with the message
//   and the exit status of the run: an option beside a FITMODE block, a
//   dataset that does not exist, a configuration without datasets, a FAIL
//   finding under AUDIT error.
// - The settings that the solver of the fit refuses (OALGO, LAMBDA, the
//   implementation of M_KRR, the ridge of OALGO 3 with an intercept, what
//   M_KRR implementation 2 ignores) and a structure that a DIMER potential
//   does not describe, under M_BLR and under M_KRR implementation 2 or
//   FORM KERNEL, are refused by a dry run as by a run, in both forms: the
//   form without the block in the configuration with the block that tadah
//   train prints as it refuses it (each with the refusal of the plain fit of
//   that form, which a program runs). A plain fit that pins every weight
//   runs no solver and does not refuse its LAMBDA -2; the block refuses it.
// - The refusals of the output file and of the stage lines are those of a run
//   too: CONFIG pot_single.tadah with the default output, with a FITMODE
//   block and in the configuration that tadah train prints of a file without
//   one, an output that is a dataset of a DBFILE line, a
//   DATA block that no stage reads, a FIX line that stage 1 cannot hold, a
//   LAMBDA line beside FIT LAMBDA, and FORM KERNEL of a model other than
//   M_KRR; the file is left as it was. The warning of FIX lines that hold
//   every linear parameter stands under "Warnings and hints".
// - An output file that cannot be created -- of -o or of the line OUTFILE,
//   in a directory that does not exist, through a file, in a directory
//   that the run cannot write into, the working directory among them -- is
//   refused by a dry run as by a run, before any dataset is read ("Loading
//   structures" at VERBOSE 2), naming the file and its directory. Before
//   the change: the dry run passed its checks (status 0), and the run
//   fitted, then could not open the file.
// - No line of a file asks for a dry run: a DRY_RUN line is refused, at
//   the top level and inside FITMODE, where a key of another command is
//   refused naming that command too.
// Every run gives -o. Before the change: tadah train refuses --dry-run as an
// argument it does not expect, and a DRY_RUN line as an invalid key.
#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "catch2/catch.hpp"
#include "fit_without_block.h"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/key_notice.h>

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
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

namespace {

namespace fs = std::filesystem;

/* A scratch directory: work/ holds the layout of the tutorial, data/ with
 * the datasets of unit 1 and tutorial/unit1/, the working directory of a
 * case, where the configurations name the data as ../../data/; the
 * standard output and error of a run go to files beside work/, so that
 * work/ holds only what a run reads and writes. Restored and removed on
 * exit. */
struct Unit1 {
  fs::path root, work, old;
  Unit1()
      : root(fs::temp_directory_path() /
             ("tadah_train_dry_run_" + std::to_string(::getpid()))),
        work(root / "work"), old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(work / "data");
    fs::create_directories(work / "tutorial" / "unit1");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, work / "data" / f);
    fs::current_path(work / "tutorial" / "unit1");
  }
  ~Unit1() {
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

void write(const std::string &name, const std::string &text) {
  std::ofstream(name) << text;
}

/* Every directory and file under @p dir, by its path relative to it: a
 * directory as "", a file with its bytes. */
std::map<std::string, std::string> snapshot(const fs::path &dir) {
  std::map<std::string, std::string> out;
  for (const auto &e : fs::recursive_directory_iterator(dir)) {
    const std::string name = fs::relative(e.path(), dir).string();
    out[name] = e.is_directory() ? std::string() : "file:" + slurp(e.path());
  }
  return out;
}

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
};

/* Runs `tadah <args...>` in process, in the working directory, with its
 * standard output and error in files of @p dir.root. main() maps an
 * escaping exception to status 1, and so does this. */
CliRun run_tadah(const Unit1 &dir, std::vector<std::string> args) {
  std::vector<char *> argv;
  for (auto &a : args)
    argv.push_back(&a[0]);
  argv.push_back(nullptr);
  const std::string out_file = (dir.root / "run.stdout").string();
  const std::string err_file = (dir.root / "run.stderr").string();
  CliRun r;
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const int saved_out = ::dup(STDOUT_FILENO), saved_err = ::dup(STDERR_FILENO);
  const int fo = ::open(out_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int fe = ::open(err_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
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
  r.out = slurp(out_file);
  r.err = slurp(err_file);
  return r;
}

/* tadah train -c @p config -o @p outfile with @p options. */
CliRun train(const Unit1 &dir, const std::string &config,
             const std::string &outfile,
             const std::vector<std::string> &options) {
  std::vector<std::string> args{"tadah", "train", "-c", config, "-o",
                                outfile};
  args.insert(args.end(), options.begin(), options.end());
  return run_tadah(dir, args);
}

std::vector<std::string> lines_of(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);)
    out.push_back(line);
  return out;
}

std::string lines_text(const std::vector<std::string> &lines) {
  std::string out;
  for (const std::string &l : lines)
    out += l + "\n";
  return out;
}

/* The lines of @p out but those of the log of VERBOSE 2 (INFO lines, and
 * the lines of a grid that one of them prints, which begin with blanks
 * after an INFO line), which start with '['. */
std::vector<std::string> without_log(const std::string &out) {
  std::vector<std::string> kept;
  bool in_log = false;
  for (const std::string &l : lines_of(out)) {
    if (l.rfind("[", 0) == 0) {
      in_log = l.find("] INFO: ") != std::string::npos;
      continue;
    }
    if (in_log && l.rfind("  ", 0) == 0 && l.find('[') == std::string::npos)
      continue;
    in_log = false;
    kept.push_back(l);
  }
  return kept;
}

/* @p text without the time at the start of each line of the log
 * ("[Fri Nov 27 04:27:22 2026] "). */
std::string without_times(const std::string &text) {
  static const std::regex time("^\\[[^\\]]*\\] ",
                               std::regex::multiline);
  return std::regex_replace(text, time, "");
}

/* The seven architecture lines of unit1/config.train. */
const char *const kArch = "INIT2B     true\n"
                          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                          "RCTYPE2B   Cut_PT\n"
                          "RCUT2B     5.3\n"
                          "CGRID2B    LIN 9 2.0 4.0\n"
                          "SGRID2B    LIN 9 2.25 2.25\n"
                          "MODEL      M_BLR BF_Linear\n";

/* The FITMODE block of the plain fit of unit 1: one DATA block of its
 * training dataset. */
const char *const kPlainFit = "FITMODE\n"
                              "    DATA\n"
                              "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                              "    ENDDATA\n"
                              "ENDFITMODE\n";

/* A row of the section Run of a start report: @p setting, then its
 * source in the column of the report. */
std::string run_row(const std::string &setting, const std::string &source) {
  return setting + std::string(49 - setting.size(), ' ') + source;
}

/* The start report of the plain fit of unit 1 written with a block, run
 * with -o @p outfile and -v @p verbose. */
std::vector<std::string> plain_fit_report(const std::string &outfile,
                                          const std::string &verbose) {
  return lines_of(
      "tadah train: config.train\n"
      "Strategy  SINGLE [default]: stage 1\n"
      "Data\n"
      "  DATA of line 9: 1 file, 40 structures; training data of stage 1\n"
      "    DBFILE ../../data/ta_eos_train.tadahdb       [line 10]\n"
      "    WDBFILE 1  ZERO_COM_FORCE false              [default]\n"
      "Transforms\n"
      "  LSCALE 1 [default]; ESHIFT none\n"
      "Parameters\n"
      "  key      number  class      stage 1\n"
      "  WEIGHTS       9  linear     fitted\n"
      "  RCUT2B        1  nonlinear  fixed at 5.3 [line 4]\n"
      "  CGRID2B       9  nonlinear  fixed [line 5]\n"
      "  SGRID2B       9  nonlinear  fixed [line 6]\n"
      "  WATOM         1  nonlinear  fixed at 73 [default: the atomic number]\n"
      "Stage 1\n"
      "  FIT        LINEAR                              [default]\n"
      "  TRAINING   the DATA block of line 9            [default: the one "
      "block]\n"
      "  OBJECTIVE  FORM SUM  ENERGY true  FORCE false  STRESS false  "
      "[default]\n"
      "             ESIGMA 1  ENORM ATOM  LAMBDA 0                    "
      "[default]\n"
      "  SOLVER     LIB TADAH  ALGO SVD  RANK_TOL 1e-8  [default]\n"
      "Design matrix\n"
      "  49 rows x 9 columns, 7.06 kB: the matrix and its copy, 3.53 kB "
      "each\n"
      "  rows: 40 energies, 9 for LAMBDA\n"
      "Run\n" +
      run_row("  VERBOSE " + verbose, "[option -v]") + "\n" +
      run_row("  NUMERIC 18", "[default]") + "\n" +
      run_row("  OUTFILE " + outfile, "[option -o]") + "\n" +
      run_row("  AUDIT off", "[default]") + "\n");
}

/* The two lines that end a dry run of @p config whose checks passed, the
 * first with the count @p counted (", with 1 warning", or empty). */
std::vector<std::string> closing(const std::string &config,
                                 const std::string &counted = "") {
  return {"tadah train --dry-run: " + config +
              " passed the checks before a run" + counted + ".",
          "No stage was executed and no file was written."};
}

std::vector<std::string> joined(std::vector<std::string> a,
                                const std::vector<std::string> &b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

/* The warning of the cubic blips of D2_Blip below C^3, which the first
 * model built in the process from the lines of a potential gives. */
const std::string kBlipC2 =
    "D2_Blip (TYPE2B): C^2 at its knots; D2_Blip5 with SGRID2B x1.5 is C^4";

}  // namespace

TEST_CASE("tadah train --dry-run: the plain fit of unit 1 written with a "
          "FITMODE block prints its start report and the two closing lines "
          "at VERBOSE 0, 1 and 2, fits nothing and leaves the directory as "
          "it was",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  write("config.train", std::string(kArch) + kPlainFit);
  // The potential of a fit at the -o name, which a dry run leaves as it is.
  const CliRun fit = train(dir, "config.train", "fit.tadah", {"-v", "0"});
  INFO(fit.what + fit.err + fit.out);
  REQUIRE(fit.status == 0);
  REQUIRE(fs::exists("fit.tadah"));
  const std::map<std::string, std::string> before = snapshot(dir.work);

  for (const std::string verbose : {"0", "1", "2"}) {
    INFO("-v " + verbose);
    const CliRun r =
        train(dir, "config.train", "fit.tadah", {"-v", verbose, "--dry-run"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    CHECK(r.what.empty());
    CHECK(r.err.empty());
    // A model of C^3 forms: no warning.
    const std::vector<std::string> expected =
        joined(plain_fit_report("fit.tadah", verbose), closing("config.train"));
    if (verbose == "2") {
      // The log of VERBOSE 2 as a run prints it, up to the fit, which a
      // dry run does not start.
      CHECK(r.out.find("] INFO: Loading structures...\n") !=
            std::string::npos);
      CHECK(r.out.find("] INFO: Training start...") == std::string::npos);
      CHECK(lines_text(without_log(r.out)) == lines_text(expected));
    } else {
      CHECK(r.out == lines_text(expected));
    }
    CHECK(snapshot(dir.work) == before);
  }

  // An output file that does not exist is not made; the report names it.
  const CliRun r = train(dir, "config.train", "other.tadah", {"--dry-run"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  std::vector<std::string> expected =
      joined(plain_fit_report("other.tadah", "1"), closing("config.train"));
  // Without -v the VERBOSE row is the default's, and shares its source with
  // NUMERIC.
  const auto row = std::find(expected.begin(), expected.end(),
                             run_row("  VERBOSE 1", "[option -v]"));
  REQUIRE(row != expected.end());
  *row = run_row("  VERBOSE 1  NUMERIC 18", "[default]");
  expected.erase(row + 1);
  CHECK(r.out == lines_text(expected));
  CHECK_FALSE(fs::exists("other.tadah"));
  CHECK(snapshot(dir.work) == before);
}

/* Pins: the start report of a dry run gives the design matrix that the fit
 * would build, after the stages: with FORCE and STRESS true, 7 rows for
 * each structure (its energy and its 6 stress components), 3 for each atom
 * and 1 for each column, the 9 linear parameters of unit 1; the memory of
 * the matrix and of its copy, 8 bytes for each number. A kernel of M_KRR
 * has SBASIS columns, BF_Polynomial2 the 45 products of the 9 descriptor
 * components; FORM KERNEL builds none. A run of each allocates the rows
 * and columns that its dry run gives, as its fit logs them at VERBOSE 2.
 * Before the change: the report gives neither, and a run gives the rows
 * and columns only in INFO lines of VERBOSE 2, as its fit allocates them. */
TEST_CASE("tadah train --dry-run: the start report gives the rows, the "
          "columns and the memory of the design matrix of the fit",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  // The training dataset of unit 1: 40 structures of 54 atoms.
  std::size_t structures = 0, atoms = 0;
  {
    std::istringstream in(slurp("../../data/ta_eos_train.tadahdb"));
    for (std::string line; std::getline(in, line);) {
      structures += line.empty() ? 1 : 0;
      atoms += line.rfind("Ta ", 0) == 0 ? 1 : 0;
    }
  }
  REQUIRE(structures == 40);
  REQUIRE(atoms == 2160);
  const std::string forces_and_stresses = "    STAGE1\n"
                                          "        OBJECTIVE\n"
                                          "            FORCE   true\n"
                                          "            STRESS  true\n"
                                          "        ENDOBJECTIVE\n"
                                          "    ENDSTAGE1\n";
  const std::string block = std::string(kPlainFit).substr(
      0, std::string(kPlainFit).find("ENDFITMODE"));
  // The part of the report of @p config, from its heading to "Run".
  const auto part = [&dir](const std::string &config) {
    const CliRun r = train(dir, config, "fit.tadah", {"--dry-run"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    const std::size_t from = r.out.find("\nDesign matrix");
    const std::size_t to = r.out.find("\nRun\n");
    REQUIRE(from != std::string::npos);
    REQUIRE(to != std::string::npos);
    REQUIRE(from < to);
    // The stages come before it.
    CHECK(r.out.rfind("\nStage 1\n", from) != std::string::npos);
    return r.out.substr(from + 1, to - from);
  };
  // The rows and the columns that a run of @p config allocates, as its fit
  // logs them at VERBOSE 2, "6769 rows x 9 columns"; empty for none.
  const auto allocated = [&dir](const std::string &config) {
    const CliRun r = train(dir, config, "fit.tadah", {"-v", "2"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    static const std::regex logged(
        "Design matrix with the rows for LAMBDA: ([0-9]+) rows x ([0-9]+) "
        "columns");
    std::smatch m;
    if (!std::regex_search(r.out, m, logged))
      return std::string();
    return m[1].str() + " rows x " + m[2].str() + " columns, ";
  };

  write("config.train", std::string(kArch) + block + forces_and_stresses +
                            "ENDFITMODE\n");
  const std::size_t rows = 7 * structures + 3 * atoms + 9;
  REQUIRE(rows == 6769);
  // 974736 bytes, 487368 for each.
  REQUIRE(2 * rows * 9 * 8 == 974736);
  CHECK(part("config.train") ==
        "Design matrix\n"
        "  6769 rows x 9 columns, 975 kB: the matrix and its copy, 487 kB "
        "each\n"
        "  rows: 40 energies, 6480 force components, 240 stress components, "
        "9 for LAMBDA\n");
  CHECK(allocated("config.train") == "6769 rows x 9 columns, ");

  // Energies alone: 40 + 9 rows, 3528 bytes for each matrix.
  write("energies.train", std::string(kArch) + kPlainFit);
  CHECK(part("energies.train") ==
        "Design matrix\n"
        "  49 rows x 9 columns, 7.06 kB: the matrix and its copy, 3.53 kB "
        "each\n"
        "  rows: 40 energies, 9 for LAMBDA\n");
  CHECK(allocated("energies.train") == "49 rows x 9 columns, ");

  // A kernel: SBASIS columns; forces alone.
  std::string kernel = kArch;
  kernel.replace(kernel.find("M_BLR BF_Linear\n"), 16,
                 "M_KRR Kern_RBF\n"
                 "MPARAMS    1.0\n"
                 "SBASIS     10\n");
  write("kernel.train", kernel + block +
                            "    STAGE1\n"
                            "        OBJECTIVE\n"
                            "            FORCE   true\n"
                            "        ENDOBJECTIVE\n"
                            "    ENDSTAGE1\n"
                            "ENDFITMODE\n");
  // 40 + 6480 + 10 rows: 522400 bytes for each matrix.
  CHECK(part("kernel.train") ==
        "Design matrix\n"
        "  6530 rows x 10 columns, 1.04 MB: the matrix and its copy, 522 kB "
        "each\n"
        "  rows: 40 energies, 6480 force components, 10 for LAMBDA\n");
  CHECK(allocated("kernel.train") == "6530 rows x 10 columns, ");

  // BF_Polynomial2: 45 columns.
  std::string polynomial = kArch;
  polynomial.replace(polynomial.find("BF_Linear"), 9, "BF_Polynomial2");
  write("polynomial.train", polynomial + kPlainFit);
  // 40 + 45 rows: 30600 bytes for each matrix.
  CHECK(part("polynomial.train") ==
        "Design matrix\n"
        "  85 rows x 45 columns, 61.2 kB: the matrix and its copy, 30.6 kB "
        "each\n"
        "  rows: 40 energies, 45 for LAMBDA\n");
  CHECK(allocated("polynomial.train") == "85 rows x 45 columns, ");

  // FORM KERNEL fits the kernel matrix of its basis vectors: no design
  // matrix.
  write("form_kernel.train", kernel + block +
                                 "    STAGE1\n"
                                 "        OBJECTIVE\n"
                                 "            FORM  KERNEL\n"
                                 "        ENDOBJECTIVE\n"
                                 "    ENDSTAGE1\n"
                                 "ENDFITMODE\n");
  CHECK(part("form_kernel.train") ==
        "Design matrix\n"
        "  none: the fit of stage 1 builds none\n");
  CHECK(allocated("form_kernel.train").empty());
}

TEST_CASE("tadah train --dry-run: the warnings and hints of the checks stand "
          "after the start report at every VERBOSE, the closing line counts "
          "them, and they are those that a run prints",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  // RCUT2B 2.3 holds no (Ta, Ta) pair of the data: a FAIL finding of the
  // audit, a warning under AUDIT warn. The density component of REFERENCE
  // ZERO, without BIAS or ESHIFT, gives a hint.
  write("notes.train",
        "INIT2B     true\n"
        "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
        "RCTYPE2B   Cut_PT\n"
        "RCUT2B     2.3\n"
        "CGRID2B    LIN 9 0.5 1.5\n"
        "SGRID2B    LIN 9 2.25 2.25\n"
        "MODEL      M_BLR BF_Linear\n"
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
        "ENDDESCRIPTOR\n"
        "FITMODE\n"
        "    AUDIT  warn\n"
        "    DATA\n"
        "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
        "    ENDDATA\n"
        "ENDFITMODE\n");
  const std::string finding =
      "AUDIT finding FAIL D2_Blip5.RCUT2B: RCUT2B = 2.3 is below the smallest "
      "(Ta, Ta) neighbour distance of the dataset (2.32964 Å): the "
      "descriptor sums over no neighbour and is 0 for every atom.";
  const std::string hint = "HINT: REFERENCE ZERO fixes the DM_Embed "
                           "isolated-atom energy at 0";
  // What a run prints of them, in its order, without the time.
  const CliRun fit = train(dir, "notes.train", "fit.tadah", {"-v", "1"});
  INFO(fit.what + fit.err + fit.out);
  REQUIRE(fit.status == 0);
  std::vector<std::string> warnings;
  for (const std::string &l : lines_of(without_times(fit.out)))
    if (l.rfind("WARNING: ", 0) == 0)
      warnings.push_back(l.substr(9));
  REQUIRE(warnings.size() == 2);
  REQUIRE(warnings[0].rfind(hint, 0) == 0);
  REQUIRE(warnings[1] == finding);
  const std::vector<std::string> notes{
      "Warnings and hints", "  HINT     " + warnings[0].substr(6),
      "  WARNING  " + finding};
  const std::map<std::string, std::string> before = snapshot(dir.work);

  for (const std::string verbose : {"0", "1", "2"}) {
    INFO("-v " + verbose);
    const CliRun r =
        train(dir, "notes.train", "fit.tadah", {"-v", verbose, "--dry-run"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    // The log prints none of them: they are held for the end.
    CHECK(r.out.find("WARNING: ") == std::string::npos);
    const std::vector<std::string> out =
        verbose == "2" ? without_log(r.out) : lines_of(r.out);
    REQUIRE(out.size() > 5);
    CHECK(out.front() == "tadah train: notes.train");
    // The last rows of the report, the notes, the closing lines.
    CHECK(lines_text(std::vector<std::string>(out.end() - 7, out.end())) ==
          lines_text(joined(
              joined({run_row("  AUDIT warn", "[line 29]"),
                      run_row("  AUDIT_SAMPLE 256", "[default]")},
                     notes),
              closing("notes.train", ", with 1 warning and 1 hint"))));
    CHECK(snapshot(dir.work) == before);
  }
}

TEST_CASE("tadah train --dry-run at VERBOSE 0 lists the warning that a "
          "descriptor gives once per process",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  // Under Cut_Dummy the support of the last blip of D2_Blip, 4 + 2/1.5,
  // reaches past RCUT2B 5.0: the first descriptor built in the process
  // warns of it. The forms below C^3 come from the lines of a potential,
  // which train with their warnings.
  write("blip.tadah", "POTENTIAL_FORMAT 1\n"
                      "INIT2B     true\n"
                      "TYPE2B     D2_Blip 9 9 Ta Ta\n"
                      "RCTYPE2B   Cut_Dummy\n"
                      "RCUT2B     5.0\n"
                      "CGRID2B    LIN 9 2.0 4.0\n"
                      "SGRID2B    LIN 9 1.5 1.5\n"
                      "MODEL      M_BLR BF_Linear\n"
                      "WEIGHTS    0.1 0.1 0.1 0.1 0.1 0.1 0.1 0.1 0.1\n");
  write("config.train", std::string("CONFIG     blip.tadah\n") + kPlainFit);
  const CliRun r =
      train(dir, "config.train", "fit.tadah", {"-v", "0", "--dry-run"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::vector<std::string> out = lines_of(r.out);
  REQUIRE(out.size() > 5);
  CHECK(lines_text(std::vector<std::string>(out.end() - 6, out.end())) ==
        lines_text(joined(
            {"Warnings and hints",
             "  WARNING  D2_Blip: bump 9 of CGRID2B (centre 4.000000, eta "
             "1.500000) has support reaching 5.333333, past RCUT2B = "
             "5.000000 — the overhang is hard-truncated at the cutoff (for "
             "an existing fitted pot the truncation is part of the model; "
             "predictions are unchanged). New fits/edits enforce centre + "
             "2.000000/eta <= RCUT2B.",
             "  WARNING  " + kBlipC2,
             "  WARNING  RCTYPE2B Cut_Dummy: discontinuous at RCUT2B, which 2 "
             "pair basis functions reach past; functions that end inside "
             "RCUT2B, or the cutoff Cut_Poly7 or Cut_PT, give C^3"},
            closing("config.train", ", with 3 warnings"))));
  CHECK_FALSE(fs::exists("fit.tadah"));
}

TEST_CASE("tadah train --dry-run lists the warning of FIX lines that hold "
          "every linear parameter under \"Warnings and hints\", as a run "
          "prints it",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  // The potential that FIX LINEAR holds the weights of.
  write("unit1.train", std::string(kArch) + kPlainFit);
  const CliRun first = train(dir, "unit1.train", "unit1.tadah", {"-v", "0"});
  INFO(first.what + first.err + first.out);
  REQUIRE(first.status == 0);
  const auto block = [](const std::string &head, const std::string &stage) {
    return head + "FITMODE\n"
                  "    DATA\n"
                  "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                  "    ENDDATA\n"
                  "    STAGE1\n" +
           stage + "    ENDSTAGE1\nENDFITMODE\n";
  };
  struct Case {
    const char *name;
    std::string text;
    std::string part;  // a short part of the warning, with its lines
  };
  const std::vector<Case> cases{
      {"FIX LINEAR of an included potential",
       block("CONFIG  unit1.tadah\n", "        FIX  LINEAR\n"),
       "FIX LINEAR on line 7 of fix.train holds every linear parameter"},
      {"two FIX WEIGHTS lines of every linear parameter",
       block(kArch, "        FIX  WEIGHTS (1-5) 0.1 0.2 0.3 0.4 0.5\n"
                    "        FIX  WEIGHTS (6-9) 0.6 0.7 0.8 0.9\n"),
       "FIX WEIGHTS (1-5) on line 13 of fix.train and FIX WEIGHTS (6-9) on "
       "line 14 of fix.train hold every linear parameter"}};
  for (const Case &c : cases) {
    DYNAMIC_SECTION(c.name) {
      write("fix.train", c.text);
      // What a run prints of it, in its order, without the time.
      const CliRun fit = train(dir, "fix.train", "fix.tadah", {"-v", "1"});
      INFO(fit.what + fit.err + fit.out);
      REQUIRE(fit.status == 0);
      std::vector<std::string> warnings;
      for (const std::string &l : lines_of(without_times(fit.out)))
        if (l.rfind("WARNING: ", 0) == 0)
          warnings.push_back(l.substr(9));
      REQUIRE(warnings.size() == 1);
      CHECK(warnings[0].find(c.part) != std::string::npos);
      fs::remove("fix.tadah");
      const std::map<std::string, std::string> before = snapshot(dir.work);

      for (const std::string verbose : {"0", "1", "2"}) {
        INFO("-v " + verbose);
        const CliRun r =
            train(dir, "fix.train", "fix.tadah", {"-v", verbose, "--dry-run"});
        INFO(r.what + r.err + r.out);
        REQUIRE(r.status == 0);
        // The log prints none of them: they are held for the end.
        CHECK(r.out.find("WARNING: ") == std::string::npos);
        const std::vector<std::string> out =
            verbose == "2" ? without_log(r.out) : lines_of(r.out);
        REQUIRE(out.size() > 4);
        CHECK(lines_text(std::vector<std::string>(out.end() - 4, out.end())) ==
              lines_text(joined({"Warnings and hints",
                                 "  WARNING  " + warnings[0]},
                                closing("fix.train", ", with 1 warning"))));
        CHECK(snapshot(dir.work) == before);
      }
    }
  }
}

namespace {

/* Requires that a run and a dry run of `tadah train @p args` are refused
 * alike, the dry run without its closing lines, and that neither writes a
 * file (the directory is the same, file for file and byte for byte);
 * returns the refusal of the dry run. The notices given once per process
 * (core::report_notice_once: a key without effect, a part below C^3) are
 * collected for each run by a capture of its own, which receives each
 * once, and are compared too. */
CliRun refused_alike_args(const Unit1 &dir, std::vector<std::string> args) {
  const std::map<std::string, std::string> before = snapshot(dir.work);
  args.insert(args.begin(), {"tadah", "train"});
  CliRun run, dry;
  std::vector<std::string> run_notices, dry_notices;
  {
    tadah::core::IgnoredKeyNoticeCapture cap;
    run = run_tadah(dir, args);
    run_notices = cap.notices();
  }
  args.push_back("--dry-run");
  {
    tadah::core::IgnoredKeyNoticeCapture cap;
    dry = run_tadah(dir, args);
    dry_notices = cap.notices();
  }
  INFO(run.what + run.err + run.out);
  INFO(dry.what + dry.err + dry.out);
  CHECK(dry_notices == run_notices);
  CHECK(run.status == 1);
  CHECK(dry.status == run.status);
  CHECK(dry.what == run.what);
  CHECK(dry.err == run.err);
  CHECK(without_times(dry.out) == without_times(run.out));
  CHECK(dry.out.find("tadah train --dry-run") == std::string::npos);
  CHECK(snapshot(dir.work) == before);
  return dry;
}

/* Requires that a run and a dry run of @p config with -o fit.tadah and
 * @p options are refused alike, and that neither writes a file; returns the
 * refusal of the dry run. */
CliRun refused_alike(const Unit1 &dir, const std::string &config,
                     const std::vector<std::string> &options) {
  std::vector<std::string> args{"-c", config, "-o", "fit.tadah"};
  args.insert(args.end(), options.begin(), options.end());
  return refused_alike_args(dir, args);
}

/* What a refused run says: the exception that escaped, else its standard
 * error, without "ERROR: " and the line end. */
std::string message(const CliRun &r) {
  std::string text = r.what.empty() ? r.err : r.what;
  if (text.rfind("ERROR: ", 0) == 0)
    text = text.substr(7);
  while (!text.empty() && text.back() == '\n')
    text.pop_back();
  return text;
}

/* Requires that a run and a dry run of @p config, a configuration without
 * a FITMODE block, with -o fit.tadah, are refused alike, with the
 * configuration with the block on standard output, which is saved as
 * printed.train; returns the refusal of a run and a dry run of
 * printed.train, which must be refused alike. */
std::string printed_refusal(const Unit1 &dir, const std::string &config) {
  const CliRun dry = refused_alike(dir, config, {});
  CHECK(message(dry).rfind("tadah train: " + config +
                               " has no FITMODE block, and ",
                           0) == 0);
  REQUIRE(dry.out.find("\nFITMODE\n") != std::string::npos);
  write("printed.train", dry.out);
  return refused_alike(dir, "printed.train", {}).what;
}

}  // namespace

/* Pins: the configuration of tutorial unit 1 without a FITMODE block is
 * refused by a dry run as by a run, at VERBOSE 0, 1 and 2: the same
 * message, and on standard output the same configuration with the block,
 * and nothing else (no closing line); no file is written.
 * Before tadah train refused such a configuration: the dry run printed the
 * two closing lines alone and exited 0. */
TEST_CASE("tadah train --dry-run: the configuration of unit 1 without a "
          "FITMODE block is refused as a run refuses it, at VERBOSE 0, 1 and "
          "2, with the configuration with the block on standard output, and "
          "leaves the directory as it was",
          "[TadahCLI][dry_run]") {
  Unit1 dir;
  fs::copy_file(fs::path(TADAH_THREE_FILES_DIR) / "tutorial" / "unit1" /
                    "config.train",
                "config.train");
  for (const std::string verbose : {"0", "1", "2"}) {
    INFO("-v " + verbose);
    const CliRun dry = refused_alike(dir, "config.train", {"-v", verbose});
    CHECK(message(dry).rfind("tadah train: config.train has no FITMODE "
                             "block, and 1 of its lines is a key of that "
                             "block (DBFILE on line 2). ",
                             0) == 0);
    CHECK(dry.out.find("\nFITMODE\n") != std::string::npos);
    CHECK(dry.out.find("    VERBOSE " + verbose + "\n") != std::string::npos);
    CHECK(dry.out.find("        DBFILE") != std::string::npos);
    CHECK(dry.out.find("No stage was executed") == std::string::npos);
    // The configuration alone, no line of the log.
    CHECK(dry.out.find("INFO:") == std::string::npos);
    CHECK_FALSE(fs::exists("fit.tadah"));
  }
}

TEST_CASE("tadah train --dry-run refuses what a run refuses before its fit, "
          "with the message and the exit status of the run, and writes no "
          "file",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  write("config.train", std::string(kArch) + kPlainFit);
  const auto refused_alike = [&dir](const std::string &config,
                                    const std::vector<std::string> &options) {
    return ::refused_alike(dir, config, options);
  };

  SECTION("an option that sets a key, beside a FITMODE block") {
    CHECK(refused_alike("config.train", {"-F"}).what ==
          "--force (-F) of tadah train is retired: the file alone states "
          "the fit. Replaced by: the lines STAGE1, "
          "OBJECTIVE, FORCE true, ENDOBJECTIVE, ENDSTAGE1 inside FITMODE, "
          "which opens on line 8 of config.train");
  }
  SECTION("a DATA block whose dataset does not exist") {
    std::string text = std::string(kArch) + kPlainFit;
    text.replace(text.find("ta_eos_train"), 12, "ta_missing");
    write("missing.train", text);
    CHECK(refused_alike("missing.train", {}).what ==
          "DBFILE does not exist: ../../data/ta_missing.tadahdb");
  }
  SECTION("a configuration without a FITMODE block and without datasets") {
    write("nodb.train", kArch);
    const CliRun dry = refused_alike("nodb.train", {});
    CHECK(dry.what == "tadah train: nodb.train has no FITMODE block: it "
                      "describes a potential and no fit. A fit names its "
                      "data: the lines FITMODE, DATA, DBFILE with the "
                      "datasets, ENDDATA, ENDFITMODE");
    CHECK(dry.out.empty());
  }
  SECTION("a FAIL finding of the audit under AUDIT error, at VERBOSE 1") {
    std::string text = std::string(kArch) + kPlainFit;
    text.replace(text.find("RCUT2B     5.3"), 14, "RCUT2B     2.3");
    text.replace(text.find("LIN 9 2.0 4.0"), 13, "LIN 9 0.5 1.5");
    text.replace(text.find("FITMODE\n"), 8, "FITMODE\n    AUDIT  error\n");
    write("audit.train", text);
    const CliRun dry = refused_alike("audit.train", {"-v", "1"});
    CHECK(dry.what.empty());
    // The start report, the finding and the refusal, as a run prints them.
    const std::vector<std::string> out = lines_of(without_times(dry.out));
    REQUIRE(out.size() > 4);
    CHECK(out.front() == "tadah train: audit.train");
    const std::string finding =
        "D2_Blip5.RCUT2B: RCUT2B = 2.3: no (Ta, Ta) pair of atoms of the "
        "dataset lies within it, so the descriptor sums over no neighbour "
        "and is 0 for every atom.";
    CHECK(lines_text(std::vector<std::string>(out.end() - 4, out.end())) ==
          run_row("  AUDIT_SAMPLE 256", "[default]") + "\n" +
          "WARNING: AUDIT finding FAIL " + finding + "\n" +
          "ERROR: AUDIT error: 1 FAIL finding(s) stop the run:\n" +
          "  - " + finding + "\n");
  }
}

namespace {

/* A dataset entry of @p atoms N atoms in a 40 A cubic cell: N2 molecules
 * (bond 1.1014 A, along z) @p sep A apart along x; an odd number ends with
 * a single atom. Zero forces and stress. */
std::string n2_entry(const std::string &label, int atoms, double sep,
                     double energy) {
  std::ostringstream s;
  s << label << "\n1 1 1\n" << energy
    << "\n40 0 0\n0 40 0\n0 0 40\n0 0 0\n0 0 0\n0 0 0\n";
  for (int a = 0; a < atoms; ++a)
    s << "N " << 10.0 + sep * (a / 2) << " 10 "
      << (a % 2 ? 10.5507 : 9.4493) << " 0 0 0\n";
  return s.str() + "\n";
}

}  // namespace

TEST_CASE("tadah train --dry-run refuses the settings that the solver of the "
          "fit refuses and a structure that a DIMER potential does not "
          "describe, with the message and the exit status of a run",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  // The configuration of unit 1 without a FITMODE block, and its lines.
  const std::string plain =
      std::string(kArch) + "DBFILE     ../../data/ta_eos_train.tadahdb\n";
  // refusal: that of the plain fit of the configuration, which a program
  // runs; block: that of the configuration with the block that tadah train
  // prints as it refuses the configuration, saved as printed.train; none:
  // tadah train refuses the configuration itself with refusal (the writer
  // of the configuration with the block refuses it as today).
  struct Case {
    const char *name, *lines, *refusal, *block;
  };
  const std::vector<Case> cases = {
      {"an OALGO that names no solve", "OALGO 7\n",
       "OALGO 7: OALGO is 1 (DGELSD), 2 (DGELS, QR), 3 (the SVD solve) or 4 "
       "(normal equations, Cholesky).",
       "Key OALGO on line 16 of printed.train is not accepted here: OALGO is "
       "retired. Replaced by: the lines LIB and ALGO of TADAH:SVD, TADAH:QR, "
       "TADAH:SVD_EVIDENCE or TADAH:CHOLESKY in the SOLVER block of STAGE1"},
      {"a rank threshold of OALGO 2", "OALGO 2 0.5\n",
       "OALGO 2 0.5: OALGO 2 (DGELS, QR) takes one value: it keeps every "
       "direction and has no rank threshold, the second value of OALGO 1 and "
       "3.",
       "Key RANK_TOL on line 18 of printed.train is not accepted here: "
       "TADAH:QR takes no RANK_TOL; the line is left out"},
      {"a rank threshold of OALGO 3 of 1 or more", "OALGO 3 1.5\n",
       "OALGO 3 1.5: the rank threshold M of OALGO 3, its second value, is a "
       "number 0 < M < 1 (a singular value at most M times the largest is "
       "left out of the coefficients) or 0 or below (only a singular value "
       "of 0 is left out); an M of 1 or more leaves out every singular "
       "direction, every coefficient 0.",
       "Invalid value for key RANK_TOL on line 18 of printed.train: '1.5'; "
       "RANK_TOL takes a number below 1"},
      {"a negative LAMBDA other than -1", "LAMBDA -2\n",
       "LAMBDA -2: only LAMBDA -1 requests the evidence approximation, which "
       "OALGO 3 runs; another negative value requests nothing. LAMBDA 0 fits "
       "without a penalty, and a positive LAMBDA is the ridge penalty.",
       "Invalid value for key LAMBDA on line 16 of printed.train: '-2'; "
       "LAMBDA takes a number of 0 or more"},
      {"a second value of LAMBDA", "LAMBDA 0 1e-8\n",
       "LAMBDA 0 1e-8: LAMBDA takes one value, the ridge penalty (0 for none, "
       "-1 for the evidence approximation of OALGO 3); a second value is not "
       "read. The rank threshold of OALGO 1 and 3 is OALGO's second value "
       "(OALGO 1 1e-8, OALGO 3 1e-8).",
       "Key LAMBDA on line 16 of printed.train is not accepted here: LAMBDA "
       "takes one value, and the line gives 2"},
      {"LAMBDA -1 under OALGO 2", "LAMBDA -1\nOALGO 2\n",
       "LAMBDA -1 requests the evidence approximation, which only OALGO 3 "
       "(the SVD solve) runs; the configuration has OALGO 2 (LAMBDA >= 0 "
       "fits with any OALGO).",
       "Key LAMBDA on line 16 of printed.train is not accepted here: LAMBDA "
       "-1 is retired: the line FIT LAMBDA asks for the evidence "
       "approximation, and LAMBDA takes a value of 0 or more. Replaced by: "
       "the line FIT LAMBDA in STAGE1, which opens on line 14 of "
       "printed.train"},
      {"a ridge of OALGO 3 with an intercept column",
       "BIAS true\nOALGO 3\nLAMBDA 1e-3\n",
       "OALGO 3 (SVD with a uniform ridge) penalises every coefficient alike, "
       "and the model has 1 intercept column(s) (BIAS true with ATOM), which "
       "the ridge of OALGO 1, 2 and 4 leaves unpenalised and OALGO 3 cannot, "
       "so OALGO 3 takes LAMBDA 0 only; OALGO 1, 2 or 4 fits such a model "
       "with a LAMBDA other than 0.",
       "Key ALGO on line 21 of printed.train is not accepted here: "
       "TADAH:SVD_EVIDENCE penalises every linear parameter alike, also the "
       "intercept of BIAS true, WEIGHTS (1), which the penalty of every other "
       "algorithm leaves out, so with BIAS true it takes LAMBDA 0 alone; "
       "TADAH:SVD, TADAH:QR or TADAH:CHOLESKY fits with LAMBDA 1e-3"},
      {"an M_KRR implementation that does not exist",
       "MODEL      M_KRR Kern_Linear 3\n",
       "MODEL M_KRR Kern_Linear 3: the third value of MODEL is retired. "
       "Replaced by: the line MODEL M_KRR Kern_Linear, which fits the sum "
       "over the training data, and for the kernel fit with it the line FORM "
       "KERNEL in the OBJECTIVE block of STAGE1.",
       ""},
      {"LAMBDA -1 under M_KRR implementation 2",
       "MODEL      M_KRR Kern_Linear 2\nSBASIS 5\nLAMBDA -1\n",
       "MODEL M_KRR Kern_Linear with FORM KERNEL cannot use LAMBDA -1: FORM "
       "KERNEL solves (K + LAMBDA sigma^2 I) w = t, sigma = ESIGMA in eV, "
       "with a fixed LAMBDA and does not run the evidence approximation. "
       "MODEL M_KRR Kern_Linear without FORM KERNEL, with OALGO 3, runs it; "
       "LAMBDA >= 0 fits with either.",
       "Key LAMBDA on line 18 of printed.train is not accepted here: LAMBDA "
       "-1 is retired: the line FIT LAMBDA asks for the evidence "
       "approximation, and LAMBDA takes a value of 0 or more. Replaced by: "
       "the line FIT LAMBDA in STAGE1, which opens on line 15 of "
       "printed.train"},
      {"forces under M_KRR implementation 2",
       "MODEL      M_KRR Kern_Linear 2\nSBASIS 5\nFORCE true\n",
       "FORM KERNEL fits the energies per atom of whole structures over "
       "ESIGMA, without forces, stresses or priorities: FORCE true would be "
       "ignored. MODEL M_KRR Kern_Linear without FORM KERNEL fits the "
       "forces; FORM KERNEL fits with FORCE false.",
       "FORM KERNEL fits the energies per atom of whole structures over "
       "ESIGMA, without forces, stresses or priorities: FORCE true would be "
       "ignored. MODEL M_KRR Kern_Linear without FORM KERNEL fits the "
       "forces; FORM KERNEL fits with FORCE false."}};
  for (const Case &c : cases) {
    DYNAMIC_SECTION("without a FITMODE block: " << c.name) {
      std::string text = plain + c.lines;
      // A MODEL line of the case takes the place of that of unit 1.
      if (std::string(c.lines).rfind("MODEL", 0) == 0)
        text.erase(text.find("MODEL      M_BLR BF_Linear\n"), 27);
      write("config.train", text);
      CHECK(tadah_tests::refusal_without_block("config.train",
                                               "fit.tadah") == c.refusal);
      if (std::string(c.block).empty())
        CHECK(refused_alike(dir, "config.train", {}).what == c.refusal);
      else
        CHECK(printed_refusal(dir, "config.train") == c.block);
    }
  }
  SECTION("with a FITMODE block: FIT LAMBDA in stage 1 with an intercept "
          "column") {
    std::string arch = kArch;
    arch += "BIAS       true\n";
    write("config.train", arch +
                              "FITMODE\n"
                              "    DATA\n"
                              "        DBFILE  "
                              "../../data/ta_eos_train.tadahdb\n"
                              "    ENDDATA\n"
                              "    STAGE1\n"
                              "        FIT  LAMBDA\n"
                              "    ENDSTAGE1\n"
                              "ENDFITMODE\n");
    for (const char *verbose : {"0", "1"}) {
      INFO("-v " << verbose);
      CHECK(refused_alike(dir, "config.train", {"-v", verbose}).what ==
            "Key FIT on line 14 of config.train is not accepted here: FIT "
            "LAMBDA fits LAMBDA by the evidence approximation with "
            "TADAH:SVD_EVIDENCE, which "
            "penalises every linear parameter alike, also the intercept of "
            "BIAS true, WEIGHTS (1), which the penalty of every other "
            "algorithm leaves out. FIT LAMBDA needs BIAS "
            "false, or the line FIX WEIGHTS (1) with its value in STAGE1; "
            "with BIAS true, the line LAMBDA with a value of 0 or more, in "
            "the OBJECTIVE block of STAGE1, takes the place of FIT LAMBDA");
    }
  }
  SECTION("with a FITMODE block: FIT LAMBDA beside a written ALGO "
          "SVD_EVIDENCE, with an intercept column") {
    std::string arch = kArch;
    arch += "BIAS       true\n";
    write("config.train", arch +
                              "FITMODE\n"
                              "    DATA\n"
                              "        DBFILE  "
                              "../../data/ta_eos_train.tadahdb\n"
                              "    ENDDATA\n"
                              "    STAGE1\n"
                              "        FIT  LAMBDA\n"
                              "        SOLVER\n"
                              "            LIB   TADAH\n"
                              "            ALGO  SVD_EVIDENCE\n"
                              "        ENDSOLVER\n"
                              "    ENDSTAGE1\n"
                              "ENDFITMODE\n");
    CHECK(refused_alike(dir, "config.train", {}).what ==
          "Key FIT on line 14 of config.train is not accepted here: FIT "
          "LAMBDA fits LAMBDA by the evidence approximation with "
          "TADAH:SVD_EVIDENCE, which "
          "penalises every linear parameter alike, also the intercept of "
          "BIAS true, WEIGHTS (1), which the penalty of every other "
          "algorithm leaves out. FIT LAMBDA needs BIAS "
          "false, or the line FIX WEIGHTS (1) with its value in STAGE1; "
          "with BIAS true, the line LAMBDA in the OBJECTIVE block of STAGE1 "
          "takes the place of FIT LAMBDA: LAMBDA 0, or a value above 0 "
          "without the line ALGO SVD_EVIDENCE on line 17 of config.train");
  }
  SECTION("with a FITMODE block: ALGO SVD_EVIDENCE with LAMBDA 0.01 and an "
          "intercept column") {
    std::string arch = kArch;
    arch += "BIAS       true\n";
    write("config.train", arch +
                              "FITMODE\n"
                              "    DATA\n"
                              "        DBFILE  "
                              "../../data/ta_eos_train.tadahdb\n"
                              "    ENDDATA\n"
                              "    STAGE1\n"
                              "        OBJECTIVE\n"
                              "            LAMBDA  0.01\n"
                              "        ENDOBJECTIVE\n"
                              "        SOLVER\n"
                              "            LIB   TADAH\n"
                              "            ALGO  SVD_EVIDENCE\n"
                              "        ENDSOLVER\n"
                              "    ENDSTAGE1\n"
                              "ENDFITMODE\n");
    CHECK(refused_alike(dir, "config.train", {}).what ==
          "Key ALGO on line 19 of config.train is not accepted here: "
          "TADAH:SVD_EVIDENCE penalises every linear parameter alike, also "
          "the intercept of BIAS true, WEIGHTS (1), which the penalty of "
          "every other algorithm leaves out, so with BIAS true it takes "
          "LAMBDA 0 alone; TADAH:SVD, TADAH:QR or TADAH:CHOLESKY fits with "
          "LAMBDA 0.01");
  }
  SECTION("with a FITMODE block: FIX WEIGHTS of numbers past the last "
          "linear parameter") {
    write("config.train", std::string(kArch) +
                              "FITMODE\n"
                              "    DATA\n"
                              "        DBFILE  "
                              "../../data/ta_eos_train.tadahdb\n"
                              "    ENDDATA\n"
                              "    STAGE1\n"
                              "        FIX  WEIGHTS (8-26) 1 2 3 4 5 6 7 8 9 "
                              "10 11 12 13 14 15 16 17 18 19\n"
                              "    ENDSTAGE1\n"
                              "ENDFITMODE\n");
    CHECK(refused_alike(dir, "config.train", {}).what ==
          "Key FIX on line 13 of config.train is not accepted here: FIX "
          "WEIGHTS (8-26) names WEIGHTS (10-26), and the model has 9 linear "
          "parameters, WEIGHTS (1-9)");
  }
  SECTION("a fit that pins every weight runs no solver: the plain fit does "
          "not refuse its LAMBDA -2, and the configuration with the block "
          "that tadah train prints of it is refused at its LAMBDA line") {
    write("config.train", plain + "FIXINDEX   1-9\n"
                                  "FIXWEIGHT  1 2 3 4 5 6 7 8 9\n"
                                  "LAMBDA     -2\n");
    tadah_tests::fit_without_block("config.train", "today.tadah");
    CHECK(fs::exists("today.tadah"));
    CHECK(printed_refusal(dir, "config.train") ==
          "Invalid value for key LAMBDA on line 17 of printed.train: '-2'; "
          "LAMBDA takes a number of 0 or more");
    CHECK_FALSE(fs::exists("fit.tadah"));
  }
  // A DIMER potential describes two diatomic molecules, four atoms: the
  // third structure of the dataset holds two.
  const std::string dimer =
      "ATOM N\nBIAS false\nINIT2B true\nINITMB false\n"
      "TYPE2B D2_Blip5 2 2 * *\nCGRID2B 2.0 3.5\nSGRID2B 1.2 0.75\n"
      "RCTYPE2B Cut_Cos\nRCUT2B 8.0\nDIMER true 1.1014 false\n"
      "MODEL M_BLR BF_Linear\n";
  const std::string not_four =
      "structure 3 ('2 atoms') has 2 atoms, which a DIMER potential does "
      "not describe. Outside LAMMPS it describes two diatomic molecules, "
      "four atoms: atoms 1 and 2, then atoms 3 and 4. In LAMMPS, pair_style "
      "tadah evaluates systems of more molecules.";
  std::ofstream("n2.tadah") << n2_entry("pair a", 4, 3.5, -0.0074)
                            << n2_entry("pair b", 4, 4.0, -0.0062)
                            << n2_entry("2 atoms", 2, 4.0, -0.0050)
                            << n2_entry("pair c", 4, 4.5, -0.0050);
  SECTION("without a FITMODE block: a structure that a DIMER potential does "
          "not describe") {
    write("dimer.train", "DBFILE n2.tadah\n" + dimer);
    CHECK(printed_refusal(dir, "dimer.train") == not_four);
  }
  SECTION("with a FITMODE block: a structure that a DIMER potential does not "
          "describe") {
    write("dimer.train", dimer + "FITMODE\n"
                                 "    DATA\n"
                                 "        DBFILE  n2.tadah\n"
                                 "    ENDDATA\n"
                                 "ENDFITMODE\n");
    CHECK(refused_alike(dir, "dimer.train", {}).what == not_four);
  }
  // The fit of M_KRR implementation 2, the kernel objective, checks the
  // structures as it computes their descriptors.
  std::string kernel = dimer;
  kernel.erase(kernel.find("MODEL M_BLR BF_Linear\n"));
  SECTION("without a FITMODE block, M_KRR implementation 2: a structure that "
          "a DIMER potential does not describe") {
    write("dimer.train", "DBFILE n2.tadah\n" + kernel +
                             "MODEL M_KRR Kern_Linear 2\nSBASIS 3\n");
    CHECK(printed_refusal(dir, "dimer.train") == not_four);
  }
  SECTION("with a FITMODE block, FORM KERNEL: a structure that a DIMER "
          "potential does not describe") {
    write("dimer.train", kernel + "MODEL M_KRR Kern_Linear\nSBASIS 3\n" +
                             "FITMODE\n"
                             "    DATA\n"
                             "        DBFILE  n2.tadah\n"
                             "    ENDDATA\n"
                             "    STAGE1\n"
                             "        OBJECTIVE\n"
                             "            FORM KERNEL\n"
                             "        ENDOBJECTIVE\n"
                             "    ENDSTAGE1\n"
                             "ENDFITMODE\n");
    CHECK(refused_alike(dir, "dimer.train", {}).what == not_four);
  }
}

TEST_CASE("tadah train --dry-run refuses an output file that the run reads, "
          "as a run does, and leaves the file as it was",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  const std::string data = "../../data/ta_eos_train.tadahdb";
  const std::string val = "../../data/ta_eos_val.tadahdb";
  write("config.train", std::string(kArch) + kPlainFit);
  // The potential that the next fit starts from, at the default output.
  const CliRun start = train(dir, "config.train", "pot_single.tadah", {});
  INFO(start.what + start.err + start.out);
  REQUIRE(start.status == 0);
  REQUIRE(fs::exists("pot_single.tadah"));
  const std::string potential = slurp("pot_single.tadah");
  // The refusal names the output and the line that names the file.
  const auto reads = [](const std::string &output, const std::string &line) {
    return "the output file " + output + " is also read by this run (" + line +
           ")";
  };
  const auto refused = [&dir](std::vector<std::string> args) {
    return message(refused_alike_args(dir, std::move(args)));
  };

  SECTION("CONFIG pot_single.tadah with the default output, with a FITMODE "
          "block") {
    write("refit.train", "CONFIG  pot_single.tadah\n" + std::string(kPlainFit));
    CHECK(refused({"-c", "refit.train"})
              .find(reads("pot_single.tadah",
                          "CONFIG on line 1 of refit.train")) !=
          std::string::npos);
    CHECK(slurp("pot_single.tadah") == potential);
    // Another output is not refused, and a dry run writes nothing at it.
    const CliRun dry = train(dir, "refit.train", "refit.tadah", {"--dry-run"});
    INFO(dry.what + dry.err + dry.out);
    CHECK(dry.status == 0);
    CHECK_FALSE(fs::exists("refit.tadah"));
  }
  // Without a FITMODE block: tadah train refuses the configuration, a dry
  // run too, and prints it with the block, which is saved and refused at
  // the output.
  const auto printed = [&dir](std::vector<std::string> args) {
    const CliRun dry = refused_alike_args(dir, args);
    CHECK(message(dry).rfind("tadah train: " + args[1] +
                                 " has no FITMODE block, and ",
                             0) == 0);
    REQUIRE(dry.out.find("\nFITMODE\n") != std::string::npos);
    write("printed.train", dry.out);
  };
  SECTION("CONFIG pot_single.tadah with the default output, without a "
          "FITMODE block") {
    write("refit.train", "CONFIG  pot_single.tadah\nDBFILE  " + data + "\n");
    printed({"-c", "refit.train"});
    CHECK(refused({"-c", "printed.train"})
              .find(reads("pot_single.tadah",
                          "CONFIG on line 1 of printed.train")) !=
          std::string::npos);
    CHECK(slurp("pot_single.tadah") == potential);
    const CliRun dry =
        train(dir, "printed.train", "refit.tadah", {"--dry-run"});
    INFO(dry.what + dry.err + dry.out);
    CHECK(dry.status == 0);
    CHECK_FALSE(fs::exists("refit.tadah"));
  }
  SECTION("a dataset of a DBFILE line as the output, without a FITMODE "
          "block") {
    write("plain.train", std::string(kArch) + "DBFILE  " + data + "\n");
    const std::string before = slurp(data);
    printed({"-c", "plain.train", "-o", data});
    CHECK(refused({"-c", "printed.train"})
              .find(reads(data, "DBFILE on line 12 of printed.train")) !=
          std::string::npos);
    CHECK(slurp(data) == before);
  }
  SECTION("a dataset of a DATA block that no stage reads") {
    // The unread block opens on line 13; it is refused, and its dataset,
    // given as the output, is left as it was.
    write("spare.train", std::string(kArch) +
                             "FITMODE\n"
                             "    DATA\n"
                             "        ID      eos\n"
                             "        DBFILE  " +
                             data +
                             "\n"
                             "    ENDDATA\n"
                             "    DATA\n"
                             "        ID      spare\n"
                             "        DBFILE  " +
                             val +
                             "\n"
                             "    ENDDATA\n"
                             "    STAGE1\n"
                             "        TRAINING  eos\n"
                             "    ENDSTAGE1\n"
                             "ENDFITMODE\n");
    const std::string before = slurp(val);
    const std::string what = refused({"-c", "spare.train", "-o", val});
    CHECK(what == "DATA on line 13 of spare.train (ID spare) is read by no "
                  "stage; a TRAINING or VALIDATION line of a stage names it, "
                  "or the block is left out");
    CHECK(slurp(val) == before);
  }
}

TEST_CASE("tadah train --dry-run refuses an output file in a directory that "
          "does not exist, or through a file, as a run does, before any "
          "dataset is read",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  write("config.train", std::string(kArch) + kPlainFit);
  const std::string output = "tadah train: the output file ";

  SECTION("-o in a directory that does not exist") {
    for (const char *verbose : {"0", "2"}) {
      INFO("-v " << verbose);
      const CliRun dry = refused_alike_args(
          dir, {"-c", "config.train", "-o", "nodir/pot.tadah", "-v", verbose});
      CHECK(message(dry) == output + "nodir/pot.tadah cannot be created: the "
                                     "directory 'nodir' does not exist");
      CHECK(dry.out.find("Loading structures") == std::string::npos);
    }
    CHECK_FALSE(fs::exists("nodir"));
  }
  SECTION("the line OUTFILE in FITMODE, in a directory that does not exist") {
    std::string text = std::string(kArch) + kPlainFit;
    text.replace(text.find("FITMODE\n"), 8,
                 "FITMODE\n    OUTFILE  nodir/sub/pot.tadah\n");
    write("out.train", text);
    CHECK(message(refused_alike_args(dir, {"-c", "out.train"})) ==
          output + "nodir/sub/pot.tadah cannot be created: the directory "
                   "'nodir/sub' does not exist");
  }
  SECTION("-o through a file") {
    write("plain.txt", "a file\n");
    CHECK(message(refused_alike_args(
              dir, {"-c", "config.train", "-o", "plain.txt/pot.tadah"})) ==
          output + "plain.txt/pot.tadah cannot be created: 'plain.txt' is "
                   "not a directory");
    CHECK(slurp("plain.txt") == "a file\n");
  }
}

namespace {

/* Takes the write permission away from the directory @p dir while it lives,
 * and gives it back. */
struct ReadOnlyDir {
  fs::path dir;
  explicit ReadOnlyDir(fs::path d) : dir(std::move(d)) {
    fs::permissions(dir,
                    fs::perms::owner_write | fs::perms::group_write |
                        fs::perms::others_write,
                    fs::perm_options::remove);
  }
  ~ReadOnlyDir() {
    std::error_code ec;
    fs::permissions(dir, fs::perms::owner_write, fs::perm_options::add, ec);
  }
  ReadOnlyDir(const ReadOnlyDir &) = delete;
  ReadOnlyDir &operator=(const ReadOnlyDir &) = delete;
};

}  // namespace

/* Skipped as root, whose writes no permission stops. */
TEST_CASE("tadah train --dry-run refuses an output file in a directory that "
          "the run cannot write into, the working directory among them, as "
          "a run does",
          "[TadahCLI][fitmode][dry_run]") {
  if (::geteuid() == 0)
    TADAH_SKIP("running as root: file permissions are not enforced");
  Unit1 dir;
  write("config.train", std::string(kArch) + kPlainFit);
  fs::create_directory("ro");
  const std::string output = "tadah train: the output file ";

  SECTION("-o in a directory that the run cannot write into") {
    const ReadOnlyDir ro("ro");
    CHECK(message(refused_alike_args(
              dir, {"-c", "config.train", "-o", "ro/pot.tadah"})) ==
          output + "ro/pot.tadah cannot be created: the directory 'ro' is "
                   "not writable");
  }
  SECTION("-o in the working directory, which the run cannot write into") {
    const std::string cwd = fs::current_path().string();
    const ReadOnlyDir ro(cwd);
    CHECK(message(refused_alike_args(
              dir, {"-c", "config.train", "-o", "fit.tadah"})) ==
          output + "fit.tadah cannot be created: the working directory '" +
              cwd + "' is not writable");
  }
}

TEST_CASE("tadah train --dry-run refuses a FIX line, a LAMBDA line beside "
          "FIT LAMBDA and FORM KERNEL of a model other than M_KRR as a run "
          "does",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  // A configuration of unit 1 whose STAGE1 holds the lines @p stage: FITMODE
  // is line 8, STAGE1 line 12, the first line of @p stage line 13.
  const auto stage = [](const std::string &lines) {
    return std::string(kArch) +
           "FITMODE\n"
           "    DATA\n"
           "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
           "    ENDDATA\n"
           "    STAGE1\n" +
           lines + "    ENDSTAGE1\nENDFITMODE\n";
  };
  struct Case {
    const char *name;
    std::string lines;
    std::vector<std::string> parts;  // short parts of its refusal
  };
  const std::vector<Case> cases{
      {"FIX of a nonlinear parameter",
       "        FIX  RCUT2B (1) 5.0\n",
       {"Key FIX on line 13 of stage.train is not accepted here", "RCUT2B"}},
      {"FIX WEIGHTS without values and no included potential",
       "        FIX  WEIGHTS (7-9)\n",
       {"Key FIX on line 13 of stage.train is not accepted here",
        "FIX WEIGHTS (7-9) v7 v8 v9"}},
      {"two FIX lines that hold one linear parameter",
       "        FIX  WEIGHTS (1-2) 0.5 0.6\n"
       "        FIX  WEIGHTS (2) 0.7\n",
       {"Key FIX on line 14 of stage.train is not accepted here",
        "FIX line on line 13 of stage.train holds WEIGHTS (2) already"}},
      {"a LAMBDA line beside FIT LAMBDA",
       "        FIT  LAMBDA\n"
       "        OBJECTIVE\n"
       "            LAMBDA  5\n"
       "        ENDOBJECTIVE\n",
       {"Key LAMBDA on line 15 of stage.train is not accepted here",
        "FIT LAMBDA on line 13 of stage.train"}},
      {"FORM KERNEL of a model other than M_KRR",
       "        OBJECTIVE\n"
       "            FORM  KERNEL\n"
       "        ENDOBJECTIVE\n",
       {"Key FORM on line 14 of stage.train is not accepted here", "M_KRR"}}};
  for (const Case &c : cases) {
    DYNAMIC_SECTION(c.name) {
      write("stage.train", stage(c.lines));
      for (const char *verbose : {"0", "1"}) {
        INFO("-v " << verbose);
        const std::string what =
            message(refused_alike(dir, "stage.train", {"-v", verbose}));
        for (const std::string &part : c.parts)
          CHECK(what.find(part) != std::string::npos);
      }
    }
  }
}

TEST_CASE("tadah train: a DRY_RUN line is refused, at the top level and "
          "inside FITMODE, and inside FITMODE a key of another command is "
          "refused naming that command",
          "[TadahCLI][fitmode][dry_run]") {
  Unit1 dir;
  const std::string option =
      "is not accepted here: DRY_RUN is the option --dry-run of tadah "
      "train, not a key of a configuration file of tadah train";
  SECTION("a DRY_RUN line beside a FITMODE block") {
    write("config.train", "DRY_RUN  true\n" + std::string(kArch) + kPlainFit);
    const CliRun r = train(dir, "config.train", "fit.tadah", {});
    CHECK(r.status == 1);
    CHECK(r.what == "Key DRY_RUN on line 1 of config.train " + option);
    CHECK_FALSE(fs::exists("fit.tadah"));
  }
  SECTION("a DRY_RUN line of a configuration without a FITMODE block") {
    write("config.train",
          std::string(kArch) + "DBFILE  ../../data/ta_eos_train.tadahdb\n"
                               "DRY_RUN  true\n");
    const CliRun r = train(dir, "config.train", "fit.tadah", {});
    CHECK(r.status == 1);
    CHECK(r.what == "Key DRY_RUN on line 9 of config.train " + option);
    CHECK_FALSE(fs::exists("fit.tadah"));
  }
  SECTION("a DRY_RUN line inside FITMODE") {
    std::string text = std::string(kArch) + kPlainFit;
    text.replace(text.find("FITMODE\n"), 8, "FITMODE\n    DRY_RUN  true\n");
    write("config.train", text);
    const CliRun r = train(dir, "config.train", "fit.tadah", {"--dry-run"});
    CHECK(r.status == 1);
    CHECK(r.what == "Key DRY_RUN on line 9 of config.train " + option);
    CHECK_FALSE(fs::exists("fit.tadah"));
  }
  SECTION("an ANALYTICS line inside FITMODE") {
    std::string text = std::string(kArch) + kPlainFit;
    text.replace(text.find("FITMODE\n"), 8, "FITMODE\n    ANALYTICS  true\n");
    write("config.train", text);
    const CliRun r = train(dir, "config.train", "fit.tadah", {});
    CHECK(r.status == 1);
    CHECK(r.what ==
          "Key ANALYTICS on line 9 of config.train is not accepted here: "
          "ANALYTICS is the option --analytics (-A) of tadah predict, not a "
          "key of a configuration file of tadah train");
    CHECK_FALSE(fs::exists("fit.tadah"));
  }
}
