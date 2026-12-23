// SPDX-License-Identifier: LGPL-2.1-or-later
// The key lines of a potential that tadah train writes are keys of the
// architecture alone (the registry of FITMODE lists them): the settings of
// the fit -- ENERGY, FORCE, STRESS, ENORM, the error scales ESIGMA, FSIGMA
// and SSIGMA, LAMBDA, ALPHA, BETA, OALGO, FIXINDEX, FIXWEIGHT and the third
// value of MODEL -- stand in the FITMODE block of its training record only,
// and the potential with the comment marks of that block removed is a
// configuration that tadah train --dry-run accepts. So for a plain fit and
// for a nested fit. The first line of each potential, the archives of DUMP
// and BDUMP of a nested fit among them, is the format line
// POTENTIAL_FORMAT 1; the header of the potential of a nested fit follows
// it.
// Before the change: the key lines held the settings of the fit beside the
// architecture (ESIGMA 1, LAMBDA, OALGO 1, MODEL M_KRR Kern_Linear 1, ...).
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/mlip/fit/fitmode_registry.h>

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

namespace {

namespace fs = std::filesystem;

/* A scratch directory with the datasets of unit 1 of the tutorial of
 * Nested Fitting under data/ and the working directory w/; w/ is the
 * working directory while it lives, and the directory is removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_train_potential_keys_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    fs::create_directories(root / "w");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    fs::current_path(root / "w");
  }
  ~Scratch() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
  Scratch(const Scratch &) = delete;
  Scratch &operator=(const Scratch &) = delete;
};

std::string slurp(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

void write(const std::string &name, const std::string &text) {
  std::ofstream(name, std::ios::binary) << text;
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

/* The key lines of the potential @p text: its lines that are no comment
 * and not blank, in order. */
std::vector<std::string> key_lines(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);)
    if (!line.empty() && line[0] != '#' &&
        line.find_first_not_of(" \t") != std::string::npos)
      out.push_back(line);
  return out;
}

/* The words of @p line. */
std::vector<std::string> words(const std::string &line) {
  std::istringstream in(line);
  std::vector<std::string> out;
  for (std::string w; in >> w;)
    out.push_back(w);
  return out;
}

/* The key lines of @p text whose key is no key of the architecture of the
 * registry of FITMODE. */
std::vector<std::string> other_key_lines(const std::string &text) {
  const std::vector<std::string> &architecture =
      tadah::mlip::fit::every_build_registry().architecture;
  std::vector<std::string> out;
  for (const std::string &line : key_lines(text))
    if (std::find(architecture.begin(), architecture.end(),
                  words(line).front()) == architecture.end())
      out.push_back(line);
  return out;
}

/* The words of the key line of @p key of the potential @p text; empty for
 * none. */
std::vector<std::string> key_line(const std::string &text,
                                  const std::string &key) {
  for (const std::string &line : key_lines(text)) {
    const std::vector<std::string> w = words(line);
    if (w.front() == key)
      return w;
  }
  return {};
}

/* The potential @p text with the comment marks "# " of the lines of the
 * FITMODE block of its record removed, and its other comment lines, its
 * format line and its WEIGHTS line left out: its key lines of the model and
 * the block, the training configuration of its fit (a potential holds no
 * FITMODE block, and a configuration with WEIGHTS is a potential). */
std::string uncommented(const std::string &text) {
  std::istringstream in(text);
  std::string out;
  bool block = false;
  for (std::string line; std::getline(in, line);) {
    if (line == "# FITMODE")
      block = true;
    if (block)
      out += line.substr(2) + "\n";
    else if ((line.empty() || line[0] != '#') &&
             line != "POTENTIAL_FORMAT 1" && line.rfind("WEIGHTS ", 0) != 0)
      out += line + "\n";
    if (line == "# ENDFITMODE")
      block = false;
  }
  return out;
}

/* Whether the record of the potential @p text holds the line "#" followed
 * by @p line. */
bool record_has(const std::string &text, const std::string &line) {
  return text.find("\n#" + line + "\n") != std::string::npos;
}

/* The architecture of the plain fit: unit 1 of the tutorial with M_KRR,
 * whose fit gave MODEL a third value. */
