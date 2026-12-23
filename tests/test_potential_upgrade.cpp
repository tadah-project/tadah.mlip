// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah upgrade -p OLD -o NEW writes a potential file without the line
// POTENTIAL_FORMAT in the current format: the line first, a training record
// that says that the file was upgraded and holds what OLD gives of its fit
// as a FITMODE block, marked as reconstructed, and the key lines of the
// architecture as a load reads OLD. Its report names each line of OLD that
// NEW does not hold, with why: a retired key with its conversion, a
// deprecated key with its reason, HPOTARGET, VALIDATION and CHECK. The
// # HOT lines of a potential of a nested fit become stage2_hotvar.tadah
// beside NEW. The command refuses, writing nothing, a file with the line, a
// file without WEIGHTS, an ESHIFT of values alone without ATOM, a potential
// that every reader refuses (with the reader's text) and -o naming the file
// of -p.
//
// The potential of Tadah! 1.5.0 of the tests of the LAMMPS package
// (ta_blip_1.5.0.tadah: D2_Blip 3 3 Ta Ta, Cut_Cos at 5 A, M_BLR BF_Linear,
// FORCE true, OALGO 3, EWEIGHT 1.0 and FWEIGHT 100, with SIGMA, SWEIGHT,
// UNCERTAINTY and WDBFILE_AUTO lines) upgrades, and in LAMMPS
// (pair_style tadah, in a build with the module of nested fitting) the
// upgraded file gives the energy and the force on every atom that the old
// file gives, on 54 atoms of bcc Ta, each moved by up to 0.05 A. A DM_REAM
// potential of the same tests (ta_ream_knot5.tadah, which has no EMBF0
// line) without its RHOFORM line, which every reader refuses, gets
// RHOFORM SIGNED, the density form of its fit, EMBF0 ZERO, which a load
// takes, and the cutoffs of its knots, which tadah predict reads (the file
// states larger ones); the report names each, the record and the report say
// that the reference of its embedding function is not known, with the line
// EMBF0 FREE for a fit in the raw basis, and it gives in LAMMPS what
// ta_ream_knot5.tadah gives (both evaluated with EAMFAST false). The report
// says that stage2_hotvar.tadah beside the output is written over, and
// names it when it cannot be opened, which leaves no potential, and a file
// that stood at -o as it was. The report of a corrected knot cutoff gives
// every value that the old file states, and a VERBOSE 0 line of the
// record of the old file leaves the report as it is without the record.
//
// Before the change: tadah has no command upgrade, and no writer writes the
// format line.
#include "catch2/catch.hpp"
#include <tadah.mlip/cli/tadah_cli.h>
#include <tadah/core/blueprint_parser.h>

#ifdef TADAH_ENABLE_SOLVERS
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/potential_format.h>
#include <tadah/solvers/runners.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <atom.h>
#include <input.h>
#include <pair_tadah.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <regex>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef TADAH_LAMMPS_POTS_DIR
#error "TADAH_LAMMPS_POTS_DIR must name lammps/tests/tests_data/pots"
#endif

namespace {

namespace fs = std::filesystem;

const std::string kOld = "ta_blip_1.5.0.tadah";
/* A DM_REAM potential (D2_Knot5 and DM_REAM, a Ta EAM table fitted by a
 * fitter of an earlier release), without an EMBF0 line. */
const std::string kReam = "ta_ream_knot5.tadah";

/* A scratch directory, the working directory while it lives, with copies
 * of ta_blip_1.5.0.tadah and ta_ream_knot5.tadah; removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_potential_upgrade_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "w");
    for (const std::string &f : {kOld, kReam})
      fs::copy_file(fs::path(TADAH_LAMMPS_POTS_DIR) / f, root / "w" / f);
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

/* The lines of @p text. */
std::vector<std::string> lines_of(const std::string &text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) out.push_back(line);
  return out;
}

/* The words of @p line. */
std::vector<std::string> words(const std::string &line) {
  std::istringstream in(line);
  std::vector<std::string> out;
  for (std::string w; in >> w;) out.push_back(w);
  return out;
}

/* The key lines of the potential @p text: its lines that are no comment
 * and not blank, each by its words. */
std::vector<std::vector<std::string>> key_lines(const std::string &text) {
  std::vector<std::vector<std::string>> out;
  for (const std::string &line : lines_of(text))
    if (!line.empty() && line[0] != '#' &&
        line.find_first_not_of(" \t") != std::string::npos)
      out.push_back(words(line));
  return out;
}

/* Whether @p text holds the line @p line. */
bool has_line(const std::string &text, const std::string &line) {
  const std::vector<std::string> all = lines_of(text);
  return std::find(all.begin(), all.end(), line) != all.end();
}

/* The conversion of the retired key @p key in its blueprint entry. */
std::string conversion(const std::string &key) {
  return tadah::core::BlueprintParser::getKeysMapRef()
      .at(key)
      .retired.conversion;
}

/* The text of ta_blip_1.5.0.tadah with the line @p from replaced by the
 * lines @p to. */
std::string old_with(const std::string &from, const std::string &to) {
  std::string text = slurp(kOld);
  const std::size_t at = text.find(from);
  REQUIRE(at != std::string::npos);
  text.replace(at, from.size(), to);
  return text;
}

/* Requires that `tadah upgrade -p @p old -o out.tadah` is refused with
 * @p message, and that it writes nothing. */
