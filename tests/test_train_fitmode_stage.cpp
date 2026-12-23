// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with a FITMODE block: what stage 1 fits and holds. Each line
// of the stage gives the potential, key line for key line, that its keys of
// a configuration without the block give: FIX WEIGHTS with values is
// FIXINDEX with FIXWEIGHT; FIX LINEAR, and FIX WEIGHTS without values, hold
// the WEIGHTS of an included potential; FIT LAMBDA is LAMBDA -1 with OALGO
// 3; FORM KERNEL is the third value 2 of MODEL M_KRR; FIT LINEAR is the
// default. What the stage cannot fit or hold is refused at its line, with
// the whole text, and the configuration the text asks for fits.
// Before the fix: FIX of a nonlinear parameter or a setting, FIX under NORM
// true or under the kernel system, two FIX lines of one linear parameter,
// FIX without values of a potential whose fit draws its basis, and FORM
// KERNEL of a model other than M_KRR are not refused with these texts (the
// fit refuses some in the names FIXINDEX and MODEL, and fits FORM KERNEL of
// M_BLR as the sum); the refusal of an ALGO beside FIT LAMBDA asks for a
// line that is refused.
// FIX LINEAR of WEIGHTS whose number of values is not that of the linear
// parameters of the model is refused at its line, with the two numbers.
// Before that fix: of fewer values (a copy with BIAS true), the fit holds
// the first linear parameters at the values in order and fits the rest,
// though the start report says that FIX LINEAR holds every one; of more,
// the fit refuses it in the name FIXINDEX.
// FIX WEIGHTS with a list and no values, which holds each parameter it
// lists at its value in WEIGHTS, is refused at its line for the same
// mismatch, with the two numbers. Before that fix: of fewer values (a copy
// with BIAS true), the fit holds the nine values one parameter off (the
// intercept at the first, each descriptor coefficient at the value of the
// next); of more, it holds the listed parameters at the values of their
// numbers; neither with a message.
// The potential holds the keys of the architecture alone: no FIXINDEX,
// FIXWEIGHT or OALGO line, and MODEL without its third value; the cases
// that read the lowering in those lines were reversed on purpose, and read
// it in the coefficients the fit gives.
// Each example of the MODEL line of the blueprint trains. Before the fix:
// the example M_KRR Kern_RBF 1, a third value that a configuration
// refuses as retired.
#include "catch2/catch.hpp"
#include "fit_without_block.h"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/blueprint_parser.h>
#include <tadah/mlip/training_record.h>

#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif

