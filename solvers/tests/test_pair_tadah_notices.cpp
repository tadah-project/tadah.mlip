// SPDX-License-Identifier: LGPL-2.1-or-later
// test_pair_tadah_notices.cpp
//
// The notices of the keys a potential carries that have no effect, through
// the real pair_style tadah (LammpsRunner): EMBF0 on a potential without a
// DM_REAM block, and WATOM where no descriptor reads it.
// pair_coeff writes each as a LAMMPS WARNING (error->warning on rank 0:
// the screen and log.lammps), not to standard error, where LAMMPS' log
// never saw it and every MPI rank wrote it once. It does so each time it
// loads such a potential, so every LAMMPS instance's log.lammps has it,
// also when the process loaded it before (core::IgnoredKeyNoticeCapture
// receives a key once per capture, whatever the process reported).
// The deprecated items a potential uses are listed in one warning per
// pair_coeff. A potential of an earlier release, without the format line,
// with a deprecated key (SIGMA, the weight covariance of Tadah! 1.0.0 to 1.5.0
// and the 2.0.0 development builds; MBLOCK, a key of the removed MPI
// training build) or the retired keys WCOV and WNOISE (the covariance of
// an OALGO 3 fit a development build of Tadah! 2.0.0 wrote), is refused
// with the text of pair_coeff, which names tadah upgrade; a potential with
// the line that holds such a key is refused at its line; and the file that
// tadah upgrade writes from it loads with no notice.
//
// The potential is the D2_LJ pair potential of Tadah.LAMMPS'
// tests_data/pots/ta_lj_cutcos.tadah, its key lines of the model alone.

#include "catch2/catch.hpp"

#include <tadah/core/deprecations.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/potential_format.h>
#include <tadah/solvers/runners.h>
#include <tadah/mlip/potential_upgrade.h>

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

const char *kPairPotential =
    "ATOM     Ta\n"
    "BIAS     false\n"
    "DIMER     false     0     false\n"
    "INIT2B     true\n"
    "INITMB     false\n"
    "MODEL     M_KRR     Kern_Linear\n"
    "NORM     false\n"
    "RCTYPE2B     Cut_Cos\n"
    "RCUT2B     6.5\n"
    "TYPE2B     D2_LJ     Ta     Ta\n"
    "WATOM     73\n"
    "WEIGHTS     14.204213349318765225     2604.396965191186154698\n";

std::string slurp(const std::string &path) {
  std::ifstream in(path);
  return std::string(std::istreambuf_iterator<char>(in),
                     std::istreambuf_iterator<char>());
}

/* The lines of @p text that contain every one of @p needles. */
std::vector<std::string> lines_with(const std::string &text,
                                    const std::vector<std::string> &needles) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) {
    bool all = true;
    for (const auto &n : needles) all = all && line.find(n) != std::string::npos;
    if (all) out.push_back(line);
  }
  return out;
}

/* The format line of a potential. */
const std::string kFormat = "POTENTIAL_FORMAT 1\n";

struct Run {
  bool ok = false;
  std::string pot;  // the potential file (removed after the run)
  std::string log;  // log.lammps
  std::string err;  // standard error during the run
  double pe = 0.0;
};

/* Two Ta atoms 2.9 A apart; pair_coeff * * <the potential file> Ta (the
 * plain LAMMPS user path), @p coeffs times, log.lammps written to a file,
 * no screen. */
