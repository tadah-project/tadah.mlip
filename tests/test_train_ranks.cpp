// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with a FITMODE block on several MPI ranks: the solver of the
// outermost stage uses the ranks, and the stages inside it are executed in
// the evaluations of each rank. A plain fit is refused, and so is a nested
// fit whose stage 2 runs NLOPT:LN_BOBYQA, or TADAH:ANNEAL_PT with an
// EXPLORE or a RESTART block: rank 0 prints the refusal before any data is
// read, and every other rank stops with status 1 and prints nothing. A
// nested fit of TADAH:ANNEAL_PT with stage 1 on TADAH:SVD runs. The ranks
// are the answer of the rank hook of MLIP (fit::program_ranks), which each
// case sets once TadahCLI has set its own; solvers/tests/mpi/train_ranks_mpi.py
// runs the plain fit, LN_BOBYQA and ANNEAL_PT on two ranks of an MPI build.
// Before the fix: on any rank the plain fit fits and writes
// pot_single.tadah, and each nested fit runs (status 0).
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/mlip/fit/ranks.h>

#include <cstdio>
#include <exception>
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

namespace {

namespace fs = std::filesystem;

/* A scratch directory with the datasets of unit 1 of the tutorial of
 * Nested Fitting under data/ and the working directory w/, which holds the
 * architecture of unit 1 in ta.arch; w/ is the working directory while it
 * lives, and the directory is removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_train_ranks_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    fs::create_directories(root / "w");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    fs::current_path(root / "w");
    std::ofstream("ta.arch") << "INIT2B     true\n"
                                "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                                "RCTYPE2B   Cut_PT\n"
                                "RCUT2B     5.3\n"
                                "CGRID2B    LIN 9 2.0 4.0\n"
                                "SGRID2B    LIN 9 2.25 2.25\n"
                                "MODEL      M_BLR BF_Linear\n";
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
  std::ifstream in(p);
  std::ostringstream oss;
  oss << in.rdbuf();
  return oss.str();
}

/* The names of the files in the working directory. */
std::set<std::string> files_here() {
  std::set<std::string> out;
  for (const auto &e : fs::directory_iterator(fs::current_path()))
    out.insert(e.path().filename().string());
  return out;
}

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
};

/* Runs `tadah <args...>` in process as rank @p rank of @p size MPI ranks,
 * the answer of the rank hook while it runs, in the working directory, with
 * its standard output and error in files beside it. main() maps an
 * escaping exception to status 1, and so does this. The hook is removed
 * afterwards. */
