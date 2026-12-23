// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train and an element of the training data that no descriptor
// describes: the datasets hold Ta and Fe, ATOM is taken from them (Fe Ta),
// and the only descriptor, `TYPE2B D2_Blip5 4 4 Ta Ta`, pairs no element
// with Fe. A potential of such a fit gives every Fe atom zero force and an
// energy that does not depend on its position (zero, or the intercept of
// Fe with BIAS true). A plain fit and a nested fit refuse it before the fit,
// naming Fe and the TYPE2B line, and write no potential; with Fe in a pair
// (`* *`, `* Fe`, or a pair of a many-body descriptor) the plain fit
// trains.
// Before the fix: exit 0 and a potential with ATOM Fe Ta beside TYPE2B
// D2_Blip5 4 4 Ta Ta, whose balance table counts the Fe structure, all
// zero, in the energy RMSE; with BIAS true too, its Fe atoms having the
// intercept of Fe as their energy and zero force.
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
             ("tadah_train_undescribed_" + name + "_" +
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

/* One bcc cell of two atoms of @p el, lattice constant @p a, energy @p e
 * (eV), zero stress and forces. */
std::string bcc(const std::string &name, const std::string &el, double a,
                double e) {
  std::ostringstream s;
  const double h = a / 2;
  s << name << "\n1 1 1\n" << e << " 0\n"
    << a << " 0 0\n0 " << a << " 0\n0 0 " << a << "\n"
    << "0 0 0\n0 0 0\n0 0 0\n"
    << el << " 0 0 0 0 0 0\n"
    << el << " " << h << " " << h << " " << h << " 0 0 0\n\n";
  return s.str();
}

/* The datasets of the cases: two Ta cells and one Fe cell. */
void write_tiny_db(const std::string &file) {
  std::ofstream(file) << bcc("Ta1", "Ta", 3.3, -23.6)
                      << bcc("Ta2", "Ta", 3.2, -23.0)
                      << bcc("Fe1", "Fe", 2.85, -16.4);
}

/* The architecture of the reproducer, with the element pairs @p pairs on
 * its TYPE2B line, the lines @p more after it and the centres @p cgrid. */
std::string arch(const std::string &pairs, const std::string &more = "",
                 const std::string &cgrid = "LIN 4 1.0 5.3") {
  return "INIT2B     true\n"
         "TYPE2B     D2_Blip5 4 4 " + pairs + "\n"
         "RCUT2B     5.3\n"
         "RCTYPE2B   Cut_PT\n"
         "SGRID2B    GEOM 4 0.1 1.0\n"
         "CGRID2B    " + cgrid + "\n" + more +
         "MODEL      M_BLR BF_Linear\n";
}

const char *const kPlainBlock = "FITMODE\n"
                                "    DATA\n"
                                "        DBFILE tiny.db\n"
                                "    ENDDATA\n"
                                "ENDFITMODE\n";

/* What the runs of `TYPE2B D2_Blip5 4 4 Ta Ta` say, whitespace collapsed. */
const char *const kRefusal =
    "ATOM Fe Ta, the elements of the run, has Fe, which no descriptor pairs "
    "with an element of ATOM (TYPE2B D2_Blip5 4 4 Ta Ta), so the potential "
    "would give its atoms zero force and an energy that does not depend on "
    "their positions; a pair of Fe on that line, such as Fe Ta, * Fe or * *, "
    "is accepted";

/* Writes tiny.db and tiny.train, @p config, and runs tadah train -c
 * tiny.train -o tiny.pot. */
CliRun train(const std::string &config) {
  write_tiny_db("tiny.db");
  std::ofstream("tiny.train") << config;
  return run_tadah({"tadah", "train", "-c", "tiny.train", "-o", "tiny.pot"});
}

}  // namespace

/* Pins: the plain fit of the reproducer exits 1 before the fit with the
 * refusal and writes no potential.
 * Before the fix: exit 0 and tiny.pot with ATOM Fe Ta. */