void refused(const std::string &old, const std::string &message) {
  INFO(old);
  const CliRun r = run_tadah({"tadah", "upgrade", "-p", old, "-o",
                              "out.tadah"});
  INFO(r.what + r.err + r.out);
  CHECK(r.status == 1);
  CHECK(r.what == message);
  CHECK_FALSE(fs::exists("out.tadah"));
  CHECK_FALSE(fs::exists("stage2_hotvar.tadah"));
}

/* @p out without the lines of the warnings of the parts below C^3 of
 * ta_blip_1.5.0.tadah (its blips are C^2 at their knots, and one reaches
 * past RCUT2B, where Cut_Cos is C^1), which the first load of the process
 * gives as WARNINGs; each is required at most once. */
std::string without_below_c3(const std::string &out) {
  static const std::vector<std::string> below_c3 = {
      "] WARNING: D2_Blip (TYPE2B): C^2 at its knots; D2_Blip5 with SGRID2B "
      "x1.5 is C^4\n",
      "] WARNING: RCTYPE2B Cut_Cos: C^1 at RCUT2B, which 1 pair basis "
      "function reaches past; functions that end inside RCUT2B, or the "
      "cutoff Cut_Poly7 or Cut_PT, give C^3\n"};
  std::string text = out;
  for (const std::string &w : below_c3) {
    const std::size_t at = text.find(w);
    if (at == std::string::npos) continue;
    const std::size_t begin = text.rfind('\n', at);
    const std::size_t from = begin == std::string::npos ? 0 : begin + 1;
    text.erase(from, at + w.size() - from);
    CHECK(text.find(w) == std::string::npos);
  }
  return text;
}

}  // namespace

