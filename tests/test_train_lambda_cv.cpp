// SPDX-License-Identifier: LGPL-2.1-or-later
// FIT LAMBDA by cross-validation: the line LAMBDA_CRITERION GCV or LOO in the
// SOLVER block of a stage under FIT LAMBDA.
//
// A plain fit of a pair potential to the equation of state of the tutorial
// of Nested Fitting with LAMBDA_CRITERION GCV, and one with LOO, run; each
// prints, in the head of its balance table and in the training record of
// its potential, the LAMBDA it chose and its cross-validation r/sigma. A
// dry run refuses LAMBDA_CRITERION with a fixed LAMBDA, under an algorithm
// other than TADAH:SVD_EVIDENCE, and with POSTERIOR true.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>

#include <cstdio>
#include <cstdlib>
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

/* The datasets of the equation of state in a scratch directory, the
 * working directory. Restored and removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_train_lambda_cv_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root);
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / f);
    fs::current_path(root);
  }
  ~Scratch() {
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

/* Runs `tadah <args...>` in process, with its standard output and error in
 * files of the working directory. */
CliRun run_tadah(std::vector<std::string> args) {
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  argv.push_back(nullptr);
  CliRun r;
  std::cout.flush();
  std::cerr.flush();
  std::fflush(stdout);
  std::fflush(stderr);
  const int saved_out = ::dup(STDOUT_FILENO), saved_err = ::dup(STDERR_FILENO);
  const int fo = ::open("run.stdout", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  const int fe = ::open("run.stderr", O_WRONLY | O_CREAT | O_TRUNC, 0644);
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
  r.out = slurp("run.stdout");
  r.err = slurp("run.stderr");
  return r;
}

/* A plain fit of a pair potential of six blips to both datasets under
 * FIT LAMBDA, with an energy error scale of 2 meV/atom; @p solver_lines go
 * into the SOLVER block of the stage. */
std::string configuration(const std::string &solver_lines) {
  return "INIT2B     true\n"
         "TYPE2B     D2_Blip5 6 6 Ta Ta\n"
         "RCTYPE2B   Cut_PT\n"
         "RCUT2B     5.3\n"
         "CGRID2B    LIN 6 2.4 4.4\n"
         "SGRID2B    LIN 6 1.2 1.2\n"
         "MODEL      M_BLR BF_Linear\n"
         "FITMODE\n"
         "    DATA\n"
         "        DBFILE  ta_eos_train.tadahdb ta_eos_val.tadahdb\n"
         "    ENDDATA\n"
         "    STAGE1\n"
         "        FIT LAMBDA\n"
         "        OBJECTIVE\n"
         "            ESIGMA 2\n"
         "        ENDOBJECTIVE\n"
         "        SOLVER\n" +
         solver_lines +
         "        ENDSOLVER\n"
         "    ENDSTAGE1\n"
         "ENDFITMODE\n";
}

}  // namespace

/* Pins: a plain fit with LAMBDA_CRITERION GCV, and one with LOO, run and
 * print the head of the balance table "Fit balance: FIT LAMBDA (GCV:
 * <LAMBDA>, cross-validation r/sigma <e>); ..." (LOO for the other), a
 * LAMBDA and an error above 0, the same line in the training record of the
 * potential, and the start report says "FIT LAMBDA  by GCV" (LOO) and
 * leaves out ALPHA and BETA, which start the evidence approximation alone
 * (a written ALPHA is "not used under LAMBDA_CRITERION GCV"); the two
 * criteria choose different LAMBDA values, and the
 * evidence approximation, without the line, prints its own head.
 * Before the fix: the configuration is refused (LAMBDA_CRITERION is no key
 * of a SOLVER block). */
