// SPDX-License-Identifier: LGPL-2.1-or-later
// The end of a run of tadah train: a nested fit says, after its solver's own
// stop line and before the balance table of its potential, why the solver
// of stage 2 stopped -- "converged" apart from "stopped at" a limit -- and
// names each value that stage 2 fitted that lies at or near a bound (at
// it when it reads as the bound, else near it, with its distance), as its
// FIT line names it, whatever the order of the list of a FIX line. At -v 0 it
// prints none of it, and a plain fit, whose solver is closed-form, prints no
// such line.
// Before the change: the run ends with the stop line of its solver and the
// balance table; why the solver stopped and a value at a bound are in the
// journal alone. Before the fix of the order: FIX WEIGHTS (9,3) and FIT
// WEIGHTS (3,9) named coefficient 3 at a bound WEIGHTS (9). Before the
// distance: a value 0.3 % of the width of its bounds below its upper bound was
// said to lie at it.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>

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

#ifdef TADAH_ENABLE_SOLVERS

namespace {

namespace fs = std::filesystem;

/* The datasets of tutorial unit 1 in data/ of a scratch directory, and a
 * working directory run/ beside it, where the configurations name the data
 * as ../data/. Restored and removed on exit. */
struct Unit1 {
  fs::path root, old;
  Unit1()
      : root(fs::temp_directory_path() /
             ("tadah_train_end_report_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    fs::create_directories(root / "run");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    fs::current_path(root / "run");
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
 * standard output and error in files beside it. */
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

std::vector<std::string> lines_of(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string l; std::getline(in, l);)
    out.push_back(l);
  return out;
}

/* The lines of @p out from the first that starts with "Stage 2: " to the
 * header of the balance table of the best potential, which ends them. */
std::vector<std::string> end_lines(const std::string &out) {
  const std::vector<std::string> all = lines_of(out);
  std::vector<std::string> end;
  bool in = false;
  for (const std::string &l : all) {
    in = in || l.rfind("Stage 2: ", 0) == 0;
    if (!in)
      continue;
    end.push_back(l);
    if (l == "[stage 2] pot_nfp.tadah:")
      break;
  }
  return end;
}

/* The architecture of unit 1, with the cutoff @p rcut. */
std::string arch(const std::string &rcut = "5.3") {
  return std::string("INIT2B     true\n") + "TYPE2B     D2_Blip5 9 9 Ta Ta\n" +
         "RCTYPE2B   Cut_PT\n" + "RCUT2B     " + rcut + "\n" +
         "CGRID2B    LIN 9 2.0 4.0\n" + "SGRID2B    LIN 9 2.25 2.25\n" +
         "MODEL      M_BLR BF_Linear\n";
}

/* The nested fit of unit 1 as one configuration, CONFIG ta.arch and a
 * FITMODE block whose stage 2 has @p fit for its FIT line and the lines
 * @p solver in its SOLVER block, and whose stage 1 has the lines @p stage1
 * after its TRAINING line. Its lines are joined from parts, so that no
 * literal of this file reads as a target file. */
std::string nested(const std::string &fit, const std::string &solver,
                   const std::string &stage1 = "") {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
         "    STRATEGY  NFP\n" + "    DATA\n" + "        ID      train\n" +
         "        DBFILE  ../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n" +
         "    DATA\n" + "        ID      val\n" +
         "        DBFILE  ../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n" +
         "    STAGE1\n" + "        TRAINING  train\n" + stage1 +
         "    ENDSTAGE1\n" +
         "    STAGE2\n" + "        VALIDATION  val\n" + "        FIT  " + fit +
         "\n" + "        OBJECTIVE\n" + "            PC_ERMSE  0 1\n" +
         "        ENDOBJECTIVE\n" + "        SOLVER\n" + solver +
         "        ENDSOLVER\n" + "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* Runs tadah train -c nested.train @p options on @p config, with ta.arch
 * the architecture @p architecture, in the working directory, and requires
 * status 0. */
CliRun train(const std::string &config,
             const std::vector<std::string> &options = {},
             const std::string &architecture = arch()) {
  write("ta.arch", architecture);
  write("nested.train", config);
  std::vector<std::string> args{"tadah", "train", "-c", "nested.train"};
  args.insert(args.end(), options.begin(), options.end());
  const CliRun r = run_tadah(args);
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  return r;
}

}  // namespace

TEST_CASE("tadah train: a nested fit whose solver converges says so at its "
          "end and names the fitted value that lies at its upper bound",
          "[TadahCLI][fitmode][nfp]") {
  Unit1 dir;
  // The loss of unit 1 falls from RCUT2B 4.6 to its minimum near 4.76:
  // from 4.65 LN_COBYLA ends on its tolerance at the upper bound 4.7.
  const CliRun r =
      train(nested("RCUT2B (1) 4.6 4.7",
                   std::string("            LIB       NLOPT\n") +
                       "            ALGO      LN_COBYLA\n" +
                       "            XTOL_REL  1e-3\n" +
                       "            MAXEVAL   60\n"),
            {}, arch("4.65"));
  INFO(r.out);
  const std::vector<std::string> end = end_lines(r.out);
  CHECK(end == std::vector<std::string>{
                   "Stage 2: the solver converged (XTOL_REACHED -- parameter "
                   "tolerance converged)",
                   "Stage 2: RCUT2B (1) 4.7 lies at its upper bound 4.7",
                   "[stage 2] pot_nfp.tadah:"});
  // The lines come after the solver's own stop line, and the balance table
  // follows them.
  REQUIRE_FALSE(end.empty());
  const std::vector<std::string> out = lines_of(r.out);
  const auto at = std::find(out.begin(), out.end(), end.front());
  REQUIRE(at != out.end());
  REQUIRE(at != out.begin());
  CHECK((at - 1)->rfind("[stage 2] NLopt finished: XTOL_REACHED", 0) == 0);
  REQUIRE(at + 3 < out.end());
  CHECK((at + 3)->rfind("Fit balance: ", 0) == 0);
}

TEST_CASE("tadah train: a fitted value that ends near a bound, not at it, "
          "is said to lie near it, with its distance",
          "[TadahCLI][fitmode][nfp]") {
  Unit1 dir;
  // The run above with the bounds 4.0 and 4.763: LN_COBYLA ends on its
  // tolerance at the minimum near 4.758, a short way below the upper one,
  // within 2 % of the width of the bounds.
  const CliRun r =
      train(nested("RCUT2B (1) 4.0 4.763",
                   std::string("            LIB       NLOPT\n") +
                       "            ALGO      LN_COBYLA\n" +
                       "            XTOL_REL  1e-3\n" +
                       "            MAXEVAL   60\n"),
            {}, arch("4.65"));
  INFO(r.out);
  const std::vector<std::string> end = end_lines(r.out);
  REQUIRE(end.size() == 3);
  CHECK(end[0] == "Stage 2: the solver converged (XTOL_REACHED -- parameter "
                  "tolerance converged)");
  // The value and its distance are those of the run; the words are not.
  const std::string head = "Stage 2: RCUT2B (1) ";
  const std::string tail = " lies near its upper bound 4.763 (";
  const std::string rest = " % of the width of its bounds away)";
  REQUIRE(end[1].rfind(head, 0) == 0);
  const std::size_t at = end[1].find(tail);
  REQUIRE(at != std::string::npos);
  CHECK(end[1].size() > rest.size());
  CHECK(end[1].compare(end[1].size() - rest.size(), rest.size(), rest) == 0);
  const double value = std::stod(end[1].substr(head.size(), at - head.size()));
  CHECK(value > 4.763 - 0.02 * (4.763 - 4.0));
  CHECK(value < 4.763);
  const double share = std::stod(end[1].substr(at + tail.size()));
  CHECK(share > 0.0);
  CHECK(share <= 2.0);
  // The share is that of the printed value: its distance from the bound
  // over the width of the bounds, to the two digits that the line gives.
  CHECK(share == Approx(100.0 * (4.763 - value) / (4.763 - 4.0)).margin(0.01));
  CHECK(end[2] == "[stage 2] pot_nfp.tadah:");
}

TEST_CASE("tadah train: a nested fit whose solver spends its MAXEVAL says "
          "that it stopped at MAXEVAL, at -v 0 not, and a plain fit has no "
          "such line",
          "[TadahCLI][fitmode][nfp]") {
  Unit1 dir;
  const std::string config =
      nested("RCUT2B (1) 4.0 6.5", std::string("            LIB    TADAH\n") +
                                       "            ALGO   GRID\n" +
                                       "            PARAM  GRID_POINTS 11\n" +
                                       "            MAXEVAL  3\n");
  SECTION("VERBOSE 1") {
    const CliRun r = train(config);
    INFO(r.out);
    // The best of the three evaluations is the start, 5.3, at no bound.
    CHECK(end_lines(r.out) ==
          std::vector<std::string>{"Stage 2: the solver stopped at MAXEVAL "
                                   "(TADAH:GRID: MAXEVAL reached)",
                                   "[stage 2] pot_nfp.tadah:"});
  }
  SECTION("VERBOSE 0") {
    const CliRun r = train(config, {"-v", "0"});
    CHECK(r.out.find("Stage 2") == std::string::npos);
  }
  SECTION("a plain fit") {
    write("ta.arch", arch());
    write("plain.train",
          std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
              "    STRATEGY  SINGLE\n" + "    DATA\n" +
              "        DBFILE  ../data/ta_eos_train.tadahdb\n" +
              "    ENDDATA\n" + "ENDFITMODE\n");
    const CliRun r =
        run_tadah({"tadah", "train", "-c", "plain.train", "-o", "fit.tadah"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    CHECK(r.out.find("Fit balance: ") != std::string::npos);
    CHECK(r.out.find("the solver") == std::string::npos);
  }
}

TEST_CASE("tadah train: a coefficient at a bound is named by its index as "
          "the FIT line writes it, whatever the order of the FIX list",
          "[TadahCLI][fitmode][nfp]") {
  Unit1 dir;
  // Stage 1 holds coefficient 9 at 0.5 and 3 at 0.1, in that order; stage
  // 2 fits both between 0.1 and 0.9, and its one evaluation, the start,
  // has coefficient 3 at the lower bound.
  const CliRun r =
      train(nested("WEIGHTS (3,9) 0.1 0.9",
                   std::string("            LIB    TADAH\n") +
                       "            ALGO   GRID\n" +
                       "            PARAM  GRID_POINTS 3\n" +
                       "            MAXEVAL  1\n",
                   "        FIX  WEIGHTS (9,3) 0.5 0.1\n"));
  INFO(r.out);
  CHECK(end_lines(r.out) ==
        std::vector<std::string>{"Stage 2: the solver stopped at MAXEVAL "
                                 "(TADAH:GRID: MAXEVAL reached)",
                                 "Stage 2: WEIGHTS (3) 0.1 lies at its lower "
                                 "bound 0.1",
                                 "[stage 2] pot_nfp.tadah:"});
}

#endif  // TADAH_ENABLE_SOLVERS
