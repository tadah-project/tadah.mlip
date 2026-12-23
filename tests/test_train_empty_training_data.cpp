// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train and training data that hold no structure after loading and
// filtering: an EFILTER or FFILTER of a DATA block that drops every
// structure of its datasets, or a dataset file without a structure. A fit of
// such data observes nothing. A plain fit, its dry run and a nested fit
// whose stage 1 reads such data refuse it before the fit, naming each
// dataset and the filter lines of its block with what each dropped, and
// write no potential; a fit whose filters keep one structure trains.
// Before the fix: exit 0 and a potential of zero linear parameters
// (WEIGHTS 0 0 0 0, a balance table with n = 0); of an empty dataset one
// without an ATOM line too. The nested fit ran every evaluation on no
// structure and wrote such a potential.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>

#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = std::filesystem;

/* A scratch directory, the working directory while it lives; w/ holds the
 * files of a case and the standard output and error of its runs stand
 * beside it. Restored and removed on exit. */
struct Scratch {
  fs::path root, old;
  explicit Scratch(const std::string &name)
      : root(fs::temp_directory_path() /
             ("tadah_train_empty_" + name + "_" +
              std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "w");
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

/* @p text with every run of white space made one space. */
std::string one_line(const std::string &text) {
  std::istringstream in(text);
  std::string out, w;
  while (in >> w)
    out += (out.empty() ? "" : " ") + w;
  return out;
}

/* One bcc cell of two Ta atoms, lattice constant @p a, energy @p e (eV),
 * zero stress, the force @p f on the first atom along x and none on the
 * second. */
std::string bcc(const std::string &name, double a, double e, double f = 0) {
  std::ostringstream s;
  const double h = a / 2;
  s << name << "\n1 1 1\n" << e << " 0\n"
    << a << " 0 0\n0 " << a << " 0\n0 0 " << a << "\n"
    << "0 0 0\n0 0 0\n0 0 0\n"
    << "Ta 0 0 0 " << f << " 0 0\n"
    << "Ta " << h << " " << h << " " << h << " " << -f << " 0 0\n\n";
  return s.str();
}

/* The architecture of the reproducer, with the centres @p cgrid: seven
 * lines, so that the FITMODE block after it opens on line 8. */
std::string arch(const std::string &cgrid = "LIN 4 1.0 5.3") {
  return "INIT2B     true\n"
         "TYPE2B     D2_Blip5 4 4 Ta Ta\n"
         "RCUT2B     5.3\n"
         "RCTYPE2B   Cut_PT\n"
         "SGRID2B    GEOM 4 0.1 1.0\n"
         "CGRID2B    " + cgrid + "\n"
         "MODEL      M_BLR BF_Linear\n";
}

/* The configuration of the reproducer: one DATA block of d.db, its
 * EFILTER line on line 11. */
const char *const kReproducer = "FITMODE\n"
                                "    DATA\n"
                                "        DBFILE     d.db\n"
                                "        EFILTER    0 1\n"
                                "    ENDDATA\n"
                                "ENDFITMODE\n";

/* Two Ta cells, -11.8 and -11.5 eV/atom: every energy below 0 eV/atom. */
void write_ta_db(const std::string &file) {
  std::ofstream(file) << bcc("Ta1", 3.3, -23.6) << bcc("Ta2", 3.2, -23.0);
}

const char *const kHead =
    "tadah train: the training data hold no structure after loading and "
    "filtering: ";

}  // namespace

/* Pins: the reproducer, EFILTER 0 1 over a dataset whose energies are all
 * below 0 eV/atom, exits 1 before the fit, naming the EFILTER line and
 * d.db, and writes no potential; its dry run is refused alike.
 * Before the fix: exit 0 and ef.pot with WEIGHTS 0 0 0 0. */
TEST_CASE("Subcommand: train refuses training data that an EFILTER empties, "
          "naming the line and the dataset",
          "[TadahCLI][train][empty_training_data]") {
  Scratch s("efilter");
  write_ta_db("d.db");
  std::ofstream("ef.train") << arch() << kReproducer;
  const std::string refusal =
      std::string(kHead) +
      "of the 2 structures of d.db, EFILTER 0 1 on line 11 of ef.train drops "
      "2";
  for (const bool dry : {false, true}) {
    std::vector<std::string> args{"tadah", "train", "-c", "ef.train", "-o",
                                  "ef.pot"};
    if (dry)
      args.push_back("--dry-run");
    const CliRun r = run_tadah(args);
    const std::string rep = one_line(r.what + "\n" + r.err + "\n" + r.out);
    INFO("dry run " << dry << ", status " << r.status << "\n" << rep);
    CHECK(r.status == 1);
    CHECK(rep.find(refusal) != std::string::npos);
    CHECK_FALSE(fs::exists("ef.pot"));
  }
}

/* Pins: a dataset file without a structure, and no filter, is refused
 * naming the file.
 * Before the fix: exit 0 and a potential of zero linear parameters without
 * an ATOM line. */
TEST_CASE("Subcommand: train refuses a dataset file that holds no "
          "structure",
          "[TadahCLI][train][empty_training_data]") {
  Scratch s("empty_file");
  std::ofstream("d.db").close();
  std::ofstream("e.train") << arch()
                           << "FITMODE\n"
                              "    DATA\n"
                              "        DBFILE     d.db\n"
                              "    ENDDATA\n"
                              "ENDFITMODE\n";
  const CliRun r =
      run_tadah({"tadah", "train", "-c", "e.train", "-o", "e.pot"});
  const std::string rep = one_line(r.what + "\n" + r.err + "\n" + r.out);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(rep.find(std::string(kHead) + "d.db holds no structure") !=
        std::string::npos);
  CHECK_FALSE(fs::exists("e.pot"));
}

/* Pins: of two DATA blocks of training data, each is named: the one whose
 * EFILTER drops one structure and whose FFILTER drops the other, with both
 * lines and the count each dropped, and the one of an empty file.
 * Before the fix: exit 0 and a potential of zero linear parameters. */
TEST_CASE("Subcommand: train names each block of emptied training data with "
          "the lines of its filters",
          "[TadahCLI][train][empty_training_data]") {
  Scratch s("two_blocks");
  // Ta1 at -11.8 eV/atom, below the EFILTER window; Ta2 at -11.5 eV/atom,
  // within it, with a force of 2 eV/Å above the FFILTER bound.
  std::ofstream("a.db") << bcc("Ta1", 3.3, -23.6);
  std::ofstream("b.db") << bcc("Ta2", 3.2, -23.0, 2.0);
  std::ofstream("c.db").close();
  std::ofstream("t.train") << arch()
                           << "FITMODE\n"                       // 8
                              "    DATA\n"                      // 9
                              "        ID         filtered\n"   // 10
                              "        DBFILE     a.db b.db\n"  // 11
                              "        EFILTER    -11.6 0\n"    // 12
                              "        FFILTER    1\n"          // 13
                              "    ENDDATA\n"                   // 14
                              "    DATA\n"                      // 15
                              "        ID         empty\n"      // 16
                              "        DBFILE     c.db\n"       // 17
                              "    ENDDATA\n"                   // 18
                              "    STAGE1\n"
                              "        TRAINING  filtered empty\n"
                              "    ENDSTAGE1\n"
                              "ENDFITMODE\n";
  const CliRun r =
      run_tadah({"tadah", "train", "-c", "t.train", "-o", "t.pot"});
  const std::string rep = one_line(r.what + "\n" + r.err + "\n" + r.out);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(rep.find(std::string(kHead) +
                 "of the 2 structures of a.db and b.db, EFILTER -11.6 0 on "
                 "line 12 of t.train drops 1 and FFILTER 1 on line 13 of "
                 "t.train drops 1; c.db holds no structure") !=
        std::string::npos);
  CHECK_FALSE(fs::exists("t.pot"));
}

/* Pins: an EFILTER that keeps one structure of the training data is no
 * refusal: the fit runs and writes its potential. */
TEST_CASE("Subcommand: train fits training data that its filters leave a "
          "structure of",
          "[TadahCLI][train][empty_training_data]") {
  Scratch s("kept");
  write_ta_db("d.db");
  std::ofstream("k.train") << arch()
                           << "FITMODE\n"
                              "    DATA\n"
                              "        DBFILE     d.db\n"
                              "        EFILTER    -11.6 0\n"
                              "    ENDDATA\n"
                              "ENDFITMODE\n";
  const CliRun r =
      run_tadah({"tadah", "train", "-c", "k.train", "-o", "k.pot"});
  INFO("status " << r.status << "\n" << r.what << r.err);
  CHECK(r.status == 0);
  CHECK(fs::exists("k.pot"));
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: a nested fit (STRATEGY NFP) whose stage 1 reads the DATA block of
 * the reproducer exits 1 before any evaluation, with the refusal of the
 * plain fit, and writes no potential.
 * Before the fix: every evaluation fitted no structure, and the run exited
 * 0 with a potential of zero linear parameters. */
TEST_CASE("Subcommand: train refuses a nested fit whose stage 1 training "
          "data an EFILTER empties",
          "[TadahCLI][train][nfp][empty_training_data]") {
  Scratch s("nested");
  write_ta_db("d.db");
  write_ta_db("val.db");
  // The centres below the smallest cutoff of the bounds of RCUT2B.
  std::ofstream("n.train") << arch("LIN 4 1.0 3.5")
                           << "FITMODE\n"                     // 8
                              "    STRATEGY NFP\n"            // 9
                              "    DATA\n"                    // 10
                              "        ID         train\n"    // 11
                              "        DBFILE     d.db\n"     // 12
                              "        EFILTER    0 1\n"      // 13
                              "    ENDDATA\n"
                              "    DATA\n"
                              "        ID         val\n"
                              "        DBFILE     val.db\n"
                              "    ENDDATA\n"
                              "    STAGE1\n"
                              "        TRAINING  train\n"
                              "    ENDSTAGE1\n"
                              "    STAGE2\n"
                              "        VALIDATION  val\n"
                              "        FIT  RCUT2B (1) 4.0 6.0\n"
                              "        SOLVER\n"
                              "            LIB      NLOPT\n"
                              "            ALGO     LN_BOBYQA\n"
                              "            MAXEVAL  2\n"
                              "        ENDSOLVER\n"
                              "    ENDSTAGE2\n"
                              "ENDFITMODE\n";
  const CliRun r =
      run_tadah({"tadah", "train", "-c", "n.train", "-o", "n.pot"});
  const std::string rep = one_line(r.what + "\n" + r.err + "\n" + r.out);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(rep.find(std::string(kHead) +
                 "of the 2 structures of d.db, EFILTER 0 1 on line 13 of "
                 "n.train drops 2") != std::string::npos);
  CHECK_FALSE(fs::exists("n.pot"));
}
#endif
