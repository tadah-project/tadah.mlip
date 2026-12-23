// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with a configuration that holds a FITMODE block: the plain
// fit of tutorial unit 1 written with a block, its model and descriptors
// and a FITMODE block of one DATA block, gives the key lines of the
// potential that unit1/config.train gives, value for value; ALGO QR is
// OALGO 2, and RANK_TOL its second value; ESHIFT_DBATOM true in the block
// derives the ESHIFT of today; the filters of a DATA block and several
// blocks named by TRAINING give the fit of a configuration that lists the
// same datasets. The record of such a fit is the completed block, which runs
// as a configuration again. Beside a block, an option that sets a key and a
// line of a key of the block at the top level are refused with the place of
// the key in the block, and so is each structural mistake of the block.
// Before the fix: tadah train refuses the line FITMODE as an invalid key.
// TRAINING NONE, which leaves stage 1 of a nested fit without training
// data, is refused in a plain fit, which has no stage after it. The loss in
// the one stage of a plain fit, which no stage of training data is inside,
// is refused at its FORM line, by a run and by its dry run; before that fix
// a stage of the loss with a VALIDATION line and LIB NLOPT with ALGO
// LN_BOBYQA passes the checks of the block and is refused as a
// configuration without a DBFILE line. A plain fit under AUDIT error takes
// TYPE2B D2_MIE with the smaller exponent first, and its WEIGHTS are those
// of the other order, swapped and negated.
#include "catch2/catch.hpp"
#include "fit_without_block.h"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/mlip/training_record.h>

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
#ifndef TADAH_THREE_FILES_DIR
#error "TADAH_THREE_FILES_DIR must name tests/fitmode_writer/three_files"
#endif

