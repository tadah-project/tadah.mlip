// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah train with STRATEGY NFP on a configuration that includes a potential
// beside its FITMODE block that holds lines the run does not read (a
// potential of an earlier version has its EFILTER, FFILTER, ESHIFT_DBATOM,
// WDBFILE and run settings as key lines): a potential with the format line
// that holds such a line is refused at the line, one without the format
// line is refused naming tadah upgrade, and the run that includes the file
// tadah upgrade writes from it is that of the potential without them.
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

#ifndef TADAH_TUTORIAL_DIR
#error "TADAH_TUTORIAL_DIR must name docs/source/nfp/files of the source tree"
#endif

#ifdef TADAH_ENABLE_SOLVERS

namespace {

namespace fs = std::filesystem;

/* The datasets of tutorial unit 1 in data/ of a scratch directory, and the
 * working directories of a case beside each other under tutorial/, where
 * the configurations name the data as ../../data/. Restored and removed on
 * exit. */
struct Tutorial {
  fs::path root, old;
  Tutorial()
      : root(fs::temp_directory_path() /
             ("tadah_train_nfp_lines_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "data");
    const fs::path data = fs::path(TADAH_TUTORIAL_DIR) / "data";
    for (const char *f : {"ta_eos_train.tadahdb", "ta_eos_val.tadahdb"})
      fs::copy_file(data / f, root / "data" / f);
  }
  ~Tutorial() {
    std::error_code ec;
    fs::current_path(old, ec);
    fs::remove_all(root, ec);
  }
  /* Makes tutorial/@p name the working directory. */
  void in(const std::string &name) const {
    fs::create_directories(root / "tutorial" / name);
    fs::current_path(root / "tutorial" / name);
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

/* @p text with its first @p from replaced by @p to. */
std::string replaced(std::string text, const std::string &from,
                     const std::string &to) {
  const std::size_t at = text.find(from);
  REQUIRE(at != std::string::npos);
  return text.replace(at, from.size(), to);
}

/* How many times @p text holds @p part. */
std::size_t count(const std::string &text, const std::string &part) {
  std::size_t n = 0;
  for (std::size_t at = text.find(part); at != std::string::npos;
       at = text.find(part, at + part.size()))
    ++n;
  return n;
}

/* The key lines of the potential file @p path: its lines that are no
 * comment and not blank, in order. */
std::vector<std::string> key_lines(const fs::path &path) {
  std::vector<std::string> out;
  std::istringstream in(slurp(path));
  std::string line;
  while (std::getline(in, line))
    if (!line.empty() && line[0] != '#' &&
        line.find_first_not_of(" \t") != std::string::npos)
      out.push_back(line);
  return out;
}

/* The rows of the loss table in @p dir, each without its time column
 * (IT-TIME/ms, which no two runs share) and with the number of each
 * evaluation counted from the first of its run: the runs of one process
 * number their evaluations on from those of the runs before. */
std::vector<std::string> loss_rows(const fs::path &dir) {
  std::istringstream in(slurp(dir / "stage2_loss.tadah"));
  std::vector<std::string> out;
  std::size_t drop = std::string::npos;
  long first = -1;
  for (std::string line; std::getline(in, line);) {
    std::istringstream words(line);
    std::vector<std::string> w;
    for (std::string x; words >> x;)
      w.push_back(x);
    if (out.empty()) {
      for (std::size_t k = 0; k < w.size(); ++k)
        if (w[k] == "IT-TIME/ms")
          drop = k;
    } else if (!w.empty() && w.front()[0] != '#') {
      if (first < 0)
        first = std::stol(w.front());
      w.front() = std::to_string(std::stol(w.front()) - first);
    }
    std::string row;
    for (std::size_t k = 0; k < w.size(); ++k)
      if (k != drop)
        row += (row.empty() ? "" : " ") + w[k];
    out.push_back(row);
  }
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

/* The DATA blocks of the nested fit of unit 1, and its STAGE1: the
 * training data and the validation data. */
const std::string kUnit1Data = std::string("    DATA\n") +
                               "        ID      train\n" +
                               "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
                               "    ENDDATA\n" + "    DATA\n" +
                               "        ID      val\n" +
                               "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
                               "    ENDDATA\n" + "    STAGE1\n" +
                               "        TRAINING  train\n" + "    ENDSTAGE1\n";

/* The nested fit of unit 1 on a grid of two points, which includes the
 * potential @p potential on its first line, with the DATA blocks and the
 * STAGE1 @p data; FITMODE opens on line 2, @p data on line 4. Its lines are
 * joined from parts, so that no literal of this file reads as a target
 * file. */
std::string nested(const std::string &potential,
                   const std::string &data = kUnit1Data) {
  return "CONFIG  " + potential + "\n" + "FITMODE\n" + "    STRATEGY  NFP\n" +
         data + "    STAGE2\n" + "        VALIDATION  val\n" +
         "        FIT  RCUT2B (1) 4.0 6.5\n" + "        OBJECTIVE\n" +
         "            PC_ERMSE  0 1\n" + "        ENDOBJECTIVE\n" +
         "        SOLVER\n" + "            LIB    TADAH\n" +
         "            ALGO   GRID\n" + "            PARAM  GRID_POINTS 2\n" +
         "        ENDSOLVER\n" + "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* @p potential, a potential file, without its format line: a potential of
 * the version before the line, with its training record. */
std::string without_format_line(const std::string &potential) {
  return replaced(potential, "POTENTIAL_FORMAT 1\n", "");
}

/* The number of lines of @p text, a file that ends with a newline. */
std::size_t line_count(const std::string &text) {
  return count(text, "\n");
}

/* The refusal by tadah train of @p config, which includes @p potential with
 * its first line, a potential without the format line. */
std::string upgrade_refusal(const std::string &potential,
                            const std::string &config) {
  return potential + " (CONFIG on line 1 of " + config +
         ") has WEIGHTS and no POTENTIAL_FORMAT line. tadah upgrade -p " +
         potential + " -o " +
         replaced(potential, ".tadah", ".upgraded.tadah") +
         " writes it with the line, and the CONFIG line then names the new "
         "file.";
}

/* The refusal by tadah train of the line of @p key on line @p line of
 * @p potential, a potential with the format line that the first line of
 * @p config includes, which @p role names. */
std::string line_refusal(const std::string &key, std::size_t line,
                         const std::string &potential,
                         const std::string &config, const std::string &role) {
  return "Key " + key + " on line " + std::to_string(line) + " of " +
         potential + " (CONFIG on line 1 of " + config +
         ") is not accepted here: " + key + " is " + role +
         ", and a potential with the line POTENTIAL_FORMAT 1 holds the keys "
         "of its model alone.";
}

/* The refusal of `tadah train @p args`: its message, the status required 1
 * and no potential written. */
std::string refused(std::vector<std::string> args) {
  args.insert(args.begin(), {"tadah", "train"});
  const CliRun r = run_tadah(args);
  INFO(r.what << r.err << "\n" << r.out);
  CHECK(r.status == 1);
  CHECK_FALSE(fs::exists("pot_nfp.tadah"));
  return r.what + r.err;
}

/* Writes @p potential, upgraded by tadah upgrade, as @p upgraded; requires
 * status 0. */
void upgrade(const std::string &potential, const std::string &upgraded) {
  const CliRun r =
      run_tadah({"tadah", "upgrade", "-p", potential, "-o", upgraded});
  INFO(r.what << r.err);
  REQUIRE(r.status == 0);
}

/* What `tadah train --dry-run -c @p config` prints, its status required
 * 0. */
std::string dry_run(const std::string &config) {
  const CliRun r = run_tadah({"tadah", "train", "--dry-run", "-c", config});
  INFO(config << ": " << r.what << r.err << "\n" << r.out);
  REQUIRE(r.status == 0);
  return r.out + r.err;
}

}  // namespace

/* Pins: tadah train -c nested.train, STRATEGY NFP, of a configuration that
 * includes a potential beside its FITMODE block. base.tadah is the plain fit
 * of the architecture of unit 1 to ta_eos_train.tadahdb; old.tadah the same
 * file with the key lines of an earlier version EFILTER 5 6 (read, it
 * would drop every structure), FFILTER 0.001, ESHIFT_DBATOM true (read, it
 * would derive an ESHIFT), WDBFILE 1 1 (read, two priorities for one
 * dataset are refused), OUTFILE old_out.tadah and HEALTH_LOG full:
 *   - with the format line, the run and its dry run are refused at the
 *     EFILTER line, "Key EFILTER on line N of old.tadah (CONFIG on line 1 of
 *     nested.train) is not accepted here: EFILTER is a setting of a fit, and
 *     a potential with the line POTENTIAL_FORMAT 1 holds the keys of its
 *     model alone.";
 *   - without it, a potential of the version before the line, both are
 *     refused with "old.tadah (CONFIG on line 1 of nested.train) has WEIGHTS
 *     and no POTENTIAL_FORMAT line. tadah upgrade -p old.tadah -o
 *     old.upgraded.tadah writes it with the line, and the CONFIG line then
 *     names the new file.";
 *   - the run that includes old.upgraded.tadah, which tadah upgrade writes
 *     from it, names no line of the potential, its dry run passes with no
 *     warning, and it writes the loss table and the pot_nfp.tadah of the run
 *     that includes base.tadah (each row of the table without its time, its
 *     evaluations counted from its first; the key lines of the potential).
 * Before: the run of old.tadah, with the format line or without, read the
 * potential and named its lines in a WARNING, "tadah train: old.tadah,
 * which the configuration file nested.train includes with CONFIG, is a
 * potential (it has WEIGHTS): its EFILTER 5 6, ... are ignored", which no
 * potential that a reader takes holds now: the refusal checks fail. */
TEST_CASE("tadah train: a nested fit names the lines of the potential it "
          "includes that it does not read, and does not act on them",
          "[train][nfp][fitmode][retrain]") {
  Tutorial t;
  t.in("clean");
  write("base.train", std::string(kArch) + "FITMODE\n" + "    DATA\n" +
                          "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
                          "    ENDDATA\n" + "ENDFITMODE\n");
  {
    const CliRun r =
        run_tadah({"tadah", "train", "-c", "base.train", "-o", "base.tadah"});
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
  }
  write("nested.train", nested("base.tadah"));
  const CliRun clean = run_tadah({"tadah", "train", "-c", "nested.train"});
  INFO("clean: " << clean.what << clean.err);
  REQUIRE(clean.status == 0);
  CHECK((clean.out + clean.err).find("is a potential") == std::string::npos);

  t.in("old");
  const std::string base = slurp("../clean/base.tadah");
  const std::string lines = "EFILTER 5 6\n"
                            "FFILTER 0.001\n"
                            "ESHIFT_DBATOM true\n"
                            "WDBFILE 1 1\n"
                            "OUTFILE old_out.tadah\n"
                            "HEALTH_LOG full\n";
  write("old.tadah", base + lines);
  write("nested.train", nested("old.tadah"));
  const std::string at_line =
      line_refusal("EFILTER", line_count(base) + 1, "old.tadah",
                   "nested.train", "a setting of a fit");
  CHECK(count(refused({"--dry-run", "-c", "nested.train"}), at_line) == 1u);
  CHECK(count(refused({"-c", "nested.train"}), at_line) == 1u);
  write("old.tadah", without_format_line(base) + lines);
  const std::string upgrade_text =
      upgrade_refusal("old.tadah", "nested.train");
  CHECK(count(refused({"--dry-run", "-c", "nested.train"}), upgrade_text) ==
        1u);
  CHECK(count(refused({"-c", "nested.train"}), upgrade_text) == 1u);
  upgrade("old.tadah", "old.upgraded.tadah");
  write("nested.train", nested("old.upgraded.tadah"));
  {
    const CliRun dry =
        run_tadah({"tadah", "train", "--dry-run", "-c", "nested.train"});
    INFO("dry run: " << dry.what << dry.err << "\n" << dry.out);
    REQUIRE(dry.status == 0);
    CHECK(count(dry.out + dry.err, "is a potential") == 0u);
    CHECK(count(dry.out, "passed the checks before a run") == 1u);
    // No warning: the last blip of the potential reaches past RCUT2B
    // (5.33333), where Cut_PT is C^3.
    CHECK(count(dry.out, " warning") == 0u);
    CHECK(count(dry.out, "WARNING") == 0u);
  }
  const CliRun old = run_tadah({"tadah", "train", "-c", "nested.train"});
  INFO("old: " << old.what << old.err << "\n" << old.out);
  REQUIRE(old.status == 0);
  CHECK(count(old.out + old.err, "is a potential") == 0u);

  const fs::path a = t.root / "tutorial" / "clean",
                 b = t.root / "tutorial" / "old";
  REQUIRE(fs::exists(b / "stage2_loss.tadah"));
  CHECK(loss_rows(b) == loss_rows(a));
  REQUIRE(fs::exists(b / "pot_nfp.tadah"));
  CHECK(key_lines(b / "pot_nfp.tadah") == key_lines(a / "pot_nfp.tadah"));
}

/* Pins: beside a FITMODE block of STRATEGY NFP, a potential that holds a
 * data setting or a run setting of the fit that wrote it is refused, with
 * the DATA blocks of the run as they may be (tadah train --dry-run;
 * base.tadah is the plain fit of the architecture of unit 1 to
 * ta_eos_train.tadahdb):
 *   - two.train, the DATA blocks of unit 1 with "EFILTER -100 100" in the
 *     validation block alone, and train.train, with it in the training
 *     block alone, include old.tadah, base.tadah with "EFILTER 5 6";
 *   - none.train, a validation block alone and STAGE1 of "TRAINING NONE"
 *     and "FIX LINEAR", includes held.tadah, base.tadah with "ESHIFT_DBATOM
 *     true", "AUDIT warn", "EFILTER 5 6", "WDBFILE 1 1" and "ZERO_COM_FORCE
 *     true".
 * With the format line, the first of those lines is refused at its line
 * ("Key EFILTER on line N of old.tadah (CONFIG on line 1 of two.train) is
 * not accepted here: EFILTER is a setting of a fit, ..."; ESHIFT_DBATOM for
 * held.tadah); without it, the potential is refused naming tadah upgrade;
 * the configuration that includes the file tadah upgrade writes from it
 * passes the dry run and names no line of the potential.
 * Before: the dry run read the potential and named in a WARNING the lines
 * that no DATA block of the run gave (two.train: EFILTER 5 6, "This run
 * takes its own EFILTER from an EFILTER line in the DATA block of its
 * datasets"; train.train: none; none.train: EFILTER 5 6 alone), which no
 * potential that a reader takes holds now: the refusal checks fail. */
TEST_CASE("tadah train: a nested fit names a data setting of the potential "
          "that a block does not give, and no setting of training data that "
          "it reads none of",
          "[train][nfp][fitmode][retrain]") {
  Tutorial t;
  t.in("lines");
  write("base.train", std::string(kArch) + "FITMODE\n" + "    DATA\n" +
                          "        DBFILE  ../../data/ta_eos_train.tadahdb\n" +
                          "    ENDDATA\n" + "ENDFITMODE\n");
  {
    const CliRun r =
        run_tadah({"tadah", "train", "-c", "base.train", "-o", "base.tadah"});
    INFO(r.what + r.err);
    REQUIRE(r.status == 0);
  }
  const std::string base = slurp("base.tadah");
  // The refusals of @p config, which includes @p potential: @p lines after
  // the potential with the format line, refused at the line of @p first,
  // then after the potential without it; then the dry run of the
  // configuration that includes its upgrade, which names no line of it.
  const auto check = [&](const std::string &potential,
                         const std::string &config,
                         const std::string &text, const std::string &lines,
                         const std::string &first) {
    write(potential, base + lines);
    write(config, text);
    CHECK(count(refused({"--dry-run", "-c", config}),
                line_refusal(first, line_count(base) + 1, potential, config,
                             "a setting of a fit")) == 1u);
    write(potential, without_format_line(base) + lines);
    CHECK(count(refused({"--dry-run", "-c", config}),
                upgrade_refusal(potential, config)) == 1u);
    const std::string upgraded =
        replaced(potential, ".tadah", ".upgraded.tadah");
    upgrade(potential, upgraded);
    write(config, replaced(text, "CONFIG  " + potential + "\n",
                           "CONFIG  " + upgraded + "\n"));
    CHECK(count(dry_run(config), "is a potential") == 0u);
  };
  SECTION("a filter of the validation block alone") {
    check("old.tadah", "two.train",
          nested("old.tadah",
                 replaced(kUnit1Data,
                          "        DBFILE  ../../data/ta_eos_val.tadahdb\n",
                          "        DBFILE  ../../data/ta_eos_val.tadahdb\n"
                          "        EFILTER  -100 100\n")),
          "EFILTER 5 6\n", "EFILTER");
  }
  SECTION("a filter of the training block alone") {
    check("old.tadah", "train.train",
          nested("old.tadah",
                 replaced(kUnit1Data,
                          "        DBFILE  ../../data/ta_eos_train.tadahdb\n",
                          "        DBFILE  ../../data/ta_eos_train.tadahdb\n"
                          "        EFILTER  -100 100\n")),
          "EFILTER 5 6\n", "EFILTER");
  }
  SECTION("a run without training data") {
    check("held.tadah", "none.train",
          nested("held.tadah",
                 std::string("    DATA\n") + "        ID      val\n" +
                     "        DBFILE  ../../data/ta_eos_val.tadahdb\n" +
                     "    ENDDATA\n" + "    STAGE1\n" +
                     "        TRAINING  NONE\n" + "        FIX  LINEAR\n" +
                     "    ENDSTAGE1\n"),
          "ESHIFT_DBATOM true\n"
          "AUDIT warn\n"
          "EFILTER 5 6\n"
          "WDBFILE 1 1\n"
          "ZERO_COM_FORCE true\n",
          "ESHIFT_DBATOM");
  }
}

#endif  // TADAH_ENABLE_SOLVERS