Run run_with_potential(const std::string &extra, const std::string &tag,
                       const std::string &base = kPairPotential,
                       int coeffs = 1) {
  tadah::core::PeriodicTable::initialize();
  const std::string stem =
      "pair_notice_" + std::to_string(::getpid()) + "_" + tag;
  const std::string pot = stem + ".tadah", script = stem + ".in",
                    log = stem + ".log";
  std::ofstream(pot) << base << extra;
  {
    std::ofstream ofs(script);
    for (const char *line :
         {"units metal", "boundary p p p", "atom_style atomic",
          "atom_modify map array",
          "region box block 0 30 0 30 0 30 units box", "create_box 1 box",
          "create_atoms 1 single 10 10 10 units box",
          "create_atoms 1 single 12.9 10 10 units box",
          "mass 1 180.94788", "pair_style tadah"})
      ofs << line << "\n";
    for (int c = 0; c < coeffs; ++c)
      ofs << "pair_coeff * * " << pot << " Ta\n";
    ofs << "neighbor 2.0 nsq\nvariable e equal pe\nrun 0 post no\n";
  }
  Run r;
  r.pot = pot;
  std::ostringstream err;
  std::streambuf *old = std::cerr.rdbuf(err.rdbuf());
  {
    LammpsRunner runner;
    auto lmp = runner.create_instance({"lmp", "-log", log, "-screen", "none"});
    if (lmp) {
      r.ok = runner.run_script(lmp, script);
      if (r.ok) r.pe = std::stod(runner.get_variable(lmp, "e"));
    }
  }  // LAMMPS destroyed: log.lammps flushed and closed
  std::cerr.rdbuf(old);
  r.log = slurp(log);
  r.err = err.str();
  std::remove(pot.c_str());
  std::remove(script.c_str());
  std::remove(log.c_str());
  return r;
}

/* The potential that tadah upgrade writes from the potential file of the
 * text @p text, of an earlier release. */
std::string upgraded(const std::string &text, const std::string &tag) {
  const std::string old =
      "pair_notice_" + std::to_string(::getpid()) + "_" + tag + "_old.tadah";
  std::ofstream(old) << text;
  const std::string out =
      tadah::mlip::upgrade_potential(old, old + ".upgraded").text;
  std::remove(old.c_str());
  return out;
}

/* The ERROR of pair_coeff for the potential file @p pot without the format
 * line. */
std::string without_format_line(const std::string &pot) {
  return "ERROR: pair_coeff: " + pot +
         " has WEIGHTS and no POTENTIAL_FORMAT line. The program tadah "
         "writes the file with the line: " +
         tadah::core::upgrade_command(pot) +
         ", and the new file is then given to pair_coeff. tadah is not part "
         "of LAMMPS; it is built from the sources of this package (the "
         "Installation page of the Tadah! documentation).";
}

}  // namespace

/* Pins: pair_coeff refuses a potential of an earlier release, without the
 * format line, that carries SIGMA and MBLOCK (deprecated keys): the run
 * fails, and log.lammps has the ERROR of pair_coeff, which says that the
 * program tadah writes the file with the line, by the command tadah
 * upgrade -p <file> -o <file>.upgraded..., and where tadah comes from;
 * nothing of a deprecated key reaches log.lammps or standard error. The
 * same file with the format line is refused at its SIGMA line, a
 * deprecated key that a potential of that format does not hold. The file
 * that tadah upgrade writes from it, which leaves both keys out, runs with
 * no notice of a deprecated key and gives the energy of the potential
 * without them.
 * Before the fix: the notices went to standard error only ("WARNING:
 * Deprecated key MBLOCK is ignored: ..."), once per process (on every MPI
 * rank), and log.lammps had none; and SIGMA was stored, with no notice.
 * Before the refusal: the file loaded, with a WARNING of each deprecated
 * key in log.lammps. */