CliRun run_on(int size, int rank, std::vector<std::string> args) {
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
    tadah::mlip::fit::set_rank_hook([size, rank] {
      return tadah::mlip::fit::Ranks{size, rank};
    });
    try {
      r.status = cli.run(static_cast<int>(args.size()), argv.data());
    } catch (const std::exception &e) {
      r.status = 1;
      r.what = e.what();
    }
    tadah::mlip::fit::set_rank_hook({});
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

/* Requires that `tadah train -c @p config @p options` is refused on every
 * rank of @p size: rank 0 throws @p text, the refusal that main() prints,
 * and the last rank returns status 1 and prints nothing; no rank writes a
 * file. */
void refused_by_rank0(int size, const std::string &config,
                      const std::string &text,
                      std::vector<std::string> options = {}) {
  const std::set<std::string> before = files_here();
  std::vector<std::string> args{"tadah", "train", "-c", config};
  args.insert(args.end(), options.begin(), options.end());
  const CliRun first = run_on(size, 0, args);
  INFO(first.out + first.err);
  CHECK(first.status == 1);
  CHECK(first.what == text);
  CHECK(first.out.empty());
  CHECK(first.err.empty());
  const CliRun last = run_on(size, size - 1, args);
  INFO(last.what + last.out + last.err);
  CHECK(last.status == 1);
  CHECK(last.what.empty());
  CHECK(last.out.empty());
  CHECK(last.err.empty());
  CHECK(files_here() == before);
}

void write(const std::string &name, const std::string &text) {
  std::ofstream(name) << text;
}

/* A plain fit of unit 1: its architecture and a FITMODE block with one
 * DATA block. */
std::string plain() {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" + "    DATA\n" +
         "        DBFILE  ../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n" +
         "ENDFITMODE\n";
}

#ifdef TADAH_ENABLE_SOLVERS
/* The nested fit of unit 1, its SOLVER block of stage 2 holding @p solver
 * from line 22 on. Its lines are joined from parts, so that no literal of
 * this file reads as a target file. */
std::string nested(const std::string &solver) {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" + "    STRATEGY  NFP\n" +
         "    DATA\n" + "        ID      train\n" +
         "        DBFILE  ../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n" +
         "    DATA\n" + "        ID      val\n" +
         "        DBFILE  ../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n" +
         "    STAGE1\n" + "        TRAINING  train\n" + "    ENDSTAGE1\n" +
         "    STAGE2\n" + "        VALIDATION  val\n" +
         "        FIT  RCUT2B (1) 4.0 6.5\n" + "        OBJECTIVE\n" +
         "            PC_ERMSE  0 1\n" + "        ENDOBJECTIVE\n" +
         "        SOLVER\n" + solver + "        ENDSOLVER\n" +
         "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* Lines 22 to 24 of nested(): NLOPT:LN_BOBYQA. */
std::string bobyqa() {
  return std::string("            LIB  NLOPT\n") +
         "            ALGO  LN_BOBYQA\n" + "            MAXEVAL  4\n";
}

/* Lines 22 to 26 of nested(): TADAH:ANNEAL_PT. */
std::string anneal_pt() {
  return std::string("            LIB  TADAH\n") +
         "            ALGO  ANNEAL_PT\n" + "            SEED  7\n" +
         "            MAXEVAL  8\n" + "            PARAM  REPLICAS 2\n";
}

/* The second sentence of the refusal of a solver with a line or a block
 * with which it runs on one rank. */
const char *const kWithout =
    " uses one. TADAH:ANNEAL_PT and TADAH:ANNEAL_PA use several ranks in a "
    "SOLVER block without N_STARTS, EXPLORE or RESTART; every other run is "
    "started on one rank";
#endif

}  // namespace

TEST_CASE("tadah train refuses a plain fit on two MPI ranks, and rank 0 "
          "prints the refusal",
          "[train][fitmode][ranks]") {
  Scratch s;
  write("plain.train", plain());
#ifdef TADAH_ENABLE_SOLVERS
  const std::string text =
      "tadah train: this run is on 2 MPI ranks, and the solver of stage 1, "
      "TADAH:SVD, uses one. TADAH:ANNEAL_PT and TADAH:ANNEAL_PA use several "
      "ranks; every other run is started on one rank";
#else
  // A build without the module of nested fitting has no solver that uses
  // several ranks.
  const std::string text =
      "tadah train: this run is on 2 MPI ranks, and the solver of stage 1, "
      "TADAH:SVD, uses one; every run is started on one rank";
#endif
  refused_by_rank0(2, "plain.train", text, {"-v", "0"});
  SECTION("also in a dry run") {
    refused_by_rank0(2, "plain.train", text, {"--dry-run"});
  }
  SECTION("on one rank it fits and writes the potential") {
    const CliRun r = run_on(1, 0, {"tadah", "train", "-c", "plain.train",
                                   "-v", "0"});
    INFO(r.what + r.err);
    CHECK(r.status == 0);
    CHECK(fs::exists("pot_single.tadah"));
  }
}

#ifdef TADAH_ENABLE_SOLVERS

TEST_CASE("tadah train refuses a nested fit whose stage 2 runs "
          "NLOPT:LN_BOBYQA on several MPI ranks",
          "[train][fitmode][nfp][ranks]") {
  Scratch s;
  write("nested.train", nested(bobyqa()));
  refused_by_rank0(
      4, "nested.train",
      "tadah train: this run is on 4 MPI ranks, and the solver of stage 2, "
      "NLOPT:LN_BOBYQA, uses one. TADAH:ANNEAL_PT and TADAH:ANNEAL_PA use "
      "several ranks; every other run is started on one rank",
      {"-v", "0"});
  SECTION("with N_STARTS the refusal names the line") {
    write("nested.train", nested(bobyqa() + "            N_STARTS  2\n" +
                                 "            INIT\n" +
                                 "                METHOD  CONFIG\n" +
                                 "                METHOD  LHS 1\n" +
                                 "            ENDINIT\n"));
    refused_by_rank0(2, "nested.train",
                     std::string("tadah train: this run is on 2 MPI ranks, "
                                 "and the solver of stage 2, NLOPT:LN_BOBYQA "
                                 "with N_STARTS on line 25 of nested.train,") +
                         kWithout,
                     {"--dry-run"});
    const CliRun one =
        run_on(1, 0, {"tadah", "train", "-c", "nested.train", "--dry-run"});
    INFO(one.what + one.err);
    CHECK(one.status == 0);
  }
  SECTION("on one rank it runs") {
    const CliRun one =
        run_on(1, 0, {"tadah", "train", "-c", "nested.train", "--dry-run"});
    INFO(one.what + one.err);
    CHECK(one.status == 0);
  }
}

TEST_CASE("tadah train runs a nested fit of TADAH:ANNEAL_PT with stage 1 on "
          "TADAH:SVD on two MPI ranks",
          "[train][fitmode][nfp][ranks]") {
  Scratch s;
  write("nested.train", nested(anneal_pt()));
  SECTION("rank 0 of 2") {
    const CliRun r =
        run_on(2, 0, {"tadah", "train", "-c", "nested.train", "-v", "0"});
    INFO(r.what + r.err);
    CHECK(r.status == 0);
    CHECK(fs::exists("pot_nfp.tadah"));
  }
  SECTION("rank 1 of 2, a dry run") {
    const CliRun r =
        run_on(2, 1, {"tadah", "train", "-c", "nested.train", "--dry-run"});
    INFO(r.what + r.err);
    CHECK(r.status == 0);
  }
}

TEST_CASE("tadah train refuses on two MPI ranks TADAH:ANNEAL_PT with an "
          "EXPLORE or a RESTART block, naming the block",
          "[train][fitmode][nfp][ranks]") {
  Scratch s;
  std::string block, name;
  SECTION("EXPLORE") {
    name = "EXPLORE";
    block = std::string("            EXPLORE\n") +
            "                LIB  TADAH\n" + "                ALGO  RANDOM\n" +
            "                MAXEVAL  4\n" + "            ENDEXPLORE\n";
  }
  SECTION("RESTART") {
    name = "RESTART";
    block = std::string("            RESTART\n") +
            "                AFTER_STAGNATION  4\n" +
            "                MAX  1\n" + "            ENDRESTART\n";
  }
  write("nested.train", nested(anneal_pt() + block));
  refused_by_rank0(2, "nested.train",
                   "tadah train: this run is on 2 MPI ranks, and the solver "
                   "of stage 2, TADAH:ANNEAL_PT with " +
                       name + " on line 27 of nested.train," + kWithout,
                   {"--dry-run"});
  // The block is accepted on one rank.
  const CliRun one =
      run_on(1, 0, {"tadah", "train", "-c", "nested.train", "--dry-run"});
  INFO(one.what + one.err);
  CHECK(one.status == 0);
}

#endif  // TADAH_ENABLE_SOLVERS
