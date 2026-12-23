// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with a FITMODE block that holds a line or a block of the
// grammar of a target file which FITMODE retires: each is refused once, at
// its line, with what replaces it, and the lines inside a retired block
// are refused with it, not as lines of the block around it.
//  - THREADS: the line WORKERS directly in FITMODE, or no line in a run
//    whose stages make no evaluations (a plain fit); in an EXPLORE block,
//    the key of the number of candidates that its algorithm proposes
//    together (PARAM REPLICAS, POPULATION, PARAM EVALS_AT_ONCE), or no line;
//  - MAXTIME directly in FITMODE, in a stage or in an OBJECTIVE block:
//    PC_SCRIPT_TIMEOUT in the OBJECTIVE block of the stage; a run with it in
//    STAGE2 stops before a solver starts, and writes no file;
//  - OPTIM: a FIT line, of the path of a setting of stage 1 (ESIGMA,
//    WDBFILE, OALGO) or of WEIGHTS for FIXWEIGHT; OPTIM_SCALE, GRAD_STRATEGY
//    and LOG_HP: SCALE, GRADIENT and LOG_ABOVE;
//  - the block OPTIMIZER: SOLVER, its lines read as those of a SOLVER block;
//    a STRATEGY block, a TYPE line and a REFINE block in a SOLVER block: the
//    lines of a SOLVER block; a STRATEGY line in an INIT or RESTART block:
//    METHOD. A line of OPTIMIZER or STRATEGY with a value is a line, refused
//    with the text of the name: STRATEGY names the arrangement of the stages.
// Before the fix: THREADS, OPTIM and the like are refused as unknown keys
// with the closest key; MAXTIME directly in a stage is refused with the
// line MAXTIME in the SOLVER block, which makes it the time limit of the
// solver; the lines of an OPTIMIZER, STRATEGY or REFINE block are each
// refused as a line of the block around it, and an EXPLORE block inside a
// STRATEGY block is refused as out of its place. Before the fix of a line
// with a value: STRATEGY NFP in a SOLVER block and OPTIMIZER x in a stage
// are refused as a block that takes no value.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>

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

/* The datasets of tutorial unit 1 in data/ of a scratch directory, and the
 * working directory tutorial/retired beside it, where the configurations
 * name the data as ../../data/. Restored and removed on exit. */
