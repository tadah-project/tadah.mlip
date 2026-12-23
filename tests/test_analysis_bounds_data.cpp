// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah analysis check_bounds and suggest_bounds read the training data as
// a fit reads them: the structures that EFILTER and FFILTER keep, and their
// lengths scaled by LSCALE. Two structures of Ta, a compressed one
// (nearest neighbours 2.25 A apart, -10 eV per atom, 3 eV/A on each atom)
// and a relaxed one (2.86 A, -11.8 eV per atom, 0.1 eV/A):
// - check_bounds of the box RCUT2B 2.5 to 6.0 passes on the two, whose
//   compressed structure holds a pair within 2.5 A; with EFILTER -12 -11 or
//   FFILTER 1, which drop that structure, it reports what it reports for
//   the relaxed structure alone, a failing corner, and the audit of tadah
//   train --dry-run (AUDIT error) of the cutoff of that corner fails.
// - check_bounds of the box RCUT2B 2.0 to 6.0 passes on the two structures
//   at half their size; with LSCALE 2 it reports what it reports for them
//   at their size, a failing corner, and the audit of a fit of the cutoff
//   2.0 fails.
// - suggest_bounds writes, for the two structures with a filter, what it
//   writes for the relaxed structure alone, and for the halved structures
//   with LSCALE 2 what it writes for the structures at their size.
// Each in a configuration of DBFILE lines and in one of a FITMODE block,
// whose DATA block holds the filter and whose architecture holds LSCALE.
// tadah train refuses a configuration of DBFILE lines: the dry run is that
// of the configuration with the block that its refusal prints. check_bounds
// refuses one with --hpotarget, which is retired: the check is that of the
// configuration with the block, and the box in STAGE2, that its refusal
// prints.
// Before the fix: the commands read the datasets as the files hold them:
// each run with a filter or LSCALE reported what the run of the same
// datasets without the key reports.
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

