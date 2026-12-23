// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train of a training configuration whose many-body term is a
// DESCRIPTOR block alone, without an INIT2B or INITMB line: the block
// switches the term on, so a plain fit and a nested fit of it train, and
// so does the configuration that tadah hpo prints of such three files. A
// block under INITMB false is refused, naming the block, and a
// configuration with neither a term nor a block is refused as before.
// Before the fix: every run of such a configuration exited 1 before the
// fit with "tadah train: INIT2B and INITMB are both false, so the
// potential has no term; tadah train needs INIT2B true or INITMB true".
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

namespace {

namespace fs = std::filesystem;

/* A scratch directory; w/, the working directory while it lives, holds
 * base.db and val.db, copies of a Ta dataset of the tutorial, and the
 * files of a case, and the standard output and error of its runs stand
 * beside it. Restored and removed on exit. */
struct Scratch {
  fs::path root, old;
  explicit Scratch(const std::string &name)
      : root(fs::temp_directory_path() /
             ("tadah_train_block_term_" + name + "_" +
              std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "w");
    const fs::path data =
        fs::path(TADAH_TUTORIAL_DIR) / "data" / "ta_elastic.tadahdb";
    fs::copy_file(data, root / "w" / "base.db");
    fs::copy_file(data, root / "w" / "val.db");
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

/* The block of the page DM_Embed. */
const char *const kBlock = "DESCRIPTOR ta DM_Embed\n"
                           "  PAIRS Ta Ta\n"
                           "  DENSITY\n"
                           "    BASIS Blip5\n"
                           "    FORM NONNEG\n"
                           "    CENTRES 1.0 2.5 4.0\n"
                           "    ETA 1.5 1.5 1.5\n"
                           "    AMPLITUDES 0.4 0.2 0.1\n"
                           "    CUTOFF\n"
                           "      TYPE Cut_Poly7\n"
                           "      RADIUS 6.0\n"
                           "    ENDCUTOFF\n"
                           "  ENDDENSITY\n"
                           "  EMBEDDING\n"
                           "    BASIS Gaussian\n"
                           "    CENTRES 0.0 0.5 1.0 1.5\n"
                           "    WIDTHS 0.5 0.5 0.5 0.5\n"
                           "    REFERENCE ZERO\n"
                           "    ENVELOPE\n"
                           "      TYPE Smoothstep4\n"
                           "      CUTOFF 2.0\n"
                           "    ENDENVELOPE\n"
                           "  ENDEMBEDDING\n"
                           "ENDDESCRIPTOR\n";

const char *const kPlainFit = "FITMODE\n"
                              "  DATA\n"
                              "    DBFILE base.db\n"
                              "  ENDDATA\n"
                              "ENDFITMODE\n";

/* A nested fit of base.db, validated on val.db, which fits the first
 * amplitude of the density of the block. */
const char *const kNestedFit = "FITMODE\n"
                               "  STRATEGY NFP\n"
                               "  VERBOSE 0\n"
                               "  DATA\n"
                               "    ID     base\n"
                               "    DBFILE base.db\n"
                               "  ENDDATA\n"
                               "  DATA\n"
                               "    ID     val\n"
                               "    DBFILE val.db\n"
                               "  ENDDATA\n"
                               "  STAGE1\n"
                               "    TRAINING  base\n"
                               "  ENDSTAGE1\n"
                               "  STAGE2\n"
                               "    VALIDATION  val\n"
                               "    FIT ta.density.amplitudes (1) 0.3 0.5\n"
                               "    SOLVER\n"
                               "      LIB      NLOPT\n"
                               "      ALGO     LN_BOBYQA\n"
                               "      MAXEVAL  2\n"
                               "    ENDSOLVER\n"
                               "  ENDSTAGE2\n"
                               "ENDFITMODE\n";

/* The reproducer: ATOM, WATOM and MODEL, the lines @p more, the block when
 * @p block, and the FITMODE block @p fit. */
std::string configuration(const std::string &fit, const std::string &more = "",
                          bool block = true) {
  return std::string("ATOM Ta\n"
                     "WATOM 1\n"
                     "MODEL M_BLR BF_Linear\n") +
         more + (block ? kBlock : "") + fit;
}

/* Writes block.train, @p config, and runs tadah train -c block.train -o
 * block.pot. */
CliRun train(const std::string &config) {
  std::ofstream("block.train") << config;
  return run_tadah({"tadah", "train", "-c", "block.train", "-o", "block.pot"});
}

std::string reported(const CliRun &r) {
  return r.what + "\n" + r.err + "\n" + r.out;
}

const char *const kInactive =
    "DM_Embed: DESCRIPTOR blocks are inactive under INITMB false";
const char *const kNoTerm =
    "tadah train: INIT2B and INITMB are both false, so the potential has no "
    "term; tadah train needs INIT2B true or INITMB true";

}  // namespace

/* Pins: the plain fit of the reproducer, a DESCRIPTOR block without an
 * INIT2B or INITMB line, exits 0 and writes a potential whose many-body
 * term is on.
 * Before the fix: exit 1 before the fit with "tadah train: INIT2B and
 * INITMB are both false, ...", and no potential. */
TEST_CASE("Subcommand: train fits a configuration whose many-body term is "
          "a DESCRIPTOR block alone",
          "[TadahCLI][train][dm_embed]") {
  Scratch s("plain");
  const CliRun r = train(configuration(kPlainFit));
  INFO("status " << r.status << "\n" << reported(r));
  CHECK(r.status == 0);
  REQUIRE(fs::exists("block.pot"));
  const std::string pot = slurp("block.pot");
  CHECK(std::regex_search(pot, std::regex("\nINITMB +true\n")));
  CHECK(pot.find("DESCRIPTOR ta DM_Embed") != std::string::npos);
}

/* Pins: the block under an INITMB false line is refused with the message
 * that names the blocks, also without an INIT2B line, and a configuration
 * with neither a term nor a block with the message that names INIT2B and
 * INITMB; neither writes a potential.
 * Before the fix: the first exited 1 with "tadah train: INIT2B and INITMB
 * are both false, ...". */
TEST_CASE("Subcommand: train refuses a DESCRIPTOR block under INITMB false "
          "and a configuration without a term",
          "[TadahCLI][train][dm_embed]") {
  Scratch s("refused");
  {
    const CliRun r = train(configuration(kPlainFit, "INITMB false\n"));
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(reported(r).find(kInactive) != std::string::npos);
    CHECK(reported(r).find("INIT2B and INITMB are both false") ==
          std::string::npos);
    CHECK_FALSE(fs::exists("block.pot"));
  }
  {
    const CliRun r = train(configuration(kPlainFit, "", false));
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(r.what == kNoTerm);
    CHECK_FALSE(fs::exists("block.pot"));
  }
}

#ifdef TADAH_ENABLE_SOLVERS
/* Pins: the nested fit (STRATEGY NFP) of the reproducer exits 0 and writes
 * a potential, and under INITMB false it is refused with the message that
 * names the blocks.
 * Before the fix: both exited 1 before the fit with "tadah train: INIT2B
 * and INITMB are both false, ...". */
TEST_CASE("Subcommand: train runs a nested fit whose many-body term is a "
          "DESCRIPTOR block alone",
          "[TadahCLI][train][nfp][dm_embed]") {
  Scratch s("nested");
  {
    const CliRun r = train(configuration(kNestedFit));
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 0);
    CHECK(fs::exists("block.pot"));
  }
  fs::remove("block.pot");
  {
    const CliRun r = train(configuration(kNestedFit, "INITMB false\n"));
    INFO("status " << r.status << "\n" << reported(r));
    CHECK(r.status == 1);
    CHECK(reported(r).find(kInactive) != std::string::npos);
    CHECK_FALSE(fs::exists("block.pot"));
  }
}

/* Pins: tadah hpo, retired, of three files whose configuration has the
 * block alone prints a configuration that, it says, runs with tadah train,
 * and tadah train -c of it exits 0 and writes a potential.
 * Before the fix: tadah hpo said so, and tadah train refused the
 * configuration with "tadah train: INIT2B and INITMB are both false,
 * ...". */
TEST_CASE("Subcommand: hpo of a configuration whose many-body term is a "
          "DESCRIPTOR block alone prints a configuration that trains",
          "[TadahCLI][train][nfp][dm_embed]") {
  Scratch s("hpo");
  std::ofstream("config.tadah") << configuration("DBFILE base.db\n");
  std::ofstream("config.val") << "DBFILE val.db\n";
  std::ofstream("config.hpo") << "OPTIMIZER\n"
                                 "LIB NLOPT\n"
                                 "ALGO LN_BOBYQA\n"
                                 "MAXEVAL 2\n"
                                 "ENDOPTIMIZER\n"
                                 "LOSS L2\n"
                                 "PC_ERMSE 0 1\n"
                                 "OPTIM ta.density.amplitudes (1) 0.3 0.5\n";
  const CliRun retired = run_tadah({"tadah", "hpo", "-c", "config.tadah",
                                    "--hpotarget", "config.hpo",
                                    "--validation", "config.val"});
  INFO("tadah hpo: status " << retired.status << "\n" << reported(retired));
  CHECK(retired.status == 1);
  CHECK(retired.what.rfind("tadah hpo is retired: ", 0) == 0);
  CHECK(retired.what.find("it runs with: tadah train -c nested.train") !=
        std::string::npos);
  std::ofstream("nested.train") << retired.out;
  const CliRun r =
      run_tadah({"tadah", "train", "-c", "nested.train", "-o", "block.pot"});
  INFO("nested.train:\n" << retired.out << "\nstatus " << r.status
                         << "\n" << reported(r));
  CHECK(r.status == 0);
  CHECK(fs::exists("block.pot"));
}
#endif