TEST_CASE("tadah upgrade: the potential of Tadah! 1.5.0 is written with the "
          "format line, the keys of its architecture and the settings of its "
          "fit as a reconstructed FITMODE block, and the report names each "
          "line it drops",
          "[upgrade][TadahCLI]") {
  Scratch s;
  const CliRun r =
      run_tadah({"tadah", "upgrade", "-p", kOld, "-o", "new.tadah"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::string pot = slurp("new.tadah");
  INFO(pot);
  const std::vector<std::string> lines = lines_of(pot);
  REQUIRE(lines.size() > 3u);
  CHECK(lines[0] == "POTENTIAL_FORMAT 1");
  CHECK(lines[1] == "# --- training record (no key is read from it) ---");
  CHECK(lines[2] == "# tadah upgrade -p ta_blip_1.5.0.tadah -o new.tadah");
  // The fit, as the writer of a configuration of today's form gives it.
  for (const char *line :
       {"# The FITMODE block is reconstructed from the lines of "
        "ta_blip_1.5.0.tadah; no run resolved it.",
        "# FITMODE", "#         DBFILE            db3.tadah",
        "#             FORCE             true",
        "#             LAMBDA            0", "#             ALGO SVD_EVIDENCE",
        "# ENDFITMODE", "# --- end of training record ---"}) {
    INFO(line);
    CHECK(has_line(pot, line));
  }
  // The key lines: the format line, then the keys of the architecture.
  std::vector<std::string> keys;
  for (const auto &w : key_lines(pot)) keys.push_back(w.front());
  CHECK(keys == std::vector<std::string>{
                    "POTENTIAL_FORMAT", "ATOM", "BIAS", "CGRID2B", "DIMER",
                    "INIT2B", "INITMB", "LSCALE", "MODEL", "NORM",
                    "RCTYPE2B", "RCUT2B", "SGRID2B", "TYPE2B", "WATOM",
                    "WEIGHTS"});
  // The coefficients, value for value.
  for (const auto &w : key_lines(pot)) {
    if (w.front() != "WEIGHTS") continue;
    REQUIRE(w.size() == 4u);
    CHECK(std::stod(w[1]) == std::stod("-0.037356236243018211"));
    CHECK(std::stod(w[2]) == std::stod("-0.056813410107936016"));
    CHECK(std::stod(w[3]) == std::stod("-0.057448075219024446"));
  }
  // The report: each line that the potential does not hold, with why.
  const std::string expected =
      "Lines of ta_blip_1.5.0.tadah that new.tadah does not hold:\n"
      "  EWEIGHT 1.0 (line 8): a retired key. " + conversion("EWEIGHT") +
      "\n"
      "  FWEIGHT 100 (line 10): a retired key. " + conversion("FWEIGHT") +
      "\n"
      "  SIGMA 3 0.000000005483394400 0.000000003255527335 and 7 more "
      "values (line 21): a deprecated key. " +
      tadah::core::BlueprintParser::getKeysMapRef().at("SIGMA").deprecated.reason +
      "\n"
      "  SWEIGHT 1.0 (line 23): a retired key. " + conversion("SWEIGHT") +
      "\n"
      "  UNCERTAINTY false (line 25): a retired key. " +
      conversion("UNCERTAINTY") + "\n"
      "  WDBFILE_AUTO 0.0 (line 27): a retired key. " +
      conversion("WDBFILE_AUTO") + "\n"
      "Wrote new.tadah\n";
  CHECK(without_below_c3(r.out) == expected);
  CHECK_FALSE(fs::exists("stage2_hotvar.tadah"));

  SECTION("the upgraded file is refused as an input of the command") {
    const CliRun again =
        run_tadah({"tadah", "upgrade", "-p", "new.tadah", "-o", "x.tadah"});
    CHECK(again.status == 1);
    CHECK(again.what == "new.tadah has the line POTENTIAL_FORMAT 1 already; "
                        "nothing was written");
    CHECK_FALSE(fs::exists("x.tadah"));
  }
}

TEST_CASE("tadah upgrade refuses, and writes nothing for, a file with the "
          "format line, a file without WEIGHTS, an ESHIFT of values alone "
          "without ATOM, a key of no release, a potential that every reader "
          "refuses and an output that is its input",
          "[upgrade][TadahCLI]") {
  Scratch s;
  SECTION("the format line") {
    write("pot.tadah", "POTENTIAL_FORMAT 1\n" + slurp(kOld));
    refused("pot.tadah", "pot.tadah has the line POTENTIAL_FORMAT 1 already; "
                         "nothing was written");
  }
  SECTION("no WEIGHTS") {
    write("fit.train", old_with("WEIGHTS ", "# WEIGHTS "));
    refused("fit.train", "fit.train has no WEIGHTS line: it is a "
                         "configuration, not a potential");
  }
  SECTION("ESHIFT of values alone without ATOM") {
    write("old.tadah", old_with("ATOM              Ta\n", "") +
                           "ESHIFT -11.9 -10.2\n");
    refused("old.tadah", "ESHIFT on line 30 of old.tadah has 2 values and "
                         "the file has no ATOM line, so the elements they "
                         "belong to are not known; an ATOM line in a copy of "
                         "the file names them");
  }
  SECTION("a key of no release") {
    write("old.tadah", old_with("LAMBDA            0\n",
                                "LAMBDA            0\nFOOBAR 1\n"));
    refused("old.tadah",
            "Invalid key FOOBAR on line 14 of old.tadah (closest key: "
            "FORMAT)");
  }
  SECTION("the cutoff Cut_SinInv, which every reader refuses") {
    write("old.tadah", old_with("Cut_Cos", "Cut_SinInv"));
    refused("old.tadah",
            "RCTYPE2B Cut_SinInv: Cut_SinInv is an inverse envelope, 1 at "
            "RCUT2B and beyond, not a cutoff. A neighbour counts only within "
            "RCUT2B, so each of its terms would drop from its full value to 0 "
            "as it crosses RCUT2B: the energy and the forces would jump "
            "there. RCTYPE2B takes Cut_Cos, Cut_CosS, Cut_Dummy, Cut_PT, "
            "Cut_Poly, Cut_Poly7, Cut_PolyS or Cut_Tanh.");
  }
  SECTION("a linear model with NORM true and BIAS false") {
    write("old.tadah", old_with("NORM              false", "NORM true"));
    const CliRun r =
        run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o", "out.tadah"});
    CHECK(r.status == 1);
    CHECK(r.what.rfind("The potential cannot be used: NORM true with "
                       "BF_Linear and BIAS false.", 0) == 0);
    CHECK_FALSE(fs::exists("out.tadah"));
  }
  SECTION("BIAS true with two species and the weights of one intercept") {
    std::string text = slurp(kOld);
    for (const auto &kv : std::vector<std::pair<std::string, std::string>>{
             {"\nWEIGHTS[^\n]*\n", "\nWEIGHTS 0.1 0.2 0.3 0.4\n"},
             {"\nWATOM[^\n]*\n", "\nWATOM 73 41\n"},
             {"\nBIAS[^\n]*\n", "\nBIAS true\n"},
             {"^ATOM[^\n]*\n", "ATOM Ta Nb\n"}})
      text = std::regex_replace(text, std::regex(kv.first), kv.second);
    write("old.tadah", text);
    const CliRun r =
        run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o", "out.tadah"});
    CHECK(r.status == 1);
    CHECK(r.what.rfind("The potential does not fit its descriptor: the "
                       "potential has 4 WEIGHTS, but BF_Linear needs 5 "
                       "weights",
                       0) == 0);
    CHECK_FALSE(fs::exists("out.tadah"));
  }
  SECTION("-o naming the file of -p") {
    for (const std::string &out : {kOld, "./" + kOld}) {
      INFO(out);
      const CliRun r = run_tadah({"tadah", "upgrade", "-p", kOld, "-o", out});
      CHECK(r.status == 1);
      CHECK(r.what == "tadah upgrade: -o " + out + " names the potential "
                      "that -p reads, which the command does not write "
                      "over: -o names another file");
      CHECK(slurp(kOld) == slurp(fs::path(TADAH_LAMMPS_POTS_DIR) / kOld));
      CHECK_FALSE(fs::exists("stage2_hotvar.tadah"));
    }
  }
}

TEST_CASE("tadah upgrade: a potential of a nested fit keeps the result of "
          "its run, its # HOT lines become stage2_hotvar.tadah beside the "
          "new file, and the record says that its stage 2 is not known",
          "[upgrade][TadahCLI]") {
  Scratch s;
  fs::create_directories("out");
  write("best_pot.tadah",
        std::string("# HPO_BEST_FORMAT 2\n") +
            "# HPO_BEST_LOSS 2.39460000000000000e-01\n" +
            "# HPO_SOURCE_RANK 0\n" + "# HPO_SOURCE_SLOT 1\n" +
            "# HPO_SOURCE_EVAL 5\n" +
            "# ==========================================\n" +
            "#  Tadah HPO -- Best potential\n" +
            "# HOT in.eos a0 3.30000000000000000e+00\n" +
            "# HOT_A0 in.relax 3.25\n" +
            old_with("DIMER", "HPOTARGET         config.hpo\nDIMER"));
  const CliRun r = run_tadah({"tadah", "upgrade", "-p", "best_pot.tadah",
                              "-o", "out/pot.tadah"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::string pot = slurp("out/pot.tadah");
  INFO(pot);
  const std::vector<std::string> lines = lines_of(pot);
  REQUIRE(lines.size() > 9u);
  CHECK(lines[0] == "POTENTIAL_FORMAT 1");
  CHECK(lines[1] == "# --- training record (no key is read from it) ---");
  CHECK(lines[2] == "# HPO_BEST_FORMAT 2");
  CHECK(lines[3] == "# HPO_BEST_LOSS 2.39460000000000000e-01");
  CHECK(lines[6] == "# HPO_SOURCE_EVAL 5");
  // The identity of the run, eight hexadecimal digits, that of the file of
  // the --hotvar values.
  std::smatch m;
  REQUIRE(std::regex_match(lines[7], m,
                           std::regex("# HPO_SOURCE_RUN ([0-9a-f]{8})")));
  CHECK(slurp("out/stage2_hotvar.tadah") ==
        "RUN " + std::string(m[1]) + "\n" +
            "in.eos a0 3.30000000000000000e+00\n" + "in.relax hot_a0 3.25\n");
  CHECK_FALSE(fs::exists("stage2_hotvar.tadah"));
  const std::string unknown =
      "Not known: stage 2 of the nested fit that wrote best_pot.tadah, of "
      "which the file keeps its banner and loss terms alone: the FITMODE "
      "block holds stage 1";
  CHECK(has_line(pot, "# " + unknown));
  CHECK(has_line(pot, "# FITMODE"));
  // No comment of the old header but the result is written.
  CHECK(pot.find("Tadah HPO") == std::string::npos);
  CHECK(pot.find("# HOT") == std::string::npos);
  CHECK(r.out.find("  HPOTARGET config.hpo (line 14): a file of the nested "
                   "fit that wrote the potential\n") != std::string::npos);
  CHECK(r.out.find(unknown + "\n") != std::string::npos);
  CHECK(r.out.find("Wrote out/pot.tadah\nWrote out/stage2_hotvar.tadah, the "
                   "--hotvar values of best_pot.tadah\n") !=
        std::string::npos);

  SECTION("an existing stage2_hotvar.tadah beside the output is written "
          "over, and the report says so") {
    write("out/stage2_hotvar.tadah", "RUN earlier0\nin.eos a0 3.1\n");
    const CliRun again = run_tadah({"tadah", "upgrade", "-p",
                                    "best_pot.tadah", "-o", "out/pot.tadah"});
    INFO(again.what + again.err + again.out);
    REQUIRE(again.status == 0);
    CHECK(slurp("out/stage2_hotvar.tadah").find("earlier0") ==
          std::string::npos);
    CHECK(again.out.find("Wrote out/stage2_hotvar.tadah, the --hotvar "
                         "values of best_pot.tadah, over the file "
                         "out/stage2_hotvar.tadah that stood beside "
                         "out/pot.tadah\n") != std::string::npos);
  }
  SECTION("a stage2_hotvar.tadah that cannot be opened is named, and no "
          "potential is written") {
    fs::remove("out/pot.tadah");
    fs::remove("out/stage2_hotvar.tadah");
    fs::create_directories("out/stage2_hotvar.tadah");
    const CliRun bad = run_tadah({"tadah", "upgrade", "-p", "best_pot.tadah",
                                  "-o", "out/pot.tadah"});
    CHECK(bad.status == 1);
    CHECK(bad.what == "Cannot open out/stage2_hotvar.tadah, the file of the "
                      "--hotvar values, for writing.");
    CHECK_FALSE(fs::exists("out/pot.tadah"));
  }
  // Before the fix: the file at -o was opened for writing first, so it was
  // emptied and removed.
  SECTION("a stage2_hotvar.tadah that cannot be opened leaves the file "
          "that stands at -o as it was") {
    write("out/pot.tadah", "an earlier file\n");
    fs::remove("out/stage2_hotvar.tadah");
    fs::create_directories("out/stage2_hotvar.tadah");
    const CliRun bad = run_tadah({"tadah", "upgrade", "-p", "best_pot.tadah",
                                  "-o", "out/pot.tadah"});
    CHECK(bad.status == 1);
    CHECK(bad.what == "Cannot open out/stage2_hotvar.tadah, the file of the "
                      "--hotvar values, for writing.");
    REQUIRE(fs::exists("out/pot.tadah"));
    CHECK(slurp("out/pot.tadah") == "an earlier file\n");
  }
}

TEST_CASE("tadah upgrade: a VERBOSE 0 line of the record of the file "
          "leaves the report as it is without the record",
          "[upgrade][TadahCLI]") {
  Scratch s;
  write("old.tadah", slurp(kOld));
  const CliRun plain =
      run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o", "new.tadah"});
  INFO(plain.what + plain.err + plain.out);
  REQUIRE(plain.status == 0);
  REQUIRE(plain.out.find("Wrote new.tadah\n") != std::string::npos);
  write("old.tadah", slurp(kOld) +
                         "# --- training record (no key is read from it) "
                         "---\n# VERBOSE 0\n# --- end of training record "
                         "---\n");
  // Before the fix: the parse of the record set the level of the Logger
  // from VERBOSE 0, and the command printed nothing.
  const CliRun r =
      run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o", "new.tadah"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  CHECK(r.out == without_below_c3(plain.out));
}

TEST_CASE("tadah upgrade: ESHIFT is written by element, and the record and "
          "the report say that whether it was given or derived is not known "
          "beside ESHIFT_ATOM true",
          "[upgrade][TadahCLI]") {
  Scratch s;
  write("old.tadah", old_with("ESHIFT_ATOM       false",
                              "ESHIFT            -11.9\n"
                              "ESHIFT_ATOM       true"));
  const CliRun r =
      run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o", "new.tadah"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::string pot = slurp("new.tadah");
  INFO(pot);
  bool eshift = false;
  for (const auto &w : key_lines(pot))
    if (w.front() == "ESHIFT") {
      eshift = true;
      REQUIRE(w.size() == 3u);
      CHECK(w[1] == "Ta");
      CHECK(std::stod(w[2]) == -11.9);
    }
  CHECK(eshift);
  const std::string unknown =
      "Not known: whether ESHIFT was given or derived: old.tadah has ESHIFT "
      "and ESHIFT_ATOM true (line 7), and the FITMODE block holds neither "
      "ESHIFT_ATOM nor ESHIFT_DBATOM";
  CHECK(has_line(pot, "# " + unknown));
  CHECK(pot.find("#     ESHIFT_ATOM") == std::string::npos);
  CHECK(r.out.find("Lines of new.tadah as a load of old.tadah reads them:\n"
                   "  ESHIFT Ta -11.9 (line 6): its values by element\n") !=
        std::string::npos);
  CHECK(r.out.find(unknown + "\n") != std::string::npos);
}

TEST_CASE("tadah upgrade: a potential whose record holds the FITMODE block "
          "of its run keeps that record, and one whose record holds key "
          "lines gets the block that they give",
          "[upgrade][TadahCLI]") {
  Scratch s;
  const std::string keys = old_with("DBFILE            db3.tadah\n", "");
  SECTION("a FITMODE block") {
    write("old.tadah",
          std::string("# --- training record (no key is read from it) ---\n") +
              "# FITMODE\n" + "#     STRATEGY SINGLE\n" + "#     DATA\n" +
              "#         DBFILE db.train\n" + "#     ENDDATA\n" +
              "# ENDFITMODE\n" + "# Fit balance: LAMBDA 0; 3 coefficients\n" +
              "# --- end of training record ---\n" + keys);
    const CliRun r =
        run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o", "new.tadah"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    const std::vector<std::string> lines = lines_of(slurp("new.tadah"));
    const std::vector<std::string> head(lines.begin(), lines.begin() + 12);
    CHECK(head == std::vector<std::string>{
                      "POTENTIAL_FORMAT 1",
                      "# --- training record (no key is read from it) ---",
                      "# tadah upgrade -p old.tadah -o new.tadah",
                      "# FITMODE", "#     STRATEGY SINGLE", "#     DATA",
                      "#         DBFILE db.train", "#     ENDDATA",
                      "# ENDFITMODE",
                      "# Fit balance: LAMBDA 0; 3 coefficients",
                      "# --- end of training record ---",
                      "ATOM              Ta"});
  }
  SECTION("key lines and a balance table") {
    write("old.tadah",
          std::string("# --- training record (no key is read from it) ---\n") +
              "# DBFILE db.train\n" + "# WDBFILE 0.5\n" +
              "# Fit balance: LAMBDA 0; 3 coefficients\n" +
              "#   energy    all  500\n" +
              "# --- end of training record ---\n" + keys);
    const CliRun r =
        run_tadah({"tadah", "upgrade", "-p", "old.tadah", "-o", "new.tadah"});
    INFO(r.what + r.err + r.out);
    REQUIRE(r.status == 0);
    const std::string pot = slurp("new.tadah");
    INFO(pot);
    for (const char *line :
         {"#         DBFILE db.train", "#         WDBFILE 0.5",
          "#             FORCE             true", "# ENDFITMODE",
          "# Fit balance: LAMBDA 0; 3 coefficients", "#   energy    all  500"}) {
      INFO(line);
      CHECK(has_line(pot, line));
    }
    CHECK(pot.find("# ENDFITMODE\n# Fit balance:") != std::string::npos);
  }
}

namespace {

/* The file of ta_ream_knot5.tadah without its RHOFORM line, as
 * ream_old.tadah. */
void write_ream_old() {
  std::string text = slurp(kReam);
  text = std::regex_replace(text, std::regex("\nRHOFORM[^\n]*\n"), "\n");
  REQUIRE(text.find("\nRHOFORM") == std::string::npos);
  write("ream_old.tadah", text);
}

}  // namespace

TEST_CASE("tadah upgrade: a DM_REAM potential without RHOFORM and EMBF0 "
          "lines gets RHOFORM SIGNED, EMBF0 ZERO and the cutoffs of its "
          "knots; the report names each, and the record and the report say "
          "that the reference of its embedding function is not known",
          "[upgrade][TadahCLI]") {
  Scratch s;
  write_ream_old();
  const CliRun r = run_tadah(
      {"tadah", "upgrade", "-p", "ream_old.tadah", "-o", "new.tadah"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::string pot = slurp("new.tadah");
  INFO(pot);
  std::map<std::string, std::vector<std::string>> keys;
  for (const auto &w : key_lines(pot)) keys[w.front()] = w;
  CHECK(keys["RHOFORM"] == std::vector<std::string>{"RHOFORM", "SIGNED"});
  CHECK(keys["EMBF0"] == std::vector<std::string>{"EMBF0", "ZERO"});
  // The cutoffs of the largest knots, where the file states 5.58190742024.
  REQUIRE(keys["RCUT2B"].size() == 2u);
  REQUIRE(keys["RCUTMB"].size() == 2u);
  CHECK(std::stod(keys["RCUT2B"][1]) == 5.456548172178545);
  CHECK(std::stod(keys["RCUTMB"][1]) == 5.484743755492015);
  const std::string stated =
      "; pair_style tadah reads the stated 5.581907420240000306 of "
      "ream_old.tadah, so its results with the two files can differ\n";
  CHECK(r.out.find(
            "Lines of new.tadah as a load of ream_old.tadah reads them:\n"
            "  RCUT2B 5.456548172178545 (line 22): the cutoff that the knots "
            "of the descriptor give, which tadah predict reads" + stated +
            "  RCUTMB 5.484743755492015 (line 23): the cutoff that the knots "
            "of the descriptor give, which tadah predict reads" + stated +
            "Lines of new.tadah that ream_old.tadah lacks:\n"
            "  RHOFORM SIGNED: the density form of the fit of a DM_REAM "
            "potential without the line, which every reader refuses\n") !=
        std::string::npos);
  // EMBF0 ZERO is what a load takes; the reference of the fit is not known.
  const std::string unknown =
      "Not known: the reference of the embedding function of the fit of "
      "ream_old.tadah, a DM_REAM potential without EMBF0: new.tadah has "
      "EMBF0 ZERO, as a load of ream_old.tadah takes it; for a fit in the "
      "raw basis the line EMBF0 FREE in its place gives the results of the "
      "fit";
  CHECK(has_line(pot, "# " + unknown));
  CHECK(r.out.find(unknown + "\n") != std::string::npos);
  // No line of the report says that a load reads RHOFORM SIGNED or adds
  // EMBF0 ZERO.
  CHECK(r.out.find("  EMBF0 ZERO") == std::string::npos);
  CHECK(r.out.find("RHOFORM SIGNED") == r.out.rfind("RHOFORM SIGNED"));
}

TEST_CASE("tadah upgrade: the report of a corrected knot cutoff names every "
          "value that the file states",
          "[upgrade][TadahCLI]") {
  Scratch s;
  write_ream_old();
  std::string text = slurp("ream_old.tadah");
  for (const std::string key : {"RCUT2B", "RCUTMB"}) {
    const std::regex line("\n" + key + "[^\n]*\n");
    REQUIRE(std::regex_search(text, line));
    text = std::regex_replace(text, line,
                              "\n" + key + " 5.581907420240000306 5.0\n");
  }
  write("ream_old.tadah", text);
  const CliRun r = run_tadah(
      {"tadah", "upgrade", "-p", "ream_old.tadah", "-o", "new.tadah"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  const std::string pot = slurp("new.tadah");
  INFO(pot);
  std::map<std::string, std::vector<std::string>> keys;
  for (const auto &w : key_lines(pot)) keys[w.front()] = w;
  // The cutoffs of the largest knots, one value each, as the file with one
  // stated value gets them.
  REQUIRE(keys["RCUT2B"].size() == 2u);
  REQUIRE(keys["RCUTMB"].size() == 2u);
  CHECK(std::stod(keys["RCUT2B"][1]) == 5.456548172178545);
  CHECK(std::stod(keys["RCUTMB"][1]) == 5.484743755492015);
  const std::string stated =
      "; pair_style tadah reads the stated 5.581907420240000306 5.0 of "
      "ream_old.tadah, so its results with the two files can differ\n";
  // Before the fix: the report gave the first stated value alone.
  CHECK(r.out.find(
            "  RCUT2B 5.456548172178545 (line 22): the cutoff that the knots "
            "of the descriptor give, which tadah predict reads" + stated +
            "  RCUTMB 5.484743755492015 (line 23): the cutoff that the knots "
            "of the descriptor give, which tadah predict reads" + stated) !=
        std::string::npos);
}

/* Pins: tadah train refuses a potential of an earlier release, without the
 * format line, in the texts of the design of the format:
 *  - a CONFIG line beside a FITMODE block that includes ta_blip_1.5.0.tadah
 *    is refused with the text of the readers of tadah: "ta_blip_1.5.0.tadah
 *    (CONFIG on line 1 of fit.train) has WEIGHTS and no POTENTIAL_FORMAT
 *    line. tadah upgrade -p ta_blip_1.5.0.tadah -o
 *    ta_blip_1.5.0.upgraded.tadah writes it with the line, and the CONFIG
 *    line then names the new file.", and no potential is written; with
 *    that command run and the line naming the new file, --dry-run passes;
 *  - the potential given with -c, without data, gets the refusal of a
 *    configuration that describes a potential and no fit, with the
 *    sentence of the upgrade first;
 *  - a configuration without a FITMODE block that includes it (and a
 *    DBFILE line) gets the refusal that prints the configuration to run,
 *    whose CONFIG line names ta_blip_1.5.0.upgraded.tadah, with the
 *    sentence that names the command that writes that file first; saved as
 *    a file, the printed configuration passes --dry-run once the command
 *    has run (its DATA block holds the DBFILE line of the 1.5.0 file,
 *    db3.tadah, a copy of the dataset here).
 * Before the change: the CONFIG line read the 1.5.0 file, passing over its
 * retired, deprecated and run lines; the potential given with -c got the
 * refusal without the sentence; the printed configuration included the
 * 1.5.0 file itself. */
TEST_CASE("tadah train refuses a potential of an earlier release, and its "
          "refusals name tadah upgrade",
          "[upgrade][TadahCLI][train][potential_format]") {
  Scratch s;
  fs::copy_file(fs::path(TADAH_QUICKSTART_DIR) / "db.train", "db.train");
  const std::string up = "ta_blip_1.5.0.upgraded.tadah";
  const std::string command = "tadah upgrade -p " + kOld + " -o " + up;
  const std::string block =
      "FITMODE\n    DATA\n        DBFILE db.train\n    ENDDATA\n"
      "ENDFITMODE\n";

  SECTION("a CONFIG line beside a FITMODE block") {
    write("fit.train", "CONFIG " + kOld + "\n\n" + block);
    const CliRun r = run_tadah({"tadah", "train", "-c", "fit.train"});
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 1);
    CHECK((r.what + r.err).find(
              kOld + " (CONFIG on line 1 of fit.train) has WEIGHTS and no "
                     "POTENTIAL_FORMAT line. " + command +
              " writes it with the line, and the CONFIG line then names the "
              "new file.") != std::string::npos);
    CHECK_FALSE(fs::exists("pot_single.tadah"));
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", kOld, "-o", up});
    REQUIRE(u.status == 0);
    write("fit.train", "CONFIG " + up + "\n\n" + block);
    const CliRun d =
        run_tadah({"tadah", "train", "--dry-run", "-c", "fit.train"});
    INFO(d.what + d.err + d.out);
    CHECK(d.status == 0);
  }
  SECTION("the potential given with -c, without data") {
    std::string text;
    for (const std::string &line : lines_of(slurp(kOld)))
      if (words(line).empty() || words(line)[0] != "DBFILE")
        text += line + "\n";
    write("nodata.tadah", text);
    const CliRun r = run_tadah({"tadah", "train", "-c", "nodata.tadah"});
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 1);
    CHECK((r.what + r.err).find(
              "tadah train: nodata.tadah has WEIGHTS and no POTENTIAL_FORMAT "
              "line, and tadah upgrade -p nodata.tadah -o "
              "nodata.upgraded.tadah writes the potential with its format "
              "line. nodata.tadah has no FITMODE block: it describes a "
              "potential and no fit.") != std::string::npos);
  }
  SECTION("a configuration without a FITMODE block") {
    // The DBFILE line of the 1.5.0 file names a dataset of the retrain of
    // its release, which the printed configuration keeps.
    fs::copy_file("db.train", "db3.tadah");
    write("retrain.train", "CONFIG " + kOld + "\nDBFILE db.train\n");
    const CliRun r = run_tadah({"tadah", "train", "-c", "retrain.train"});
    INFO(r.what + r.err + r.out);
    CHECK(r.status == 1);
    const std::vector<std::string> printed = lines_of(r.out);
    REQUIRE_FALSE(printed.empty());
    CHECK(printed.front() == "CONFIG " + up);
    CHECK((r.what + r.err).find(
              "The printed configuration includes " + up + " in place of " +
              kOld + ", a potential without the POTENTIAL_FORMAT line, "
              "which " + command + " writes first") != std::string::npos);
    write("fit.train", r.out);
    const CliRun u = run_tadah({"tadah", "upgrade", "-p", kOld, "-o", up});
    REQUIRE(u.status == 0);
    const CliRun d =
        run_tadah({"tadah", "train", "--dry-run", "-c", "fit.train"});
    INFO("fit.train:\n" << slurp("fit.train") << d.what + d.err + d.out);
    CHECK(d.status == 0);
  }
}

#ifdef TADAH_ENABLE_SOLVERS

namespace {

using LMPPtr = LammpsRunner::LMPPtr;

/* Executes one LAMMPS command, which must run. */
void ok(const LMPPtr &lmp, const std::string &line) {
  INFO("LAMMPS: '" << line << "'");
  bool ran = true;
  std::string error;
  try {
    lmp->input->one(line);
  } catch (const std::exception &e) {
    ran = false;
    error = e.what();
  }
  INFO(error);
  REQUIRE(ran);
}

/* The energy and the force on each atom, by atom ID, of `run 0` with
 * pair_style tadah and the potential @p path, on 54 atoms of bcc Ta at
 * 3.30 A, each moved by up to 0.05 A. */
struct Result {
  double pe = 0.0;
  std::map<int, std::vector<double>> forces;
};

/* The pair_coeff line of lammps_run(): that of the file @p path, or, with
 * @p memory, `pair_coeff * * EXTERN Ta` of the potential of @p path read by
 * the parse of the library and staged from memory, which no reader checks
 * for the format line (a potential of an earlier release, which pair_coeff
 * of its file refuses). */
Result lammps_run(const std::string &path, bool memory = false);

/* What pair_coeff * * @p path Ta gives on a fresh pair_style tadah: "" when
 * it loads, else the LAMMPS error. */
std::string pair_coeff_error(const std::string &path) {
  LMPPtr lmp =
      LammpsRunner().create_instance({"lmp", "-log", "none", "-screen",
                                      "none"});
  REQUIRE(lmp != nullptr);
  std::string error;
  try {
    for (const std::string &line :
         {std::string("units metal"), std::string("atom_style atomic"),
          std::string("region box block 0 3 0 3 0 3"),
          std::string("create_box 1 box"), std::string("mass * 180.94788"),
          std::string("pair_style tadah"), "pair_coeff * * " + path + " Ta"})
      lmp->input->one(line);
  } catch (const std::exception &e) {
    error = e.what();
  }
  return error;
}

Result lammps_run(const std::string &path, bool memory) {
  LMPPtr lmp =
      LammpsRunner().create_instance({"lmp", "-log", "none", "-screen",
                                      "none"});
  REQUIRE(lmp != nullptr);
  struct Staged {
    explicit Staged(bool on, const std::string &path) : on_(on) {
      if (on_)
        LAMMPS_NS::PairTadah::stage_extern(std::make_shared<tadah::LammpsTadah>(
            tadah::core::CoreUserConfigParser().parse(path)));
    }
    ~Staged() {
      if (on_) LAMMPS_NS::PairTadah::clear_staged_extern();
    }
    bool on_;
  } staged(memory, path);
  for (const std::string &line :
       {std::string("units metal"), std::string("atom_style atomic"),
        std::string("atom_modify map array sort 0 0.0"),
        std::string("boundary p p p"), std::string("lattice bcc 3.30"),
        std::string("region box block 0 3 0 3 0 3"),
        std::string("create_box 1 box"), std::string("create_atoms 1 box"),
        std::string("displace_atoms all random 0.05 0.05 0.05 4711 units box"),
        std::string("mass * 180.94788"), std::string("neighbor 1.0 bin"),
        std::string("variable e equal pe"), std::string("pair_style tadah"),
        "pair_coeff * * " + (memory ? std::string("EXTERN") : path) + " Ta",
        std::string("run 0 post no")})
    ok(lmp, line);
  Result r;
  r.pe = std::stod(LammpsRunner().get_variable(lmp, "e"));
  const LAMMPS_NS::Atom *atom = lmp->atom;
  for (int i = 0; i < atom->nlocal; ++i)
    r.forces[atom->tag[i]] = {atom->f[i][0], atom->f[i][1], atom->f[i][2]};
  return r;
}

}  // namespace

TEST_CASE("tadah upgrade: the upgraded potential of Tadah! 1.5.0 gives in "
          "LAMMPS the energy and the forces of the old file, and that of a "
          "DM_REAM potential without RHOFORM and EMBF0 those of the old file "
          "with RHOFORM SIGNED",
          "[upgrade][TadahCLI][lammps]") {
  Scratch s;
  write_ream_old();
  // The file upgraded, and the file whose potential LAMMPS reads for the
  // old one, from memory: pair_coeff refuses either file, which has no
  // format line; a DM_REAM potential without RHOFORM is refused by
  // pair_style tadah, and the one with RHOFORM SIGNED, ta_ream_knot5.tadah,
  // holds its density.
  std::string old, reference;
  SECTION("ta_blip_1.5.0.tadah") { old = reference = kOld; }
  SECTION("a DM_REAM potential") {
    // Both files with EAMFAST false: the tables of the fast path span the
    // cutoff, which the upgrade takes from the knots (5.46 A, where the
    // file states 5.58 A), so under EAMFAST true the two agree to the
    // accuracy of those tables (forces to 2e-9 of the largest), not
    // exactly.
    old = "ream_old.tadah";
    reference = "ream_reference.tadah";
    write(old, slurp(old) + "EAMFAST false\n");
    write(reference, slurp(kReam) + "EAMFAST false\n");
  }
  INFO(old);
  const CliRun r =
      run_tadah({"tadah", "upgrade", "-p", old, "-o", "new.tadah"});
  INFO(r.what + r.err + r.out);
  REQUIRE(r.status == 0);
  CHECK(pair_coeff_error(old).find(
            "pair_coeff: " + old +
            " has WEIGHTS and no POTENTIAL_FORMAT line. The program tadah "
            "writes the file with the line: " +
            tadah::core::upgrade_command(old)) != std::string::npos);
  CHECK(pair_coeff_error("new.tadah").empty());
  const Result before = lammps_run(reference, true);
  const Result after = lammps_run("new.tadah");
  INFO("pe " << before.pe << " and " << after.pe);
  REQUIRE(before.forces.size() == 54u);
  REQUIRE(after.forces.size() == 54u);
  CHECK(std::fabs(before.pe) > 1e-3);  // a potential that gives an energy
  CHECK(std::fabs(after.pe - before.pe) <= 1e-12 * std::fabs(before.pe));
  double largest = 0.0, apart = 0.0;
  for (const auto &f : before.forces)
    for (std::size_t k = 0; k < 3; ++k) {
      largest = std::max(largest, std::fabs(f.second[k]));
      apart = std::max(apart,
                       std::fabs(f.second[k] - after.forces.at(f.first)[k]));
    }
  INFO("largest force component " << largest << ", difference " << apart);
  CHECK(largest > 1e-3);
  CHECK(apart <= 1e-12 * largest);
}

#endif  // TADAH_ENABLE_SOLVERS
