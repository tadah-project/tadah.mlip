// SPDX-License-Identifier: LGPL-2.1-or-later
// The writer of a configuration (tadah::mlip::fit::write_configuration) for
// a nested fit, a training configuration with a target file. In a build
// without the module of nested fitting, which reads target files, the
// writer refuses it with the message of tadah hpo in that build, and writes
// the plain fit of the training configuration alone. In a build with the
// module, a nest of today without training data, whose FIXINDEX and
// FIXWEIGHT hold every coefficient, with a validation configuration, run by
// tadah train on the written configuration, gives the tables that tadah
// hpo gives on the three files; the other rules of the writer:
// solvers/tests/test_nested_writer_corpus.cpp.
// Before the fix: does not compile (the input of the writer has no target
// file); then, the nest without training data was written with the one
// DATA block of its validation data, which stage 1 read as its training
// data, and its first loss differed.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/mlip/engines/engine_factory.h>
#include <tadah/mlip/fit/writer.h>

#include <stdexcept>
#include <string>

#ifndef TADAH_ENABLE_SOLVERS

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;

/* A scratch working directory, removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_fitmode_writer_nested_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root);
    fs::current_path(root);
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
};

}  // namespace

/* Pins: in a build without the module, a target file given to the writer
 * is refused with the message of tadah hpo in that build, which names the
 * build option; the training configuration alone is written. */
TEST_CASE("the writer of a build without NFP refuses a target file with "
          "the message of tadah hpo, and writes the plain fit",
          "[fitmode][not-built]") {
  { tadah::mlip::cli::TadahCLI cli; }
  const Scratch scratch;
  std::ofstream("config.train") << std::string("DBFILE ta.tadahdb\n") +
                                       "INIT2B true\n" +
                                       "TYPE2B D2_Blip5 4 4 Ta Ta\n" +
                                       "RCTYPE2B Cut_PT\n" + "RCUT2B 5.0\n" +
                                       "CGRID2B LIN 4 2.0 4.0\n" +
                                       "SGRID2B LIN 4 1.5 1.5\n" +
                                       "MODEL M_BLR BF_Linear\n";
  std::ofstream("config.hpo") << "PC_ERMSE 0 1\n";
  tadah::mlip::fit::WriterInput input;
  input.configuration = "config.train";
  input.target = "config.hpo";
  std::string refused;
  try {
    tadah::mlip::fit::write_configuration(input);
  } catch (const std::runtime_error &e) {
    refused = e.what();
  }
  const std::string not_built =
      tadah::mlip::engines::EngineFactory::notBuiltMessage("HPO");
  CHECK(!not_built.empty());
  CHECK(refused == not_built);
  CHECK(refused.find("TADAH_ENABLE_SOLVERS") != std::string::npos);
  input.target.clear();
  const std::string text =
      tadah::mlip::fit::write_configuration(input).text();
  CHECK(text.find("FITMODE") != std::string::npos);
  CHECK(text.find("STAGE2") == std::string::npos);
}

#else  // TADAH_ENABLE_SOLVERS

#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unistd.h>
#include <vector>

#include "nested_without_command.h"

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif
#ifndef TADAH_THREE_FILES_DIR
#error "TADAH_THREE_FILES_DIR must name tests/fitmode_writer/three_files"
#endif