std::string architecture() {
  return std::string("INIT2B     true\n") + "TYPE2B     D2_Blip5 9 9 Ta Ta\n" +
         "RCTYPE2B   Cut_PT\n" + "RCUT2B     5.3\n" +
         "CGRID2B    LIN 9 2.0 4.0\n" + "SGRID2B    LIN 9 2.25 2.25\n" +
         "MODEL      M_KRR Kern_Linear\n";
}

/* The plain fit of unit 1 with M_KRR, its STAGE1 the lines @p stage. Its
 * lines are joined from parts, so that no literal of this file reads as a
 * target file. */
std::string plain(const std::string &stage) {
  return architecture() + "FITMODE\n" + "    DATA\n" +
         "        DBFILE  ../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n" +
         "    STAGE1\n" + stage + "    ENDSTAGE1\n" + "ENDFITMODE\n";
}

/* The keys that the key lines of a potential held before the change, each
 * a setting of the fit. */
const std::vector<std::string> kFitKeys = {
    "ENERGY", "FORCE",  "STRESS", "ENORM",    "ESIGMA",   "FSIGMA", "SSIGMA",
    "LAMBDA", "ALPHA",  "BETA",   "OALGO",    "FIXINDEX", "FIXWEIGHT"};

/* Requires that the first line of the potential @p text is the format
 * line, POTENTIAL_FORMAT 1, and that its other key lines are keys of the
 * architecture alone, none of kFitKeys, and MODEL with two values; and that
 * @p text with the comment marks of its block removed, as
 * uncommented.train, passes tadah train --dry-run. */
void check_architecture_alone(const std::string &text) {
  INFO(text);
  const std::string format = "POTENTIAL_FORMAT 1\n";
  REQUIRE(text.rfind(format, 0) == 0);
  CHECK(other_key_lines(text.substr(format.size())).empty());
  for (const std::string &key : kFitKeys) {
    INFO("key " << key);
    CHECK(key_line(text, key).empty());
  }
  const std::vector<std::string> model = key_line(text, "MODEL");
  CHECK(model.size() == 3u);
  CHECK_FALSE(key_line(text, "WEIGHTS").empty());

  write("uncommented.train", uncommented(text));
  const CliRun dry = run_tadah(
      {"tadah", "train", "-c", "uncommented.train", "--dry-run", "-v", "1"});
  INFO(dry.what + dry.err + dry.out);
  CHECK(dry.status == 0);
  CHECK(dry.out.find("tadah train --dry-run: uncommented.train passed the "
                     "checks before a run") != std::string::npos);
}

}  // namespace

TEST_CASE("tadah train: the key lines of the potential of a plain fit are "
          "keys of the architecture, and the settings of its fit stand in "
          "the FITMODE block of its record",
          "[train][fitmode][potential_content][architecture]") {
  Scratch s;
  SECTION("a ridge, forces and two linear parameters held") {
    write("plain.train",
          plain(std::string("        FIX  WEIGHTS (1-2) 0.1 0.2\n") +
                "        OBJECTIVE\n" + "            FORCE   true\n" +
                "            ESIGMA  2\n" + "            LAMBDA  1e-6\n" +
                "        ENDOBJECTIVE\n"));
    const CliRun r = run_tadah({"tadah", "train", "-c", "plain.train", "-v",
                                "0"});
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
    const std::string pot = slurp("pot_single.tadah");
    check_architecture_alone(pot);
    CHECK(key_line(pot, "MODEL") ==
          std::vector<std::string>{"MODEL", "M_KRR", "Kern_Linear"});
    // The two values held are those of WEIGHTS.
    const std::vector<std::string> weights = key_line(pot, "WEIGHTS");
    REQUIRE(weights.size() == 10u);
    CHECK(std::stod(weights[1]) == 0.1);
    CHECK(std::stod(weights[2]) == 0.2);
    // The record holds the settings of the fit.
    CHECK(record_has(pot, "         FIX WEIGHTS (1-2) 0.1 0.2"));
    CHECK(record_has(pot, "             FORCE true"));
    CHECK(record_has(pot, "             ESIGMA 2"));
    CHECK(record_has(pot, "             LAMBDA 1e-6"));
    CHECK(record_has(pot, "             ALGO SVD"));
  }
  SECTION("the evidence approximation") {
    write("plain.train",
          plain(std::string("        FIT  LAMBDA\n") + "        OBJECTIVE\n" +
                "            FORCE   true\n" + "        ENDOBJECTIVE\n"));
    const CliRun r = run_tadah({"tadah", "train", "-c", "plain.train", "-v",
                                "0"});
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
    const std::string pot = slurp("pot_single.tadah");
    check_architecture_alone(pot);
    CHECK(record_has(pot, "         FIT LAMBDA"));
  }
}

