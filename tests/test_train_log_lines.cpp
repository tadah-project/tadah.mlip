// SPDX-License-Identifier: LGPL-2.1-or-later
// The lines that a plain fit of tadah train prints at VERBOSE 2 name what
// they give in the words of the configuration, and no C++ class or
// namespace: the kernel matrix of M_KRR under FORM KERNEL and its condition
// number; the rows and columns of the design matrix, of the structures and
// with the rows for LAMBDA; the standard deviations of the reference
// energies, forces and stresses, the forces in eV/A as the stresses in
// eV/A^3; the standard deviation and the mean of each descriptor component
// under NORM true; the LAMBDA that the evidence approximation gives under
// FIT LAMBDA.
// Before the change: "Computing Kernel tadah::core::Matrix",
// "tadah::core::Matrix condition number: ...", "DesignMatrix: rows: 6760
// cols: 10", "DesignMatrix (including augmented matrix): rows: 6770 cols:
// 10", "Normaliser standard deviation: ...", "Normaliser mean: ...",
// "LinearRegressor::train -> Regularization lambda: ..." and "Force
// standard deviation (ev/A): ...".
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>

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

/* A scratch directory: work/ holds the layout of the tutorial, data/ with
 * the training dataset of unit 1 and tutorial/unit1/, the working directory
 * of a case, where the configurations name the data as ../../data/; the
 * standard output and error of a run go to files beside work/. Restored
 * and removed on exit. */
struct Unit1 {
  fs::path root, work, old;
  Unit1()
      : root(fs::temp_directory_path() /
             ("tadah_train_log_lines_" + std::to_string(::getpid()))),
        work(root / "work"), old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(work / "data");
    fs::create_directories(work / "tutorial" / "unit1");
    fs::copy_file(fs::path(TADAH_TUTORIAL_DIR) / "data" /
                      "ta_eos_train.tadahdb",
                  work / "data" / "ta_eos_train.tadahdb");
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

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
};

/* Runs `tadah train -c @p config -o @p outfile -v 2` in process, in the
 * working directory, with its standard output and error in files of
 * @p dir.root. main() maps an escaping exception to status 1, and so does
 * this. */
CliRun train_verbose(const Unit1 &dir, const std::string &config,
                     const std::string &outfile) {
  std::vector<std::string> args{"tadah", "train", "-c", config,
                                "-o",    outfile, "-v", "2"};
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

/* @p text without the time at the start of each line of the log
 * ("[Fri Nov 27 04:27:22 2026] "). */
std::string without_times(const std::string &text) {
  static const std::regex time("^\\[[^\\]]*\\] ", std::regex::multiline);
  return std::regex_replace(text, time, "");
}

/* Whether a line of @p text matches @p pattern whole. */
bool has_line(const std::string &text, const std::string &pattern) {
  const std::regex line(pattern);
  std::istringstream in(text);
  for (std::string l; std::getline(in, l);)
    if (std::regex_match(l, line))
      return true;
  return false;
}

/* The words of a C++ name that the lines of a fit printed, and the unit of
 * its force line: none stands in the output of a run. */
void check_no_cpp_name(const std::string &out) {
  for (const char *word :
       {"::", "Matrix", "Normaliser", "LinearRegressor", "ev/A"}) {
    INFO(word);
    CHECK(out.find(word) == std::string::npos);
  }
}

/* The architecture of unit 1 but its model. */
const char *const kDescriptors = "INIT2B     true\n"
                                 "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                                 "RCTYPE2B   Cut_PT\n"
                                 "RCUT2B     5.3\n"
                                 "CGRID2B    LIN 9 2.0 4.0\n"
                                 "SGRID2B    LIN 9 2.25 2.25\n";

/* The FITMODE block of a plain fit of the training dataset of unit 1, up to
 * its stage 1. */
const char *const kData = "FITMODE\n"
                          "    DATA\n"
                          "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                          "    ENDDATA\n";

/* A number as the log writes it. */
const std::string kNumber = "-?[0-9][0-9.e+-]*";

}  // namespace

