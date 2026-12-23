// SPDX-License-Identifier: LGPL-2.1-or-later
// pair_style tadah (tadah::LammpsTadah, the object pair_coeff builds from
// the potential file) and the keys of uncertainty output, which is removed:
// WCOV and WNOISE, the covariance of the WEIGHTS and the noise variance of
// each quantity that a development build of Tadah! 2.0.0 wrote for an
// OALGO 3 fit, are retired keys, and SIGMA, which Tadah! 1.0.0 to 1.5.0
// wrote, is a deprecated key. A potential of those releases has no format
// line, and a load refuses it before a line of it is read; a potential with
// the format line holds none of the keys, and a load refuses its line of
// one. Neither refusal gives a notice of the key.
//
// The potential is the D2_LJ pair potential of
// tests_data/pots/ta_lj_cutcos.tadah: as an earlier release wrote it, with
// the error scale lines of a fit (the defaults), and as tadah writes it,
// the key lines of its model alone.

#include "catch2/catch.hpp"

#include <tadah/core/key_notice.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/potential_format.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

const char *kPairPotential =
    "ATOM     Ta\n"
    "BIAS     false\n"
    "DIMER     false     0     false\n"
    "ENERGY     true\n"
    "ENORM     ATOM\n"
    "ESIGMA     1\n"
    "FSIGMA     0.1     0\n"
    "INIT2B     true\n"
    "INITMB     false\n"
    "LAMBDA     0\n"
    "MODEL     M_KRR     Kern_Linear     1\n"
    "NORM     false\n"
    "OALGO     3\n"
    "RCTYPE2B     Cut_Cos\n"
    "RCUT2B     6.5\n"
    "SSIGMA     0.5     0\n"
    "TYPE2B     D2_LJ     Ta     Ta\n"
    "WATOM     73\n"
    "WEIGHTS     14.204213349318765225     2604.396965191186154698\n";

/* The potential with the format line: the key lines of its model. */
const char *kCurrentPotential =
    "POTENTIAL_FORMAT 1\n"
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

/* A potential file unique to this process, removed with the object: @p
 * base, then @p extra. */
struct PotFile {
  std::string path;
  PotFile(const std::string &extra, const std::string &base = kPairPotential,
          const std::string &tag = "") {
    path = "uncertainty_keys_" + std::to_string(::getpid()) + tag + ".tadah";
    std::ofstream(path) << base << extra;
  }
  ~PotFile() { std::remove(path.c_str()); }
};

/* The text of the refusal of the potential file @p path without the
 * format line. */
std::string without_format_line(const std::string &path) {
  return path + " has WEIGHTS and no POTENTIAL_FORMAT line. " +
         tadah::core::upgrade_command(path) + " writes it with the line.";
}

/* pair_coeff * * <file> Ta: LammpsTadah from the file, then the type map. */
std::unique_ptr<tadah::LammpsTadah> load(const std::string &path) {
  std::vector<std::string> args = {"*", "*", path, "Ta"};
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  std::unique_ptr<tadah::LammpsTadah> lt(
      new tadah::LammpsTadah(static_cast<int>(argv.size()), argv.data()));
  lt->initialize(static_cast<int>(argv.size()), argv.data());
  return lt;
}

std::string load_error(const std::string &path) {
  try {
    load(path);
  } catch (const std::exception &e) {
    return e.what();
  }
  return "";
}

}  // namespace

/* Pins: a potential of an earlier release, without the format line, with
 * WCOV (N = 2, then the 2 x 2 matrix) and WNOISE (E and F) beside its error
 * scales is refused by a load as pair_coeff loads it, twice, before a line
 * of it is read ("<file> has WEIGHTS and no POTENTIAL_FORMAT line. tadah
 * upgrade -p <file> -o <file'> writes it with the line."), with no notice;
 * a potential with the format line and the same WCOV line after the key
 * lines of its model is refused at that line, a retired key that such a
 * potential does not hold.
 * Before the fix: the Context kept both keys (5 and 4 values), with no
 * notice. Before the refusal: the potential loaded, with one notice per
 * load, "Retired keys WCOV (line 20 of <file>) and WNOISE (line 21 of
 * <file>) are ignored: ...", and its Context had neither key. */
TEST_CASE("pair_style tadah refuses a potential with WCOV and WNOISE, "
          "without a notice",
          "[lammps_tadah][retired][uncertainty][potential_format]") {
  tadah::core::PeriodicTable::initialize();
  const std::string keys = "WCOV     2     0.5 0.1 0.1 0.25\n"
                           "WNOISE     E 0.04     F 0.0025\n";
  const PotFile pot(keys);
  for (int load_no = 1; load_no <= 2; ++load_no) {
    INFO("load " << load_no);
    tadah::core::IgnoredKeyNoticeCapture notices;
    CHECK(load_error(pot.path) == without_format_line(pot.path));
    CHECK(notices.notices().empty());
  }
  const PotFile current(keys, kCurrentPotential, "_current");
  tadah::core::IgnoredKeyNoticeCapture notices;
  CHECK(load_error(current.path).rfind(
            "Key WCOV on line 14 of " + current.path +
                " is not accepted here: WCOV is a retired key",
            0) == 0);
  CHECK(notices.notices().empty());
}

/* Pins: a potential of an earlier release with a SIGMA line (an OALGO 3
 * potential of Tadah! 1.0.0 to 1.5.0), without the format line, is refused
 * by a load as pair_coeff loads it before a line of it is read, with no
 * deprecation notice of SIGMA on standard error; a potential with the
 * format line and a SIGMA line is refused at that line, a deprecated key
 * that such a potential does not hold.
 * Before the fix: SIGMA was stored, with no notice. Before the refusal: the
 * potential loaded, its Context had no SIGMA, and the deprecation notice
 * ("WARNING: Deprecated key SIGMA is ignored: ...") went to standard error
 * once (pair_style tadah routes it to LAMMPS' warning). */
TEST_CASE("pair_style tadah refuses a potential with SIGMA, without a notice",
          "[lammps_tadah][uncertainty][potential_format]") {
  tadah::core::PeriodicTable::initialize();
  const PotFile pot("SIGMA     2     1 0 0 1\n");
  const PotFile current("SIGMA     2     1 0 0 1\n", kCurrentPotential,
                        "_current");
  std::ostringstream err;
  std::streambuf *old = std::cerr.rdbuf(err.rdbuf());
  const std::string earlier = load_error(pot.path);
  const std::string line = load_error(current.path);
  std::cerr.rdbuf(old);
  INFO("stderr: " << err.str());
  CHECK(earlier == without_format_line(pot.path));
  CHECK(line.rfind("Key SIGMA on line 14 of " + current.path +
                       " is not accepted here: SIGMA is a deprecated key",
                   0) == 0);
  CHECK(err.str().find("deprecated item") == std::string::npos);
}