TEST_CASE("Subcommand: train refuses an element of the datasets that no "
          "descriptor describes, naming it and the TYPE2B line",
          "[TadahCLI][train][atom_element_pairs]") {
  Scratch s("plain");
  const CliRun r = train(arch("Ta Ta") + kPlainBlock);
  const std::string rep = one_line(r.what + "\n" + r.err + "\n" + r.out);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(rep.find(kRefusal) != std::string::npos);
  CHECK_FALSE(fs::exists("tiny.pot"));
}

/* Pins: with BIAS true the reproducer is refused alike: its potential
 * would give each Fe atom the intercept of Fe, an energy that does not
 * depend on the positions, and zero force.
 * Before the fix: exit 0 and tiny.pot, whose Fe atoms have the intercept
 * of Fe as their energy. */
TEST_CASE("Subcommand: train refuses an element that no descriptor "
          "describes also with BIAS true",
          "[TadahCLI][train][atom_element_pairs]") {
  Scratch s("bias");
  const CliRun r = train(arch("Ta Ta", "BIAS       true\n") + kPlainBlock);
  const std::string rep = one_line(r.what + "\n" + r.err + "\n" + r.out);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(rep.find(kRefusal) != std::string::npos);
  CHECK_FALSE(fs::exists("tiny.pot"));
}

/* Pins: Fe in a pair of the TYPE2B line (`* *`, `* Fe`) or of a many-body
 * descriptor (`TYPEMB DM_EAD 0 2 2 Fe Fe`) trains: exit 0, a potential. */
TEST_CASE("Subcommand: train fits an element that a wildcard pair or a pair "
          "of another descriptor describes",
          "[TadahCLI][train][atom_element_pairs]") {
  Scratch s("described");
  const std::string mb = "INITMB     true\n"
                         "TYPEMB     DM_EAD 0 2 2 Fe Fe\n"
                         "RCUTMB     5.3\n"
                         "RCTYPEMB   Cut_PT\n"
                         "SGRIDMB    0.5 1.0\n"
                         "CGRIDMB    1.0 2.0\n";
  for (const auto &config : {arch("* *") + kPlainBlock,
                             arch("Ta Ta * Fe") + kPlainBlock,
                             arch("Ta Ta", mb) + kPlainBlock}) {
    fs::remove("tiny.pot");
    const CliRun r = train(config);
    INFO(config << "\nstatus " << r.status << "\n" << r.what << r.err);
    CHECK(r.status == 0);
    CHECK(fs::exists("tiny.pot"));
  }
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: the nested fit (STRATEGY NFP) of the reproducer exits 1 at
 * startup with the same refusal and writes no potential.
 * Before the fix: its evaluations fit the Fe structure as the plain fit
 * does, and the run wrote a potential with ATOM Fe Ta. */
TEST_CASE("Subcommand: train refuses a nested fit of an element of the "
          "datasets that no descriptor describes",
          "[TadahCLI][train][nfp][atom_element_pairs]") {
  Scratch s("nested");
  write_tiny_db("val.db");
  const std::string block = "FITMODE\n"
                            "    STRATEGY NFP\n"
                            "    DATA\n"
                            "        ID     train\n"
                            "        DBFILE tiny.db\n"
                            "    ENDDATA\n"
                            "    DATA\n"
                            "        ID     val\n"
                            "        DBFILE val.db\n"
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
  // The centres below the smallest cutoff of the bounds of RCUT2B.
  const CliRun r = train(arch("Ta Ta", "", "LIN 4 1.0 3.5") + block);
  const std::string rep = one_line(r.what + "\n" + r.err + "\n" + r.out);
  INFO("status " << r.status << "\n" << rep);
  CHECK(r.status == 1);
  CHECK(rep.find(kRefusal) != std::string::npos);
  CHECK_FALSE(fs::exists("tiny.pot"));
}
#endif