TEST_CASE("pair_coeff refuses a potential of an earlier release with "
          "deprecated keys, and loads its upgrade without a notice",
          "[pair_tadah][notices][potential_format]") {
  const std::string extra = "SIGMA     2     1 0 0 1\nMBLOCK     64\n";
  const Run r = run_with_potential(extra, "deprecated");
  INFO("log.lammps:\n" << r.log << "\nstderr:\n" << r.err);
  CHECK_FALSE(r.ok);
  CHECK(lines_with(r.log, {without_format_line(r.pot)}).size() == 1);
  CHECK(lines_with(r.log, {"deprecated item"}).empty());
  CHECK(lines_with(r.err, {"deprecated item"}).empty());

  const Run line = run_with_potential(extra, "deprecated_line",
                                      kFormat + kPairPotential);
  INFO("with the format line, log.lammps:\n" << line.log);
  CHECK_FALSE(line.ok);
  CHECK(lines_with(line.log, {"ERROR: pair_coeff: failed to load Tadah "
                              "potential from '" + line.pot + "': Key SIGMA "
                              "on line 14 of " + line.pot +
                              " is not accepted here: SIGMA is a deprecated "
                              "key"})
            .size() == 1);

  const Run plain = run_with_potential("", "deprecated_plain",
                                       kFormat + kPairPotential);
  const Run up = run_with_potential(
      "", "deprecated_up", upgraded(kPairPotential + extra, "deprecated"));
  INFO("upgraded, log.lammps:\n" << up.log << "\nstderr:\n" << up.err);
  REQUIRE(plain.ok);
  REQUIRE(up.ok);
  CHECK(up.pe == plain.pe);
  CHECK(lines_with(up.log, {"deprecated item"}).empty());
  CHECK(lines_with(up.err, {"deprecated item"}).empty());
}

/* Pins: pair_coeff of a potential that uses deprecated items (here the
 * key BIAS and the cutoff name Cut_Cos, marked for the test alone, the
 * name with the release that drops it) writes one LAMMPS WARNING per
 * pair_coeff that lists them, on rank 0 (log.lammps): "WARNING: pair tadah:
 * potential '<file>': 2 deprecated items:", then a line per item with its
 * line in the file and its replacement; nothing reaches standard error,
 * and the potential gives the energy it gives unmarked.
 * Before the change: nothing could mark a key in use, or a name. */
TEST_CASE("pair_coeff writes one warning of the deprecated items of a "
          "potential per pair_coeff",
          "[pair_tadah][notices][deprecations]") {
  const Run plain = run_with_potential("", "deprecated_items_plain",
                                       kFormat + kPairPotential);
  tadah::core::Deprecations marked;
  marked.add(tadah::core::DeprecatedItem{
      tadah::core::DeprecatedKind::Key, "BIAS", "",
      tadah::core::Deprecation{"A test key.", "INTERCEPT", ""}});
  marked.add(tadah::core::DeprecatedItem{
      tadah::core::DeprecatedKind::Name, "Cut_Cos", "",
      tadah::core::Deprecation{"A test name.", "Cut_CosS", "9.9.0"}});
  const tadah::core::DeprecationsOverride mark(marked);
  const Run r = run_with_potential("", "deprecated_items",
                                   kFormat + kPairPotential, 2);
  INFO("log.lammps:\n" << r.log << "\nstderr:\n" << r.err);
  REQUIRE(plain.ok);
  REQUIRE(r.ok);
  CHECK(r.pe == plain.pe);
  CHECK(lines_with(r.log, {"WARNING: pair tadah: potential '" + r.pot +
                           "': 2 deprecated items:"})
            .size() == 2);
  CHECK(lines_with(r.log, {"  key BIAS (line 3 of " + r.pot +
                           "): replaced by INTERCEPT"})
            .size() == 2);
  CHECK(lines_with(r.log, {"  name Cut_Cos (line 9 of " + r.pot +
                           "): replaced by Cut_CosS; removed in 9.9.0"})
            .size() == 2);
  CHECK(lines_with(r.err, {"deprecated item"}).empty());
  CHECK(lines_with(plain.log, {"deprecated item"}).empty());
}

/* Pins: pair_coeff with a potential without a DM_REAM block that carries
 * EMBF0 (a key only DM_REAM reads) writes its notice to log.lammps once as
 * a LAMMPS WARNING ("WARNING: pair tadah: potential '<file>': Key EMBF0 is
 * ignored: ..."), and nothing of it to standard error.
 * Before the fix: the notice went to standard error only. Before the
 * review fix (once per capture): only when the process had not reported
 * EMBF0 before. */