struct Tutorial {
  fs::path root, old;
  Tutorial()
      : root(fs::temp_directory_path() /
             ("tadah_train_retired_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    fs::create_directories(root / "tutorial" / "retired");
    fs::current_path(root / "tutorial" / "retired");
  }
  ~Tutorial() {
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

/* The seven architecture lines of unit1/config.train. */
const char *const kArch = "INIT2B     true\n"
                          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                          "RCTYPE2B   Cut_PT\n"
                          "RCUT2B     5.3\n"
                          "CGRID2B    LIN 9 2.0 4.0\n"
                          "SGRID2B    LIN 9 2.25 2.25\n"
                          "MODEL      M_BLR BF_Linear\n";

/* The nested fit of unit 1, one line a string, numbered from 1:
 *    1 CONFIG ta.arch        15 STAGE2
 *    2 FITMODE               16 VALIDATION val
 *    3 STRATEGY NFP          17 FIT RCUT2B (1) 4.0 6.5
 *    4-7 DATA train          18 OBJECTIVE
 *    8-11 DATA val           19 PC_ERMSE 0 1
 *   12 STAGE1                20 ENDOBJECTIVE
 *   13 TRAINING train        21 SOLVER
 *   14 ENDSTAGE1             22-24 LIB NLOPT, ALGO LN_BOBYQA, MAXEVAL 5
 *                            25 ENDSOLVER, 26 ENDSTAGE2, 27 ENDFITMODE */
std::vector<std::string> unit1() {
  return {"CONFIG  ta.arch",
          "FITMODE",
          "    STRATEGY  NFP",
          "    DATA",
          "        ID      train",
          "        DBFILE  ../../data/ta_eos_train.tadahdb",
          "    ENDDATA",
          "    DATA",
          "        ID      val",
          "        DBFILE  ../../data/ta_eos_val.tadahdb",
          "    ENDDATA",
          "    STAGE1",
          "        TRAINING  train",
          "    ENDSTAGE1",
          "    STAGE2",
          "        VALIDATION  val",
          "        FIT  RCUT2B (1) 4.0 6.5",
          "        OBJECTIVE",
          "            PC_ERMSE  0 1",
          "        ENDOBJECTIVE",
          "        SOLVER",
          "            LIB      NLOPT",
          "            ALGO     LN_BOBYQA",
          "            MAXEVAL  5",
          "        ENDSOLVER",
          "    ENDSTAGE2",
          "ENDFITMODE"};
}

/* @p lines with @p add inserted before line @p at (from 1), and the lines
 * from @p at to @p at + @p drop - 1 left out. */
std::vector<std::string> edited(std::vector<std::string> lines, std::size_t at,
                                const std::vector<std::string> &add,
                                std::size_t drop = 0) {
  lines.erase(lines.begin() + (at - 1), lines.begin() + (at - 1 + drop));
  lines.insert(lines.begin() + (at - 1), add.begin(), add.end());
  return lines;
}

/* Writes ta.arch and t.train, the lines @p lines, and runs tadah train -c
 * t.train -v 0 with @p options. */
CliRun train(const std::vector<std::string> &lines,
             const std::vector<std::string> &options = {"--dry-run"}) {
  std::ofstream("ta.arch") << kArch;
  {
    std::ofstream out("t.train");
    for (const std::string &l : lines)
      out << l << "\n";
  }
  std::vector<std::string> args{"tadah", "train", "-c", "t.train", "-v", "0"};
  args.insert(args.end(), options.begin(), options.end());
  return run_tadah(args);
}

/* The refusal of a line: "Key KEY on line N of t.train is not accepted
 * here: " and @p text. */
std::string refusal(const std::string &key, int line, const std::string &text) {
  return "Key " + key + " on line " + std::to_string(line) +
         " of t.train is not accepted here: " + text;
}

const std::string kWorkers =
    "THREADS is retired: the number of workers of a run is the line WORKERS "
    "directly in FITMODE";

}  // namespace

TEST_CASE("tadah train: THREADS in a FITMODE block is refused with the "
          "line WORKERS, and in an EXPLORE block with the number of "
          "candidates of its algorithm",
          "[train][fitmode][retired]") {
  Tutorial t;
  {
    INFO("the nested fit of unit 1 itself");
    const CliRun r = train(unit1());
    CHECK(r.status == 0);
    CHECK(r.what.empty());
  }
  const std::string workers =
      "THREADS is retired: the number of workers of a run is a run setting. "
      "Replaced by: the line WORKERS 2 directly in FITMODE, which opens on "
      "line 2 of t.train";
  {
    INFO("THREADS in SOLVER");
    const CliRun r = train(edited(unit1(), 25, {"            THREADS  2"}));
    CHECK(r.status == 1);
    CHECK(r.what == refusal("THREADS", 25, workers));
  }
  {
    INFO("THREADS in INNER");
    const CliRun r = train(edited(unit1(), 23,
                                  {"            ALGO     G_MLSL_LDS",
                                   "            INNER",
                                   "                LIB   NLOPT",
                                   "                ALGO  LN_BOBYQA",
                                   "                THREADS  2",
                                   "            ENDINNER"},
                                  1));
    CHECK(r.status == 1);
    CHECK(r.what == refusal("THREADS", 27, workers));
  }
  {
    // A plain fit makes no evaluations, and refuses a WORKERS line
    // directly in FITMODE as it refuses THREADS: the line is left out.
    // Before that fix: THREADS gets the line WORKERS 2, which the run then
    // refuses.
    INFO("THREADS in the SOLVER block and directly in FITMODE of a plain "
         "fit");
    const std::string none = "THREADS is retired, and no stage of this run "
                             "makes evaluations for workers to run; the line "
                             "is left out";
    const CliRun r = train({"CONFIG  ta.arch",
                            "FITMODE",
                            "    THREADS  2",
                            "    DATA",
                            "        DBFILE  ../../data/ta_eos_train.tadahdb",
                            "    ENDDATA",
                            "    STAGE1",
                            "        SOLVER",
                            "            LIB      TADAH",
                            "            ALGO     SVD",
                            "            THREADS  2",
                            "        ENDSOLVER",
                            "    ENDSTAGE1",
                            "ENDFITMODE"});
    CHECK(r.status == 1);
    CHECK(r.what == refusal("THREADS", 3, none) + "\n" +
                        refusal("THREADS", 11, none));
  }
  // The algorithm of the exploration, its line of the number of
  // candidates when one is written, and what the THREADS 3 line gets.
  struct Case {
    std::string lib, algo, count, text;
  };
  const std::string block =
      " in the EXPLORE block of SOLVER, which opens on line 25 of t.train";
  const std::vector<Case> cases = {
      {"TADAH", "ANNEAL_PT", "",
       kWorkers + ", and PARAM REPLICAS gives the number of candidates that "
                  "TADAH:ANNEAL_PT proposes together. Replaced by: the line "
                  "PARAM REPLICAS 3" +
           block},
      {"TADAH", "ANNEAL_PA", "",
       kWorkers + ", and POPULATION gives the number of candidates that "
                  "TADAH:ANNEAL_PA proposes together. Replaced by: the line "
                  "POPULATION 16" +
           block},
      {"DLIB", "GFS", "",
       kWorkers + ", and PARAM EVALS_AT_ONCE gives the number of candidates "
                  "that DLIB:GFS proposes together. Replaced by: the line "
                  "PARAM EVALS_AT_ONCE 3" +
           block},
      {"TADAH", "ANNEAL_PT", "PARAM  REPLICAS 4",
       kWorkers + ", and the PARAM REPLICAS line of this block gives the "
                  "number of candidates that TADAH:ANNEAL_PT proposes "
                  "together; the line is left out"},
      {"ASA", "ASA", "",
       kWorkers + ", and ASA:ASA evaluates each block of its points (PARAM "
                  "Gener_Block) on those workers; the line is left out"},
      {"NLOPT", "GN_DIRECT", "", kWorkers + "; the line is left out"},
  };
  for (const Case &c : cases) {
    INFO("THREADS in EXPLORE of " << c.lib << ":" << c.algo
                                  << (c.count.empty() ? "" : ", ") << c.count);
    std::vector<std::string> explore = {"            EXPLORE",
                                        "                LIB   " + c.lib,
                                        "                ALGO  " + c.algo,
                                        "                MAXEVAL  4"};
    if (!c.count.empty())
      explore.push_back("                " + c.count);
    explore.push_back("                THREADS  3");
    explore.push_back("            ENDEXPLORE");
    const CliRun r = train(edited(unit1(), 25, explore));
    CHECK(r.status == 1);
    CHECK(r.what == refusal("THREADS", c.count.empty() ? 29 : 30, c.text));
  }
}

/* Pins: THREADS 4 beside PARAM REPLICAS AUTO in an EXPLORE block of
 * TADAH:ANNEAL_PT, whose AUTO takes the larger of THREADS and 2, is refused
 * with the line PARAM REPLICAS 4 in place of the two lines, as the writer
 * of a configuration writes them; the block of that line runs a ladder of 4
 * replicas, and the block without the THREADS line a ladder of 2, as no
 * THREADS line stands in a FITMODE block and WORKERS does not give it.
 * Before the fix: the THREADS line is refused with "the PARAM REPLICAS line
 * of this block gives the number of candidates [...]; the line is left
 * out", and the block without it runs a ladder of 2 replicas. */
TEST_CASE("tadah train: THREADS beside PARAM REPLICAS AUTO in an EXPLORE "
          "block is refused with PARAM REPLICAS and the number that AUTO "
          "takes, which runs that ladder",
          "[train][fitmode][retired]") {
  Tutorial t;
  // Lines 25 to 32 of the file: the EXPLORE block in the SOLVER block of
  // stage 2, with @p lines before its ENDEXPLORE line.
  const auto explore = [](const std::vector<std::string> &lines) {
    std::vector<std::string> block = {"            EXPLORE",
                                      "                LIB   TADAH",
                                      "                ALGO  ANNEAL_PT",
                                      "                SEED  1",
                                      "                MAXEVAL  12"};
    for (const std::string &l : lines)
      block.push_back("                " + l);
    block.push_back("            ENDEXPLORE");
    return edited(unit1(), 25, block);
  };
  {
    INFO("PARAM REPLICAS AUTO and THREADS 4");
    const CliRun r = train(explore({"PARAM  REPLICAS AUTO", "THREADS  4"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("THREADS", 31,
                  kWorkers +
                      ", and PARAM REPLICAS gives the number of candidates "
                      "that TADAH:ANNEAL_PT proposes together, which AUTO "
                      "takes from THREADS. Replaced by: the line PARAM "
                      "REPLICAS 4 in the EXPLORE block of SOLVER, which "
                      "opens on line 25 of t.train, in place of the line "
                      "PARAM REPLICAS AUTO"));
  }
  // The ladder of a run: the number after REPLICAS= on the line that the
  // exploration prints as it starts.
  const auto ladder = [](const CliRun &r) {
    const std::string mark = "  REPLICAS=";
    const std::size_t at = r.out.find(mark);
    if (at == std::string::npos)
      return std::string();
    const std::size_t from = at + mark.size();
    return r.out.substr(from, r.out.find(' ', from) - from);
  };
  {
    INFO("the block that the refusal gives: a ladder of 4 replicas");
    const CliRun r = train(explore({"PARAM  REPLICAS 4"}), {});
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
    CHECK(ladder(r) == "4");
  }
  {
    INFO("PARAM REPLICAS AUTO without THREADS, and WORKERS 4: a ladder of "
         "2 replicas");
    const CliRun r = train(
        edited(explore({"PARAM  REPLICAS AUTO"}), 3, {"    WORKERS  4"}), {});
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
    CHECK(ladder(r) == "2");
  }
}

TEST_CASE("tadah train: MAXTIME directly in a stage or in FITMODE is "
          "refused with PC_SCRIPT_TIMEOUT, and no solver stops by it",
          "[train][fitmode][retired]") {
  Tutorial t;
  const std::string text =
      "MAXTIME outside a SOLVER block is retired: the time limit of each "
      "script is PC_SCRIPT_TIMEOUT. Replaced by: the line PC_SCRIPT_TIMEOUT "
      "60 in the OBJECTIVE block of STAGE2, which opens on line 19 of "
      "t.train; MAXTIME in a SOLVER block is the time limit of its solver";
  const std::vector<std::string> in_stage =
      edited(unit1(), 18, {"        MAXTIME  60"});
  {
    INFO("MAXTIME in STAGE2, --dry-run");
    const CliRun r = train(in_stage);
    CHECK(r.status == 1);
    CHECK(r.what == refusal("MAXTIME", 18, text));
  }
  {
    INFO("MAXTIME in STAGE2, a run: refused before a solver starts");
    std::set<std::string> before;
    for (const auto &e : fs::directory_iterator("."))
      before.insert(e.path().filename().string());
    const CliRun r = train(in_stage, {});
    CHECK(r.status == 1);
    CHECK(r.what == refusal("MAXTIME", 18, text));
    std::set<std::string> after;
    for (const auto &e : fs::directory_iterator("."))
      after.insert(e.path().filename().string());
    before.insert({"ta.arch", "t.train"});
    CHECK(after == before);
  }
  {
    INFO("MAXTIME directly in FITMODE");
    const CliRun r = train(edited(unit1(), 4, {"    MAXTIME  60"}));
    CHECK(r.status == 1);
    CHECK(r.what == refusal("MAXTIME", 4, text));
  }
  {
    INFO("MAXTIME in the OBJECTIVE block of STAGE2");
    const CliRun r = train(edited(unit1(), 20, {"            MAXTIME  60"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("MAXTIME", 20,
                  "MAXTIME outside a SOLVER block is retired: the time limit "
                  "of each script is PC_SCRIPT_TIMEOUT. Replaced by: the line "
                  "PC_SCRIPT_TIMEOUT 60 in the OBJECTIVE block of STAGE2, "
                  "which opens on line 18 of t.train; MAXTIME in a SOLVER "
                  "block is the time limit of its solver"));
  }
}

TEST_CASE("tadah train: OPTIM, OPTIM_SCALE, GRAD_STRATEGY and LOG_HP in a "
          "FITMODE block are refused with the lines that replace them",
          "[train][fitmode][retired]") {
  Tutorial t;
  {
    INFO("OPTIM of a parameter and of settings of stage 1");
    const CliRun r = train(edited(unit1(), 18,
                                  {"        OPTIM  CGRID2B (1) 1.5 2.5",
                                   "        OPTIM  ESIGMA (1) 0.5 2",
                                   "        OPTIM  WDBFILE (1) 0.5 2",
                                   "        OPTIM  FIXWEIGHT (2) -1 1",
                                   "        OPTIM  OALGO (2) 1e-9 1e-6"}));
    const std::string head = "OPTIM is retired: a FIT line names what a "
                             "stage fits. Replaced by: the line ";
    const std::string stage = " in STAGE2, which opens on line 15 of t.train";
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("OPTIM", 18, head + "FIT CGRID2B (1) 1.5 2.5" + stage) +
              "\n" +
              refusal("OPTIM", 19,
                      head + "FIT STAGE1.OBJECTIVE.ESIGMA (1) 0.5 2" + stage) +
              "\n" +
              refusal("OPTIM", 20, head + "FIT train.WDBFILE (1) 0.5 2" + stage) +
              "\n" + refusal("OPTIM", 21, head + "FIT WEIGHTS (2) -1 1" + stage) +
              "\n" +
              refusal("OPTIM", 22,
                      head + "FIT STAGE1.SOLVER.RANK_TOL (1) 1e-9 1e-6" +
                          stage));
  }
  {
    INFO("OPTIM_SCALE in STAGE2");
    const CliRun r = train(edited(unit1(), 18, {"        OPTIM_SCALE  LINEAR"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("OPTIM_SCALE", 18,
                  "OPTIM_SCALE is retired. Replaced by: the line SCALE LINEAR "
                  "in the SOLVER block of STAGE2, which opens on line 22 of "
                  "t.train"));
  }
  {
    INFO("GRAD_STRATEGY in EXPLORE");
    const CliRun r = train(edited(unit1(), 25,
                                  {"            EXPLORE",
                                   "                LIB   NLOPT",
                                   "                ALGO  GN_DIRECT",
                                   "                MAXEVAL  4",
                                   "                GRAD_STRATEGY  FD",
                                   "            ENDEXPLORE"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("GRAD_STRATEGY", 29,
                  "GRAD_STRATEGY is retired. Replaced by: the line GRADIENT "
                  "FD in the EXPLORE block of SOLVER, which opens on line 25 "
                  "of t.train"));
  }
  {
    INFO("OPTIM WDBFILE in a stage 1 without a TRAINING line");
    const CliRun r = train(edited(edited(unit1(), 18,
                                         {"        OPTIM  WDBFILE (1) 0.5 2"}),
                                  13, {}, 1));
    CHECK(r.status == 1);
    CHECK(r.what.find(refusal(
              "OPTIM", 17,
              "OPTIM is retired: a FIT line names what a stage fits. "
              "Replaced by: the line FIT ID.WDBFILE (1) 0.5 2 in STAGE2, "
              "which opens on line 14 of t.train, ID the ID of the DATA "
              "block of the training data")) != std::string::npos);
  }
  {
    INFO("GRAD_STRATEGY and LOG_HP in SOLVER");
    const CliRun r = train(edited(unit1(), 25,
                                  {"            GRAD_STRATEGY  FD",
                                   "            LOG_HP  1"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("GRAD_STRATEGY", 25,
                  "GRAD_STRATEGY is retired. Replaced by: the line GRADIENT "
                  "FD in the SOLVER block of STAGE2, which opens on line 21 "
                  "of t.train") +
              "\n" +
              refusal("LOG_HP", 26,
                      "LOG_HP is retired. Replaced by: the line LOG_ABOVE 1 "
                      "in the SOLVER block of STAGE2, which opens on line 21 "
                      "of t.train"));
  }
}

TEST_CASE("tadah train: an OPTIMIZER block is refused with SOLVER and its "
          "lines are read as those of the SOLVER block; a STRATEGY block, "
          "TYPE and a REFINE block are refused once each",
          "[train][fitmode][retired]") {
  Tutorial t;
  const std::string strategy =
      "a STRATEGY block is retired: STRATEGY names the arrangement of the "
      "stages, directly in FITMODE. Replaced by: the lines of the block but "
      "TYPE, directly in the SOLVER block that holds it";
  {
    INFO("OPTIMIZER in STAGE2, with THREADS and a STRATEGY block");
    const CliRun r = train(edited(unit1(), 21,
                                  {"        OPTIMIZER",
                                   "            LIB      NLOPT",
                                   "            ALGO     LN_BOBYQA",
                                   "            MAXEVAL  5",
                                   "            THREADS  2",
                                   "            STRATEGY",
                                   "                TYPE      MULTISTART",
                                   "                N_STARTS  2",
                                   "            ENDSTRATEGY",
                                   "        ENDOPTIMIZER"},
                                  5));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("OPTIMIZER", 21,
                  "OPTIMIZER is retired: the solver of a stage is its SOLVER "
                  "block, which takes the lines of this block. Replaced by: "
                  "SOLVER on this line and ENDSOLVER on line 30 of t.train") +
              "\n" +
              refusal("THREADS", 25,
                      "THREADS is retired: the number of workers of a run is "
                      "a run setting. Replaced by: the line WORKERS 2 "
                      "directly in FITMODE, which opens on line 2 of "
                      "t.train") +
              "\n" +
              refusal("STRATEGY", 26,
                      strategy + "; there N_STARTS with an INIT block runs "
                                 "several starts"));
  }
  {
    INFO("OPTIMIZER directly in FITMODE");
    const CliRun r = train(edited(unit1(), 4,
                                  {"    OPTIMIZER", "        LIB  NLOPT",
                                   "    ENDOPTIMIZER"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("OPTIMIZER", 4,
                  "OPTIMIZER is retired: the solver of a stage is its SOLVER "
                  "block, which takes the lines of this block. Replaced by: "
                  "the lines SOLVER, the lines of this block, ENDSOLVER in "
                  "STAGE2, which opens on line 18 of t.train"));
  }
  {
    INFO("a STRATEGY block of TYPE PRESTAGE in SOLVER, with EXPLORE and "
         "REFINE blocks");
    const CliRun r = train(edited(unit1(), 25,
                                  {"            STRATEGY",
                                   "                TYPE  PRESTAGE",
                                   "                EXPLORE",
                                   "                    LIB      TADAH",
                                   "                    ALGO     RANDOM",
                                   "                    MAXEVAL  3",
                                   "                ENDEXPLORE",
                                   "                REFINE",
                                   "                    MAXEVAL  4",
                                   "                ENDREFINE",
                                   "            ENDSTRATEGY"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("STRATEGY", 25,
                  strategy + "; there an EXPLORE block runs the exploration "
                             "first, and the lines of a REFINE block take "
                             "the place of those of their keys"));
  }
  {
    INFO("TYPE in SOLVER");
    const std::string head =
        "TYPE is retired: a SOLVER block runs several starts by N_STARTS "
        "with an INIT block, and an exploration first by an EXPLORE block";
    const std::vector<std::pair<std::string, std::string>> types = {
        {"PLAIN", head + "; the line is left out"},
        {"MULTISTART",
         head + ". Replaced by: the line N_STARTS with the number of starts "
                "and an INIT block of their starting points, in the SOLVER "
                "block"},
        {"PRESTAGE", head + ". Replaced by: an EXPLORE block of the "
                            "exploration in the SOLVER block"}};
    for (const auto &type : types) {
      INFO("TYPE " << type.first);
      const CliRun r =
          train(edited(unit1(), 25, {"            TYPE  " + type.first}));
      CHECK(r.status == 1);
      CHECK(r.what == refusal("TYPE", 25, type.second));
    }
  }
  {
    INFO("STRATEGY of a value in SOLVER, a line of the key of FITMODE");
    const CliRun r = train(edited(unit1(), 25, {"            STRATEGY  NFP"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("STRATEGY", 25,
                  "STRATEGY names the arrangement of the stages, written as "
                  "the line STRATEGY NFP directly in FITMODE, which opens on "
                  "line 2 of t.train"));
  }
  {
    INFO("OPTIMIZER of a value in STAGE2");
    const CliRun r = train(edited(unit1(), 18, {"        OPTIMIZER  x"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("OPTIMIZER", 18,
                  "OPTIMIZER is retired: the solver of a stage is its SOLVER "
                  "block. Replaced by: the lines SOLVER, the lines of the "
                  "solver, ENDSOLVER in STAGE2, which opens on line 15 of "
                  "t.train"));
  }
  {
    INFO("a STRATEGY line in RESTART");
    const CliRun r = train(edited(unit1(), 25,
                                  {"            RESTART",
                                   "                AFTER_STAGNATION  3",
                                   "                STRATEGY  RANDOM 2",
                                   "            ENDRESTART"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("STRATEGY", 27,
                  "STRATEGY in a RESTART block is retired. Replaced by: the "
                  "line METHOD RANDOM 2 in the RESTART block of SOLVER, which "
                  "opens on line 25 of t.train"));
  }
  {
    INFO("a STRATEGY line in INIT, a REFINE block in SOLVER");
    const CliRun r = train(edited(unit1(), 25,
                                  {"            INIT",
                                   "                STRATEGY  RANDOM 2",
                                   "            ENDINIT",
                                   "            REFINE",
                                   "                MAXEVAL  3",
                                   "            ENDREFINE"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("STRATEGY", 26,
                  "STRATEGY in an INIT block is retired. Replaced by: the "
                  "line METHOD RANDOM 2 in the INIT block of SOLVER, which "
                  "opens on line 25 of t.train") +
              "\n" +
              refusal("REFINE", 28,
                      "a REFINE block is retired: after an EXPLORE block, "
                      "the lines of the SOLVER block run the refinement. "
                      "Replaced by: the lines of the block directly in the "
                      "SOLVER block that holds it, in place of those of "
                      "their keys there"));
  }
}

/* The names of the table of removed names of a target file, written inside
 * a FITMODE block where a target file had them: each is refused once, at
 * its line, with what replaces it there, or that it is left out.
 *  - lines of the optimiser, in the SOLVER block: N_STARTS, BUDGET_PER_START
 *    and an EXPLORE block in the SOLVER block, lines of its INIT, NOISE and
 *    RESTART blocks; MULTISTART_PARALLEL and PARALLEL are left out;
 *  - the same names in the blocks of today's target file (INIT, RESTART,
 *    NOISE, EXPLORE), and PC_SRMSE in OBJECTIVE or directly in a stage:
 *    PC_SRMSE_GPA in the OBJECTIVE block, with its scale;
 *  - the blocks LOCAL and PRESTAGE: INNER and EXPLORE, the lines inside
 *    them not read; ENDLOCAL and ENDPRESTAGE, which closed them, close no
 *    INNER or EXPLORE block.
 * Before the fix: each line is refused as an unknown key, with the closest
 * key of its block; the lines of a LOCAL or PRESTAGE block are each refused
 * as lines of the SOLVER block around it, and ENDLOCAL after INNER, or
 * ENDPRESTAGE after EXPLORE, leaves that block open to ENDSOLVER. A
 * PRESTAGE line without its ENDPRESTAGE is refused at its line as the
 * retired block it is. Before that fix: it was refused as "Mismatched
 * ENDSOLVER on line 26 of t.train; expected ENDPRESTAGE". */
TEST_CASE("tadah train: the names that the grammar of a target file has "
          "removed are refused in a FITMODE block once each, with what "
          "replaces them",
          "[train][fitmode][retired]") {
  Tutorial t;
  const std::string solver =
      " in the SOLVER block of STAGE2, which opens on line 21 of t.train";
  const std::string inside =
      " inside the SOLVER block of STAGE2, which opens on line 21 of t.train";
  const std::string config =
      " is retired: the values of the configuration for what a stage fits "
      "are a starting point only by the line METHOD CONFIG of an INIT block";
  const std::string explore =
      " is retired: a SOLVER block runs an exploration first by an EXPLORE "
      "block";
  const std::string parallel =
      " is retired: the starts of a SOLVER block run one after another";
  const std::string workers =
      ", and the number of workers of a run is the line WORKERS directly in "
      "FITMODE; the line is left out";
  // The line in the SOLVER block, and the text of its refusal.
  const std::vector<std::pair<std::string, std::string>> lines = {
      {"MULTISTART  4",
       "MULTISTART is retired: a SOLVER block runs several starts by "
       "N_STARTS with an INIT block of their starting points. Replaced by: "
       "the line N_STARTS 4" +
           solver},
      {"MULTISTART_PARALLEL  2", "MULTISTART_PARALLEL" + parallel + workers},
      {"PARALLEL  2", "PARALLEL" + parallel + workers},
      {"MULTISTART_BUDGET_PER_START  50",
       "MULTISTART_BUDGET_PER_START is retired. Replaced by: the line "
       "BUDGET_PER_START 50" +
           solver},
      {"STAGE_GLOBAL  true",
       "STAGE_GLOBAL" + explore +
           ". Replaced by: the lines EXPLORE, the lines of the exploration, "
           "ENDEXPLORE" +
           solver},
      {"STAGE_GLOBAL  false",
       "STAGE_GLOBAL" + explore + "; the line is left out"},
      {"RESTART_AFTER_STAGNATION  20",
       "RESTART_AFTER_STAGNATION is retired. Replaced by: the lines RESTART, "
       "AFTER_STAGNATION 20, ENDRESTART" +
           inside},
      {"RESTART_MAX  3",
       "RESTART_MAX is retired. Replaced by: the lines RESTART, MAX 3, "
       "ENDRESTART" +
           inside},
      {"RESTART_INIT_STRATEGY  RANDOM 2",
       "RESTART_INIT_STRATEGY is retired. Replaced by: the lines RESTART, "
       "METHOD RANDOM 2, ENDRESTART" +
           inside},
      {"INIT_STRATEGY  LHS 4",
       "INIT_STRATEGY is retired. Replaced by: the lines INIT, METHOD LHS 4, "
       "ENDINIT" +
           inside},
      {"INIT_K  4",
       "INIT_K is retired. Replaced by: the lines INIT, K_TOTAL 4, ENDINIT" +
           inside},
      {"INIT_SEED  1",
       "INIT_SEED is retired. Replaced by: the lines INIT, SEED 1, ENDINIT" +
           inside},
      {"INIT_INCLUDE_CONFIG  true",
       "INIT_INCLUDE_CONFIG" + config +
           ". Replaced by: the lines INIT, METHOD CONFIG, ENDINIT" + inside},
      {"INCLUDE_CONFIG  true",
       "INCLUDE_CONFIG" + config +
           ". Replaced by: the lines INIT, METHOD CONFIG, ENDINIT" + inside},
      {"NOISE_AUTO  true",
       "NOISE_AUTO is retired. Replaced by: the lines NOISE, AUTO true, "
       "ENDNOISE" +
           inside},
      {"NOISE_CALIBRATION  5",
       "NOISE_CALIBRATION is retired. Replaced by: the lines NOISE, "
       "CALIBRATION 5, ENDNOISE" +
           inside},
  };
  for (const auto &line : lines) {
    INFO(line.first << " in SOLVER");
    const CliRun r = train(edited(unit1(), 25, {"            " + line.first}));
    CHECK(r.status == 1);
    CHECK(r.what == refusal(line.first.substr(0, line.first.find(' ')), 25,
                            line.second));
  }

  // The block that holds the line, its lines before it, and the text of
  // the refusal of the line, at line 27.
  struct InBlock {
    std::string block, before, line, text;
  };
  const std::vector<InBlock> blocks = {
      {"INIT", "METHOD  LHS 2", "INIT_K  4",
       "INIT_K is retired. Replaced by: the line K_TOTAL 4 in the INIT block "
       "of SOLVER, which opens on line 25 of t.train"},
      {"INIT", "METHOD  LHS 2", "INCLUDE_CONFIG  true",
       "INCLUDE_CONFIG" + config +
           ". Replaced by: the line METHOD CONFIG in the INIT block of "
           "SOLVER, which opens on line 25 of t.train"},
      {"INIT", "METHOD  LHS 2", "INCLUDE_CONFIG  false",
       "INCLUDE_CONFIG" + config + "; the line is left out"},
      {"RESTART", "AFTER_STAGNATION  3", "RESTART_INIT_STRATEGY  RANDOM 2",
       "RESTART_INIT_STRATEGY is retired. Replaced by: the line METHOD "
       "RANDOM 2 in the RESTART block of SOLVER, which opens on line 25 of "
       "t.train"},
      {"NOISE", "AUTO  true", "NOISE_CALIBRATION  5",
       "NOISE_CALIBRATION is retired. Replaced by: the line CALIBRATION 5 in "
       "the NOISE block of SOLVER, which opens on line 25 of t.train"},
      {"EXPLORE", "LIB  TADAH", "INIT_SEED  3",
       "INIT_SEED is retired. Replaced by: the lines INIT, SEED 3, ENDINIT "
       "inside the EXPLORE block of SOLVER, which opens on line 25 of "
       "t.train"},
  };
  for (const InBlock &b : blocks) {
    INFO(b.line << " in " << b.block);
    std::vector<std::string> add = {"            " + b.block,
                                    "                " + b.before,
                                    "                " + b.line};
    if (b.block == "EXPLORE")
      add.insert(add.end(), {"                ALGO  RANDOM",
                             "                MAXEVAL  3"});
    add.push_back("            END" + b.block);
    const CliRun r = train(edited(unit1(), 25, add));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal(b.line.substr(0, b.line.find(' ')), 27, b.text));
  }

  {
    INFO("PC_SRMSE in OBJECTIVE and directly in STAGE2");
    const std::string text =
        "PC_SRMSE is retired: PC_SRMSE_GPA is the root mean square of the "
        "nine entries of each residual stress tensor in GPa, about 160.2 "
        "times PC_SRMSE. Replaced by: the line PC_SRMSE_GPA in the OBJECTIVE "
        "block of STAGE2, which opens on line 19 of t.train, with a target "
        "and a --skip-above cap about 160.2 times those of PC_SRMSE, and "
        "under LOSS L2 a loss-term weight about 25 670 times smaller";
    const CliRun r = train(edited(unit1(), 18,
                                  {"        PC_SRMSE  0.001 1",
                                   "        OBJECTIVE",
                                   "            PC_ERMSE  0 1",
                                   "            PC_SRMSE  0.001 1"},
                                  2));
    CHECK(r.status == 1);
    CHECK(r.what == refusal("PC_SRMSE", 18, text) + "\n" +
                        refusal("PC_SRMSE", 21, text));
  }

  {
    INFO("a LOCAL block in SOLVER");
    const CliRun r = train(edited(unit1(), 23,
                                  {"            ALGO     G_MLSL_LDS",
                                   "            LOCAL",
                                   "                LIB   NLOPT",
                                   "                ALGO  LN_BOBYQA",
                                   "            ENDLOCAL"},
                                  1));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("LOCAL", 24,
                  "LOCAL is retired: the local solver of an NLopt MLSL or "
                  "AUGLAG algorithm is its INNER block, which takes the "
                  "lines of this block. Replaced by: INNER on this line and "
                  "ENDINNER on line 27 of t.train"));
  }
  {
    INFO("a LOCAL block directly in STAGE2");
    const CliRun r = train(edited(unit1(), 18,
                                  {"        LOCAL",
                                   "            LIB   NLOPT",
                                   "            ALGO  LN_BOBYQA",
                                   "        ENDLOCAL"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("LOCAL", 18,
                  "LOCAL is retired: the local solver of an NLopt MLSL or "
                  "AUGLAG algorithm is its INNER block, which takes the "
                  "lines of this block. Replaced by: the lines INNER, the "
                  "lines of this block, ENDINNER in the SOLVER block of "
                  "STAGE2, which opens on line 25 of t.train"));
  }
  {
    INFO("ENDLOCAL after INNER");
    const CliRun r = train(edited(unit1(), 23,
                                  {"            ALGO     G_MLSL_LDS",
                                   "            INNER",
                                   "                LIB   NLOPT",
                                   "                ALGO  LN_BOBYQA",
                                   "            ENDLOCAL"},
                                  1));
    CHECK(r.status == 1);
    CHECK(r.what ==
          "Mismatched ENDLOCAL on line 27 of t.train; expected ENDINNER");
  }
  {
    INFO("a PRESTAGE block in SOLVER");
    const CliRun r = train(edited(unit1(), 25,
                                  {"            PRESTAGE",
                                   "                LIB      TADAH",
                                   "                ALGO     RANDOM",
                                   "                MAXEVAL  3",
                                   "            ENDPRESTAGE"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("PRESTAGE", 25,
                  "PRESTAGE" + explore +
                      ". Replaced by: the lines EXPLORE, the lines of the "
                      "exploration, ENDEXPLORE" +
                      solver));
  }
  for (const char *name : {"a PRESTAGE line alone in SOLVER",
                           "a PRESTAGE block in SOLVER without ENDPRESTAGE"}) {
    INFO(name);
    std::vector<std::string> lines{"            PRESTAGE"};
    if (std::string(name).find("block") != std::string::npos)
      lines.insert(lines.end(), {"                LIB      TADAH",
                                 "                ALGO     RANDOM",
                                 "                MAXEVAL  3"});
    const CliRun r = train(edited(unit1(), 25, lines));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("PRESTAGE", 25,
                  "PRESTAGE" + explore +
                      ". Replaced by: the lines EXPLORE, the lines of the "
                      "exploration, ENDEXPLORE" +
                      solver));
  }
  {
    INFO("ENDPRESTAGE after EXPLORE");
    const CliRun r = train(edited(unit1(), 25,
                                  {"            EXPLORE",
                                   "                LIB      TADAH",
                                   "                ALGO     RANDOM",
                                   "                MAXEVAL  3",
                                   "            ENDPRESTAGE"}));
    CHECK(r.status == 1);
    CHECK(r.what ==
          "Mismatched ENDPRESTAGE on line 29 of t.train; expected ENDEXPLORE");
  }
  {
    INFO("an OPTIMIZER block of a target file with MULTISTART and a LOCAL "
         "block, in STAGE2");
    const CliRun r = train(edited(unit1(), 21,
                                  {"        OPTIMIZER",
                                   "            LIB      NLOPT",
                                   "            ALGO     G_MLSL_LDS",
                                   "            MAXEVAL  5",
                                   "            MULTISTART  2",
                                   "            LOCAL",
                                   "                LIB   NLOPT",
                                   "                ALGO  LN_BOBYQA",
                                   "            ENDLOCAL",
                                   "        ENDOPTIMIZER"},
                                  5));
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("OPTIMIZER", 21,
                  "OPTIMIZER is retired: the solver of a stage is its SOLVER "
                  "block, which takes the lines of this block. Replaced by: "
                  "SOLVER on this line and ENDSOLVER on line 30 of t.train") +
              "\n" +
              refusal("MULTISTART", 25,
                      "MULTISTART is retired: a SOLVER block runs several "
                      "starts by N_STARTS with an INIT block of their "
                      "starting points. Replaced by: the lines SOLVER, "
                      "N_STARTS 2, ENDSOLVER inside STAGE2, which opens on "
                      "line 15 of t.train") +
              "\n" +
              refusal("LOCAL", 26,
                      "LOCAL is retired: the local solver of an NLopt MLSL "
                      "or AUGLAG algorithm is its INNER block, which takes "
                      "the lines of this block. Replaced by: INNER on this "
                      "line and ENDINNER on line 29 of t.train"));
  }
  {
    // A plain fit makes no evaluations, and refuses a WORKERS line.
    INFO("PARALLEL in the SOLVER block of a plain fit");
    const CliRun r = train({"CONFIG  ta.arch",
                            "FITMODE",
                            "    DATA",
                            "        DBFILE  ../../data/ta_eos_train.tadahdb",
                            "    ENDDATA",
                            "    STAGE1",
                            "        SOLVER",
                            "            LIB       TADAH",
                            "            ALGO      SVD",
                            "            PARALLEL  2",
                            "        ENDSOLVER",
                            "    ENDSTAGE1",
                            "ENDFITMODE"});
    CHECK(r.status == 1);
    CHECK(r.what ==
          refusal("PARALLEL", 10, "PARALLEL" + parallel +
                                      "; the line is left out"));
  }
}

#endif  // TADAH_ENABLE_SOLVERS