TEST_CASE("tadah train -v 2: the lines of a plain fit of M_KRR under FORM "
          "KERNEL name the kernel matrix, and no C++ name",
          "[TadahCLI][fitmode][verbose]") {
  Unit1 dir;
  write("kernel.train", std::string(kDescriptors) +
                            "MODEL      M_KRR Kern_RBF\n"
                            "MPARAMS    1.0\n"
                            "SBASIS     10\n" +
                            kData +
                            "    STAGE1\n"
                            "        OBJECTIVE\n"
                            "            FORM  KERNEL\n"
                            "        ENDOBJECTIVE\n"
                            "    ENDSTAGE1\n"
                            "ENDFITMODE\n");
  const CliRun r = train_verbose(dir, "kernel.train", "kernel.tadah");
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::string out = without_times(r.out);
  CHECK(has_line(out, "Computing the kernel matrix"));
  CHECK(has_line(out, "Condition number of the kernel matrix: " + kNumber));
  check_no_cpp_name(out + r.err);
}

TEST_CASE("tadah train -v 2: the lines of a plain fit of M_BLR with NORM, "
          "forces and stresses name the design matrix, the spread of the "
          "data and the scale of the descriptors, the forces in eV/A, and no "
          "C++ name",
          "[TadahCLI][fitmode][verbose]") {
  Unit1 dir;
  // 40 structures of 54 atoms: 40 energies, 6480 force components and 240
  // stress components; 10 columns, the 9 of D2_Blip and the intercept of
  // BIAS, and as many rows for LAMBDA.
  write("norm.train", std::string(kDescriptors) +
                          "MODEL      M_BLR BF_Linear\n"
                          "NORM       true\n"
                          "BIAS       true\n"
                          "ATOM       Ta\n" +
                          kData +
                          "    STAGE1\n"
                          "        OBJECTIVE\n"
                          "            FORCE   true\n"
                          "            STRESS  true\n"
                          "        ENDOBJECTIVE\n"
                          "    ENDSTAGE1\n"
                          "ENDFITMODE\n");
  const CliRun r = train_verbose(dir, "norm.train", "norm.tadah");
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::string out = without_times(r.out);
  CHECK(has_line(out, "INFO: Design matrix of the structures: 6760 rows x "
                      "10 columns"));
  CHECK(has_line(out, "INFO: Design matrix with the rows for LAMBDA: 6770 "
                      "rows x 10 columns"));
  CHECK(has_line(out, "INFO: Energy standard deviation \\(eV/atom\\): " +
                          kNumber));
  CHECK(has_line(out, "INFO: Force standard deviation \\(eV/A\\): " +
                          kNumber));
  CHECK(has_line(out, "INFO: Stress standard deviation \\(eV/A\\^3\\): (" +
                          kNumber + " ){6}"));
  CHECK(has_line(out, "INFO: Standard deviation of each descriptor "
                      "component \\(NORM\\): (" + kNumber + " ){10}"));
  CHECK(has_line(out, "INFO: Mean of each descriptor component \\(NORM\\): "
                      "(" + kNumber + " ){10}"));
  check_no_cpp_name(out + r.err);
}

TEST_CASE("tadah train -v 2: the line of LAMBDA of a plain fit of M_BLR "
          "under FIT LAMBDA names the key, and no C++ name",
          "[TadahCLI][fitmode][verbose]") {
  Unit1 dir;
  // FIT LAMBDA: the evidence approximation, which gives the LAMBDA of the
  // solve.
  write("evidence.train", std::string(kDescriptors) +
                              "MODEL      M_BLR BF_Linear\n"
                              "BIAS       false\n" +
                              kData +
                              "    STAGE1\n"
                              "        FIT  LAMBDA\n"
                              "    ENDSTAGE1\n"
                              "ENDFITMODE\n");
  const CliRun r = train_verbose(dir, "evidence.train", "evidence.tadah");
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::string out = without_times(r.out);
  CHECK(has_line(out, "INFO: LAMBDA of the fit: " + kNumber));
  check_no_cpp_name(out + r.err);
}