/* A scratch working directory, restored and removed on exit. */
struct Scratch {
  fs::path root, old;
  Scratch()
      : root(fs::temp_directory_path() /
             ("tadah_analysis_bounds_data_" + std::to_string(::getpid()))),
        old(fs::current_path()) {
    fs::remove_all(root);
    fs::create_directories(root / "case");
    fs::current_path(root / "case");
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

void write(const std::string &name, const std::string &text) {
  std::ofstream(name) << text;
}

struct CliRun {
  int status = 0;
  std::string what;  // an exception that escaped TadahCLI::run
  std::string out;
  std::string err;
};

/* Runs `tadah <args...>` in process, with its standard output and error in
 * files beside the working directory. main() maps an escaping exception to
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

/* @p text without the time at the start of each line that the log writes
 * ("[Fri Nov 27 12:00:00 2026] WARNING: ..." to "WARNING: ..."). */
std::string untimed(const std::string &text) {
  std::istringstream in(text);
  std::string out;
  for (std::string line; std::getline(in, line);) {
    const std::size_t end = line.find("] ");
    if (!line.empty() && line[0] == '[' && end != std::string::npos)
      line = line.substr(end + 2);
    out += line + "\n";
  }
  return out;
}

/* What a run reports: its status, what it prints and its refusal. */
std::string report(const CliRun &r) {
  return "status " + std::to_string(r.status) + "\n" + r.what + "\n" +
         untimed(r.out) + untimed(r.err);
}

/* A Ta structure in a cubic cell of edge @p a, @p half its half, with two
 * atoms, the total energy @p energy and the force @p f along x on the
 * first atom and its opposite on the second. */
std::string bcc(const std::string &label, const std::string &a,
                const std::string &half, const std::string &energy,
                const std::string &f) {
  return label + "\n" + "1 1 1\n" + energy + "\n" + a + " 0 0\n" + "0 " + a +
         " 0\n" + "0 0 " + a + "\n" + "0 0 0\n0 0 0\n0 0 0\n" + "Ta 0 0 0 " +
         f + " 0 0\n" + "Ta " + half + " " + half + " " + half + " -" + f +
         " 0 0\n\n";
}

/* The datasets: full.tadahdb, the compressed and the relaxed structure;
 * relaxed.tadahdb and val.tadahdb, the relaxed one; half.tadahdb, the two
 * at half their size. */
void write_datasets() {
  const std::string compressed = bcc("compressed", "2.6", "1.3", "-20", "3");
  const std::string relaxed = bcc("relaxed", "3.3", "1.65", "-23.6", "0.1");
  write("full.tadahdb", compressed + relaxed);
  write("relaxed.tadahdb", relaxed);
  write("val.tadahdb", relaxed);
  write("half.tadahdb", bcc("compressed", "1.3", "0.65", "-20", "3") +
                            bcc("relaxed", "1.65", "0.825", "-23.6", "0.1"));
}

/* The architecture of tutorial unit 1, with @p rcut as its cutoff and the
 * lines @p more after it. */
std::string arch(const std::string &rcut = "5.3",
                 const std::string &more = "") {
  return std::string("INIT2B     true\n") + "TYPE2B     D2_Blip5 9 9 Ta Ta\n" +
         "RCTYPE2B   Cut_PT\n" + "RCUT2B     " + rcut + "\n" +
         "CGRID2B    LIN 9 2.0 4.0\n" + "SGRID2B    LIN 9 2.25 2.25\n" +
         "MODEL      M_BLR BF_Linear\n" + more;
}

/* A configuration of the architecture and the lines @p data. */
std::string plain(const std::string &data, const std::string &more = "") {
  return arch("5.3", more) + data;
}

/* A nested fit of the architecture ta.arch: the DATA block train, the
 * lines @p train in it, the DATA block val of val.tadahdb, and the FIT
 * line of RCUT2B from @p lo to 6.0 in STAGE2. Joined from parts, so that
 * no literal of this file reads as a target file. */
std::string nested(const std::string &train, const std::string &lo) {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" +
         "    STRATEGY  NFP\n" + "    DATA\n" + "        ID      train\n" +
         train + "    ENDDATA\n" + "    DATA\n" + "        ID      val\n" +
         "        DBFILE  val.tadahdb\n" + "    ENDDATA\n" + "    STAGE1\n" +
         "        TRAINING  train\n" + "    ENDSTAGE1\n" + "    STAGE2\n" +
         "        VALIDATION  val\n" + "        FIT  RCUT2B (1) " + lo +
         " 6.0\n" + "        OBJECTIVE\n" + "            PC_ERMSE  0 1\n" +
         "        ENDOBJECTIVE\n" + "        SOLVER\n" +
         "            LIB    TADAH\n" + "            ALGO   GRID\n" +
         "            PARAM  GRID_POINTS 11\n" + "        ENDSOLVER\n" +
         "    ENDSTAGE2\n" + "ENDFITMODE\n";
}

/* A plain fit with a FITMODE block: the architecture ta.arch and one DATA
 * block of the lines @p data. */
std::string block(const std::string &data) {
  return std::string("CONFIG  ta.arch\n") + "FITMODE\n" + "    DATA\n" +
         data + "    ENDDATA\n" + "ENDFITMODE\n";
}

/* check_bounds of the configuration @p config, written to c.train, at -v
 * 1; with @p target, of it and the target file of the box RCUT2B @p lo to
 * 6.0: --hpotarget is retired, and its refusal prints the configuration of
 * the two files with a FITMODE block, whose STAGE2 holds the box, which is
 * written to c.fit and checked. */
CliRun check(const std::string &config, const std::string &lo,
             bool target) {
  write("c.train", config);
  if (target) {
    write("box.hpo", "OPTIM  RCUT2B (1) " + lo + " 6.0\n");
    const CliRun refused =
        run_tadah({"tadah", "analysis", "check_bounds", "-c", "c.train",
                   "--hpotarget", "box.hpo", "-v", "1"});
    INFO(report(refused));
    REQUIRE(refused.status == 1);
    REQUIRE(refused.out.find("\nFITMODE\n") != std::string::npos);
    write("c.fit", refused.out);
  }
  return run_tadah({"tadah", "analysis", "check_bounds", "-c",
                    target ? "c.fit" : "c.train", "-v", "1"});
}

/* tadah train --dry-run of the configuration @p config, written to
 * fit.train; of a configuration without a FITMODE block, which tadah train
 * refuses, the dry run of the configuration with the block that the
 * refusal prints. */
CliRun dry_run(const std::string &config) {
  write("fit.train", config);
  if (config.find("FITMODE") == std::string::npos) {
    const CliRun refused = run_tadah({"tadah", "train", "-c", "fit.train"});
    INFO(report(refused));
    REQUIRE(refused.status == 1);
    REQUIRE(refused.out.find("\nFITMODE\n") != std::string::npos);
    write("fit.train", refused.out);
  }
  return run_tadah(
      {"tadah", "train", "-c", "fit.train", "--dry-run", "-v", "0"});
}

/* suggest_bounds of the configuration @p config, written to s.train: what
 * it reports and the file it writes. */
std::string suggest(const std::string &config) {
  write("s.train", config);
  const CliRun r = run_tadah({"tadah", "analysis", "suggest_bounds", "-c",
                              "s.train", "-o", "suggested.txt", "-v", "1"});
  return report(r) + slurp("suggested.txt");
}

/* The finding of check_bounds at the corner @p lo of the box, and that of
 * the audit of a fit of the cutoff @p lo, on data whose shortest distance
 * is @p shortest. */
std::string corner_finding(const std::string &lo,
                           const std::string &shortest) {
  return "D2_Blip5.RCUT2B: RCUT2B = " + lo +
         " is below the smallest (Ta, Ta) neighbour distance of the dataset (" +
         shortest + " Å)";
}
std::string audit_finding(const std::string &lo) {
  return "D2_Blip5.RCUT2B: RCUT2B = " + lo +
         ": no (Ta, Ta) pair of atoms of the dataset lies within it";
}

}  // namespace

TEST_CASE("tadah analysis check_bounds judges the bounds on the structures "
          "that EFILTER and FFILTER keep",
          "[TadahCLI][analysis][check_bounds][load_transforms]") {
  Scratch s;
  write_datasets();
  for (const std::string filter : {"EFILTER  -12 -11", "FFILTER  1"}) {
    DYNAMIC_SECTION(filter << " in a configuration of DBFILE lines") {
      const CliRun both = check(plain("DBFILE  full.tadahdb\n"), "2.5", true);
      const CliRun relaxed =
          check(plain("DBFILE  relaxed.tadahdb\n"), "2.5", true);
      INFO(report(both));
      INFO(report(relaxed));
      REQUIRE(both.status == 0);
      REQUIRE(relaxed.status == 1);
      REQUIRE((relaxed.out + relaxed.err)
                  .find(corner_finding("2.5", "2.85788")) !=
              std::string::npos);
      const CliRun filtered = check(
          plain(std::string("DBFILE  full.tadahdb\n") + filter + "\n"), "2.5",
          true);
      CHECK(report(filtered) == report(relaxed));
      // The audit of a fit of the cutoff of that corner fails alike.
      const CliRun fit = dry_run(arch("2.5", "AUDIT  error\n") +
                                 "DBFILE  full.tadahdb\n" + filter + "\n");
      INFO(report(fit));
      CHECK(fit.status == 1);
      CHECK((fit.what + fit.out + fit.err).find(audit_finding("2.5")) !=
            std::string::npos);
    }
    DYNAMIC_SECTION(filter << " in a DATA block") {
      write("ta.arch", arch());
      const CliRun relaxed =
          check(nested("        DBFILE  relaxed.tadahdb\n", "2.5"), "2.5",
                false);
      INFO(report(relaxed));
      REQUIRE(relaxed.status == 1);
      REQUIRE((relaxed.out + relaxed.err)
                  .find(corner_finding("2.5", "2.85788")) !=
              std::string::npos);
      const CliRun filtered =
          check(nested(std::string("        DBFILE  full.tadahdb\n") +
                           "        " + filter + "\n",
                       "2.5"),
                "2.5", false);
      CHECK(report(filtered) == report(relaxed));
    }
  }
}

TEST_CASE("tadah analysis check_bounds judges the bounds on the lengths that "
          "LSCALE scales",
          "[TadahCLI][analysis][check_bounds][load_transforms]") {
  Scratch s;
  write_datasets();
  SECTION("in a configuration of DBFILE lines") {
    const CliRun half = check(plain("DBFILE  half.tadahdb\n"), "2.0", true);
    const CliRun full = check(plain("DBFILE  full.tadahdb\n"), "2.0", true);
    INFO(report(half));
    INFO(report(full));
    REQUIRE(half.status == 0);
    REQUIRE(full.status == 1);
    REQUIRE((full.out + full.err).find(corner_finding("2", "2.25167")) !=
            std::string::npos);
    const CliRun scaled =
        check(plain("DBFILE  half.tadahdb\n", "LSCALE  2\n"), "2.0", true);
    CHECK(report(scaled) == report(full));
    // The audit of a fit of the cutoff of that corner fails alike.
    const CliRun fit = dry_run(arch("2.0", "AUDIT  error\n") +
                               "LSCALE  2\n" + "DBFILE  half.tadahdb\n");
    INFO(report(fit));
    CHECK(fit.status == 1);
    CHECK((fit.what + fit.out + fit.err).find(audit_finding("2")) !=
          std::string::npos);
  }
  SECTION("in the architecture of a FITMODE block") {
    write("ta.arch", arch());
    const CliRun full =
        check(nested("        DBFILE  full.tadahdb\n", "2.0"), "2.0", false);
    INFO(report(full));
    REQUIRE(full.status == 1);
    write("ta.arch", arch("5.3", "LSCALE  2\n"));
    const CliRun scaled =
        check(nested("        DBFILE  half.tadahdb\n", "2.0"), "2.0", false);
    CHECK(report(scaled) == report(full));
  }
}

TEST_CASE("tadah analysis suggest_bounds suggests the bounds from the data "
          "that EFILTER, FFILTER and LSCALE prepare",
          "[TadahCLI][analysis][suggest_bounds][load_transforms]") {
  Scratch s;
  write_datasets();
  SECTION("in a configuration of DBFILE lines") {
    const std::string full = suggest(plain("DBFILE  full.tadahdb\n"));
    const std::string relaxed = suggest(plain("DBFILE  relaxed.tadahdb\n"));
    const std::string half = suggest(plain("DBFILE  half.tadahdb\n"));
    INFO(full);
    INFO(relaxed);
    REQUIRE(full.compare(0, 9, "status 0\n") == 0);
    REQUIRE(relaxed.compare(0, 9, "status 0\n") == 0);
    REQUIRE(full != relaxed);
    REQUIRE(half != full);
    CHECK(suggest(plain(std::string("DBFILE  full.tadahdb\n") +
                        "EFILTER  -12 -11\n")) == relaxed);
    CHECK(suggest(plain(std::string("DBFILE  full.tadahdb\n") +
                        "FFILTER  1\n")) == relaxed);
    CHECK(suggest(plain("DBFILE  half.tadahdb\n", "LSCALE  2\n")) == full);
  }
  SECTION("in a FITMODE block") {
    write("ta.arch", arch());
    const std::string full = suggest(block("        DBFILE  full.tadahdb\n"));
    const std::string relaxed =
        suggest(block("        DBFILE  relaxed.tadahdb\n"));
    INFO(full);
    INFO(relaxed);
    REQUIRE(full.compare(0, 9, "status 0\n") == 0);
    REQUIRE(full != relaxed);
    CHECK(suggest(block(std::string("        DBFILE  full.tadahdb\n") +
                        "        EFILTER  -12 -11\n")) == relaxed);
    CHECK(suggest(block(std::string("        DBFILE  full.tadahdb\n") +
                        "        FFILTER  1\n")) == relaxed);
    write("ta.arch", arch("5.3", "LSCALE  2\n"));
    CHECK(suggest(block("        DBFILE  half.tadahdb\n")) == full);
  }
}