#ifdef TADAH_ENABLE_SOLVERS

TEST_CASE("tadah train: the key lines of the potential of a nested fit are "
          "keys of the architecture, and the error scale it fitted stands "
          "in the FITMODE block of its record",
          "[train][fitmode][nfp][potential_content][architecture]") {
  Scratch s;
  write("ta.arch", architecture());
  write("nested.train",
        std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
            "    STRATEGY  NFP\n" + "    DUMP  1 dump\n" +
            "    BDUMP  1 best\n" + "    DATA\n" +
            "        ID      train\n" +
            "        DBFILE  ../data/ta_eos_train.tadahdb\n" +
            "    ENDDATA\n" + "    DATA\n" + "        ID      val\n" +
            "        DBFILE  ../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n" +
            "    STAGE1\n" + "        TRAINING  train\n" +
            "        OBJECTIVE\n" + "            FORCE   true\n" +
            "            ESIGMA  2\n" + "            LAMBDA  1e-6\n" +
            "        ENDOBJECTIVE\n" + "    ENDSTAGE1\n" + "    STAGE2\n" +
            "        VALIDATION  val\n" +
            "        FIT  STAGE1.OBJECTIVE.ESIGMA (1) 0.5 4.5\n" +
            "        OBJECTIVE\n" + "            PC_ERMSE  0 1\n" +
            "            PC_FRMSE  0 1\n" + "        ENDOBJECTIVE\n" +
            "        SOLVER\n" + "            LIB    TADAH\n" +
            "            ALGO   GRID\n" + "            PARAM  GRID_POINTS 3\n" +
            "        ENDSOLVER\n" + "    ENDSTAGE2\n" + "ENDFITMODE\n");
  const CliRun r =
      run_tadah({"tadah", "train", "-c", "nested.train", "-v", "0"});
  INFO(r.what + r.err);
  REQUIRE(r.status == 0);
  const std::string pot = slurp("pot_nfp.tadah");
  check_architecture_alone(pot);
  CHECK(pot.rfind("POTENTIAL_FORMAT 1\n# HPO_BEST_FORMAT 2\n", 0) == 0);
  // The archives of the evaluations and of the improvements.
  for (const char *dir : {"dump", "best"}) {
    INFO(dir);
    std::size_t archives = 0;
    for (const auto &e : fs::directory_iterator(dir)) {
      INFO(e.path());
      ++archives;
      CHECK(slurp(e.path()).rfind("POTENTIAL_FORMAT 1\n# ", 0) == 0);
    }
    CHECK(archives > 0u);
  }
  // The error scale of the best evaluation stands in the record: that of
  // the last row of stage2_best_params.tadah, at the digits of that file. On these
  // data it is a point of the grid, not the ESIGMA 2 of the configuration,
  // where the search starts.
  std::istringstream best(slurp("stage2_best_params.tadah"));
  std::string row, last;
  while (std::getline(best, row))
    if (!row.empty() && row[0] != '#')
      last = row;
  const std::vector<std::string> w = words(last);
  REQUIRE(w.size() == 4u);  // IMPROVEMENT, EVAL, SLOT, ESIGMA
  const double searched = std::stod(w[3]);
  CHECK(searched != 2.0);
  const std::string at = "\n#             ESIGMA ";
  const std::size_t found = pot.find(at);
  REQUIRE(found != std::string::npos);
  const double esigma = std::stod(pot.substr(found + at.size()));
  CHECK(esigma == Approx(searched).epsilon(1e-6));
}

#endif  // TADAH_ENABLE_SOLVERS