TEST_CASE("pair_coeff writes the notice of a key without effect to "
          "log.lammps",
          "[pair_tadah][notices]") {
  const std::size_t n = 1;
  const Run r = run_with_potential("EMBF0     FREE\n", "embf0",
                                   kFormat + kPairPotential);
  INFO("log.lammps:\n" << r.log << "\nstderr:\n" << r.err);
  REQUIRE(r.ok);
  CHECK(lines_with(r.log, {"WARNING: pair tadah: potential '",
                           "Key EMBF0 is ignored"})
            .size() == n);
  CHECK(lines_with(r.err, {"Key EMBF0 is ignored"}).empty());
}

/* Pins: two LAMMPS instances of one process, one after the other, each
 * with its own log.lammps and pair_coeff of a potential with EMBF0 and no
 * DM_REAM block: each log.lammps has the notice of EMBF0 once, as a LAMMPS
 * WARNING naming the potential, and nothing of it goes to standard error
 * in either run (a driver such as the LAMMPS Python module, or the
 * PC_LAMMPS evaluations of a nested fit, runs several instances in one
 * process).
 * Before the fix: the first run's log.lammps had it and the second's had
 * none (report_ignored_key_once() gave the key once per process, so the
 * second load's capture received nothing). Before the refusal of a
 * potential without the format line, the case loaded a potential of an
 * earlier release with SIGMA, which pair_coeff now refuses (the case
 * above). */
TEST_CASE("pair_coeff writes the notice to the log.lammps of every LAMMPS "
          "instance of a process",
          "[pair_tadah][notices]") {
  for (int run = 0; run < 2; ++run) {
    INFO("run " << run + 1);
    const Run r = run_with_potential("EMBF0     FREE\n",
                                     "twice" + std::to_string(run),
                                     kFormat + kPairPotential);
    INFO("log.lammps:\n" << r.log << "\nstderr:\n" << r.err);
    REQUIRE(r.ok);
    CHECK(lines_with(r.log, {"WARNING: pair tadah: potential '",
                             "Key EMBF0 is ignored"})
              .size() == 1);
    CHECK(lines_with(r.err, {"Key EMBF0 is ignored"}).empty());
  }
}

/* Pins: pair_coeff refuses a potential of an earlier release, without the
 * format line, with the retired keys WCOV and WNOISE (the covariance of an
 * OALGO 3 fit, written by a development build of Tadah! 2.0.0): the run
 * fails, with the ERROR of pair_coeff that names tadah upgrade, and no
 * WARNING of retired keys. The file that tadah upgrade writes from it,
 * which leaves both lines out, computes the energy of the potential
 * without them (bit for bit), with no WARNING of retired keys.
 * Before the fix: log.lammps had no WARNING (the keys were read as the
 * covariance of the potential). Before the refusal: the file loaded, with
 * one WARNING that listed both keys. */
TEST_CASE("pair_coeff refuses a potential of an earlier release with WCOV "
          "and WNOISE, and its upgrade gives the energy without them",
          "[pair_tadah][uncertainty][potential_format]") {
  const Run plain = run_with_potential("", "plain", kFormat + kPairPotential);
  REQUIRE(plain.ok);
  CHECK(lines_with(plain.log, {"WARNING", "Retired key"}).empty());
  const std::string extra =
      "WCOV     2     0.5 0.1 0.1 0.25\nWNOISE     E 0.04     F 0.0025\n";
  const Run r = run_with_potential(extra, "wcov");
  INFO("log.lammps:\n" << r.log);
  CHECK_FALSE(r.ok);
  CHECK(lines_with(r.log, {without_format_line(r.pot)}).size() == 1);
  CHECK(lines_with(r.log, {"WARNING", "Retired key"}).empty());
  const Run up =
      run_with_potential("", "wcov_up", upgraded(kPairPotential + extra, "wcov"));
  INFO("upgraded, log.lammps:\n" << up.log);
  REQUIRE(up.ok);
  CHECK(up.pe == plain.pe);
  CHECK(lines_with(up.log, {"WARNING", "Retired key"}).empty());
}