namespace {

namespace fs = std::filesystem;

/* The layout of the tutorial in a scratch directory: data/ with the
 * datasets of units 1 and 2, and tutorial/unit/, the working directory of a
 * case, where the configurations name the data as ../../data/. Restored and
 * removed on exit. */
struct Tutorial {
  fs::path root, old;
  Tutorial()
      : root(fs::temp_directory_path() /
             ("tadah_train_fitmode_stage_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    fs::create_directories(root / "tutorial" / "unit");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_md_train.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    fs::current_path(root / "tutorial" / "unit");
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
 * standard output and error in files. main() maps an escaping exception to
 * status 1, and so does this. */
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

/* The key lines of the potential file @p path: its lines that are no
 * comment and not blank, in order. */
std::vector<std::string> key_lines(const std::string &path) {
  std::vector<std::string> out;
  std::istringstream in(slurp(path));
  std::string line;
  while (std::getline(in, line))
    if (!line.empty() && line[0] != '#' &&
        line.find_first_not_of(" \t") != std::string::npos)
      out.push_back(line);
  return out;
}

/* The values of the key line of @p key of the potential @p path, as
 * written; empty for none. */
std::vector<std::string> key_values(const std::string &path,
                                    const std::string &key) {
  for (const std::string &l : key_lines(path)) {
    std::istringstream words(l);
    std::string first, v;
    words >> first;
    if (first != key)
      continue;
    std::vector<std::string> out;
    while (words >> v)
      out.push_back(v);
    return out;
  }
  return {};
}

/* Runs tadah train -c @p config -o @p out -v 0 and requires status 0. A
 * configuration without a FITMODE block, which tadah train refuses, is the
 * plain fit of its context (fit_without_block.h): the potential of today's
 * form. */
void train(const std::string &config, const std::string &out) {
  if (!tadah_tests::has_fitmode_line(config)) {
    tadah_tests::fit_without_block(config, out);
    return;
  }
  const CliRun r =
      run_tadah({"tadah", "train", "-c", config, "-o", out, "-v", "0"});
  INFO(config + ":\n" + slurp(config) + r.what + r.err);
  REQUIRE(r.status == 0);
}

/* The refusal of tadah train -c @p config -o refused.tadah: what it prints
 * after "ERROR: ", "" when it is not refused; requires that the output is
 * not written. */
std::string refusal(const std::string &config) {
  std::remove("refused.tadah");
  const CliRun r = run_tadah(
      {"tadah", "train", "-c", config, "-o", "refused.tadah", "-v", "0"});
  CHECK_FALSE(fs::exists("refused.tadah"));
  if (r.status == 0)
    return std::string();
  std::string text = r.what.empty() ? r.err : r.what;
  if (text.rfind("ERROR: ", 0) == 0)
    text = text.substr(7);
  while (!text.empty() && text.back() == '\n')
    text.pop_back();
  return text;
}

/* The seven architecture lines of unit1/config.train: 9 coefficients. */
const char *const kArch = "INIT2B     true\n"
                          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                          "RCTYPE2B   Cut_PT\n"
                          "RCUT2B     5.3\n"
                          "CGRID2B    LIN 9 2.0 4.0\n"
                          "SGRID2B    LIN 9 2.25 2.25\n"
                          "MODEL      M_BLR BF_Linear\n";

/* The architecture of unit 1 with a kernel of M_KRR: lines 1 to 9. */
std::string krr_arch() {
  std::string arch = kArch;
  arch.replace(arch.find("M_BLR BF_Linear\n"), 16,
               "M_KRR Kern_RBF\n"
               "MPARAMS    1.0\n"
               "SBASIS     10\n");
  return arch;
}

/* The architecture lines of unit2/config.train in C^3 forms (DM_REAM of
 * a Gaussian density and Gaussian embedding functions in place of
 * DM_mBlipEnv): 28 coefficients. */
const char *const kArch2 = "INIT2B     true\n"
                           "TYPE2B     D2_Blip5 17 17 Ta Ta\n"
                           "RCTYPE2B   Cut_PT\n"
                           "RCUT2B     6.5\n"
                           "CGRID2B    LIN 17 2.0 6.0\n"
                           "SGRID2B    LIN 17 2.0 2.0\n"
                           "INITMB     true\n"
                           "TYPEMB     DM_REAM 1 1 1 1 11 11 0 0 Ta Ta\n"
                           "RCTYPEMB   Cut_PT\n"
                           "RCUTMB     5.0\n"
                           "CGRIDMB    0.0\n"
                           "SGRIDMB    0.2\n"
                           "WATOM      3.0\n"
                           "CEMBFUNC   0 1 2 3 4 5 6 7 8 9 10\n"
                           "SEMBFUNC   1 1 1 1 1 1 1 1 1 1 1\n"
                           "RHOFORM    NONNEG\n"
                           "AMPGRIDMB  1.0\n"
                           "MODEL      M_BLR BF_Linear\n";

/* The objective of unit 2: energies, forces and stresses, with their error
 * scales, as lines of a configuration without the block. */
const char *const kObjective2 = "FORCE      true\n"
                                "STRESS     true\n"
                                "ESIGMA     2\n"
                                "FSIGMA     0.1\n"
                                "SSIGMA     0.5\n";

/* The same objective as the OBJECTIVE block of a stage. */
const char *const kObjectiveBlock2 = "        OBJECTIVE\n"
                                     "            FORCE   true\n"
                                     "            STRESS  true\n"
                                     "            ESIGMA  2\n"
                                     "            FSIGMA  0.1\n"
                                     "            SSIGMA  0.5\n"
                                     "        ENDOBJECTIVE\n";

/* A configuration of the lines @p head (the architecture, or a CONFIG line
 * of a potential) and a FITMODE block of one DATA block of @p dataset, with
 * the lines of STAGE1 @p stage (none: no STAGE1 block). */
std::string with_block(const std::string &head, const std::string &stage,
                       const std::string &dataset = "ta_eos_train.tadahdb") {
  return head + "FITMODE\n"
                "    DATA\n"
                "        DBFILE  ../../data/" +
         dataset + "\n    ENDDATA\n" +
         (stage.empty() ? std::string()
                        : "    STAGE1\n" + stage + "    ENDSTAGE1\n") +
         "ENDFITMODE\n";
}

/* A configuration without the block: @p head and a DBFILE line of
 * @p dataset. */
std::string without_block(const std::string &head,
                          const std::string &dataset = "ta_eos_train.tadahdb") {
  return head + "DBFILE     ../../data/" + dataset + "\n";
}

/* The configuration that tadah train prints on standard output as it
 * refuses @p text, a configuration without the block: the same fit with
 * the block. */
std::string printed_with_block(const std::string &text) {
  write("without.train", text);
  const CliRun r = run_tadah({"tadah", "train", "-c", "without.train"});
  INFO(text + r.what + r.err);
  REQUIRE(r.status == 1);
  REQUIRE(r.out.find("\nFITMODE\n") != std::string::npos);
  return r.out;
}

/* Requires that the configurations @p today (without the block) and
 * @p block (with it) give potentials of the same key lines. */
void same_potential(const std::string &today, const std::string &block) {
  write("today.train", today);
  train("today.train", "today.tadah");
  write("block.train", block);
  train("block.train", "block.tadah");
  CHECK(key_lines("block.tadah") == key_lines("today.tadah"));
}

}  // namespace

TEST_CASE("tadah train: FIX WEIGHTS with values is FIXINDEX with FIXWEIGHT, "
          "and FIT LAMBDA is LAMBDA -1 with OALGO 3",
          "[TadahCLI][fitmode]") {
  Tutorial dir;
  const std::string fixed = "FIXINDEX   26 27 28\n"
                            "FIXWEIGHT  8.4 10.2 12.0\n";
  const std::string evidence = "OALGO      3\n"
                               "LAMBDA     -1\n";
  SECTION("FIX WEIGHTS (26-28) 8.4 10.2 12.0") {
    same_potential(
        without_block(kArch2 + std::string(kObjective2) + fixed,
                      "ta_md_train.tadahdb"),
        with_block(kArch2,
                   "        FIX  WEIGHTS (26-28) 8.4 10.2 12.0\n" +
                       std::string(kObjectiveBlock2),
                   "ta_md_train.tadahdb"));
    CHECK(key_values("block.tadah", "FIXINDEX").empty());
    CHECK(key_values("block.tadah", "FIXWEIGHT").empty());
    // The coefficients held, at their values.
    const std::vector<std::string> w = key_values("block.tadah", "WEIGHTS");
    REQUIRE(w.size() >= 28u);
    CHECK(std::stod(w[25]) == 8.4);
    CHECK(std::stod(w[26]) == 10.2);
    CHECK(std::stod(w[27]) == 12.0);
  }
  SECTION("FIT LAMBDA") {
    same_potential(without_block(kArch2 + std::string(kObjective2) + evidence,
                                 "ta_md_train.tadahdb"),
                   with_block(kArch2,
                              "        FIT  LAMBDA\n" +
                                  std::string(kObjectiveBlock2),
                              "ta_md_train.tadahdb"));
    CHECK(key_values("block.tadah", "OALGO").empty());
    // The record is the block as the run resolved it: no LAMBDA line, which
    // the evidence approximation fits; as a configuration it fits again.
    std::string record;
    for (const std::string &l :
         tadah::mlip::read_training_record("block.tadah").lines) {
      if (l.rfind("Fit balance", 0) == 0)
        break;
      CHECK(l.find("LAMBDA ") == std::string::npos);
      record += l + "\n";
    }
    write("again.train", kArch2 + record);
    train("again.train", "again.tadah");
    // The same potential, key line for key line: the record writes out the
    // second values of FSIGMA and SSIGMA and the RANK_TOL that their
    // defaults give, settings of the fit that no key line shows.
    CHECK(key_lines("again.tadah") == key_lines("block.tadah"));
    CHECK(key_values("again.tadah", "OALGO").empty());
  }
  SECTION("FIT LAMBDA beside FIX WEIGHTS (26-28) 8.4 10.2 12.0") {
    same_potential(
        without_block(kArch2 + std::string(kObjective2) + evidence + fixed,
                      "ta_md_train.tadahdb"),
        with_block(kArch2,
                   "        FIT  LAMBDA\n"
                   "        FIX  WEIGHTS (26-28) 8.4 10.2 12.0\n" +
                       std::string(kObjectiveBlock2),
                   "ta_md_train.tadahdb"));
  }
}

TEST_CASE("tadah train: FORM KERNEL is MODEL M_KRR with the third value 2, "
          "and FIT LINEAR is the default",
          "[TadahCLI][fitmode]") {
  Tutorial dir;
  SECTION("FORM KERNEL of M_KRR Kern_RBF") {
    std::string today = krr_arch();
    today.replace(today.find("Kern_RBF"), 8, "Kern_RBF 2");
    same_potential(without_block(today),
                   with_block(krr_arch(), "        OBJECTIVE\n"
                                          "            FORM  KERNEL\n"
                                          "        ENDOBJECTIVE\n"));
    CHECK(key_values("block.tadah", "MODEL") ==
          std::vector<std::string>{"M_KRR", "Kern_RBF"});
  }
  SECTION("FIT LINEAR") {
    same_potential(without_block(kArch),
                   with_block(kArch, "        FIT  LINEAR\n"));
  }
}

/* Pins: a fit of FORM KERNEL refuses a setting that the kernel system
 * would ignore (FORCE true, STRESS true) with a message that names the
 * kernel fit and the fit of the sum by the lines a configuration takes,
 * FORM KERNEL and MODEL M_KRR Kern_Linear, and each configuration it
 * offers fits: the FORM line deleted, or the setting false.
 * Before the fix: the refusal named the fit MODEL M_KRR Kern_Linear 2 and
 * offered "Implementation 1 (MODEL M_KRR Kern_Linear 1)", two lines that a
 * configuration refuses as retired. */
TEST_CASE("tadah train: the refusal of a setting that FORM KERNEL would "
          "ignore names FORM KERNEL and MODEL M_KRR <kernel>, and the "
          "configurations it offers fit",
          "[TadahCLI][fitmode][krr]") {
  Tutorial dir;
  std::string arch = kArch;
  arch.replace(arch.find("M_BLR BF_Linear\n"), 16,
               "M_KRR Kern_Linear\n"
               "SBASIS     10\n");
  struct Case {
    const char *setting, *fits;
  };
  for (const Case &c : {Case{"FORCE", "the forces"},
                        Case{"STRESS", "the stresses"}}) {
    DYNAMIC_SECTION(c.setting << " true") {
      const std::string key = c.setting;
      const auto objective = [&](const std::string &form,
                                 const std::string &value) {
        return "        OBJECTIVE\n" + form + "            " + key + "  " +
               value + "\n        ENDOBJECTIVE\n";
      };
      const std::string kernel = "            FORM  KERNEL\n";
      write("t.train", with_block(arch, objective(kernel, "true")));
      CHECK(refusal("t.train") ==
            "FORM KERNEL fits the energies per atom of whole structures over "
            "ESIGMA, without forces, stresses or priorities: " + key +
                " true would be ignored. MODEL M_KRR Kern_Linear without FORM "
                "KERNEL fits " + c.fits + "; FORM KERNEL fits with " + key +
                " false.");
      write("sum.train", with_block(arch, objective("", "true")));
      train("sum.train", "sum.tadah");
      write("kernel.train", with_block(arch, objective(kernel, "false")));
      train("kernel.train", "kernel.tadah");
    }
  }
}

/* Pins: the refusal of an OALGO other than the default under the kernel
 * fit, which the plain fit of a configuration without the block gives (a
 * configuration with the block refuses an OALGO line as retired), offers
 * two configurations that tadah train takes, and each does what the
 * refusal says: MODEL M_KRR Kern_Linear without FORM KERNEL solves with the
 * algorithm of the SOLVER block (ALGO CHOLESKY is the fit of OALGO 4), and
 * FORM KERNEL without an OALGO line is the kernel fit.
 * Before the fix: the refusal offered "OALGO 1 or OALGO 1 1e-8" beside FORM
 * KERNEL and a fit "with OALGO", lines that a configuration with the block
 * refuses as retired. */
TEST_CASE("tadah train: the refusal of an OALGO under the kernel fit offers "
          "configurations that fit as it says",
          "[TadahCLI][fitmode][krr]") {
  Tutorial dir;
  std::string sum = kArch;
  sum.replace(sum.find("M_BLR BF_Linear\n"), 16,
              "M_KRR Kern_Linear\n"
              "SBASIS     10\n");
  std::string kernel = sum;
  kernel.replace(kernel.find("Kern_Linear\n"), 12, "Kern_Linear 2\n");
  write("oalgo.train", without_block(kernel + "OALGO      4\n"));
  CHECK(tadah_tests::refusal_without_block("oalgo.train", "oalgo.tadah") ==
        "FORM KERNEL solves (K + LAMBDA sigma^2 I) w = t by Cholesky and "
        "reads no OALGO: OALGO 4 would be ignored. MODEL M_KRR Kern_Linear "
        "without FORM KERNEL solves with the algorithm of the SOLVER block "
        "of STAGE1 (LIB and ALGO); FORM KERNEL fits without an OALGO line.");
  SECTION("MODEL M_KRR Kern_Linear without FORM KERNEL, ALGO CHOLESKY") {
    same_potential(without_block(sum + "OALGO      4\n"),
                   with_block(sum, "        SOLVER\n"
                                   "            LIB   TADAH\n"
                                   "            ALGO  CHOLESKY\n"
                                   "        ENDSOLVER\n"));
  }
  SECTION("FORM KERNEL without an OALGO line") {
    same_potential(without_block(kernel),
                   with_block(sum, "        OBJECTIVE\n"
                                   "            FORM  KERNEL\n"
                                   "        ENDOBJECTIVE\n"));
  }
}

TEST_CASE("tadah train: FIX LINEAR and FIX WEIGHTS without values hold the "
          "WEIGHTS of an included potential, as FIXINDEX with FIXWEIGHT does",
          "[TadahCLI][fitmode]") {
  Tutorial dir;
  write("unit1.train", without_block(kArch));
  train("unit1.train", "unit1.tadah");
  const std::vector<std::string> w = key_values("unit1.tadah", "WEIGHTS");
  REQUIRE(w.size() == 9);
  SECTION("FIX LINEAR") {
    std::string values;
    for (const std::string &v : w)
      values += " " + v;
    same_potential(without_block("CONFIG     unit1.tadah\n"
                                 "FIXINDEX   1 2 3 4 5 6 7 8 9\n"
                                 "FIXWEIGHT " +
                                 values + "\n"),
                   with_block("CONFIG  unit1.tadah\n",
                              "        FIX  LINEAR\n"));
    CHECK(key_values("block.tadah", "WEIGHTS") == w);
  }
  SECTION("FIX WEIGHTS (2,4-5)") {
    same_potential(without_block("CONFIG     unit1.tadah\n"
                                 "FIXINDEX   2 4 5\n"
                                 "FIXWEIGHT  " +
                                 w[1] + " " + w[3] + " " + w[4] + "\n"),
                   with_block("CONFIG  unit1.tadah\n",
                              "        FIX  WEIGHTS (2,4-5)\n"));
    const std::vector<std::string> held = key_values("block.tadah", "WEIGHTS");
    REQUIRE(held.size() == 9);
    CHECK(held[1] == w[1]);
    CHECK(held[3] == w[3]);
    CHECK(held[4] == w[4]);
  }
}

TEST_CASE("tadah train: what stage 1 cannot fit or hold is refused at its "
          "line, and the configuration the refusal asks for fits",
          "[TadahCLI][fitmode]") {
  Tutorial dir;
  // The potentials that the configurations include: unit 1 (9
  // coefficients) and unit 1 with M_KRR Kern_RBF.
  write("unit1.train", without_block(kArch));
  train("unit1.train", "unit1.tadah");
  write("krr.train", without_block(krr_arch()));
  train("krr.train", "krr.tadah");
  // Copies of unit 1 whose model has one linear parameter more than their
  // WEIGHTS give (BIAS true: an intercept) and one fewer, and those copies
  // with one value for each linear parameter, each with the format line:
  // WEIGHTS on line 9 or 10.
  const std::string weights = "WEIGHTS    0.051829 0.029913 -0.021823 "
                              "-0.033456 0.00029555 0.057209 -0.040476 "
                              "-0.036984 0.045806";
  const std::string format = "POTENTIAL_FORMAT 1\n";
  write("bias.tadah",
        format + kArch + "BIAS       true\n" + weights + "\n");
  write("bias10.tadah",
        format + kArch + "BIAS       true\n" + weights + " 0.1\n");
  write("ten.tadah", format + kArch + weights + " 0.1\n");
  write("nine.tadah", format + kArch + weights + "\n");

  const std::string objective_kernel = "        OBJECTIVE\n"
                                       "            FORM  KERNEL\n"
                                       "        ENDOBJECTIVE\n";
  // The SOLVER blocks of a stage, each its own string: beside a FIT line in
  // one string, such lines read as a target file of a nested fit to the
  // reader of the target files that tests write (nfptarget_corpus.py).
  const std::string solver_qr = "        SOLVER\n"
                                "            LIB   TADAH\n"
                                "            ALGO  QR\n"
                                "        ENDSOLVER\n";
  const std::string solver_empty = "        SOLVER\n"
                                   "        ENDSOLVER\n";
  const std::string norm = std::string(kArch) + "NORM       true\n"
                                                "BIAS       true\n"
                                                "ATOM       Ta\n";
  // The configuration of NORM false that holds the line FIX WEIGHTS.
  std::string norm_false =
      with_block(norm, "        FIX  WEIGHTS (2-3) 0.5 0.6\n");
  norm_false.replace(norm_false.find("NORM       true"), 15,
                     "NORM       false");
  // The architecture of unit 2 without its WATOM line, line 13.
  const std::string watom = "WATOM      3.0\n";
  std::string unset_watom = kArch2;
  unset_watom.erase(unset_watom.find(watom), watom.size());
  struct Case {
    std::string what;
    std::string text;     // the configuration t.train
    std::string refusal;  // its refusal
    std::string fits;     // the configuration the refusal asks for
  };
  // In a configuration of kArch, FITMODE is line 8 and STAGE1 line 12; of
  // the architecture of M_KRR, FITMODE is line 10 and STAGE1 line 14; of a
  // CONFIG line, FITMODE is line 2 and STAGE1 line 6.
  const std::vector<Case> cases{
      // FIX names linear parameters alone.
      {"FIX of a nonlinear parameter that a line of the architecture sets",
       with_block(kArch, "        FIX  RCUT2B (1) 5.0\n"),
       "Key FIX on line 13 of t.train is not accepted here: RCUT2B is fixed "
       "unless a FIT line names it, and RCUT2B on line 4 of t.train sets its "
       "value; the FIX line is left out",
       with_block(kArch, "")},
      {"FIX of a nonlinear parameter that no line sets",
       with_block(unset_watom, "        FIX  WATOM (1) 3.0\n",
                  "ta_md_train.tadahdb"),
       "Key FIX on line 23 of t.train is not accepted here: WATOM is fixed "
       "unless a FIT line names it, and its line, before FITMODE or after "
       "ENDFITMODE, sets its value; the FIX line is left out",
       with_block(kArch2, "", "ta_md_train.tadahdb")},
      {"FIX of an objective setting of a line of the stage",
       with_block(kArch, "        OBJECTIVE\n"
                         "            ESIGMA  2\n"
                         "        ENDOBJECTIVE\n"
                         "        FIX  ESIGMA 2\n"),
       "Key FIX on line 16 of t.train is not accepted here: ESIGMA is fixed "
       "unless a FIT line names it, and ESIGMA on line 14 of t.train sets its "
       "value; the FIX line is left out",
       with_block(kArch, "        OBJECTIVE\n"
                         "            ESIGMA  2\n"
                         "        ENDOBJECTIVE\n")},
      {"FIX of an objective setting of no line, in a stage without an "
       "OBJECTIVE block",
       with_block(kArch, "        FIX  LAMBDA\n"),
       "Key FIX on line 13 of t.train is not accepted here: LAMBDA is fixed "
       "unless a FIT line names it, and its value is set by the lines "
       "OBJECTIVE, LAMBDA 0, ENDOBJECTIVE inside STAGE1, which opens on line "
       "12 of t.train; the FIX line is left out",
       with_block(kArch, "        OBJECTIVE\n"
                         "            LAMBDA  0\n"
                         "        ENDOBJECTIVE\n")},
      {"FIX of a run setting of no line, with a value",
       with_block(kArch, "        FIX  NUMERIC 12\n"),
       "Key FIX on line 13 of t.train is not accepted here: NUMERIC is fixed "
       "unless a FIT line names it, and its value is set by the line NUMERIC "
       "12 directly in FITMODE, which opens on line 8 of t.train; the FIX "
       "line is left out",
       std::string(kArch) + "FITMODE\n"
                            "    NUMERIC  12\n"
                            "    DATA\n"
                            "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                            "    ENDDATA\n"
                            "ENDFITMODE\n"},
      {"FIX of a word that names nothing",
       with_block(kArch, "        FIX  COEFFICIENTS (1) 0.5\n"),
       "Key FIX on line 13 of t.train is not accepted here: a FIX line holds "
       "LINEAR or WEIGHTS, and 'COEFFICIENTS' is neither",
       with_block(kArch, "        FIX  WEIGHTS (1) 0.5\n")},
      {"FIX of the algorithm, of no line",
       with_block(kArch, "        FIX  ALGO QR\n"),
       "Key FIX on line 13 of t.train is not accepted here: ALGO is fixed "
       "unless a FIT line names it, and its value is set by the lines SOLVER, "
       "LIB TADAH, ALGO SVD, ENDSOLVER inside STAGE1, which opens on line 12 "
       "of t.train; the FIX line is left out",
       with_block(kArch, "        SOLVER\n"
                         "            LIB   TADAH\n"
                         "            ALGO  SVD\n"
                         "        ENDSOLVER\n")},
      {"FIX of a data setting of no line and no value",
       with_block(kArch, "        FIX  EFILTER\n"),
       "Key FIX on line 13 of t.train is not accepted here: EFILTER is fixed "
       "unless a FIT line names it, and its value is set by its line in the "
       "DATA block; the FIX line is left out",
       with_block(kArch, "")},
      // The values a FIX line holds.
      {"FIX WEIGHTS without values, and no included potential",
       with_block(kArch, "        FIX  WEIGHTS (7-9)\n"),
       "Key FIX on line 13 of t.train is not accepted here: the configuration "
       "includes no potential, so WEIGHTS (7-9) have no values to hold; the "
       "line gives them: FIX WEIGHTS (7-9) v7 v8 v9",
       with_block(kArch, "        FIX  WEIGHTS (7-9) 8.4 10.2 12.0\n")},
      {"FIX LINEAR, and no included potential",
       with_block(kArch, "        FIX  LINEAR\n"),
       "Key FIX on line 13 of t.train is not accepted here: the configuration "
       "includes no potential, so the linear parameters have no values to "
       "hold; without the FIX line the stage fits every one",
       with_block(kArch, "")},
      {"FIX LINEAR of a potential whose fit draws its basis anew",
       with_block("CONFIG  krr.tadah\n", "        FIX  LINEAR\n"),
       "Key FIX on line 7 of t.train is not accepted here: the linear "
       "parameters of krr.tadah belong to its basis vectors, and a fit of "
       "MODEL M_KRR Kern_RBF draws the basis anew from the data. The basis "
       "cannot be kept, so the linear parameters cannot be either: without "
       "the FIX line the stage fits every one",
       with_block("CONFIG  krr.tadah\n", "")},
      {"FIX WEIGHTS without values of a potential whose fit draws its basis "
       "anew; with values, the line fits",
       with_block("CONFIG  krr.tadah\n", "        FIX  WEIGHTS (1-2)\n"),
       "Key FIX on line 7 of t.train is not accepted here: the linear "
       "parameters of krr.tadah belong to its basis vectors, and a fit of "
       "MODEL M_KRR Kern_RBF draws the basis anew from the data. The basis "
       "cannot be kept, so the linear parameters cannot be either: without "
       "the FIX line the stage fits every one",
       with_block("CONFIG  krr.tadah\n",
                  "        FIX  WEIGHTS (1-2) 0.5 0.6\n")},
      {"FIX WEIGHTS of a coefficient past the last of the potential",
       with_block("CONFIG  unit1.tadah\n", "        FIX  WEIGHTS (10)\n"),
       "Key FIX on line 7 of t.train is not accepted here: '(10)' names no "
       "coefficients: FIX WEIGHTS takes the list of their numbers in "
       "brackets, from 1, up to 9, the number of WEIGHTS of the "
       "configuration",
       with_block("CONFIG  unit1.tadah\n", "        FIX  WEIGHTS (9)\n")},
      {"two FIX lines that hold one linear parameter",
       with_block(kArch, "        FIX  WEIGHTS (1-2) 0.5 0.6\n"
                         "        FIX  WEIGHTS (2) 0.7\n"),
       "Key FIX on line 14 of t.train is not accepted here: the FIX line on "
       "line 13 of t.train holds WEIGHTS (2) already; each linear parameter "
       "is held by one FIX line",
       with_block(kArch, "        FIX  WEIGHTS (1-2) 0.5 0.6\n"
                         "        FIX  WEIGHTS (3) 0.7\n")},
      {"FIX WEIGHTS beside FIX LINEAR",
       with_block("CONFIG  unit1.tadah\n",
                  "        FIX  LINEAR\n"
                  "        FIX  WEIGHTS (2,4-5) 0.5 0.6 0.7\n"),
       "Key FIX on line 8 of t.train is not accepted here: the FIX line on "
       "line 7 of t.train holds WEIGHTS (2,4-5) already; each linear "
       "parameter is held by one FIX line",
       with_block("CONFIG  unit1.tadah\n", "        FIX  LINEAR\n")},
      {"FIX WEIGHTS with a value of a coefficient past the last of the "
       "potential",
       with_block("CONFIG  unit1.tadah\n", "        FIX  WEIGHTS (10) 0.5\n"),
       "Key FIX on line 7 of t.train is not accepted here: '(10)' names no "
       "coefficients: FIX WEIGHTS takes the list of their numbers in "
       "brackets, from 1, up to 9, the number of WEIGHTS of the "
       "configuration",
       with_block("CONFIG  unit1.tadah\n", "        FIX  WEIGHTS (9) 0.5\n")},
      {"FIX LINEAR of WEIGHTS of fewer values than the linear parameters of "
       "the model",
       with_block("CONFIG  bias.tadah\n", "        FIX  LINEAR\n"),
       "Key FIX on line 7 of t.train is not accepted here: FIX LINEAR holds "
       "each of the 10 linear parameters of the model at its value in "
       "WEIGHTS, and WEIGHTS on line 10 of bias.tadah (CONFIG on line 1 of "
       "t.train) gives 9 values; a WEIGHTS line of 10 values gives one for "
       "each",
       with_block("CONFIG  bias10.tadah\n", "        FIX  LINEAR\n")},
      {"FIX LINEAR of WEIGHTS of more values than the linear parameters of "
       "the model",
       with_block("CONFIG  ten.tadah\n", "        FIX  LINEAR\n"),
       "Key FIX on line 7 of t.train is not accepted here: FIX LINEAR holds "
       "each of the 9 linear parameters of the model at its value in "
       "WEIGHTS, and WEIGHTS on line 9 of ten.tadah (CONFIG on line 1 of "
       "t.train) gives 10 values; a WEIGHTS line of 9 values gives one for "
       "each",
       with_block("CONFIG  nine.tadah\n", "        FIX  LINEAR\n")},
      {"FIX WEIGHTS without values, of WEIGHTS of fewer values than the "
       "linear parameters of the model",
       with_block("CONFIG  bias.tadah\n", "        FIX  WEIGHTS (1-9)\n"),
       "Key FIX on line 7 of t.train is not accepted here: FIX WEIGHTS (1-9) "
       "holds each linear parameter it lists at its value in WEIGHTS, and "
       "WEIGHTS on line 10 of bias.tadah (CONFIG on line 1 of t.train) gives "
       "9 values for the 10 linear parameters of the model; a WEIGHTS line "
       "of 10 values gives one for each",
       with_block("CONFIG  bias10.tadah\n", "        FIX  WEIGHTS (1-9)\n")},
      {"FIX WEIGHTS without values, of WEIGHTS of more values than the "
       "linear parameters of the model",
       with_block("CONFIG  ten.tadah\n", "        FIX  WEIGHTS (2,4-5)\n"),
       "Key FIX on line 7 of t.train is not accepted here: FIX WEIGHTS "
       "(2,4-5) holds each linear parameter it lists at its value in "
       "WEIGHTS, and WEIGHTS on line 9 of ten.tadah (CONFIG on line 1 of "
       "t.train) gives 10 values for the 9 linear parameters of the model; a "
       "WEIGHTS line of 9 values gives one for each",
       with_block("CONFIG  nine.tadah\n", "        FIX  WEIGHTS (2,4-5)\n")},
      // What the fit cannot hold.
      {"FIX under NORM true",
       with_block(norm, "        FIX  WEIGHTS (2-3) 0.5 0.6\n"),
       "Key FIX on line 16 of t.train is not accepted here: FIX is not "
       "supported with NORM true, on line 8 of t.train: the fit holds the "
       "linear parameters of the normalised descriptors, and their conversion "
       "to those of the raw descriptors moves the values held; NORM false is "
       "accepted",
       norm_false},
      {"FIX without values under NORM true, and no included potential: both "
       "at once",
       with_block(norm, "        FIX  WEIGHTS (2-3)\n"),
       "Key FIX on line 16 of t.train is not accepted here: FIX is not "
       "supported with NORM true, on line 8 of t.train: the fit holds the "
       "linear parameters of the normalised descriptors, and their conversion "
       "to those of the raw descriptors moves the values held; NORM false is "
       "accepted\n"
       "Key FIX on line 16 of t.train is not accepted here: the configuration "
       "includes no potential, so WEIGHTS (2-3) have no values to hold; the "
       "line gives them: FIX WEIGHTS (2-3) v2 v3",
       norm_false},
      {"FIX under the kernel system",
       with_block(krr_arch(),
                  "        FIX  WEIGHTS (1-2) 0.5 0.6\n" + objective_kernel),
       "Key FIX on line 15 of t.train is not accepted here: the objective of "
       "stage 1 is the kernel system (FORM KERNEL on line 17 of t.train), "
       "which determines the linear parameters of all its basis vectors at "
       "once and holds none; without the FIX line the stage fits every one",
       with_block(krr_arch(), objective_kernel)},
      // The objective and the algorithm.
      {"FORM KERNEL of a model other than M_KRR",
       with_block(kArch, objective_kernel),
       "Key FORM on line 14 of t.train is not accepted here: the kernel "
       "system needs MODEL M_KRR, and MODEL on line 7 of t.train is M_BLR "
       "BF_Linear; without the FORM line the stage minimises the sum",
       with_block(kArch, "")},
      {"FORM KERNEL of a model other than M_KRR, beside a FIX line that the "
       "sum holds: one refusal",
       with_block(kArch,
                  "        FIX  WEIGHTS (1) 0.5\n" + objective_kernel),
       "Key FORM on line 15 of t.train is not accepted here: the kernel "
       "system needs MODEL M_KRR, and MODEL on line 7 of t.train is M_BLR "
       "BF_Linear; without the FORM line the stage minimises the sum",
       with_block(kArch, "        FIX  WEIGHTS (1) 0.5\n")},
      {"FORM of no form",
       with_block(kArch, "        OBJECTIVE\n"
                         "            FORM  KERNAL\n"
                         "        ENDOBJECTIVE\n"),
       "Invalid value for key FORM on line 14 of t.train: 'KERNAL'; FORM "
       "takes the name of a form: SUM, KERNEL or LOSS",
       with_block(kArch, "        OBJECTIVE\n"
                         "            FORM  SUM\n"
                         "        ENDOBJECTIVE\n")},
      {"a setting of the sum under FORM KERNEL",
       with_block(krr_arch(), "        OBJECTIVE\n"
                              "            FORM   KERNEL\n"
                              "            ALPHA  2\n"
                              "        ENDOBJECTIVE\n"),
       "Key ALPHA on line 17 of t.train is not accepted here: ALPHA is a "
       "setting of the sum, and the objective of stage 1 is the kernel "
       "system; the line is left out",
       with_block(krr_arch(), objective_kernel)},
      {"an ALGO beside FORM KERNEL that does not minimise the kernel system",
       with_block(krr_arch(), objective_kernel +
                                  "        SOLVER\n"
                                  "            LIB   TADAH\n"
                                  "            ALGO  SVD\n"
                                  "        ENDSOLVER\n"),
       "Key ALGO on line 20 of t.train is not accepted here: TADAH:SVD does "
       "not minimise the kernel system, the objective of stage 1, which "
       "TADAH:CHOLESKY minimises; without the lines LIB and ALGO the stage "
       "runs TADAH:CHOLESKY",
       with_block(krr_arch(), objective_kernel +
                                  "        SOLVER\n"
                                  "        ENDSOLVER\n")},
      {"FIT LAMBDA under FORM KERNEL",
       with_block(krr_arch(), "        FIT  LAMBDA\n" + objective_kernel),
       "Key FIT on line 15 of t.train is not accepted here: FIT LAMBDA fits "
       "LAMBDA for a fit that minimises the sum, and the "
       "objective of stage 1 is the kernel system; without the FIT line the "
       "stage fits at the LAMBDA of its objective",
       with_block(krr_arch(), objective_kernel)},
      {"FIT LAMBDA under FORM KERNEL beside an algorithm of the kernel "
       "system: one refusal, of the FIT line",
       with_block(krr_arch(), "        FIT  LAMBDA\n" + objective_kernel +
                                  "        SOLVER\n"
                                  "            LIB   TADAH\n"
                                  "            ALGO  CHOLESKY\n"
                                  "        ENDSOLVER\n"),
       "Key FIT on line 15 of t.train is not accepted here: FIT LAMBDA fits "
       "LAMBDA for a fit that minimises the sum, and the "
       "objective of stage 1 is the kernel system; without the FIT line the "
       "stage fits at the LAMBDA of its objective",
       with_block(krr_arch(), objective_kernel +
                                  "        SOLVER\n"
                                  "            LIB   TADAH\n"
                                  "            ALGO  CHOLESKY\n"
                                  "        ENDSOLVER\n")},
      {"a LAMBDA line beside FIT LAMBDA",
       with_block(kArch, "        FIT  LAMBDA\n"
                         "        OBJECTIVE\n"
                         "            LAMBDA  5\n"
                         "        ENDOBJECTIVE\n"),
       "Key LAMBDA on line 15 of t.train is not accepted here: FIT LAMBDA on "
       "line 13 of t.train fits LAMBDA from the training data, and the "
       "LAMBDA line gives it a value: for a LAMBDA fitted from the data the "
       "LAMBDA line is left out, for a fit at LAMBDA 5 the FIT line",
       with_block(kArch, "        FIT  LAMBDA\n")},
      {"an ALGO beside FIT LAMBDA",
       with_block(kArch, "        FIT  LAMBDA\n" + solver_qr),
       "Key ALGO on line 16 of t.train is not accepted here: FIT LAMBDA on "
       "line 13 of t.train fits LAMBDA from the training data, which "
       "TADAH:SVD_EVIDENCE runs; without the lines LIB and ALGO the stage "
       "runs it",
       with_block(kArch, "        FIT  LAMBDA\n" + solver_empty)},
      // The words of a FIT or FIX line.
      {"FIT without a word",
       with_block(kArch, "        FIT\n"),
       "Key FIT on line 13 of t.train is not accepted here: a FIT line names "
       "what its stage fits, such as FIT LINEAR",
       with_block(kArch, "        FIT  LINEAR\n")},
      {"FIT LAMBDA with bounds",
       with_block(kArch, "        FIT  LAMBDA (1) 0 1\n"),
       "Key FIT on line 13 of t.train is not accepted here: FIT LAMBDA takes "
       "no value after LAMBDA, and the line gives 3",
       with_block(kArch, "        FIT  LAMBDA\n")},
      {"FIX without a word",
       with_block("CONFIG  unit1.tadah\n", "        FIX\n"),
       "Key FIX on line 7 of t.train is not accepted here: a FIX line names "
       "what its stage holds: FIX LINEAR, or FIX WEIGHTS with the list of its "
       "coefficients",
       with_block("CONFIG  unit1.tadah\n", "        FIX  LINEAR\n")},
      {"FIX LINEAR with a value",
       with_block("CONFIG  unit1.tadah\n", "        FIX  LINEAR 0.5\n"),
       "Key FIX on line 7 of t.train is not accepted here: FIX LINEAR takes "
       "no value after LINEAR, and the line gives 1",
       with_block("CONFIG  unit1.tadah\n", "        FIX  LINEAR\n")},
      {"FIX WEIGHTS with fewer values than coefficients",
       with_block(kArch, "        FIX  WEIGHTS (1-2) 0.5\n"),
       "Key FIX on line 13 of t.train is not accepted here: FIX WEIGHTS (1-2) "
       "takes one value for each coefficient it names, 2, or none, and the "
       "line gives 1",
       with_block(kArch, "        FIX  WEIGHTS (1-2) 0.5 0.6\n")},
      {"FIX WEIGHTS without a list in brackets",
       with_block(kArch, "        FIX  WEIGHTS 1-2 0.5 0.6\n"),
       "Key FIX on line 13 of t.train is not accepted here: '1-2' names no "
       "coefficients: FIX WEIGHTS takes the list of their numbers in "
       "brackets, from 1, such as (1-3)",
       with_block(kArch, "        FIX  WEIGHTS (1-2) 0.5 0.6\n")},
      {"FIX WEIGHTS alone",
       with_block(kArch, "        FIX  WEIGHTS\n"),
       "Key FIX on line 13 of t.train is not accepted here: FIX WEIGHTS takes "
       "the list of the numbers of its coefficients in brackets, from 1, such "
       "as (1-3)",
       with_block(kArch, "        FIX  WEIGHTS (1-3) 0.5 0.6 0.7\n")},
      {"FIX WEIGHTS of a value that is no number",
       with_block(kArch, "        FIX  WEIGHTS (1-2) 0.5 x\n"),
       "Key FIX on line 13 of t.train is not accepted here: 'x' is not a "
       "number, and FIX WEIGHTS takes a value for each coefficient it names",
       with_block(kArch, "        FIX  WEIGHTS (1-2) 0.5 0.6\n")}};
  for (const Case &c : cases) {
    INFO(c.what + "\n" + c.text);
    write("t.train", c.text);
    CHECK(refusal("t.train") == c.refusal);
    if (!c.fits.empty()) {
      write("fits.train", c.fits);
      train("fits.train", "fits.tadah");
    }
  }
}

TEST_CASE("tadah train: the warning of FIX lines that hold every linear "
          "parameter names them",
          "[TadahCLI][fitmode]") {
  Tutorial dir;
  write("unit1.train", without_block(kArch));
  train("unit1.train", "unit1.tadah");
  const std::vector<std::string> w = key_values("unit1.tadah", "WEIGHTS");
  REQUIRE(w.size() == 9);
  std::string values;
  for (const std::string &v : w)
    values += " " + v;
  struct Case {
    std::string what;
    std::string text;     // the configuration t.train
    std::string warning;  // the warning it gets, once
  };
  const std::vector<Case> cases{
      {"FIX LINEAR of an included potential",
       with_block("CONFIG  unit1.tadah\n", "        FIX  LINEAR\n"),
       "tadah train: FIX LINEAR on line 7 of t.train holds every linear "
       "parameter, all 9 of them, so the fit changes none: the WEIGHTS of the "
       "potential written are the values it holds; without the FIX line the "
       "stage fits every one"},
      {"two FIX WEIGHTS lines of every linear parameter",
       with_block(kArch, "        FIX  WEIGHTS (1-5) 0.1 0.2 0.3 0.4 0.5\n"
                         "        FIX  WEIGHTS (6-9) 0.6 0.7 0.8 0.9\n"),
       "tadah train: FIX WEIGHTS (1-5) on line 13 of t.train and FIX WEIGHTS "
       "(6-9) on line 14 of t.train hold every linear parameter, all 9 of "
       "them, so the fit changes none: the WEIGHTS of the potential written "
       "are the values they hold; without the FIX lines the stage fits every "
       "one"},
      // FIXINDEX and FIXWEIGHT without the block: tadah train refuses the
      // file and prints it with the block, whose FIX WEIGHTS line gets the
      // warning of the block.
      {"FIXINDEX and FIXWEIGHT of every coefficient, as the refusal of the "
       "file without the block prints them",
       printed_with_block(without_block("CONFIG     unit1.tadah\n"
                                        "FIXINDEX   1 2 3 4 5 6 7 8 9\n"
                                        "FIXWEIGHT " +
                                        values + "\n")),
       "tadah train: FIX WEIGHTS (1,2,3,4,5,6,7,8,9) on line 8 of t.train "
       "holds every "
       "linear parameter, all 9 of them, so the fit changes none: the "
       "WEIGHTS of the potential written are the values it holds; without "
       "the FIX line the stage fits every one"}};
  for (const Case &c : cases) {
    INFO(c.what + "\n" + c.text);
    write("t.train", c.text);
    const CliRun r =
        run_tadah({"tadah", "train", "-c", "t.train", "-o", "w.tadah"});
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
    const std::string printed = r.out + r.err;
    const std::size_t at = printed.find(c.warning + "\n");
    REQUIRE(at != std::string::npos);
    // Once, and no other warning of the kind.
    for (const char *other : {"pin every weight", "every linear parameter"})
      CHECK(printed.find(other, at + c.warning.size()) == std::string::npos);
    CHECK(printed.rfind("pin every weight", at) == std::string::npos);
    CHECK(printed.rfind("every linear parameter", at) == std::string::npos);
  }
}

TEST_CASE("tadah train: each example of the MODEL line of the blueprint, "
          "the line tadah explain MODEL prints, trains",
          "[TadahCLI][fitmode]") {
  Tutorial dir;
  // The MPARAMS of each kernel that takes some (the help of MPARAMS).
  const std::vector<std::pair<std::string, std::string>> mparams = {
      {"Kern_RBF", "1.0"},
      {"Kern_Polynomial", "2 0.5 1.0"},
      {"Kern_Sigmoid", "0.5 1.0"}};
  const auto &keys = tadah::core::BlueprintParser::getKeysMapRef();
  const std::vector<std::string> &examples = keys.at("MODEL").examples;
  REQUIRE_FALSE(examples.empty());
  for (const std::string &example : examples) {
    std::istringstream words(example);
    std::string model, function;
    words >> model >> function;
    std::string arch = kArch;
    std::string line = "MODEL      " + example + "\n";
    if (model == "M_KRR" && function != "Kern_Linear") {
      line += "SBASIS     10\n";
      for (const auto &m : mparams)
        if (m.first == function)
          line += "MPARAMS    " + m.second + "\n";
    }
    const std::string linear = "MODEL      M_BLR BF_Linear\n";
    arch.replace(arch.find(linear), linear.size(), line);
    write("example.train", with_block(arch, ""));
    INFO(example);
    train("example.train", "example.tadah");
  }
}