namespace {

namespace fs = std::filesystem;

/* The layout of the tutorial in a scratch directory: data/ with the
 * datasets of unit 1, and tutorial/unit1/, the working directory of a case,
 * where the configurations name the data as ../../data/. Restored and
 * removed on exit. */
struct Unit1 {
  fs::path root, old;
  Unit1()
      : root(fs::temp_directory_path() /
             ("tadah_train_fitmode_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    fs::create_directories(root / "tutorial" / "unit1");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
    fs::current_path(root / "tutorial" / "unit1");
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

/* The key line of @p key of the potential @p path; empty for none. */
std::string key_line(const std::string &path, const std::string &key) {
  for (const std::string &l : key_lines(path))
    if (l.compare(0, key.size() + 1, key + " ") == 0)
      return l;
  return std::string();
}

/* The values of the key line WEIGHTS of the potential @p path. */
std::vector<double> weights_of(const std::string &path) {
  std::istringstream in(key_line(path, "WEIGHTS"));
  std::string key;
  in >> key;
  std::vector<double> out;
  for (double w; in >> w;)
    out.push_back(w);
  return out;
}

/* The lines of the record of @p path from its line "Fit balance" on. */
std::vector<std::string> balance_lines(const std::string &path) {
  const std::vector<std::string> record =
      tadah::mlip::read_training_record(path).lines;
  std::vector<std::string> out;
  bool in = false;
  for (const std::string &l : record) {
    in = in || l.rfind("Fit balance", 0) == 0;
    if (in)
      out.push_back(l);
  }
  return out;
}

std::string lines_text(const std::vector<std::string> &lines) {
  std::string out;
  for (const std::string &l : lines)
    out += l + "\n";
  return out;
}

/* The seven architecture lines of unit1/config.train. */
const char *const kArch = "INIT2B     true\n"
                          "TYPE2B     D2_Blip5 9 9 Ta Ta\n"
                          "RCTYPE2B   Cut_PT\n"
                          "RCUT2B     5.3\n"
                          "CGRID2B    LIN 9 2.0 4.0\n"
                          "SGRID2B    LIN 9 2.25 2.25\n"
                          "MODEL      M_BLR BF_Linear\n";

/* The plain fit of unit 1 written with a block: the model and descriptors
 * of unit1/config.train and a FITMODE block of one DATA block, with
 * @p run (lines directly in FITMODE), @p data (lines of the DATA block) and
 * @p stage (the lines and blocks of STAGE1; none: no STAGE1 block). */
std::string unit1_block(const std::string &run = "",
                      const std::string &data = "",
                      const std::string &stage = "") {
  return std::string(kArch) + "FITMODE\n" + run +
         "    DATA\n"
         "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
         data + "    ENDDATA\n" +
         (stage.empty() ? std::string()
                        : "    STAGE1\n" + stage + "    ENDSTAGE1\n") +
         "ENDFITMODE\n";
}

/* unit1/config.train as the tutorial ships it, with the lines @p more. */
std::string unit1(const std::string &more = "") {
  return slurp(fs::path(TADAH_THREE_FILES_DIR) / "tutorial" / "unit1" /
               "config.train") +
         more;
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
  const CliRun r = run_tadah({"tadah", "train", "-c", config, "-o", out,
                              "-v", "0"});
  INFO(r.what + r.err);
  REQUIRE(r.status == 0);
}

/* The refusal of tadah train -c @p config @p options: what it prints after
 * "ERROR: ", "" when it is not refused; requires that no pot_single.tadah
 * is written. */
std::string refusal(const std::string &config,
                    std::vector<std::string> options = {}) {
  std::vector<std::string> args{"tadah", "train", "-c", config};
  args.insert(args.end(), options.begin(), options.end());
  std::remove("pot_single.tadah");
  const CliRun r = run_tadah(args);
  CHECK_FALSE(fs::exists("pot_single.tadah"));
  if (r.status == 0)
    return std::string();
  std::string text = r.what.empty() ? r.err : r.what;
  if (text.rfind("ERROR: ", 0) == 0)
    text = text.substr(7);
  while (!text.empty() && text.back() == '\n')
    text.pop_back();
  return text;
}

}  // namespace

TEST_CASE("tadah train: the plain fit of unit 1 written with a FITMODE "
          "block gives its potential; the record is the completed block",
          "[TadahCLI][fitmode]") {
  Unit1 dir;
  write("config.train", unit1());
  train("config.train", "today.tadah");
  write("fit.train", unit1_block());
  const CliRun r = run_tadah({"tadah", "train", "-c", "fit.train"});
  INFO(r.what + r.err);
  REQUIRE(r.status == 0);
  // The default output of tadah train.
  REQUIRE(fs::exists("pot_single.tadah"));
  CHECK(key_lines("pot_single.tadah") == key_lines("today.tadah"));

  const std::vector<std::string> record =
      tadah::mlip::read_training_record("pot_single.tadah").lines;
  std::vector<std::string> block;
  for (const std::string &l : record) {
    if (l.rfind("Fit balance", 0) == 0)
      break;
    block.push_back(l);
  }
  CHECK(lines_text(block) == "FITMODE\n"
                             "    STRATEGY SINGLE\n"
                             "    VERBOSE 1\n"
                             "    NUMERIC 18\n"
                             "    OUTFILE pot_single.tadah\n"
                             "    AUDIT off\n"
                             "    AUDIT_SAMPLE 256\n"
                             "    ESHIFT_ATOM false\n"
                             "    ESHIFT_DBATOM false\n"
                             "    DATA\n"
                             "        DBFILE ../../data/ta_eos_train.tadahdb\n"
                             "        WDBFILE 1\n"
                             "        ZERO_COM_FORCE false\n"
                             "    ENDDATA\n"
                             "    STAGE1\n"
                             "        FIT LINEAR\n"
                             "        OBJECTIVE\n"
                             "            FORM SUM\n"
                             "            ENERGY true\n"
                             "            FORCE false\n"
                             "            STRESS false\n"
                             "            ESIGMA 1\n"
                             "            FSIGMA 0.1 0\n"
                             "            SSIGMA 0.5 0\n"
                             "            ENORM ATOM\n"
                             "            LAMBDA 0\n"
                             "            ALPHA 1.0\n"
                             "            BETA 1.0\n"
                             "        ENDOBJECTIVE\n"
                             "        SOLVER\n"
                             "            LIB TADAH\n"
                             "            ALGO SVD\n"
                             "            RANK_TOL 1e-8\n"
                             "        ENDSOLVER\n"
                             "    ENDSTAGE1\n"
                             "ENDFITMODE\n");
  // The balance table follows the block, as it ends today's record.
  CHECK(balance_lines("pot_single.tadah") == balance_lines("today.tadah"));

  SECTION("the block of the record, in a configuration, fits the same "
          "coefficients") {
    write("again.train", kArch + lines_text(block));
    train("again.train", "again.tadah");
    CHECK(key_line("again.tadah", "WEIGHTS") ==
          key_line("today.tadah", "WEIGHTS"));
    CHECK(tadah::mlip::read_training_record("again.tadah").lines.at(4) ==
          "    OUTFILE again.tadah");
  }
  SECTION("-o and -v are the lines OUTFILE and VERBOSE of the record") {
    train("fit.train", "out.tadah");
    const std::vector<std::string> lines =
        tadah::mlip::read_training_record("out.tadah").lines;
    REQUIRE(lines.size() > 4);
    CHECK(lines[2] == "    VERBOSE 0");
    CHECK(lines[4] == "    OUTFILE out.tadah");
    CHECK(key_lines("out.tadah") == key_lines("today.tadah"));
  }
}

TEST_CASE("tadah train: in a FITMODE block, ALGO QR is OALGO 2 and RANK_TOL "
          "the second value of OALGO",
          "[TadahCLI][fitmode]") {
  Unit1 dir;
  SECTION("ALGO QR") {
    write("config.train", unit1("OALGO 2\n"));
    train("config.train", "today.tadah");
    write("fit.train",
          unit1_block("", "",
                    "        SOLVER\n"
                    "            LIB   TADAH\n"
                    "            ALGO  QR\n"
                    "        ENDSOLVER\n"));
    train("fit.train", "fit.tadah");
    // No OALGO line, a setting of the fit (reversed on purpose: the line
    // was "OALGO 2"); the coefficients of OALGO 2 differ from those of the
    // default in their last digits, so the key lines hold the solve.
    CHECK(key_line("fit.tadah", "OALGO").empty());
    CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
  }
  SECTION("RANK_TOL of ALGO SVD") {
    write("config.train", unit1("OALGO 1 1e-6\n"));
    train("config.train", "today.tadah");
    write("fit.train", unit1_block("", "",
                                 "        SOLVER\n"
                                 "            RANK_TOL  1e-6\n"
                                 "        ENDSOLVER\n"));
    train("fit.train", "fit.tadah");
    CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
  }
}

TEST_CASE("tadah train: ESHIFT_DBATOM true in a FITMODE block derives the "
          "ESHIFT of today; the filters of a DATA block and several blocks "
          "give the fit of their datasets",
          "[TadahCLI][fitmode]") {
  Unit1 dir;
  SECTION("ESHIFT_DBATOM true directly in FITMODE") {
    write("config.train", unit1("ESHIFT_DBATOM true\n"));
    train("config.train", "today.tadah");
    REQUIRE(key_line("today.tadah", "ESHIFT").rfind("ESHIFT ", 0) == 0);
    write("fit.train", unit1_block("    ESHIFT_DBATOM  true\n"));
    train("fit.train", "fit.tadah");
    CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
  }
  SECTION("EFILTER of the DATA block") {
    write("config.train", unit1("EFILTER -9 -3\n"));
    train("config.train", "today.tadah");
    write("fit.train", unit1_block("", "        EFILTER  -9 -3\n"));
    train("fit.train", "fit.tadah");
    CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
    CHECK(balance_lines("fit.tadah") == balance_lines("today.tadah"));
  }
  SECTION("two DATA blocks named by TRAINING, the second with its priority") {
    write("config.train", unit1("DBFILE ../../data/ta_eos_val.tadahdb\n"
                                "WDBFILE 1 0.5\n"));
    train("config.train", "today.tadah");
    write("fit.train", std::string(kArch) +
                           "FITMODE\n"
                           "    DATA\n"
                           "        ID       more\n"
                           "        DBFILE   ../../data/ta_eos_val.tadahdb\n"
                           "        WDBFILE  0.5\n"
                           "    ENDDATA\n"
                           "    DATA\n"
                           "        ID       eos\n"
                           "        DBFILE   ../../data/ta_eos_train.tadahdb\n"
                           "    ENDDATA\n"
                           "    STAGE1\n"
                           "        TRAINING  eos more\n"
                           "    ENDSTAGE1\n"
                           "ENDFITMODE\n");
    train("fit.train", "fit.tadah");
    CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
    CHECK(balance_lines("fit.tadah") == balance_lines("today.tadah"));
  }
}

/* Pins: a plain fit under AUDIT error, which stops at a FAIL finding of
 * the pre-flight check, takes TYPE2B D2_MIE with the smaller exponent
 * first, as the descriptor does: D2_MIE 6 12 runs with no finding of the
 * check, and its potential gives the energies of the fit of D2_MIE 12 6.
 * Its two components, -r^-6 and r^-12 times the cutoff function, are those
 * of 12 6 in the other order and with the other sign, so its WEIGHTS are
 * those of 12 6, swapped and negated.
 * Before the fix: the run of 6 12 is refused with status 1 and no
 * potential, "AUDIT error: 1 FAIL finding(s) stop the run:" and "D2_MIE:
 * D2_MIE needs n > m for a finite prefactor (got n = 6, m = 12).". */
TEST_CASE("tadah train: a plain fit under AUDIT error takes TYPE2B D2_MIE "
          "with the smaller exponent first",
          "[TadahCLI][fitmode][d2_mie]") {
  Unit1 dir;
  const auto mie = [](const std::string &exponents) {
    return "INIT2B     true\n"
           "TYPE2B     D2_MIE " + exponents + " Ta Ta\n"
           "RCTYPE2B   Cut_PT\n"
           "RCUT2B     5.3\n"
           "MODEL      M_BLR BF_Linear\n"
           "FITMODE\n"
           "    AUDIT  error\n"
           "    DATA\n"
           "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
           "    ENDDATA\n"
           "ENDFITMODE\n";
  };
  write("larger_first.train", mie("12 6"));
  train("larger_first.train", "larger_first.tadah");
  write("smaller_first.train", mie("6 12"));
  const CliRun r = run_tadah({"tadah", "train", "-c", "smaller_first.train",
                              "-o", "smaller_first.tadah", "-v", "1"});
  INFO(r.what + r.out + r.err);
  REQUIRE(r.status == 0);
  CHECK((r.out + r.err).find("AUDIT finding") == std::string::npos);
  CHECK((r.out + r.err).find("AUDIT error:") == std::string::npos);
  const std::vector<double> larger = weights_of("larger_first.tadah");
  const std::vector<double> smaller = weights_of("smaller_first.tadah");
  REQUIRE(larger.size() == 2);
  REQUIRE(smaller.size() == 2);
  CHECK(larger[0] != 0.0);
  CHECK(larger[1] != 0.0);
  CHECK(smaller[0] == Approx(-larger[1]).epsilon(1e-9));
  CHECK(smaller[1] == Approx(-larger[0]).epsilon(1e-9));
}

/* Pins: a potential holds no setting of its fit; one of an earlier form
 * held its ENERGY, ESIGMA, LAMBDA and OALGO as key lines, as old.tadah
 * does. With the format line, the fit that includes it is refused at the
 * ENERGY line; without it, a potential of the version before the line, the
 * fit is refused naming tadah upgrade; the fit that includes the file
 * tadah upgrade writes from it gives the potential of the fit of
 * config.train.
 * Before: the fit read old.tadah, with the format line or without, and
 * passed its lines over: the refusal checks fail. */
TEST_CASE("tadah train: a fit that includes a potential with lines of a fit "
          "is refused, and the upgrade of one without the format line "
          "retrains",
          "[TadahCLI][fitmode]") {
  Unit1 dir;
  write("config.train", unit1());
  train("config.train", "today.tadah");
  REQUIRE(key_line("today.tadah", "OALGO").empty());
  const std::string today = slurp("today.tadah");
  const std::string lines =
      std::string("ENERGY  true\n") + "ESIGMA  1\n" + "LAMBDA  0\n" +
      "OALGO  1\n";
  std::size_t at = 1;
  for (char c : today)
    at += c == '\n';
  write("old.tadah", today + lines);
  const std::string refit = "CONFIG  old.tadah\n"
                            "FITMODE\n"
                            "    DATA\n"
                            "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                            "    ENDDATA\n"
                            "ENDFITMODE\n";
  write("refit.train", refit);
  CHECK(refusal("refit.train") ==
        "Key ENERGY on line " + std::to_string(at) +
            " of old.tadah (CONFIG on line 1 of refit.train) is not accepted "
            "here: ENERGY is a setting of a fit, and a potential with the "
            "line POTENTIAL_FORMAT 1 holds the keys of its model alone. A "
            "potential of an earlier release, a file without the "
            "POTENTIAL_FORMAT line, is written in this format by tadah "
            "upgrade");
  const std::size_t format = today.find("POTENTIAL_FORMAT 1\n");
  REQUIRE(format != std::string::npos);
  write("old.tadah", std::string(today).erase(format, 19) + lines);
  CHECK(refusal("refit.train") ==
        "old.tadah (CONFIG on line 1 of refit.train) has WEIGHTS and no "
        "POTENTIAL_FORMAT line. tadah upgrade -p old.tadah -o "
        "old.upgraded.tadah writes it with the line, and the CONFIG line "
        "then names the new file.");
  const CliRun up = run_tadah(
      {"tadah", "upgrade", "-p", "old.tadah", "-o", "old.upgraded.tadah"});
  INFO(up.what + up.err);
  REQUIRE(up.status == 0);
  write("refit.train", "CONFIG  old.upgraded.tadah\n" + refit.substr(18));
  train("refit.train", "refit.tadah");
  CHECK(key_lines("refit.tadah") == key_lines("today.tadah"));
}

TEST_CASE("tadah train: beside a FITMODE block, an option that sets a key "
          "and a line of a key of the block at the top level are refused, "
          "with the place of the key in the block",
          "[TadahCLI][fitmode]") {
  Unit1 dir;
  write("fit.train", unit1_block());
  CHECK(refusal("fit.train", {"-F"}) ==
        "--force (-F) of tadah train is retired: the file alone states the "
        "fit. Replaced by: the lines STAGE1, "
        "OBJECTIVE, FORCE true, ENDOBJECTIVE, ENDSTAGE1 inside FITMODE, "
        "which opens on line 8 of fit.train");
  CHECK(refusal("fit.train", {"--efilter", "-9", "-3"}) ==
        "--efilter of tadah train is retired: the file alone states the "
        "fit. Replaced by: the line EFILTER -9 -3 in "
        "the DATA block, which opens on line 9 of fit.train");
  CHECK(refusal("fit.train", {"--lscale", "1.1"}) ==
        "--lscale of tadah train is retired: the file alone states the fit. "
        "Replaced by: the line LSCALE 1.1 at the top "
        "level of fit.train, outside FITMODE");
  CHECK(refusal("fit.train", {"--eshift-dbatom"}) ==
        "--eshift-dbatom of tadah train is retired: the file alone states "
        "the fit. Replaced by: the line ESHIFT_DBATOM "
        "true directly in FITMODE, which opens on line 8 of fit.train");
  // Each of the ten options that set a key, by its flag.
  const std::vector<std::vector<std::string>> ten{
      {"-F"},           {"-S"},
      {"--lscale", "1.1"}, {"--eshift", "Ta", "-11"},
      {"--eshift-atom"}, {"--eshift-dbatom"},
      {"--efilter", "-9", "-3"}, {"--ffilter", "5"},
      {"--wdbfile", "1"}, {"--zero-com-force"}};
  for (const std::vector<std::string> &option : ten) {
    INFO(option.front());
    const std::string text = refusal("fit.train", option);
    CHECK(text.find(" of tadah train is retired: the file alone states the "
                    "fit. Replaced by: the line") !=
          std::string::npos);
  }

  write("moved.train", "ESIGMA  2\n"
                       "DBFILE  ../../data/ta_eos_val.tadahdb\n"
                       "OALGO   2\n" +
                           unit1_block("", "",
                                     "        OBJECTIVE\n"
                                     "        ENDOBJECTIVE\n"));
  CHECK(refusal("moved.train") ==
        "Key ESIGMA on line 1 of moved.train is not accepted here: the "
        "configuration has a FITMODE block, and ESIGMA is an objective "
        "setting, written as the line ESIGMA 2 in the OBJECTIVE block of "
        "STAGE1, which opens on line 16 of moved.train\n"
        "Key DBFILE on line 2 of moved.train is not accepted here: the "
        "configuration has a FITMODE block, and DBFILE is a data setting, "
        "written as the line DBFILE ../../data/ta_eos_val.tadahdb in the "
        "DATA block, which opens on line 12 of moved.train\n"
        "Key OALGO on line 3 of moved.train is not accepted here: OALGO is "
        "retired. Replaced by: the lines SOLVER, LIB TADAH, ALGO QR, "
        "ENDSOLVER inside STAGE1, which opens on line 15 of moved.train");
  // The architecture with a MODEL line of three values.
  std::string arch = unit1_block();
  arch.replace(arch.find("M_BLR BF_Linear"), 15, "M_BLR BF_Linear 1");
  write("model.train", arch);
  CHECK(refusal("model.train") ==
        "Key MODEL on line 7 of model.train is not accepted here: the third "
        "value of MODEL is retired. Replaced by: the line MODEL M_BLR "
        "BF_Linear; the value 1 needs no line");
}

TEST_CASE("tadah train: what a FITMODE block of a plain fit gets wrong is "
          "refused at its line, with the lines to write",
          "[TadahCLI][fitmode]") {
  Unit1 dir;
  const std::string fitmode = std::string(kArch) + "FITMODE\n";  // line 8
  const std::string data = "    DATA\n"
                           "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                           "    ENDDATA\n";
  const auto refused = [&](const std::string &text) {
    write("t.train", text);
    return refusal("t.train");
  };
  CHECK(refused(fitmode + "    DATA  eos\n" + data.substr(9) +
                "ENDFITMODE\n") ==
        "Key DATA on line 9 of t.train is not accepted here: DATA opens a "
        "block and takes no value (unexpected 'eos'); the line ID eos inside "
        "the block names it");
  CHECK(refused(fitmode + data +
                "    OBJECTIVE\n        FORCE  true\n    ENDOBJECTIVE\n"
                "ENDFITMODE\n") ==
        "OBJECTIVE on line 12 of t.train stands directly in FITMODE, and an "
        "OBJECTIVE block stands in a stage: the lines STAGE1, OBJECTIVE, its "
        "lines, ENDOBJECTIVE, ENDSTAGE1 inside FITMODE, which opens on line "
        "8 of t.train");
  CHECK(refused(fitmode + "ENDFITMODE\n") ==
        "FITMODE on line 8 of t.train has no DATA block, so the fit has no "
        "data: the lines DATA, DBFILE with the datasets, ENDDATA inside "
        "FITMODE");
  CHECK(refused(fitmode + data + "ENDFITMODE\nFITMODE\n" + data +
                "ENDFITMODE\n") ==
        "FITMODE on line 13 of t.train is a second FITMODE block, after the "
        "one on line 8 of t.train; a configuration holds one");
  CHECK(refused(fitmode + data + "    STAGE 2\n    ENDSTAGE 2\nENDFITMODE\n") ==
        "Key STAGE on line 12 of t.train is not accepted here: a stage block "
        "carries its number in its name: STAGE2, closed by ENDSTAGE2");
  CHECK(refused(fitmode + data + "    STAGE2\n    ENDSTAGE2\nENDFITMODE\n") ==
        "Key STAGE2 on line 12 of t.train is not accepted here: STRATEGY "
        "SINGLE has one stage, STAGE1");
  CHECK(refused(fitmode + data + "    STAGE1\n        SOLVER\n"
                "    ENDSTAGE1\nENDFITMODE\n") ==
        "Mismatched ENDSTAGE1 on line 14 of t.train; expected ENDSOLVER");
  CHECK(refused(fitmode + data) ==
        "FITMODE on line 8 of t.train is not closed; expected ENDFITMODE");
#ifdef TADAH_ENABLE_SOLVERS
  CHECK(refused(fitmode + "    STRATEGY  NFP\n" + data + "ENDFITMODE\n") ==
        "tadah train: stage 2 of NFP fits nothing. What it fits is named by "
        "the lines STAGE2, FIT KEY (indices) low high, ENDSTAGE2 inside "
        "FITMODE, which opens on line 8 of t.train\n"
        "tadah train: stage 2 of NFP scores each candidate on validation "
        "data (its default loss), and t.train names none. A nested fit "
        "declares its training data and its validation data in DATA blocks, "
        "each with an ID, and each stage names what it reads. Inside "
        "FITMODE, which opens on line 8 of t.train:\n"
        "    DATA\n"
        "        ID  train\n"
        "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
        "    ENDDATA\n"
        "    DATA\n"
        "        ID  val\n"
        "        DBFILE with the validation datasets\n"
        "    ENDDATA\n"
        "    STAGE1\n"
        "        TRAINING  train\n"
        "    ENDSTAGE1\n"
        "    STAGE2\n"
        "        VALIDATION  val\n"
        "    ENDSTAGE2");
#else
  CHECK(refused(fitmode + "    STRATEGY  NFP\n" + data + "ENDFITMODE\n") ==
        "Key STRATEGY on line 9 of t.train is not accepted here: STRATEGY "
        "NFP needs the Nested Fitting Procedure, which this build of tadah "
        "does not have; a build with -DTADAH_ENABLE_SOLVERS=ON (see "
        "Installation) has it");
  // So is a nest whose stage 1 reads no training data, of no DATA block.
  CHECK(refused(fitmode + "    STRATEGY  NFP\n" + "    STAGE1\n" +
                "        TRAINING  NONE\n" +
                "        FIX  WEIGHTS (1-9) 1 2 3 4 5 6 7 8 9\n" +
                "    ENDSTAGE1\n" + "ENDFITMODE\n") ==
        "Key STRATEGY on line 9 of t.train is not accepted here: STRATEGY "
        "NFP needs the Nested Fitting Procedure, which this build of tadah "
        "does not have; a build with -DTADAH_ENABLE_SOLVERS=ON (see "
        "Installation) has it");
#endif
  CHECK(refused(fitmode +
                "    DATA\n"
                "        ID      Stage1\n"
                "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                "    ENDDATA\n"
                "ENDFITMODE\n") ==
        "Key ID on line 10 of t.train is not accepted here: Stage1 names a "
        "stage (letter case does not count), and the ID of a DATA block "
        "heads a path as that name does; the block takes another ID");
  CHECK(refused(fitmode + data +
                "    STAGE1\n"
                "        OBJECTIVE\n"
                "            LAMBDA  -1\n"
                "        ENDOBJECTIVE\n"
                "    ENDSTAGE1\n"
                "ENDFITMODE\n") ==
        "Key LAMBDA on line 14 of t.train is not accepted here: LAMBDA -1 is "
        "retired: the line FIT LAMBDA asks for the evidence approximation, "
        "and LAMBDA takes a value of 0 or more. Replaced by: the line FIT "
        "LAMBDA in STAGE1, which opens on line 12 of t.train");
  CHECK(refused(fitmode + data +
                "    DATA\n"
                "        DBFILE   ../../data/ta_eos_val.tadahdb\n"
                "        EFILTER  -9 -3\n"
                "    ENDDATA\n"
                "ENDFITMODE\n") ==
        "tadah train: t.train has 2 DATA blocks, none with an ID, and STAGE1 "
        "names none on a TRAINING line. A fit of several DATA blocks gives "
        "each block an ID, and its stage names the blocks it reads on its "
        "TRAINING line. Inside FITMODE, which opens on line 8 of t.train:\n"
        "    DATA\n"
        "        ID  data1\n"
        "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
        "    ENDDATA\n"
        "    DATA\n"
        "        ID  data2\n"
        "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
        "        EFILTER  -9  -3\n"
        "    ENDDATA\n"
        "    STAGE1\n"
        "        TRAINING  data1 data2\n"
        "    ENDSTAGE1");
  // Every line that no block takes, together.
  CHECK(refused(fitmode + data +
                "    FORCE  true\n"
                "    STAGE1\n"
                "        OBJECTIVE\n"
                "            ESIGM   3\n"
                "            ESIGMA  0\n"
                "        ENDOBJECTIVE\n"
                "    ENDSTAGE1\n"
                "ENDFITMODE\n") ==
        "Key FORCE on line 12 of t.train is not accepted here: FORCE is an "
        "objective setting, written as the line FORCE true in the OBJECTIVE "
        "block of STAGE1, which opens on line 14 of t.train\n"
        "Invalid key ESIGM on line 15 of t.train, in the OBJECTIVE block of "
        "STAGE1 (closest key: ESIGMA)\n"
        "Invalid value for key ESIGMA on line 16 of t.train: '0'; ESIGMA "
        "takes a number above 0");
}

TEST_CASE("tadah train: an error scale of one value in a FITMODE block gives "
          "the fit of the configuration without the block",
          "[TadahCLI][fitmode]") {
  Unit1 dir;
  write("config.train",
        unit1("FORCE true\nSTRESS true\nFSIGMA 0.2\nSSIGMA 0.4\n"));
  train("config.train", "today.tadah");
  // No key line of an error scale, a setting of the fit (reversed on
  // purpose: the case was named "... gives the key line of the
  // configuration without the block", and held the line SSIGMA of one
  // value at the 18 digits of a potential).
  REQUIRE(key_line("today.tadah", "SSIGMA").empty());
  write("fit.train", unit1_block("", "",
                                 "        OBJECTIVE\n"
                                 "            FORCE   true\n"
                                 "            STRESS  true\n"
                                 "            FSIGMA  0.2\n"
                                 "            SSIGMA  0.4\n"
                                 "        ENDOBJECTIVE\n"));
  train("fit.train", "fit.tadah");
  CHECK(key_lines("fit.tadah") == key_lines("today.tadah"));
  // The record holds the completed line, its second value the default.
  const std::vector<std::string> record =
      tadah::mlip::read_training_record("fit.tadah").lines;
  CHECK(std::find(record.begin(), record.end(),
                  "            SSIGMA 0.4 0") != record.end());
}

TEST_CASE("tadah train: each refusal of a FITMODE block that a plain fit "
          "meets has its text",
          "[TadahCLI][fitmode]") {
  Unit1 dir;
  const std::string fitmode = std::string(kArch) + "FITMODE\n";  // line 8
  const std::string data = "    DATA\n"
                           "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                           "    ENDDATA\n";
  const auto stage1 = [](const std::string &lines) {
    return "    STAGE1\n" + lines + "    ENDSTAGE1\n";
  };
  // Where the loss stands, in a build that runs nested fitting.
#ifdef TADAH_ENABLE_SOLVERS
  const std::string loss_around =
      ". STRATEGY NFP has the loss in STAGE2, around that fit: the line "
      "STRATEGY NFP directly in FITMODE, and this stage as STAGE2";
#else
  const std::string loss_around;
#endif
  struct Case {
    std::string text;
    std::vector<std::string> options;
    std::string refusal;
  };
  const std::vector<Case> cases{
      // An option that replaces the line of its key does not hide it.
      {"OUTFILE  y.tadah\n" + fitmode + data + "ENDFITMODE\n",
       {"-o", "z.tadah"},
       "Key OUTFILE on line 1 of t.train is not accepted here: the "
       "configuration has a FITMODE block, and OUTFILE is a run setting, "
       "written as the line OUTFILE y.tadah directly in FITMODE, which opens "
       "on line 9 of t.train"},
      {"VERBOSE  2\n" + fitmode + data + "ENDFITMODE\n",
       {"-v", "0"},
       "Key VERBOSE on line 1 of t.train is not accepted here: the "
       "configuration has a FITMODE block, and VERBOSE is a run setting, "
       "written as the line VERBOSE 2 directly in FITMODE, which opens on "
       "line 9 of t.train"},
      // Retired keys at the top level.
      {"FIXINDEX   1 2\nFIXWEIGHT  0.5 0.6\n" + fitmode + data +
           "ENDFITMODE\n",
       {},
       "Key FIXINDEX on line 1 of t.train is not accepted here: FIXINDEX and "
       "FIXWEIGHT are retired. Replaced by: the lines STAGE1, FIX WEIGHTS "
       "(1,2) 0.5 0.6, ENDSTAGE1 inside FITMODE, which opens on line 10 of "
       "t.train"},
      // The list of the FIX line from the entries of FIXINDEX, not its
      // words: before, a blank after a comma gave FIX WEIGHTS (1,,3).
      {"FIXINDEX   1, 3\nFIXWEIGHT  0.5 0.6\n" + fitmode + data +
           "ENDFITMODE\n",
       {},
       "Key FIXINDEX on line 1 of t.train is not accepted here: FIXINDEX and "
       "FIXWEIGHT are retired. Replaced by: the lines STAGE1, FIX WEIGHTS "
       "(1,3) 0.5 0.6, ENDSTAGE1 inside FITMODE, which opens on line 10 of "
       "t.train"},
      {"LAMBDA  -1\n" + fitmode + data + "ENDFITMODE\n",
       {},
       "Key LAMBDA on line 1 of t.train is not accepted here: LAMBDA -1 is "
       "retired: the line FIT LAMBDA asks for the evidence approximation, "
       "and LAMBDA takes a value of 0 or more. Replaced by: the lines "
       "STAGE1, FIT LAMBDA, ENDSTAGE1 inside FITMODE, which opens on line 9 "
       "of t.train"},
      // A key or a block of FITMODE outside it.
      {"ALGO  QR\n" + fitmode + data + "ENDFITMODE\n",
       {},
       "Key ALGO on line 1 of t.train is not accepted here: ALGO is a solver "
       "setting, and its line stands in the SOLVER block of a stage inside "
       "FITMODE"},
      {std::string(kArch) + "DATA\n"
                            "    DBFILE  ../../data/ta_eos_train.tadahdb\n"
                            "ENDDATA\n",
       {},
       "DATA on line 8 of t.train stands outside FITMODE, and a DATA block "
       "stands directly in FITMODE: the lines FITMODE, DATA, its lines, "
       "ENDDATA, ENDFITMODE at the top level of t.train"},
      {std::string(kArch) + "DATA\nENDDATA\nFITMODE\n" + data +
           "ENDFITMODE\n",
       {},
       "DATA on line 8 of t.train stands outside FITMODE, and a DATA block "
       "stands directly in FITMODE: the lines DATA, its lines, ENDDATA "
       "directly in FITMODE, which opens on line 10 of t.train"},
      {fitmode + data +
           stage1("        DATA\n"
                  "            DBFILE  ../../data/ta_eos_val.tadahdb\n"
                  "        ENDDATA\n") +
           "ENDFITMODE\n",
       {},
       "DATA on line 13 of t.train stands in STAGE1, and a DATA block stands "
       "directly in FITMODE: the lines DATA, its lines, ENDDATA directly in "
       "FITMODE, which opens on line 8 of t.train"},
      // Lines of FITMODE that its blocks do not take.
      {fitmode + "    RCUT2B  4.0\n" + data + "ENDFITMODE\n",
       {},
       "Key RCUT2B on line 9 of t.train is not accepted here: RCUT2B is a "
       "key of the architecture; its line goes before FITMODE or after "
       "ENDFITMODE"},
      {fitmode + "    CONFIG  ta.arch\n" + data + "ENDFITMODE\n",
       {},
       "Key CONFIG on line 9 of t.train is not accepted here: CONFIG "
       "includes a file at the top level of a configuration, outside every "
       "block"},
      {fitmode + "    FIT  LINEAR\n" + data + "ENDFITMODE\n",
       {},
       "Key FIT on line 9 of t.train is not accepted here: a FIT line stands "
       "in the block of its stage, written as the lines STAGE1, FIT LINEAR, "
       "ENDSTAGE1 inside FITMODE, which opens on line 8 of t.train"},
      // A line that opens no block, and its END line, give one refusal.
      {fitmode + data + "    STAGE 1\n    ENDSTAGE 1\nENDFITMODE\n",
       {},
       "Key STAGE on line 12 of t.train is not accepted here: a stage block "
       "carries its number in its name: STAGE1, closed by ENDSTAGE1"},
      {fitmode + data + "    STAGE3\n    ENDSTAGE3\nENDFITMODE\n",
       {},
       "Key STAGE3 on line 12 of t.train is not accepted here: STRATEGY "
       "SINGLE has one stage, STAGE1"},
      {fitmode + data +
           stage1("        OBJECTIVE\n        ENDOBJECTIVE\n"
                  "        OBJECTIVE\n        ENDOBJECTIVE\n") +
           "ENDFITMODE\n",
       {},
       "OBJECTIVE on line 15 of t.train is a second OBJECTIVE block, after "
       "the one on line 13 of t.train; a stage holds one"},
      // Values.
      {fitmode + data +
           stage1("        OBJECTIVE\n"
                  "            ESIGMA  2\n"
                  "            ESIGMA  3\n"
                  "        ENDOBJECTIVE\n") +
           "ENDFITMODE\n",
       {},
       "Key ESIGMA on line 15 of t.train is not accepted here: the OBJECTIVE "
       "block of STAGE1 has an ESIGMA line already, on line 14 of t.train; "
       "the key is given once in its block"},
      {fitmode + "    NUMERIC  12 14\n" + data + "ENDFITMODE\n",
       {},
       "Key NUMERIC on line 9 of t.train is not accepted here: NUMERIC takes "
       "one value, and the line gives 2"},
      {fitmode +
           "    DATA\n"
           "        DBFILE   ../../data/ta_eos_train.tadahdb\n"
           "        WDBFILE  1 0.5\n"
           "    ENDDATA\n"
           "ENDFITMODE\n",
       {},
       "Key WDBFILE on line 11 of t.train is not accepted here: WDBFILE "
       "takes one value for each DBFILE entry of its block, 1, and the line "
       "gives 2"},
      {fitmode + "    AUDIT  loud\n" + data + "ENDFITMODE\n",
       {},
       "Invalid value for key AUDIT on line 9 of t.train: 'loud'; AUDIT "
       "takes one of off, warn or error"},
      {fitmode + "    STRATEGY  NESTED\n" + data + "ENDFITMODE\n",
       {},
       "Key STRATEGY on line 9 of t.train is not accepted here: NESTED is no "
       "strategy; the strategies are SINGLE and NFP"},
      // The DATA blocks and the lines that name them.
      {fitmode + "    DATA\n        ID  eos\n    ENDDATA\nENDFITMODE\n",
       {},
       "DATA on line 9 of t.train has no DBFILE line: a DATA block lists its "
       "datasets on DBFILE lines"},
      {fitmode +
           "    DATA\n"
           "        ID      eos\n"
           "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
           "    ENDDATA\n"
           "    DATA\n"
           "        ID      EOS\n"
           "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
           "    ENDDATA\n" +
           stage1("        TRAINING  eos\n") + "ENDFITMODE\n",
       {},
       "Key ID on line 14 of t.train is not accepted here: the ID EOS is "
       "given already, on line 10 of t.train (letter case does not count); "
       "each DATA block has an ID of its own"},
      {fitmode +
           "    DATA\n"
           "        ID      eos\n"
           "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
           "    ENDDATA\n" +
           stage1("        TRAINING  eso\n") + "ENDFITMODE\n",
       {},
       "Key TRAINING on line 14 of t.train is not accepted here: no DATA "
       "block has the ID eso (closest: eos); the block is eos"},
      {fitmode + data + stage1("        TRAINING  eos\n") + "ENDFITMODE\n",
       {},
       "Key TRAINING on line 13 of t.train is not accepted here: no DATA "
       "block has the ID eos, and no DATA block has an ID: the line ID in a "
       "DATA block names it"},
      {"DESCRIPTOR ta DM_Embed\nENDDESCRIPTOR\n" + fitmode +
           "    DATA\n"
           "        ID      TA\n"
           "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
           "    ENDDATA\n"
           "ENDFITMODE\n",
       {},
       "Key ID on line 12 of t.train is not accepted here: TA names the "
       "DESCRIPTOR block on line 1 of t.train (letter case does not count), "
       "and the ID of a DATA block heads a path as that name does; the block "
       "takes another ID"},
      // A key of another command inside the block.
      {fitmode + data + "    SHUFFLE  true\n" + "ENDFITMODE\n",
       {},
       "Key SHUFFLE on line 12 of t.train is not accepted here: SHUFFLE is "
       "the option --shuffle of tadah data split, not a key of a "
       "configuration file of tadah train"},
      // A line of a retired key beside the block, and a stage the
      // strategies do not have, at the top level.
      {"OALGO  7\n" + fitmode + data + "ENDFITMODE\n",
       {},
       "Key OALGO on line 1 of t.train is not accepted here: OALGO is "
       "retired. Replaced by: the lines LIB and ALGO of TADAH:SVD, TADAH:QR, "
       "TADAH:SVD_EVIDENCE or TADAH:CHOLESKY in the SOLVER block of STAGE1"},
      {std::string(kArch) + "STAGE3\nENDSTAGE3\nFITMODE\n" + data +
           "ENDFITMODE\n",
       {},
       "Key STAGE3 on line 8 of t.train is not accepted here: no strategy "
       "has a STAGE3 block: STRATEGY SINGLE has one stage, STAGE1; STRATEGY "
       "NFP has 2 stages, STAGE1 and STAGE2; a stage block stands directly "
       "in FITMODE"},
      {fitmode + data + stage1("        VALIDATION  eos\n") + "ENDFITMODE\n",
       {},
       "Key VALIDATION on line 13 of t.train is not accepted here: the "
       "objective of stage 1 is the sum, which reads its training data only; "
       "the line is left out"},
      // A plain fit has no stage after stage 1 to fit what it does not.
      {fitmode + data +
           stage1(std::string("        TRAINING  NONE\n") +
                  "        FIX  WEIGHTS (1-9) 1 2 3 4 5 6 7 8 9\n") +
           "ENDFITMODE\n",
       {},
       "Key TRAINING on line 13 of t.train is not accepted here: TRAINING "
       "NONE leaves stage 1 with nothing to fit, for a stage after it that "
       "fits other parameters, and STRATEGY SINGLE has one stage, STAGE1; "
       "the line is left out"},
      // The objective and the solver.
      {fitmode + data +
           stage1("        OBJECTIVE\n"
                  "            FORM  LOSS\n"
                  "        ENDOBJECTIVE\n") +
           "ENDFITMODE\n",
       {},
       "Key FORM on line 14 of t.train is not accepted here: the loss scores "
       "on validation data the fit of a stage inside its own, and STRATEGY "
       "SINGLE has one stage, STAGE1, which minimises the sum or the kernel "
       "system over its training data" +
           loss_around},
      {fitmode + data +
           stage1("        SOLVER\n"
                  "            LIB  TADAH\n"
                  "        ENDSOLVER\n") +
           "ENDFITMODE\n",
       {},
       "Key LIB on line 14 of t.train is not accepted here: LIB and ALGO "
       "name the algorithm together, and the SOLVER block of STAGE1 has no "
       "ALGO line"},
      {fitmode + data +
           stage1("        SOLVER\n"
                  "            ALGO  QR\n"
                  "        ENDSOLVER\n") +
           "ENDFITMODE\n",
       {},
       "Key ALGO on line 14 of t.train is not accepted here: LIB and ALGO "
       "name the algorithm together, and the SOLVER block of STAGE1 has no "
       "LIB line"},
      {fitmode + data +
           stage1("        SOLVER\n"
                  "            LIB   TADAH\n"
                  "            ALGO  QRR\n"
                  "        ENDSOLVER\n") +
           "ENDFITMODE\n",
       {},
       "Key ALGO on line 15 of t.train is not accepted here: TADAH:QRR is no "
       "algorithm (closest: TADAH:QR); the algorithms are TADAH:SVD, "
       "TADAH:QR, TADAH:SVD_EVIDENCE and TADAH:CHOLESKY"},
      {fitmode + data +
           stage1("        SOLVER\n"
                  "            LIB       TADAH\n"
                  "            ALGO      QR\n"
                  "            RANK_TOL  1e-6\n"
                  "        ENDSOLVER\n") +
           "ENDFITMODE\n",
       {},
       "Key RANK_TOL on line 16 of t.train is not accepted here: TADAH:QR "
       "takes no RANK_TOL; the line is left out"}};
  for (const Case &c : cases) {
    INFO(c.text);
    write("t.train", c.text);
    CHECK(refusal("t.train", c.options) == c.refusal);
  }
}

#ifdef TADAH_ENABLE_SOLVERS
TEST_CASE("tadah train: a plain fit whose stage has the loss, a VALIDATION "
          "line and an iterative algorithm is refused once, at its FORM "
          "line, by a run and by its dry run",
          "[TadahCLI][fitmode]") {
  // Before the fix: the block passes its checks, and the run and the dry
  // run refuse it as a configuration without a DBFILE line.
  Unit1 dir;
  write("t.train", std::string(kArch) +
                       "FITMODE\n"
                       "    DATA\n"
                       "        ID      val\n"
                       "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
                       "    ENDDATA\n"
                       "    STAGE1\n"
                       "        VALIDATION  val\n"
                       "        FIT  RCUT2B (1) 4.0 6.5\n"
                       "        OBJECTIVE\n"
                       "            FORM      LOSS\n"
                       "            PC_ERMSE  0 1\n"
                       "        ENDOBJECTIVE\n"
                       "        SOLVER\n"
                       "            LIB      NLOPT\n"
                       "            ALGO     LN_BOBYQA\n"
                       "            MAXEVAL  5\n"
                       "        ENDSOLVER\n"
                       "    ENDSTAGE1\n"
                       "ENDFITMODE\n");
  const std::string refused =
      "Key FORM on line 17 of t.train is not accepted here: the loss scores "
      "on validation data the fit of a stage inside its own, and STRATEGY "
      "SINGLE has one stage, STAGE1, which minimises the sum or the kernel "
      "system over its training data. STRATEGY NFP has the loss in STAGE2, "
      "around that fit: the line STRATEGY NFP directly in FITMODE, and this "
      "stage as STAGE2";
  CHECK(refusal("t.train") == refused);
  CHECK(refusal("t.train", {"--dry-run"}) == refused);
  // Stage 1 of a nested fit, whose strategy has the loss in stage 2: the
  // one refusal, and none of its TRAINING line, read under the sum.
  write("n.train", std::string(kArch) +
                       "FITMODE\n"
                       "    STRATEGY  NFP\n"
                       "    DATA\n"
                       "        ID      train\n"
                       "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                       "    ENDDATA\n"
                       "    DATA\n"
                       "        ID      val\n"
                       "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
                       "    ENDDATA\n"
                       "    STAGE1\n"
                       "        TRAINING  train\n"
                       "        OBJECTIVE\n"
                       "            FORM  LOSS\n"
                       "        ENDOBJECTIVE\n"
                       "    ENDSTAGE1\n"
                       "    STAGE2\n"
                       "        VALIDATION  val\n"
                       "        FIT  RCUT2B (1) 4.0 6.5\n"
                       "    ENDSTAGE2\n"
                       "ENDFITMODE\n");
  CHECK(refusal("n.train", {"--dry-run"}) ==
        "Key FORM on line 21 of n.train is not accepted here: the loss scores "
        "on validation data the fit of a stage inside its own, and no stage "
        "is inside STAGE1, which minimises the sum or the kernel system over "
        "its training data; the loss stands in STAGE2, around it");
}
#endif