namespace {

/* A one-element Ta setfl file of analytic tables (cutoff 4.5 A), written to
 * @p path: F(rho) = -sqrt(rho), rho(r) = (rc - r)^2, phi(r) = 0.5 (rc - r)^3. */
void write_ta_setfl(const std::string &path) {
  const int nrho = 501, nr = 501;
  const double drho = 0.1, dr = 0.01, rc = 4.5;
  std::ofstream os(path);
  os.precision(17);
  os << "Ta setfl of the pair_tadah notice test\nanalytic tables\n\n"
     << "1 Ta\n"
     << nrho << " " << drho << " " << nr << " " << dr << " 4.5\n"
     << "73 180.95 3.304 bcc\n";
  for (int i = 0; i < nrho; ++i) os << -std::sqrt(i * drho) << "\n";
  for (int i = 0; i < nr; ++i) {
    const double r = i * dr;
    os << (r < rc ? (rc - r) * (rc - r) : 0.0) << "\n";
  }
  for (int i = 0; i < nr; ++i) {
    const double r = i * dr;
    os << (r < rc ? r * 0.5 * (rc - r) * (rc - r) * (rc - r) : 0.0) << "\n";
  }
}

/* A D2_EAM + DM_EAM potential on the setfl file @p setfl, without WATOM. */
std::string eam_potential(const std::string &setfl) {
  return "POTENTIAL_FORMAT 1\n"
         "ATOM     Ta\nBIAS     false\nDIMER     false     0     false\n"
         "INIT2B     true\nINITMB     true\n"
         "MODEL     M_BLR     BF_Linear\nNORM     false\n"
         "RCTYPE2B     Cut_Dummy\nRCTYPEMB     Cut_Dummy\nRCUT2B     4.5\n"
         "RCUTMB     4.5\nSETFL     " +
         setfl +
         "\nTYPE2B     D2_EAM     0     Ta     Ta\n"
         "TYPEMB     DM_EAM     0     Ta     Ta\nWEIGHTS     1     1\n";
}

}  // namespace

/* Pins: pair_coeff with a D2_EAM + DM_EAM potential whose WATOM is 2.5 (a
 * pair weight no descriptor of it reads: both take their functions from
 * the SETFL file, unweighted) writes one LAMMPS WARNING naming the
 * potential, "WARNING: pair tadah: potential '<file>': Key WATOM (2.5) is
 * ignored: no descriptor of the potential reads it ...", and nothing of it
 * to standard error; its energy is that of the potential with WATOM 1 (bit
 * for bit), whose log.lammps has no notice of WATOM.
 * Before the fix: no notice; the same energy. */
TEST_CASE("pair_coeff writes the notice of a WATOM no descriptor reads to "
          "log.lammps",
          "[pair_tadah][notices][watom]") {
  const std::string setfl =
      "pair_notice_" + std::to_string(::getpid()) + "_ta.alloy";
  write_ta_setfl(setfl);
  const Run w = run_with_potential("WATOM     2.5\n", "watom25",
                                   eam_potential(setfl));
  const Run one = run_with_potential("WATOM     1\n", "watom1",
                                     eam_potential(setfl));
  std::remove(setfl.c_str());
  INFO("WATOM 2.5 log.lammps:\n" << w.log << "\nstderr:\n" << w.err);
  REQUIRE(w.ok);
  REQUIRE(one.ok);
  CHECK(lines_with(w.log, {"WARNING: pair tadah: potential '",
                           "Key WATOM (2.5) is ignored: no descriptor of the "
                           "potential reads it"})
            .size() == 1);
  CHECK(lines_with(w.err, {"WATOM"}).empty());
  CHECK(lines_with(one.log, {"WATOM"}).empty());
  CHECK(w.pe == one.pe);
}