TEST_CASE("A plain fit with LAMBDA_CRITERION prints the LAMBDA it chose "
          "and its cross-validation error",
          "[train][lambda][cv]") {
  Scratch scratch;
  // The head, wrapped at any space; a LAMBDA at an end of the range searched
  // is said to be there.
  const std::regex head(
      R"(Fit balance: FIT LAMBDA \((GCV|LOO): ([^\s,]+)((?:\s+at\s+the\s+)"
      R"((?:low|high)\s+end\s+of\s+the\s+searched\s+range)?),\s+)"
      R"(cross-validation\s+r/sigma\s+(\S+)\);)");
  std::vector<std::string> chosen;
  for (const std::string criterion : {"GCV", "LOO"}) {
    std::ofstream("fit.train")
        << configuration("            LAMBDA_CRITERION " + criterion + "\n");
    const CliRun fit =
        run_tadah({"tadah", "train", "-c", "fit.train", "-o", "pot.tadah"});
    INFO(criterion << ": " << fit.what << fit.err << fit.out);
    REQUIRE(fit.status == 0);
    std::smatch m;
    REQUIRE(std::regex_search(fit.out, m, head));
    CHECK(m[1] == criterion);
    const double lambda = std::strtod(m[2].str().c_str(), nullptr);
    const double error = std::strtod(m[4].str().c_str(), nullptr);
    CHECK(lambda > 0.0);
    CHECK(error > 0.0);
    chosen.push_back(m[2]);
    // The same head in the training record of the potential.
    // The record's lines open with "# ".
    const std::string pot =
        std::regex_replace(slurp("pot.tadah"), std::regex("\n#"), "\n");
    std::smatch r;
    REQUIRE(std::regex_search(pot, r, head));
    for (std::size_t g = 1; g <= 4; ++g) CHECK(r[g] == m[g]);
    CHECK(fit.out.find("evidence approximation") == std::string::npos);
    // The start report names the criterion on the line FIT LAMBDA.
    CHECK(fit.out.find("LAMBDA  by " + criterion) != std::string::npos);
    CHECK(fit.out.find("by the evidence") == std::string::npos);
    // ALPHA and BETA start the evidence approximation alone.
    CHECK(fit.out.find("the start of the evidence") == std::string::npos);
    CHECK(fit.out.find("BETA") == std::string::npos);
  }
  // A written ALPHA is said not to be used.
  std::string alpha =
      configuration("            LAMBDA_CRITERION GCV\n");
  alpha.replace(alpha.find("            ESIGMA 2\n"), 0,
                "            ALPHA 2\n");
  std::ofstream("alpha.train") << alpha;
  const CliRun a =
      run_tadah({"tadah", "train", "-c", "alpha.train", "--dry-run"});
  INFO(a.what << a.err << a.out);
  CHECK(a.status == 0);
  CHECK(a.out.find("2: not used under LAMBDA_CRITERION GCV") !=
        std::string::npos);
  CHECK(a.out.find("the start of the evidence") == std::string::npos);
  CHECK(chosen[0] != chosen[1]);

  std::ofstream("ea.train") << configuration("            LIB TADAH\n"
                                             "            ALGO SVD_EVIDENCE\n");
  const CliRun ea =
      run_tadah({"tadah", "train", "-c", "ea.train", "-o", "pot.tadah"});
  INFO(ea.what << ea.err);
  REQUIRE(ea.status == 0);
  CHECK(ea.out.find("Fit balance: FIT LAMBDA (evidence approximation: ") !=
        std::string::npos);
  CHECK(ea.out.find("the start of the evidence") != std::string::npos);
}

/* Pins: a dry run refuses LAMBDA_CRITERION with a fixed LAMBDA, naming the
 * criterion, the LAMBDA and FIT LAMBDA; under TADAH:QR, an algorithm that
 * does not take it, naming the key; with POSTERIOR true, naming both; and
 * FIT LAMBDA by GCV beside an intercept of BIAS true, naming the
 * criterion, not the evidence approximation.
 * Before the fix: each is refused as a line of an unknown key. */
TEST_CASE("LAMBDA_CRITERION is refused without FIT LAMBDA and with "
          "POSTERIOR true",
          "[train][lambda][cv]") {
  Scratch scratch;
  std::string fixed = configuration("            LIB TADAH\n"
                                    "            ALGO SVD_EVIDENCE\n"
                                    "            LAMBDA_CRITERION GCV\n");
  fixed.replace(fixed.find("        FIT LAMBDA\n"),
                std::string("        FIT LAMBDA\n").size(), "");
  fixed.replace(fixed.find("            ESIGMA 2\n"),
                std::string("            ESIGMA 2\n").size(),
                "            ESIGMA 2\n            LAMBDA 0.01\n");
  std::ofstream("fixed.train") << fixed;
  const CliRun f =
      run_tadah({"tadah", "train", "-c", "fixed.train", "--dry-run"});
  CHECK(f.status != 0);
  INFO(f.what << f.err);
  CHECK((f.what + f.err).find("LAMBDA_CRITERION GCV chooses the LAMBDA of "
                              "FIT LAMBDA, and the fit has a fixed LAMBDA "
                              "0.01") != std::string::npos);

  std::string qr = configuration("            LIB TADAH\n"
                                 "            ALGO QR\n"
                                 "            LAMBDA_CRITERION LOO\n");
  qr.replace(qr.find("        FIT LAMBDA\n"),
             std::string("        FIT LAMBDA\n").size(), "");
  std::ofstream("qr.train") << qr;
  const CliRun g = run_tadah({"tadah", "train", "-c", "qr.train", "--dry-run"});
  CHECK(g.status != 0);
  INFO(g.what << g.err);
  CHECK((g.what + g.err).find("LAMBDA_CRITERION") != std::string::npos);

  std::ofstream("post.train")
      << configuration("            LAMBDA_CRITERION GCV\n"
                       "            POSTERIOR true\n");
  const CliRun h =
      run_tadah({"tadah", "train", "-c", "post.train", "--dry-run"});
  CHECK(h.status != 0);
  INFO(h.what << h.err);
  CHECK((h.what + h.err).find("POSTERIOR true keeps the posterior of the "
                              "evidence approximation, and FIT LAMBDA "
                              "chooses LAMBDA by LAMBDA_CRITERION GCV") !=
        std::string::npos);

  std::string bias = configuration("            LAMBDA_CRITERION GCV\n");
  bias.replace(bias.find("MODEL "), 0, "BIAS       true\n");
  std::ofstream("bias.train") << bias;
  const CliRun b =
      run_tadah({"tadah", "train", "-c", "bias.train", "--dry-run"});
  CHECK(b.status != 0);
  INFO(b.what << b.err);
  CHECK((b.what + b.err).find("FIT LAMBDA fits LAMBDA by generalised "
                              "cross-validation (LAMBDA_CRITERION GCV) with "
                              "TADAH:SVD_EVIDENCE, which penalises every "
                              "linear parameter alike") != std::string::npos);
  CHECK((b.what + b.err).find("evidence approximation") == std::string::npos);
}
