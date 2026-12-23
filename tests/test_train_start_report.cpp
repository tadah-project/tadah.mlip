// SPDX-License-Identifier: LGPL-2.1-or-later
// The start report of tadah train for a configuration with a FITMODE block,
// line for line: the plain fit of tutorial unit 1 written with a block, and
// a fit that starts from the potential of that fit, included with CONFIG,
// on both datasets of unit 1. The report is printed before the fit at
// VERBOSE 1, the default, and 2, and not at 0; no line of it is longer than
// 80 characters, also for a derived ESHIFT of four elements, a DBFILE line
// of three files and a long FIX line; each setting of the record of the
// potential that the run reads stands in it with its value, one source for
// each line, and a setting that it does not read (FSIGMA under FORCE false,
// ALPHA and BETA without FIT LAMBDA, LAMBDA under FIT LAMBDA, AUDIT_SAMPLE
// under AUDIT off) is left out. A line of an included architecture file is
// named with its file, and
// written LIB and ALGO lines in place of the default algorithm are marked.
// Every run gives -o: the report names the output that the run resolved.
// Before the change: the first line that tadah train prints at VERBOSE 1 is
// the first line of the balance table, after the fit.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/mlip/training_record.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif

namespace {

namespace fs = std::filesystem;

/* The layout of the tutorial in a scratch directory: data/ with the
 * datasets of unit 1, and tutorial/unit1/, the working directory of a case,
 * where the configurations name the data as ../../data/. Restored and
 * removed on exit. */
struct Unit1 {
  fs::path root, old;
  Unit1()
      : root(fs::temp_directory_path() /
             ("tadah_train_start_report_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    fs::create_directories(root / "tutorial" / "unit1");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    fs::current_path(root / "tutorial" / "unit1");
  }
  ~Unit1() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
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
 * standard output and error in files. */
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
  r.out = slurp("run.stdout");
  r.err = slurp("run.stderr");
  return r;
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

/* @p text without the time stamps that begin the lines of the Logger. */
std::string without_times(const std::string &text) {
  static const std::regex time("^\\[[^\\]]*\\] ", std::regex::multiline);
  return std::regex_replace(text, time, "");
}

/* The start report in the standard output @p out of a run of @p config:
 * its lines from "tadah train: <config>" to the line before the next line
 * of the log (one that starts with '[') or of the balance table ("Fit
 * balance"); empty when the output has no such line. */
std::vector<std::string> report_of(const std::string &out,
                                   const std::string &config) {
  std::vector<std::string> report;
  bool in = false;
  for (const std::string &l : lines_of(out)) {
    if (!in && l == "tadah train: " + config)
      in = true;
    else if (in && (l.rfind("[", 0) == 0 || l.rfind("Fit balance", 0) == 0))
      break;
    if (in)
      report.push_back(l);
  }
  return report;
}

/* Runs tadah train -c @p config with @p options, requires status 0, and
 * returns its start report. */
std::vector<std::string> report(const std::string &config,
                                std::vector<std::string> options) {
  std::vector<std::string> args{"tadah", "train", "-c", config};
  args.insert(args.end(), options.begin(), options.end());
  const CliRun r = run_tadah(args);
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  return report_of(r.out, config);
}

/* The lines of the section @p name of @p report ("Stage 1"), without its
 * heading. */
std::string section(const std::vector<std::string> &report,
                    const std::string &name) {
  std::vector<std::string> out;
  bool in = false;
  for (const std::string &l : report) {
    if (!l.empty() && l[0] != ' ')
      in = l == name;
    else if (in)
      out.push_back(l);
  }
  return lines_text(out);
}

/* The settings of the record of the potential @p path: the lines of its
 * FITMODE block but the lines that open or close a block, without their
 * indent. */
std::vector<std::string> record_settings(const std::string &path) {
  std::vector<std::string> out;
  for (const std::string &l : tadah::mlip::read_training_record(path).lines) {
    if (l.rfind("Fit balance", 0) == 0)
      break;
    const std::string text = l.substr(l.find_first_not_of(' '));
    if (text.find(' ') != std::string::npos)
      out.push_back(text);
  }
  return out;
}

/* @p text in upper case without its sources in brackets, its lines joined
 * (a setting may continue on the rows after its own) and each run of
 * blanks one blank. */
std::string folded(const std::string &text) {
  std::string out;
  bool source = false;
  for (char c : text) {
    source = c == '[' || (source && c != ']');
    if (source || c == ']')
      continue;
    if (c == '\n')
      c = ' ';
    if (c == ' ' && !out.empty() && out.back() == ' ')
      continue;
    out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return out;
}

/* Requires that every line of @p report is at most 80 characters long,
 * that each setting of the record of the potential @p potential stands in
 * it, its key and values as the record writes them (a row of the report
 * may set the key apart from its values: "FIT        LINEAR"), but those of
 * @p left_out, the settings that the run does not read, and that none of
 * those does, whether the record holds it or not. */
void check_against_record(const std::vector<std::string> &report,
                          const std::string &potential,
                          const std::vector<std::string> &left_out) {
  const std::string text = folded(lines_text(report));
  for (const std::string &l : report) {
    INFO(l);
    CHECK(l.size() <= 80);
  }
  const std::vector<std::string> settings = record_settings(potential);
  REQUIRE(settings.size() > 20);
  for (const std::string &s : settings) {
    INFO(s);
    if (std::find(left_out.begin(), left_out.end(), s) == left_out.end())
      CHECK(text.find(folded(s)) != std::string::npos);
  }
  for (const std::string &s : left_out) {
    INFO(s);
    CHECK(text.find(folded(s)) == std::string::npos);
  }
}

/* The settings of the record of a plain fit of unit 1 that the run does not
 * read: the scales of forces and stresses, which it does not fit, the start
 * of the evidence approximation, which no FIT LAMBDA line asks for, the
 * sample of an audit that is off. ESHIFT_ATOM and ESHIFT_DBATOM false stand
 * in the transforms as "ESHIFT none". */
const std::vector<std::string> kNotRead{
    "FSIGMA 0.1 0",     "SSIGMA 0.5 0",      "ALPHA 1.0",
    "BETA 1.0",         "AUDIT_SAMPLE 256",  "ESHIFT_ATOM false",
    "ESHIFT_DBATOM false"};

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

/* The report of the plain fit of unit 1 written with a block, run with
 * -o fit.tadah; @p verbose: its VERBOSE row. */
std::vector<std::string> plain_fit_report(const std::string &verbose) {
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
      verbose +
      "  OUTFILE fit.tadah                              [option -o]\n"
      "  AUDIT off                                      [default]\n");
}

}  // namespace

TEST_CASE("tadah train: the start report of the plain fit of unit 1 written "
          "with a FITMODE block, at VERBOSE 1 and 2, and none at 0",
          "[TadahCLI][fitmode][start_report]") {
  Unit1 dir;
  write("config.train", std::string(kArch) + kPlainFit);

  SECTION("VERBOSE 1, the default: the report is the first output") {
    const CliRun r =
        run_tadah({"tadah", "train", "-c", "config.train", "-o", "fit.tadah"});
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
    // D2_Blip5 under Cut_PT is C^3: no WARNING before the report.
    const std::vector<std::string> report = plain_fit_report(
        "  VERBOSE 1  NUMERIC 18                          [default]\n");
    const std::vector<std::string> expected = report;
    const std::vector<std::string> out = lines_of(without_times(r.out));
    REQUIRE(out.size() > expected.size());
    CHECK(lines_text(std::vector<std::string>(
              out.begin(), out.begin() + expected.size())) ==
          lines_text(expected));
    CHECK(out[expected.size()].rfind("Fit balance", 0) == 0);
    check_against_record(report, "fit.tadah", kNotRead);
  }
  SECTION("VERBOSE 1 and 2 by -v") {
    CHECK(lines_text(report("config.train", {"-o", "fit.tadah", "-v", "1"})) ==
          lines_text(plain_fit_report(
              "  VERBOSE 1                                      [option -v]\n"
              "  NUMERIC 18                                     [default]\n")));
    const std::vector<std::string> two =
        report("config.train", {"-o", "fit.tadah", "-v", "2"});
    CHECK(lines_text(two) ==
          lines_text(plain_fit_report(
              "  VERBOSE 2                                      [option -v]\n"
              "  NUMERIC 18                                     [default]\n")));
    check_against_record(two, "fit.tadah", kNotRead);
  }
  SECTION("VERBOSE 0 prints none of it") {
    const CliRun r = run_tadah({"tadah", "train", "-c", "config.train", "-o",
                                "fit.tadah", "-v", "0"});
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
    CHECK(r.out.empty());
    CHECK(fs::exists("fit.tadah"));
  }
}

TEST_CASE("tadah train: the start report of a fit that starts from the "
          "potential of the plain fit of unit 1, included with CONFIG, on "
          "both datasets of unit 1",
          "[TadahCLI][fitmode][start_report]") {
  Unit1 dir;
  write("config.train", std::string(kArch) + kPlainFit);
  REQUIRE(run_tadah({"tadah", "train", "-c", "config.train", "-o",
                     "plain.tadah", "-v", "0"})
              .status == 0);
  write("refit.train", "CONFIG  plain.tadah\n"
                       "FITMODE\n"
                       "    DATA\n"
                       "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                       "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
                       "    ENDDATA\n"
                       "ENDFITMODE\n");
  const std::vector<std::string> refit =
      report("refit.train", {"-o", "refit.tadah"});
  CHECK(lines_text(refit) ==
        "tadah train: refit.train\n"
        "Strategy  SINGLE [default]: stage 1\n"
        "Architecture\n"
        "  that of the potential plain.tadah\n"
        "Data\n"
        "  DATA of line 3: 2 files, 80 structures; training data of stage 1\n"
        "    DBFILE ../../data/ta_eos_train.tadahdb       [line 4]\n"
        "    DBFILE ../../data/ta_eos_val.tadahdb         [line 5]\n"
        "    WDBFILE 1 1  ZERO_COM_FORCE false            [default]\n"
        "Transforms\n"
        "  LSCALE 1 [plain.tadah]; ESHIFT none\n"
        "Parameters\n"
        "  key      number  class      stage 1\n"
        "  WEIGHTS       9  linear     fitted: the 9 values of plain.tadah are "
        "replaced\n"
        "  RCUT2B        1  nonlinear  fixed at 5.3 [plain.tadah]\n"
        "  CGRID2B       9  nonlinear  fixed [plain.tadah]\n"
        "  SGRID2B       9  nonlinear  fixed [plain.tadah]\n"
        "  WATOM         1  nonlinear  fixed at 73 [plain.tadah]\n"
        "Stage 1\n"
        "  FIT        LINEAR                              [default]\n"
        "  TRAINING   the DATA block of line 3            [default: the one "
        "block]\n"
        "  OBJECTIVE  FORM SUM  ENERGY true  FORCE false  STRESS false  "
        "[default]\n"
        "             ESIGMA 1  ENORM ATOM  LAMBDA 0                    "
        "[default]\n"
        "  SOLVER     LIB TADAH  ALGO SVD  RANK_TOL 1e-8  [default]\n"
        "  The objective and the solver are those of refit.train; the record "
        "of\n"
        "  plain.tadah shows those of the fit that wrote it.\n"
        "Design matrix\n"
        "  89 rows x 9 columns, 12.8 kB: the matrix and its copy, 6.41 kB "
        "each\n"
        "  rows: 80 energies, 9 for LAMBDA\n"
        "Run\n"
        "  VERBOSE 1  NUMERIC 18                          [default]\n"
        "  OUTFILE refit.tadah                            [option -o]\n"
        "  AUDIT off                                      [default]\n");
  check_against_record(refit, "refit.tadah", kNotRead);
}

TEST_CASE("tadah train: the start report names a line of an included "
          "architecture file with its file, and marks written LIB and ALGO "
          "lines that replace the default algorithm",
          "[TadahCLI][fitmode][start_report]") {
  Unit1 dir;
  write("ta.arch", kArch);
  const std::string head = "CONFIG  ta.arch\n"
                           "FITMODE\n"
                           "    DATA\n"
                           "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                           "    ENDDATA\n";

  write("arch.train", head + "ENDFITMODE\n");
  const std::vector<std::string> arch =
      report("arch.train", {"-o", "arch.tadah"});
  CHECK(section(arch, "Parameters") ==
        "  key      number  class      stage 1\n"
        "  WEIGHTS       9  linear     fitted\n"
        "  RCUT2B        1  nonlinear  fixed at 5.3 [line 4 of ta.arch]\n"
        "  CGRID2B       9  nonlinear  fixed [line 5 of ta.arch]\n"
        "  SGRID2B       9  nonlinear  fixed [line 6 of ta.arch]\n"
        "  WATOM         1  nonlinear  fixed at 73 [default: the atomic "
        "number]\n");
  check_against_record(arch, "arch.tadah", kNotRead);

  write("qr.train", head +
                        "    STAGE1\n"
                        "        FIX  WEIGHTS (8-9) 0.03 0.02\n"
                        "        SOLVER\n"
                        "            LIB   TADAH\n"
                        "            ALGO  QR\n"
                        "        ENDSOLVER\n"
                        "    ENDSTAGE1\n"
                        "ENDFITMODE\n");
  const std::vector<std::string> qr = report("qr.train", {"-o", "qr.tadah"});
  CHECK(section(qr, "Stage 1") ==
        "  FIT        LINEAR                              [default]\n"
        "  FIX        WEIGHTS (8-9) 0.03 0.02             [line 7]\n"
        "  TRAINING   the DATA block of line 3            [default: the one "
        "block]\n"
        "  OBJECTIVE  FORM SUM  ENERGY true  FORCE false  STRESS false  "
        "[default]\n"
        "             ESIGMA 1  ENORM ATOM  LAMBDA 0                    "
        "[default]\n"
        "  SOLVER     LIB TADAH                           [line 9]\n"
        "             ALGO QR                             [line 10]\n"
        "             (LIB and ALGO replace the default algorithm, "
        "TADAH:SVD)\n");
  CHECK(section(qr, "Parameters").find(
            "  WEIGHTS       9  linear     1-7 fitted\n"
            "                              8-9 fixed [line 7]\n") !=
        std::string::npos);
  check_against_record(qr, "qr.tadah", kNotRead);

  // The default algorithm, written: nothing is replaced.
  write("svd.train", head +
                         "    STAGE1\n"
                         "        SOLVER\n"
                         "            LIB   TADAH\n"
                         "            ALGO  SVD\n"
                         "        ENDSOLVER\n"
                         "    ENDSTAGE1\n"
                         "ENDFITMODE\n");
  const std::string svd =
      section(report("svd.train", {"-o", "svd.tadah"}), "Stage 1");
  CHECK(svd.find("  SOLVER     LIB TADAH                           [line 8]\n"
                 "             ALGO SVD                            [line 9]\n"
                 "             RANK_TOL 1e-8                       "
                 "[default]\n") != std::string::npos);
  CHECK(svd.find("replace") == std::string::npos);
}

TEST_CASE("tadah train: the start report leaves out the settings that the "
          "run does not read, gives each once its switch is on, and says "
          "that FIT LAMBDA fits LAMBDA by the evidence",
          "[TadahCLI][fitmode][start_report]") {
  Unit1 dir;
  // Forces and stresses fitted, the evidence approximation, an audit.
  write("on.train", std::string(kArch) +
                        "FITMODE\n"  // line 8
                        "    AUDIT  warn\n"
                        "    DATA\n"
                        "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                        "    ENDDATA\n"
                        "    STAGE1\n"
                        "        FIT  LAMBDA\n"  // line 14
                        "        OBJECTIVE\n"
                        "            FORCE   true\n"
                        "            STRESS  true\n"
                        "        ENDOBJECTIVE\n"
                        "    ENDSTAGE1\n"
                        "ENDFITMODE\n");
  const std::vector<std::string> on = report("on.train", {"-o", "on.tadah"});
  CHECK(section(on, "Stage 1") ==
        "  FIT        LINEAR                              [default]\n"
        "  FIT        LAMBDA  by the evidence             [line 14]\n"
        "  TRAINING   the DATA block of line 10           [default: the one "
        "block]\n"
        "  OBJECTIVE  FORM SUM  ENERGY true               [default]\n"
        "             FORCE true                          [line 16]\n"
        "             STRESS true                         [line 17]\n"
        "             ESIGMA 1  FSIGMA 0.1 0  SSIGMA 0.5 0  ENORM ATOM  "
        "[default]\n"
        "             ALPHA 1.0  BETA 1.0: the start of the evidence  "
        "[default]\n"
        "  SOLVER     LIB TADAH  ALGO SVD_EVIDENCE        [implied by FIT "
        "LAMBDA]\n"
        "             RANK_TOL 1e-8                       [default]\n");
  CHECK(section(on, "Run") ==
        "  VERBOSE 1  NUMERIC 18                          [default]\n"
        "  OUTFILE on.tadah                               [option -o]\n"
        "  AUDIT warn                                     [line 9]\n"
        "  AUDIT_SAMPLE 256                               [default]\n");
  // LAMBDA 0, where the completed block holds the default, is no value of
  // this fit: the evidence fits it.
  check_against_record(on, "on.tadah",
                       {"LAMBDA 0", "ESHIFT_ATOM false", "ESHIFT_DBATOM false"});
}

TEST_CASE("tadah train: the start report gives the structures that the "
          "filters of a DATA block keep, an ESHIFT that the run derives and "
          "the parameters of a DESCRIPTOR block by their paths",
          "[TadahCLI][fitmode][start_report]") {
  Unit1 dir;
  write("embed.train",
        std::string(kArch) +
            "DESCRIPTOR ta DM_Embed\n"  // line 8
            "  PAIRS Ta Ta\n"
            "  DENSITY\n"
            "    BASIS Blip5\n"
            "    FORM NONNEG\n"
            "    CENTRES 1.0 2.5 4.0\n"  // line 13
            "    ETA 1.5 1.5 1.5\n"
            "    AMPLITUDES 0.4 0.2 0.1\n"
            "    CUTOFF\n"
            "      TYPE Cut_Poly7\n"
            "      RADIUS 6.0\n"  // line 18
            "    ENDCUTOFF\n"
            "  ENDDENSITY\n"
            "  EMBEDDING\n"
            "    BASIS Gaussian\n"
            "    CENTRES 0.0 0.5 1.0 1.5\n"  // line 23
            "    WIDTHS 0.5 0.5 0.5 0.5\n"
            "  ENDEMBEDDING\n"
            "ENDDESCRIPTOR\n"
            "FITMODE\n"  // line 27
            "    ESHIFT_DBATOM  true\n"
            "    DATA\n"
            "        ID       eos\n"
            "        DBFILE   ../../data/ta_eos_train.tadahdb\n"
            "        EFILTER  -9 -3\n"
            "    ENDDATA\n"
            "ENDFITMODE\n");
  const std::vector<std::string> r =
      report("embed.train", {"-o", "embed.tadah"});
  const std::string text = lines_text(r);
  INFO(text);
  CHECK(text.find(
            "Data\n"
            "  eos [line 29]: 1 file, 37 of 40 structures; training data of "
            "stage 1\n"
            "    ID eos                                       [line 30]\n"
            "    DBFILE ../../data/ta_eos_train.tadahdb       [line 31]\n"
            "    WDBFILE 1                                    [default]\n"
            "    EFILTER -9 -3                                [line 32]\n"
            "    ZERO_COM_FORCE false                         [default]\n"
            "Transforms\n"
            "  LSCALE 1 [default]\n"
            "  ESHIFT derived by ESHIFT_DBATOM [line 28] from eos:\n"
            "    37 structures with an energy; Ta -") !=
        std::string::npos);
  CHECK(text.find(
            "  TA.DENSITY.CENTRES             3  nonlinear  fixed [line 13]\n"
            "  TA.DENSITY.ETA                 3  nonlinear  fixed [line 14]\n"
            "  TA.DENSITY.AMPLITUDES          3  nonlinear  fixed [line 15]\n"
            "  TA.EMBEDDING.CENTRES           4  nonlinear  fixed [line 23]\n"
            "  TA.EMBEDDING.WIDTHS            4  nonlinear  fixed [line 24]\n"
            "  TA.DENSITY.CUTOFF.RADIUS       1  nonlinear  fixed at 6 [line "
            "18]\n"
            "Stage 1\n") != std::string::npos);
  // ESHIFT_DBATOM true stands in the transforms, as the setting that
  // derives ESHIFT, with its line.
  std::vector<std::string> left_out = kNotRead;
  left_out.back() = "ESHIFT_DBATOM true";
  check_against_record(r, "embed.tadah", left_out);
}

TEST_CASE("tadah train: no line of the start report is longer than 80 "
          "characters for a derived ESHIFT of four elements, a DBFILE line of "
          "three files and a FIX line of long values",
          "[TadahCLI][fitmode][start_report]") {
  Unit1 dir;
  // The training dataset of unit 1 with W, Mo and Nb in place of the first
  // three atoms of some structures, in compositions that determine one
  // reference energy for each element.
  {
    std::istringstream in(slurp("../../data/ta_eos_train.tadahdb"));
    std::ofstream out("../../data/four_elements.tadahdb");
    std::size_t structure = 0, atom = 0;
    for (std::string line; std::getline(in, line);) {
      if (line.empty()) {
        ++structure;
        atom = 0;
      } else if (line.rfind("Ta ", 0) == 0) {
        const char *with[] = {structure % 2 ? "W " : nullptr,
                              structure / 2 % 2 ? "Mo" : nullptr,
                              structure / 4 % 2 ? "Nb" : nullptr};
        if (atom < 3 && with[atom])
          line.replace(0, 2, with[atom]);
        ++atom;
      }
      out << line << "\n";
    }
  }
  write("four.train",
        "INIT2B     true\n"
        "TYPE2B     D2_Blip5 5 5 * *\n"
        "RCTYPE2B   Cut_PT\n"
        "RCUT2B     5.3\n"
        "CGRID2B    LIN 5 2.0 4.0\n"
        "SGRID2B    LIN 5 1.5 1.5\n"
        "MODEL      M_BLR BF_Linear\n"
        "FITMODE\n"
        "    ESHIFT_DBATOM  true\n"  // line 9
        "    DATA\n"
        "        DBFILE  ../../data/ta_eos_train.tadahdb "
        "../../data/ta_eos_val.tadahdb ../../data/four_elements.tadahdb\n"
        "    ENDDATA\n"
        "    STAGE1\n"
        "        FIX  WEIGHTS (1-4) 0.0123456789012 0.0234567890123 "
        "0.0345678901234 0.0456789012345\n"  // line 14
        "    ENDSTAGE1\n"
        "ENDFITMODE\n");
  const std::vector<std::string> r = report("four.train", {"-o", "four.tadah"});
  const std::string text = lines_text(r);
  INFO(text);
  CHECK(section(r, "Data") ==
        "  DATA of line 10: 3 files, 120 structures; training data of stage 1\n"
        "    DBFILE ../../data/ta_eos_train.tadahdb       [line 11]\n"
        "           ../../data/ta_eos_val.tadahdb ../../data/four_elements."
        "tadahdb\n"
        "    WDBFILE 1 1 1  ZERO_COM_FORCE false          [default]\n");
  CHECK(text.find("  FIX        WEIGHTS (1-4) 0.0123456789012 0.0234567890123  "
                  "[line 14]\n"
                  "             0.0345678901234 0.0456789012345\n") !=
        std::string::npos);
  // The reference energies of the four elements, in the order of their
  // atomic numbers, each element with its value on one line, on two lines
  // or more, after the block of the derivation and its count.
  const std::vector<std::string> transforms =
      lines_of(section(r, "Transforms"));
  REQUIRE(transforms.size() >= 4);
  CHECK(transforms[0] == "  LSCALE 1 [default]");
  CHECK(transforms[1] ==
        "  ESHIFT derived by ESHIFT_DBATOM [line 9] from DATA of line 10:");
  const std::string value = " [A-Z][a-z]? -?[0-9][0-9.e+-]*";
  CHECK(std::regex_match(
      transforms[2],
      std::regex("    120 structures with an energy;(" + value + ")+")));
  std::string elements;
  for (std::size_t k = 2; k < transforms.size(); ++k) {
    INFO(transforms[k]);
    if (k > 2)
      CHECK(std::regex_match(transforms[k],
                             std::regex("   (" + value + ")+")));
    std::istringstream words(transforms[k]);
    for (std::string w; words >> w;)
      if (std::isupper(static_cast<unsigned char>(w[0])) && w.size() <= 2)
        elements += w + " ";
  }
  CHECK(elements == "Nb Mo Ta W ");
  CHECK(section(r, "Parameters").find(
            "  WATOM         4  nonlinear  fixed [default: the atomic "
            "numbers]\n") != std::string::npos);
  std::vector<std::string> left_out = kNotRead;
  left_out.back() = "ESHIFT_DBATOM true";
  check_against_record(r, "four.tadah", left_out);
}
