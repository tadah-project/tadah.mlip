// SPDX-License-Identifier: LGPL-2.1-or-later
// The potential of a nested fit of tadah train: OUTFILE, pot_nfp.tadah by
// default or the file of -o or of a line OUTFILE in FITMODE. The run
// removes no earlier file at its start: it draws an identity, which every
// potential it publishes carries in its line HPO_SOURCE_RUN, and its first
// potential replaces a file of another run, whatever that file's loss, in
// one step; a run stopped before its first potential, or one whose
// evaluations give no usable loss, leaves the earlier file as it was, and
// prints no balance table of it. The start report says when the output
// exists. A METHOD WARM line that reads the output is refused, as a run
// whose output is a file that it reads, and an output in a directory that
// does not exist as a plain fit refuses it.
// Before the change: the run writes best_pot.tadah, which it removes before
// its first evaluation, refuses -o and the line OUTFILE, and warns about a
// METHOD WARM line of best_pot.tadah.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/signal_handler.h>

#include <algorithm>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif

#ifdef TADAH_ENABLE_SOLVERS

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
             ("tadah_train_nfp_output_" + std::to_string(::getpid()))),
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

/* The nested fit of unit 1 with 3 grid points: CONFIG ta.arch and a
 * FITMODE block with @p run directly in FITMODE after its STRATEGY line
 * (line 4 on), @p loss in the OBJECTIVE of stage 2, @p solver as its
 * SOLVER block and @p fit as its FIT lines. Its lines are joined from
 * parts, so that no literal of this file reads as a target file. */
