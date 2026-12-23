// SPDX-License-Identifier: LGPL-2.1-or-later
// pair_style tadah (tadah::LammpsTadah, the object pair_coeff builds from
// the potential file) and the keys Tadah! 2.0.0 retired: EWEIGHT, FWEIGHT,
// SWEIGHT, WDBFILE_AUTO and EWEIGHT_TEMP weighted the training data of a fit
// before 2.0.0, and UNCERTAINTY asked tadah train for weights.tadah: a
// potential that tadah train or tadah hpo of 1.0.0 to 1.5.0 wrote has
// EWEIGHT, FWEIGHT and SWEIGHT lines, from 1.3.0 a WDBFILE_AUTO line, and
// a potential of tadah train an UNCERTAINTY line. Such a potential has no
// format line, and pair_coeff refuses it before a line of it is read, with
// the text that names tadah upgrade (pair_style tadah writes its own, which
// test_pair_coeff_reload of the tests of tadah runs in LAMMPS, with the
// file that tadah upgrade writes from it); a potential with the format
// line holds none of the keys, and its line of one is refused.
//
// tests_data/pots/ta_blip_1.5.0.tadah is a potential of Tadah! 1.5.0, byte
// for byte as `tadah train -c config.train` of tadah 1.5.0 wrote it (D2_Blip
// 3 3 Ta Ta, Cut_Cos at 5 A, M_BLR BF_Linear, FORCE true, OALGO 3, EWEIGHT
// 1.0 and FWEIGHT 100, on three 54-atom bcc Ta cells): its EWEIGHT, FWEIGHT,
// SWEIGHT, UNCERTAINTY and WDBFILE_AUTO lines are lines 8, 10, 23, 25 and
// 27.
// tests_data/pots/tadah.n2 is a verbatim copy of the published Tadah!N2
// potential (Tadah.MLIP docs/source/mlips/tadah.n2): the EWEIGHT, FWEIGHT
// and SWEIGHT of its fit are in its training record, the comment block
// above its key lines, which no loader reads.

#include "catch2/catch.hpp"

#include <tadah/core/key_notice.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/potential_format.h>
#include <tadah/tadah.lammps/lammps_tadah.h>

#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

/* pair_coeff * * <file> <species>: LammpsTadah from the file, then the type
 * map. */
std::unique_ptr<tadah::LammpsTadah> load(const std::string &path,
                                         const std::string &species) {
  std::vector<std::string> args = {"*", "*", path, species};
  std::vector<char *> argv;
  for (auto &a : args) argv.push_back(&a[0]);
  std::unique_ptr<tadah::LammpsTadah> lt(
      new tadah::LammpsTadah(static_cast<int>(argv.size()), argv.data()));
  lt->initialize(static_cast<int>(argv.size()), argv.data());
  return lt;
}

std::size_t retired_notices(const std::vector<std::string> &notices) {
  std::size_t n = 0;
  for (const auto &s : notices)
    if (s.find("Retired key") != std::string::npos) ++n;
  return n;
}

}  // namespace

/* Pins: the potential of Tadah! 1.5.0, which has no format line, is
 * refused by a load as pair_coeff loads it, twice, with no notice of its
 * retired keys: core::PotentialWithoutFormatLine, "<file> has WEIGHTS and
 * no POTENTIAL_FORMAT line. tadah upgrade -p <file> -o <file'> writes it
 * with the line." The file with the format line put first by hand is
 * refused at its first line of a key that no potential of that format
 * holds, its DBFILE on line 5, a setting of a fit.
 * Before the fix: the keys were stored as keys of the model (EWEIGHT 1.0,
 * FWEIGHT 100 ...), with no notice. Before UNCERTAINTY was retired: the
 * notice listed four keys, and the context stored UNCERTAINTY false.
 * Before the refusal: each load succeeded and gave one notice that listed
 * the retired keys with their lines, and the loaded context wrote the key
 * lines of the file without them. (The published Tadah!N2 was a second
 * case, with EWEIGHT, FWEIGHT and SWEIGHT on lines 8, 9 and 22, until
 * those moved into its training record: the case below.) */
TEST_CASE("pair_style tadah refuses a potential of Tadah! 1.5.0, naming "
          "tadah upgrade, with no notice of its retired keys",
          "[lammps_tadah][retired][potential_format]") {
  tadah::core::PeriodicTable::initialize();
  const std::string file = "tests_data/pots/ta_blip_1.5.0.tadah";
  for (int load_no = 1; load_no <= 2; ++load_no) {
    INFO("load " << load_no);
    tadah::core::IgnoredKeyNoticeCapture notices;
    std::string msg;
    try {
      (void)load(file, "Ta");
    } catch (const tadah::core::PotentialWithoutFormatLine &e) {
      msg = e.what();
    }
    CHECK(msg == file + " has WEIGHTS and no POTENTIAL_FORMAT line. " +
                     tadah::core::upgrade_command(file) +
                     " writes it with the line.");
    CHECK(retired_notices(notices.notices()) == 0);
  }
  const std::string formatted =
      "retired_keys_" + std::to_string(::getpid()) + "_formatted.tadah";
  {
    std::ifstream in(file);
    std::ofstream out(formatted);
    out << "POTENTIAL_FORMAT 1\n" << in.rdbuf();
  }
  std::string msg;
  try {
    (void)load(formatted, "Ta");
  } catch (const std::exception &e) {
    msg = e.what();
  }
  std::remove(formatted.c_str());
  CHECK(msg.rfind("Key DBFILE on line 5 of " + formatted +
                      " is not accepted here: DBFILE is a setting of a fit",
                  0) == 0);
}

/* Pins: the published Tadah!N2 (tests_data/pots/tadah.n2) loads as
 * pair_coeff loads it with no notice of retired keys, twice: the EWEIGHT,
 * FWEIGHT and SWEIGHT of its fit are in its training record, and none of
 * them is stored.
 * Before the fix: each load gave "Retired keys EWEIGHT (line 8 of <file>),
 * FWEIGHT (line 9 of <file>) and SWEIGHT (line 22 of <file>) are ignored:
 * ...". */
TEST_CASE("pair_style tadah loads the published Tadah!N2 without a notice "
          "of retired keys",
          "[lammps_tadah][retired][published]") {
  tadah::core::PeriodicTable::initialize();
  for (int load_no = 1; load_no <= 2; ++load_no) {
    INFO("load " << load_no);
    tadah::core::IgnoredKeyNoticeCapture notices;
    std::unique_ptr<tadah::LammpsTadah> lt;
    std::string msg;
    try {
      lt = load("tests_data/pots/tadah.n2", "N");
    } catch (const std::exception &e) {
      msg = e.what();
    }
    INFO("load: " << msg);
    REQUIRE(lt != nullptr);
    CHECK(retired_notices(notices.notices()) == 0);
    for (const char *k : {"EWEIGHT", "FWEIGHT", "SWEIGHT"}) {
      INFO("key " << k);
      CHECK_FALSE(lt->c.has_stored(k));
    }
  }
}