namespace {

namespace fs = std::filesystem;

std::string slurp(const fs::path &p) {
  std::ifstream in(p);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

/* The data of the tutorial and the working directories of a case under a
 * scratch directory, as the files of the tutorial name the data
 * (../../data/); restored and removed on exit. */
struct Tutorial {
  fs::path root, old;
  Tutorial()
      : root(fs::temp_directory_path() /
             ("tadah_fitmode_writer_nested_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    for (const char *f : {"ta_eos_val.tadahdb"})
      fs::copy_file(fs::path(TADAH_TUTORIAL_DIR) / "data" / f,
                    root / "data" / f);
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

/* Runs `tadah <args...>` in process, in the working directory, with its
 * standard output and error in files; its exit status (1 for an exception
 * that escapes), and in @p what what it printed and the exception. */
int run_tadah(std::vector<std::string> args, std::string &what) {
  std::vector<char *> argv;
  for (auto &a : args)
    argv.push_back(&a[0]);
  argv.push_back(nullptr);
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const int saved_out = ::dup(STDOUT_FILENO), saved_err = ::dup(STDERR_FILENO);
  const int fo = ::open("../run.out", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  ::dup2(fo, STDOUT_FILENO);
  ::dup2(fo, STDERR_FILENO);
  ::close(fo);
  int status = 0;
  {
    tadah::mlip::cli::TadahCLI cli;
    try {
      status = cli.run(static_cast<int>(args.size()), argv.data());
    } catch (const std::exception &e) {
      status = 1;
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
  what = slurp("../run.out") + what;
  return status;
}

/* The rows of the table @p path, each as its words one blank apart,
 * without the column IT-TIME/ms (the time of each evaluation) and with the
 * number of each evaluation counted from the first of its run: the runs of
 * one process number their evaluations on from those of the runs before,
 * and @p before is the number of those. */
std::vector<std::string> rows(const fs::path &path, long before) {
  std::istringstream in(slurp(path));
  std::vector<std::string> out;
  std::size_t drop = std::string::npos, number = std::string::npos;
  for (std::string line; std::getline(in, line);) {
    std::istringstream words(line);
    std::vector<std::string> w;
    for (std::string x; words >> x;)
      w.push_back(x);
    if (out.empty()) {
      for (std::size_t k = 0; k < w.size(); ++k)
        if (w[k] == "IT-TIME/ms")
          drop = k;
      if (!w.empty() && w.front() == "#ITERATION")
        number = 0;
      if (!w.empty() && w.front() == "#IMPROVEMENT")
        number = 1;
    } else if (number < w.size()) {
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
  for (std::string line; std::getline(in, line);)
    if (!line.empty() && line[0] != '#')
      return std::stol(line) - 1;
  return 0;
}

/* The text @p text with its first @p from replaced by @p to. */
std::string replaced(std::string text, const std::string &from,
                     const std::string &to) {
  const std::size_t at = text.find(from);
  REQUIRE(at != std::string::npos);
  return text.replace(at, from.size(), to);
}

}  // namespace

/* Pins: a nest of today without training data, whose FIXINDEX and
 * FIXWEIGHT hold every coefficient, with a validation configuration and
 * ESHIFT_DBATOM true (the shift that training data would give, which none
 * give it), is written with TRAINING NONE in STAGE1, the DATA block of the
 * validation data alone and no ESHIFT_DBATOM line: tadah train on the
 * written configuration gives the tables of the nested fit of the three
 * files (nested_without_command.h, the fit of tadah hpo), the loss of each
 * evaluation among them. */
TEST_CASE("the writer: a nest without training data, run by tadah train on "
          "the written configuration, gives the tables of tadah hpo",
          "[fitmode][nfp]") {
  const Tutorial t;
  const fs::path unit1 =
      fs::path(TADAH_THREE_FILES_DIR) / "tutorial" / "unit1";
  const auto files = [&] {
    std::ofstream("config.train")
        << replaced(slurp(unit1 / "config.train"),
                    "DBFILE     ../../data/ta_eos_train.tadahdb", "") +
               "ATOM Ta\n" + "ESHIFT_DBATOM true\n" + "FIXINDEX 1-9\n" +
               "FIXWEIGHT 0.1 -0.2 0.3 -0.4 0.5 -0.6 0.7 -0.8 0.9\n";
    std::ofstream("config.val") << slurp(unit1 / "config.val");
    std::ofstream("config.hpo")
        << replaced(slurp(unit1 / "config.hpo"), "GRID_POINTS 11",
                    "GRID_POINTS 3");
  };
  std::string train;
  t.in("three_files");
  files();
  tadah_tests::fit_three_files("config.train", "config.hpo", "config.val",
                               {{"VERBOSE", {"0"}}});
  t.in("train");
  files();
  tadah::mlip::fit::WriterInput input;
  input.configuration = "config.train";
  input.target = "config.hpo";
  input.validation = "config.val";
  const std::string text =
      tadah::mlip::fit::write_configuration(input).text();
  std::ofstream("nested.train") << text;
  INFO(text);
  CHECK(text.find("        TRAINING NONE\n") != std::string::npos);
  CHECK(text.find("        ID val\n") != std::string::npos);
  CHECK(text.find("        ID train\n") == std::string::npos);
  // ESHIFT_DBATOM derives the shift from training data, of which there
  // are none: no line.
  CHECK(text.find("ESHIFT_DBATOM") == std::string::npos);
  const int status =
      run_tadah({"tadah", "train", "-c", "nested.train", "-v", "0"}, train);
  INFO(train);
  REQUIRE(status == 0);
  for (const char *table : {"stage2_loss.tadah", "stage2_params.tadah", "stage2_best_loss.tadah",
                            "stage2_best_params.tadah", "stage2_bounds.tsv"}) {
    INFO(table);
    const fs::path x = t.root / "tutorial" / "three_files";
    const fs::path y = t.root / "tutorial" / "train";
    REQUIRE(fs::exists(x / table));
    REQUIRE(fs::exists(y / table));
    // The legend of a FITMODE block names RANK_TOL, not OALGO[2].
    CHECK(tadah_tests::fitmode_legend(rows(x / table, evaluations_before(x))) ==
          rows(y / table, evaluations_before(y)));
  }
}

#endif  // TADAH_ENABLE_SOLVERS