std::string nested(const std::string &run = "",
                   const std::string &loss = "            PC_ERMSE  0 1\n",
                   const std::string &solver =
                       std::string("            LIB    TADAH\n") +
                       "            ALGO   GRID\n" +
                       "            PARAM  GRID_POINTS 3\n",
                   const std::string &fit = "        FIT  RCUT2B (1) 4.0 6.5\n") {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
         "    STRATEGY  NFP\n" + run + "    DATA\n" +
         "        ID      train\n" +
         "        DBFILE  ../data/ta_eos_train.tadahdb\n" + "    ENDDATA\n" +
         "    DATA\n" + "        ID      val\n" +
         "        DBFILE  ../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n" +
         "    STAGE1\n" + "        TRAINING  train\n" + "    ENDSTAGE1\n" +
         "    STAGE2\n" + "        VALIDATION  val\n" + fit +
         "        OBJECTIVE\n" + loss + "        ENDOBJECTIVE\n" +
         "        SOLVER\n" + solver + "        ENDSOLVER\n" +
         "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* The names of the files and directories under the working directory, each
 * as its path from there. */
std::vector<std::string> names_under_here() {
  std::vector<std::string> out;
  const fs::path here = fs::current_path();
  for (const auto &e : fs::recursive_directory_iterator(here))
    out.push_back(fs::relative(e.path(), here).string());
  std::sort(out.begin(), out.end());
  return out;
}

/* Checks that the working directory holds each name of @p expected (a path
 * from there) and that no name under it holds "hpo", in any case. */
void check_names(const std::vector<std::string> &expected) {
  const std::vector<std::string> names = names_under_here();
  std::string all;
  for (const std::string &n : names)
    all += n + "\n";
  INFO("the names under the working directory:\n" + all);
  for (const std::string &n : expected) {
    INFO(n);
    CHECK(std::find(names.begin(), names.end(), n) != names.end());
  }
  for (std::string n : names) {
    std::transform(n.begin(), n.end(), n.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    INFO(n);
    CHECK(n.find("hpo") == std::string::npos);
  }
}

/* The value of the line `# <name> <value>` of the potential @p text, ""
 * without one. */
std::string header(const std::string &text, const std::string &name) {
  std::smatch m;
  if (!std::regex_search(text, m, std::regex("(^|\n)# " + name + " (\\S+)\n")))
    return std::string();
  return m[2];
}

/* The names of the files in the working directory. */
std::vector<std::string> files_here() {
  std::vector<std::string> out;
  for (const auto &e : fs::directory_iterator(fs::current_path()))
    out.push_back(e.path().filename().string());
  std::sort(out.begin(), out.end());
  return out;
}

/* An earlier potential at pot_nfp.tadah: that of a first run of
 * nested(), with its loss lowered to 1e-30, below every loss a run gives,
 * and its identity changed. Returns its text. */
std::string earlier_lower_potential() {
  const CliRun first =
      run_tadah({"tadah", "train", "-c", "nested.train", "-v", "0"});
  INFO(first.what + first.err);
  REQUIRE(first.status == 0);
  std::string text = slurp("pot_nfp.tadah");
  const std::string loss = header(text, "HPO_BEST_LOSS");
  const std::string run = header(text, "HPO_SOURCE_RUN");
  REQUIRE_FALSE(loss.empty());
  REQUIRE_FALSE(run.empty());
  text.replace(text.find("# HPO_BEST_LOSS " + loss),
               std::string("# HPO_BEST_LOSS " + loss).size(),
               "# HPO_BEST_LOSS 1.00000000000000000e-30");
  text.replace(text.find("# HPO_SOURCE_RUN " + run),
               std::string("# HPO_SOURCE_RUN " + run).size(),
               "# HPO_SOURCE_RUN earlier0");
  write("pot_nfp.tadah", text);
  return text;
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

TEST_CASE("tadah train: without -o a nested fit writes pot_nfp.tadah and no "
          "best_pot.tadah; -o and the line OUTFILE name the file of its "
          "potential",
          "[train][fitmode][nfp][outfile]") {
  Scratch s;
  write("nested.train", nested());
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train", "-v",
                              "0"});
  INFO(r.what + r.err);
  REQUIRE(r.status == 0);
  CHECK(fs::exists("pot_nfp.tadah"));
  CHECK_FALSE(fs::exists("best_pot.tadah"));
  CHECK_FALSE(fs::exists("pot_nfp.tadah.lock"));
  const std::string pot = slurp("pot_nfp.tadah");
  // The identity of the run, eight hexadecimal digits.
  CHECK(std::regex_match(header(pot, "HPO_SOURCE_RUN"),
                         std::regex("[0-9a-f]{8}")));
  CHECK_FALSE(header(pot, "HPO_BEST_LOSS").empty());
  // The record holds the output of the run.
  CHECK(pot.find("\n#     OUTFILE pot_nfp.tadah\n") != std::string::npos);

  SECTION("-o") {
    fs::remove("pot_nfp.tadah");
    const CliRun o = run_tadah({"tadah", "train", "-c", "nested.train", "-v",
                                "0", "-o", "fit.tadah"});
    INFO(o.what + o.err);
    REQUIRE(o.status == 0);
    CHECK(fs::exists("fit.tadah"));
    CHECK_FALSE(fs::exists("pot_nfp.tadah"));
    CHECK_FALSE(fs::exists("best_pot.tadah"));
    CHECK(slurp("fit.tadah").find("\n#     OUTFILE fit.tadah\n") !=
          std::string::npos);
  }
  SECTION("the line OUTFILE in FITMODE") {
    fs::remove("pot_nfp.tadah");
    write("out.train", nested("    OUTFILE  line.tadah\n"));
    const CliRun o =
        run_tadah({"tadah", "train", "-c", "out.train", "-v", "0"});
    INFO(o.what + o.err);
    REQUIRE(o.status == 0);
    CHECK(fs::exists("line.tadah"));
    CHECK_FALSE(fs::exists("pot_nfp.tadah"));
    CHECK_FALSE(fs::exists("best_pot.tadah"));
  }
}

/* Before the change: the refusal of the check of the output files of a
 * nested fit, which names the lock of the potential ("'nodir/pot.tadah.lock'
 * in the working directory ... cannot be created"). */
TEST_CASE("tadah train: a nested fit whose output is in a directory that "
          "does not exist is refused as a plain fit is, by a run and a dry "
          "run, and writes no file",
          "[train][fitmode][nfp][outfile]") {
  Scratch s;
  write("nested.train", nested());
  const std::vector<std::string> before = names_under_here();
  for (const bool dry : {false, true}) {
    std::vector<std::string> args{"tadah", "train", "-c", "nested.train",
                                  "-v",    "0",     "-o", "nodir/pot.tadah"};
    if (dry)
      args.push_back("--dry-run");
    INFO((dry ? "--dry-run" : "the run"));
    const CliRun r = run_tadah(args);
    INFO(r.out + r.err);
    CHECK(r.status == 1);
    CHECK(r.what == "tadah train: the output file nodir/pot.tadah cannot be "
                    "created: the directory 'nodir' does not exist");
    CHECK(names_under_here() == before);
  }
}

TEST_CASE("tadah train: the first potential of a nested fit replaces an "
          "earlier output of a lower loss, and the start report says that "
          "the output exists",
          "[train][fitmode][nfp][outfile]") {
  Scratch s;
  write("nested.train", nested());
  const std::string earlier = earlier_lower_potential();
  const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train"});
  INFO(r.what + r.err);
  REQUIRE(r.status == 0);
  CHECK(r.out.find("\npot_nfp.tadah exists; the first potential of this run "
                   "replaces it.\n") != std::string::npos);
  const std::string pot = slurp("pot_nfp.tadah");
  CHECK(pot != earlier);
  CHECK(header(pot, "HPO_BEST_LOSS") != "1.00000000000000000e-30");
  CHECK(std::regex_match(header(pot, "HPO_SOURCE_RUN"),
                         std::regex("[0-9a-f]{8}")));
  // The balance table is that of the run's potential.
  CHECK(r.out.find("[stage 2] pot_nfp.tadah:\n") != std::string::npos);

  SECTION("a file of no run: a potential of a plain fit") {
    write("plain.tadah", "earlier\n");
    const CliRun o = run_tadah({"tadah", "train", "-c", "nested.train", "-v",
                                "0", "-o", "plain.tadah"});
    INFO(o.what + o.err);
    REQUIRE(o.status == 0);
    CHECK_FALSE(header(slurp("plain.tadah"), "HPO_SOURCE_RUN").empty());
  }
}

TEST_CASE("tadah train: an earlier output stays as it was when every "
          "evaluation of a nested fit gives no usable loss, and no balance "
          "table of it is printed",
          "[train][fitmode][nfp][outfile]") {
  Scratch s;
  write("nested.train", nested());
  const std::string earlier = earlier_lower_potential();
  write("none.train",
        nested("", "            PC_ERMSE  0 1 --skip-above 1e-30\n"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "none.train"});
  INFO(r.what + r.err);
  CHECK(r.status == 1);
  CHECK(r.out.find("pot_nfp.tadah exists; the first potential of this run "
                   "replaces it.\n") != std::string::npos);
  CHECK(slurp("pot_nfp.tadah") == earlier);
  CHECK(r.out.find("[stage 2] pot_nfp.tadah:") == std::string::npos);
}

TEST_CASE("tadah train: an earlier output stays as it was when a signal "
          "stops a nested fit before its first evaluation",
          "[train][fitmode][nfp][outfile][signal]") {
  Scratch s;
  write("nested.train", nested());
  const std::string earlier = std::string("# HPO_BEST_FORMAT 2\n") +
                              "# HPO_BEST_LOSS 1.0e-30\n" +
                              "# HPO_SOURCE_RANK 0\n" +
                              "# HPO_SOURCE_SLOT 1\n" +
                              "# HPO_SOURCE_EVAL 1\n" +
                              "# HPO_SOURCE_RUN earlier0\n" + "earlier\n";
  write("pot_nfp.tadah", earlier);
  // The stop flag is never lowered in a process: the run is made in a
  // child, which raises SIGINT once the handler is installed, before
  // anything else of the test has run in this process.
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const pid_t child = ::fork();
  REQUIRE(child >= 0);
  if (child == 0) {
    const int null = ::open("/dev/null", O_WRONLY);
    ::dup2(null, STDOUT_FILENO);
    ::dup2(null, STDERR_FILENO);
    ::close(null);
    tadah::core::SignalHandler::install();
    std::raise(SIGINT);
    const CliRun r =
        run_tadah({"tadah", "train", "-c", "nested.train", "-v", "0"});
    std::_Exit(r.status);
  }
  int status = 0;
  REQUIRE(::waitpid(child, &status, 0) == child);
  REQUIRE(WIFEXITED(status));
  CHECK(WEXITSTATUS(status) == 128 + SIGINT);
  CHECK(slurp("pot_nfp.tadah") == earlier);
  for (const std::string &f : files_here())
    CHECK(f.find(".tmp.") == std::string::npos);
}

TEST_CASE("tadah train: a METHOD WARM line that reads the output of a "
          "nested fit is refused",
          "[train][fitmode][nfp][outfile][warm]") {
  Scratch s;
  write("nested.train", nested());
  const CliRun first =
      run_tadah({"tadah", "train", "-c", "nested.train", "-v", "0"});
  INFO(first.what + first.err);
  REQUIRE(first.status == 0);
  fs::copy_file("pot_nfp.tadah", "seed.tadah");
  // Lines 21 to 28: the SOLVER block of stage 2, the METHOD line of its
  // INIT block on line 26.
  const auto warm = [](const std::string &file) {
    return nested("", "            PC_ERMSE  0 1\n",
                  std::string("            LIB      NLOPT\n") +
                      "            ALGO     LN_BOBYQA\n" +
                      "            MAXEVAL  5\n" + "            INIT\n" +
                      "                METHOD  WARM " + file + "\n" +
                      "            ENDINIT\n");
  };
  const auto refusal = [](const std::vector<std::string> &args) {
    const CliRun r = run_tadah(args);
    INFO(r.out + r.err);
    CHECK(r.status == 1);
    return r.what;
  };
  const std::string before = slurp("pot_nfp.tadah");
  write("warm.train", warm("pot_nfp.tadah"));
  const std::string text =
      "tadah train: the output file pot_nfp.tadah is also read by this run "
      "(METHOD WARM on line 26 of warm.train). A run does not write over a "
      "file it reads: -o names another file, or the line OUTFILE in "
      "FITMODE.";
  for (const bool dry : {true, false}) {
    std::vector<std::string> args{"tadah", "train", "-c", "warm.train", "-v",
                                  "0"};
    if (dry)
      args.push_back("--dry-run");
    INFO((dry ? "--dry-run" : "the run"));
    CHECK(refusal(args) == text);
  }
  CHECK(slurp("pot_nfp.tadah") == before);

  // -o names the seed.
  write("seed.train", warm("seed.tadah"));
  CHECK(refusal({"tadah", "train", "-c", "seed.train", "-v", "0", "-o",
                 "./seed.tadah"}) ==
        "tadah train: the output file ./seed.tadah is also read by this run "
        "(METHOD WARM on line 26 of seed.train). A run does not write over "
        "a file it reads: -o names another file, or the line OUTFILE in "
        "FITMODE.");

  // Another output: the run starts from the seed.
  const CliRun other = run_tadah({"tadah", "train", "-c", "warm.train", "-v",
                                  "0", "-o", "other.tadah"});
  INFO(other.what + other.err);
  CHECK(other.status == 0);
  CHECK(fs::exists("other.tadah"));
  CHECK(slurp("pot_nfp.tadah") == before);
}

/* Pins: the --hotvar values of the potential of a nested fit stand in
 * stage2_hotvar.tadah beside the potential, in the directory of -o: a run
 * with -o out/pot.tadah and a PC_LAMMPS line with --hotvar a0 0 100 5.0,
 * whose script reports the a0 it is given as --outvar A and then sets a0
 * to 7.25, writes out/stage2_hotvar.tadah, its first line the RUN of the
 * HPO_SOURCE_RUN of out/pot.tadah and its line of a0 the value 7.25, and
 * no stage2_hotvar.tadah in the working directory; a run that starts with
 * METHOD WARM out/pot.tadah gives its script a0 = 7.25 at its first
 * evaluation (A is 7.25, not 5), and its journal says where the value
 * comes from.
 * Before the file stood beside the potential: it was written in the
 * working directory, the warm start found none beside out/pot.tadah, and
 * its first A was 5, the initial value. */
TEST_CASE("tadah train: a nested fit writes stage2_hotvar.tadah beside its "
          "potential in the directory of -o, and a warm start from that "
          "potential takes the values of the file",
          "[train][fitmode][nfp][outfile][warm][hotvar]") {
  Scratch s;
  write("hot.in", std::string("units metal\n") + "boundary p p p\n" +
                      "atom_style atomic\n" + "lattice bcc 3.3\n" +
                      "region box block 0 2 0 2 0 2 units lattice\n" +
                      "create_box 1 box\n" + "create_atoms 1 region box\n" +
                      "pair_style tadah\n" + "pair_coeff * * EXTERN Ta\n" +
                      "mass 1 180.95\n" + "thermo_style custom step pe\n" +
                      "run 0 post no\n" + "variable E equal pe/atoms\n" +
                      "variable A equal ${a0}\n" +
                      "variable a0 equal 7.25\n");
  const std::string loss = std::string("            PC_ERMSE  0 1\n") +
                           "            PC_LAMMPS  --script hot.in "
                           "--varloss E 0 1 --outvar A " +
                           "--hotvar a0 0 100 5.0\n";
  // The scripts run inside the process: test_tadah runs no worker process.
  const std::string run = "    PC_ISOLATION  THREAD\n";
  write("nested.train", nested(run, loss));
  fs::create_directories("out");
  const CliRun first = run_tadah({"tadah", "train", "-c", "nested.train",
                                  "-v", "0", "-o", "out/pot.tadah"});
  INFO(first.what + first.err);
  REQUIRE(first.status == 0);
  const std::string identity =
      header(slurp("out/pot.tadah"), "HPO_SOURCE_RUN");
  REQUIRE_FALSE(identity.empty());
  CHECK_FALSE(fs::exists("stage2_hotvar.tadah"));
  REQUIRE(fs::exists("out/stage2_hotvar.tadah"));
  const std::string hot = slurp("out/stage2_hotvar.tadah");
  INFO(hot);
  CHECK(hot.rfind("RUN " + identity + "\n", 0) == 0);
  CHECK(hot.find(" a0 7.25000000000000000e+00\n") != std::string::npos);

  write("warm.train",
        nested(run, loss,
               std::string("            INIT\n") +
                   "                METHOD  WARM out/pot.tadah\n" +
                   "            ENDINIT\n" + "            LIB      NLOPT\n" +
                   "            ALGO     LN_SBPLX\n" +
                   "            MAXEVAL  1\n"));
  const CliRun warm =
      run_tadah({"tadah", "train", "-c", "warm.train", "-v", "0"});
  INFO(warm.what + warm.err);
  REQUIRE(warm.status == 0);
  // The A of the first evaluation, in the column of its name in
  // stage2_outvar.tadah.
  std::istringstream rows(slurp("stage2_outvar.tadah"));
  std::string line;
  REQUIRE(std::getline(rows, line));
  std::istringstream head(line);
  std::vector<std::string> names;
  for (std::string w; head >> w;)
    names.push_back(w);
  const auto column = std::find(names.begin(), names.end(), "A");
  REQUIRE(column != names.end());
  std::vector<std::string> first_row;
  while (first_row.empty() && std::getline(rows, line)) {
    if (line.empty() || line[0] == '#')
      continue;
    std::istringstream words(line);
    for (std::string w; words >> w;)
      first_row.push_back(w);
  }
  REQUIRE(first_row.size() == names.size());
  CHECK(std::stod(first_row[column - names.begin()]) == 7.25);
  CHECK(slurp("train.log").find("WARM: out/stage2_hotvar.tadah gives the "
                                "start of 1 --hotvar value") !=
        std::string::npos);
}

/* The names of a nested fit: the journal is train.log, each file of stage 2
 * begins with stage2_ and each line that the stage prints with [stage 2];
 * no file or directory that a run writes has "hpo" in its name. One run of
 * each solver or setting that writes a file of its own: the timing tables
 * (TADAH_SOLVERS_BENCH) with the values of a --hotvar, the GRID search with an AUTO box and the archives of
 * DUMP and BDUMP, ANNEAL_PT with its warm-up of the steps, LADDER_ADAPT and
 * INIT_MODE JITTER AUTO, ANNEAL_PT under CORANA, and ASA:ASA.
 * Before the change: hpo_run.log, loss.tadah and the other tables,
 * hpo_search_space.tsv, hpo_optim_resolved.hpo, the solvers_*.tsv and solvers_*.csv
 * tables, asa_out, and lines that begin with [tadah hpo]. */
TEST_CASE("tadah train: a nested fit writes its journal to train.log and "
          "each file of stage 2 with the prefix stage2_, its lines begin "
          "with [stage 2], and no name it writes holds hpo",
          "[train][fitmode][nfp][outfile]") {
  const std::vector<std::string> tables{
      "train.log",
      "stage2_loss.tadah",
      "stage2_params.tadah",
      "stage2_outvar.tadah",
      "stage2_stats.tadah",
      "stage2_best_loss.tadah",
      "stage2_best_params.tadah",
      "stage2_best_outvar.tadah",
      "stage2_best_stats.tadah",
      "stage2_bounds.tsv",
      "pot_nfp.tadah"};
  const auto with = [&tables](std::vector<std::string> more) {
    more.insert(more.end(), tables.begin(), tables.end());
    return more;
  };
  const auto run = [](const std::string &text) {
    write("nested.train", text);
    const CliRun r = run_tadah({"tadah", "train", "-c", "nested.train"});
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
    return r;
  };

  SECTION("the timing tables of TADAH_SOLVERS_BENCH, and the --hotvar values") {
    // The variable is read once in a process: the run is made in a child,
    // before any run of this test in this process.
    Scratch s;
    write("e.in", kScript);
    write("nested.train",
          nested("    PC_ISOLATION  THREAD\n",
                 std::string("            PC_ERMSE  0 1\n") +
                     "            PC_LAMMPS  --script e.in --varloss E "
                     "-11.0 1 --hotvar a0 0 100 5.0\n"));
    std::cout.flush();
    std::cerr.flush();
    std::fflush(stdout);
    std::fflush(stderr);
    const pid_t child = ::fork();
    REQUIRE(child >= 0);
    if (child == 0) {
      ::setenv("TADAH_SOLVERS_BENCH", "1", 1);
      const CliRun r =
          run_tadah({"tadah", "train", "-c", "nested.train", "-v", "0"});
      std::_Exit(r.status);
    }
    int status = 0;
    REQUIRE(::waitpid(child, &status, 0) == child);
    REQUIRE(WIFEXITED(status));
    INFO(slurp("../run.stderr"));
    REQUIRE(WEXITSTATUS(status) == 0);
    check_names(with({"stage2_phase_times.csv", "stage2_script_times.csv",
                      "stage2_hotvar.tadah"}));
  }
  SECTION("GRID, an AUTO box, DUMP and BDUMP") {
    Scratch s;
    const CliRun r = run(nested(
        std::string("    DUMP   1 pots\n") + "    BDUMP  1 best_pots\n",
        "            PC_ERMSE  0 1\n",
        std::string("            LIB    TADAH\n") +
            "            ALGO   GRID\n" + "            PARAM  GRID_POINTS 3\n",
        std::string("        FIT  RCUT2B (1) 4.0 6.5\n") +
            "        FIT  SGRID2B (1) AUTO RATIO 2 LOG\n"));
    check_names(with({"stage2_bounds.fit", "pots", "pots/pot_1.tadah",
                      "best_pots", "best_pots/best_pot_1.tadah"}));
    // The lines of the stage.
    CHECK(r.out.find("\n[stage 2] TADAH:GRID") != std::string::npos);
    CHECK(r.out.find("\n[stage 2] pot_nfp.tadah:\n") != std::string::npos);
    CHECK(r.out.find("[tadah hpo]") == std::string::npos);
    CHECK(r.err.find("[tadah hpo]") == std::string::npos);
  }
  SECTION("ANNEAL_PT: the warm-up of the steps, LADDER_ADAPT and INIT_MODE "
          "JITTER AUTO") {
    Scratch s;
    run(nested("", "            PC_ERMSE  0 1\n",
               std::string("            LIB    TADAH\n") +
                   "            ALGO   ANNEAL_PT\n" +
                   "            MAXEVAL  40\n" + "            SEED   1\n" +
                   "            PARAM  REPLICAS 3\n" +
                   "            PARAM  LADDER_ADAPT ON\n" +
                   "            PARAM  INIT_MODE JITTER AUTO 0.1\n"));
    check_names(with({"stage2_step_scales.tsv",
                      "stage2_temperature_ladder.tsv",
                      "stage2_init_jitter.tsv"}));
  }
  SECTION("ANNEAL_PT under CORANA") {
    Scratch s;
    run(nested("", "            PC_ERMSE  0 1\n",
               std::string("            LIB    TADAH\n") +
                   "            ALGO   ANNEAL_PT\n" +
                   "            MAXEVAL  40\n" + "            SEED   1\n" +
                   "            PARAM  REPLICAS 2\n" +
                   "            PARAM  CORANA ON\n"));
    check_names(with({"stage2_corana_acceptance.tsv"}));
  }
  SECTION("ASA:ASA") {
    Scratch s;
    run(nested("", "            PC_ERMSE  0 1\n",
               std::string("            LIB    ASA\n") +
                   "            ALGO   ASA\n" + "            MAXEVAL  10\n" +
                   "            SEED   1\n"));
    check_names(with({"stage2_asa_out"}));
  }
}

namespace {

/* The rows of the table @p path (stage2_bounds.tsv): its lines but the
 * comment lines, each split at its tabs and each field stripped of its
 * padding. */
std::vector<std::vector<std::string>> table_rows(const fs::path &path) {
  std::vector<std::vector<std::string>> rows;
  std::istringstream in(slurp(path));
  for (std::string line; std::getline(in, line);) {
    if (line.empty() || line.front() == '#')
      continue;
    std::vector<std::string> fields;
    std::istringstream cells(line);
    for (std::string f; std::getline(cells, f, '\t');) {
      const std::size_t a = f.find_first_not_of(' ');
      const std::size_t b = f.find_last_not_of(' ');
      fields.push_back(a == std::string::npos ? std::string()
                                              : f.substr(a, b - a + 1));
    }
    rows.push_back(fields);
  }
  return rows;
}

/* The columns @p names of the rows of @p rows, whose first row names the
 * columns. */
std::vector<std::vector<std::string>>
columns(const std::vector<std::vector<std::string>> &rows,
        const std::vector<std::string> &names) {
  std::vector<std::vector<std::string>> out;
  if (rows.empty())
    return out;
  std::vector<std::size_t> at;
  for (const std::string &n : names) {
    const auto it = std::find(rows.front().begin(), rows.front().end(), n);
    if (it == rows.front().end())
      return out;
    at.push_back(static_cast<std::size_t>(it - rows.front().begin()));
  }
  for (std::size_t r = 1; r < rows.size(); ++r) {
    std::vector<std::string> row;
    for (const std::size_t c : at)
      row.push_back(c < rows[r].size() ? rows[r][c] : std::string());
    out.push_back(row);
  }
  return out;
}

}  // namespace

/* Pins: stage2_bounds.fit, which a nested fit writes when an AUTO form of
 * a FIT line sets a box, holds one FIT line per search parameter, named as
 * the FIT line of STAGE2 that selects it names it (a value of the
 * architecture by its key, an error scale of stage 1 by its path
 * STAGE1.OBJECTIVE.ESIGMA, the priority of the second DATA block of the
 * training data by more.WDBFILE (1), its first entry), with the bounds and
 * the shape of the run. In place of the FIT lines of STAGE2 the lines pass
 * the dry run, and the run searches the same boxes: its stage2_bounds.tsv
 * gives the bounds and the shapes of the first, each box now explicit.
 * Before the fix: the file held OPTIM lines (OPTIM ESIGMA (1),
 * OPTIM WDBFILE (2)) under a header of a target file of tadah hpo, and
 * STAGE2 refuses each ("OPTIM is retired: a FIT line names what a stage
 * fits"). */
TEST_CASE("tadah train: the FIT lines of stage2_bounds.fit, in place of "
          "those of STAGE2, search the same space",
          "[TadahCLI][fitmode][nfp][autobox]") {
  Scratch s;
  fs::copy_file(fs::path(TADAH_TUTORIAL_DIR) / "data" / "ta_elastic.tadahdb",
                "../data/ta_elastic.tadahdb");
  const std::string fit =
      std::string("        FIT  RCUT2B (1) 4.0 6.5\n") +
      "        FIT  SGRID2B (1) AUTO RATIO 2 LOG\n" +
      "        FIT  STAGE1.OBJECTIVE.ESIGMA (1) AUTO RATIO 3\n" +
      "        FIT  more.WDBFILE (1) AUTO FRAC 0.5 ASINH 0.1\n";
  const auto config = [](const std::string &lines) {
    return std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
           "    STRATEGY  NFP\n" + "    DATA\n" + "        ID      train\n" +
           "        DBFILE  ../data/ta_eos_train.tadahdb\n" +
           "    ENDDATA\n" + "    DATA\n" + "        ID      more\n" +
           "        DBFILE  ../data/ta_elastic.tadahdb\n" +
           "        WDBFILE 0.5\n" + "    ENDDATA\n" + "    DATA\n" +
           "        ID      val\n" +
           "        DBFILE  ../data/ta_eos_val.tadahdb\n" + "    ENDDATA\n" +
           "    STAGE1\n" + "        TRAINING  train more\n" +
           "        OBJECTIVE\n" + "            LAMBDA  1e-3\n" +
           "            ESIGMA  2\n" + "        ENDOBJECTIVE\n" +
           "    ENDSTAGE1\n" + "    STAGE2\n" + "        VALIDATION  val\n" +
           lines + "        OBJECTIVE\n" + "            PC_ERMSE  0 1\n" +
           "        ENDOBJECTIVE\n" + "        SOLVER\n" +
           "            LIB    TADAH\n" + "            ALGO   GRID\n" +
           "            PARAM  GRID_POINTS 2\n" + "        ENDSOLVER\n" +
           "    ENDSTAGE2\n" + "ENDFITMODE\n";
  };
  write("nested.train", config(fit));
  const CliRun first =
      run_tadah({"tadah", "train", "-c", "nested.train", "-v", "0"});
  INFO(first.what + first.err);
  REQUIRE(first.status == 0);

  const std::string file = slurp("stage2_bounds.fit");
  INFO(file);
  // The header is in the terms of a configuration.
  CHECK(file.find("OPTIM") == std::string::npos);
  CHECK(file.find("target file") == std::string::npos);
  CHECK(file.find("tadah hpo") == std::string::npos);
  CHECK(file.find("STAGE2") != std::string::npos);
  std::string lines;
  std::size_t count = 0;
  {
    std::istringstream in(file);
    for (std::string line; std::getline(in, line);) {
      if (line.empty() || line.front() == '#')
        continue;
      CHECK(line.rfind("FIT ", 0) == 0);
      lines += "        " + line + "\n";
      ++count;
    }
  }
  CHECK(count == 4);
  CHECK(lines.find("FIT RCUT2B (1) 4 6.5\n") != std::string::npos);
  CHECK(lines.find("FIT SGRID2B (1) ") != std::string::npos);
  CHECK(lines.find("FIT STAGE1.OBJECTIVE.ESIGMA (1) ") != std::string::npos);
  CHECK(lines.find("FIT more.WDBFILE (1) ") != std::string::npos);
  CHECK(lines.find(" ASINH 0.1") != std::string::npos);
  const auto searched = table_rows("stage2_bounds.tsv");

  // The lines in place of the FIT lines of STAGE2, in another directory.
  fs::create_directories("../pasted");
  fs::copy_file("ta.arch", "../pasted/ta.arch");
  fs::current_path("../pasted");
  write("nested.train", config(lines));
  const CliRun dry = run_tadah(
      {"tadah", "train", "-c", "nested.train", "--dry-run", "-v", "0"});
  {
    INFO(dry.what + dry.err + dry.out);
    REQUIRE(dry.status == 0);
  }
  const CliRun again =
      run_tadah({"tadah", "train", "-c", "nested.train", "-v", "0"});
  INFO(again.what + again.err);
  REQUIRE(again.status == 0);
  const auto pasted = table_rows("stage2_bounds.tsv");
  const std::vector<std::string> box = {"label", "lo", "hi", "scale", "c"};
  REQUIRE(columns(searched, box).size() == 4);
  CHECK(columns(pasted, box) == columns(searched, box));
  for (const auto &row : columns(pasted, {"origin"}))
    CHECK(row.front().rfind("AUTO", 0) == std::string::npos);
  // Every box explicit: the run writes no file of resolved bounds.
  CHECK_FALSE(fs::exists("stage2_bounds.fit"));
}

#endif  // TADAH_ENABLE_SOLVERS
