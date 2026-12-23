// SPDX-License-Identifier: LGPL-2.1-or-later
// Tests for the extended XYZ reader of 'tadah data convert', read as the
// command reads a file: DatasetReaderSelector::get_reader, then parse_data.
//
// Conventions checked: energies in eV (free_energy before energy), positions
// and Lattice rows in A, forces in eV/A, stress in eV/A^3 as the Cauchy stress
// positive under tension: a `stress` is stored as given, a `virial` W as
// -W/V. Six values are Voigt order xx yy zz yz xz xy. The names may carry
// the prefix REF_, DFT_ or dft_.
//
// Every file is written by hand below into a scratch directory; every
// expected value is written out by hand. The triclinic Lattice
// a = (4, 0, 0), b = (1, 3, 0), c = (0.5, 0.5, 5) has V = 4 * 3 * 5 = 60 A^3.
//
// Before the reader: get_reader refused every file below as "not a
// recognised DFT output", so each test case failed at its first REQUIRE.

#include "catch2/catch.hpp"

#include "tadah/core/periodic_table.h"

#include <tadah/mlip/dataset_readers/dataset_reader_selector.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unistd.h>

using Catch::Matchers::Contains;
using tadah::core::PeriodicTable;
using tadah::mlip::DatasetReader;
using tadah::mlip::DatasetReaderSelector;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;

namespace {

namespace fs = std::filesystem;

/* A scratch directory, unique to this process and test case, removed on
 * exit. */
struct ScratchDir {
  fs::path dir;
  explicit ScratchDir(const std::string &stem)
      : dir(fs::temp_directory_path() /
            ("tadah_extxyz_" + stem + "_" + std::to_string(::getpid()))) {
    fs::remove_all(dir);
    fs::create_directories(dir);
  }
  ~ScratchDir() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  std::string write(const std::string &name, const std::string &body) const {
    const fs::path p = dir / name;
    std::ofstream os(p, std::ios::binary);
    os << body;
    return p.string();
  }
  ScratchDir(const ScratchDir &) = delete;
  ScratchDir &operator=(const ScratchDir &) = delete;
};

/* What reading `path` as 'tadah data convert' does gave: the structures, what
 * went to std::cerr, and the message of a std::runtime_error. */
struct Outcome {
  StructureDB db;
  std::string err;
  std::optional<std::string> error;
};

Outcome convert(const std::string &path) {
  PeriodicTable::initialize();
  Outcome o;
  std::ostringstream captured;
  std::streambuf *old = std::cerr.rdbuf(captured.rdbuf());
  try {
    std::unique_ptr<DatasetReader> r = DatasetReaderSelector::get_reader(path, o.db);
    r->parse_data();
  } catch (const std::runtime_error &e) {
    o.error = std::string(e.what());
  }
  std::cerr.rdbuf(old);
  o.err = captured.str();
  return o;
}

void check_matrix(const std::string &what, const tadah::core::Matrix3d &m,
                  const double (&want)[3][3]) {
  for (size_t i = 0; i < 3; ++i)
    for (size_t j = 0; j < 3; ++j) {
      INFO(what << "(" << i << ", " << j << ")");
      CHECK(m(i, j) == Approx(want[i][j]).margin(1e-12));
    }
}

void check_vec(const std::string &what, const tadah::core::Vec3d &v,
               double x, double y, double z) {
  INFO(what);
  CHECK(v[0] == Approx(x).margin(1e-12));
  CHECK(v[1] == Approx(y).margin(1e-12));
  CHECK(v[2] == Approx(z).margin(1e-12));
}

const char *const kTriclinic = "Lattice=\"4 0 0 1 3 0 0.5 0.5 5\"";

/* A frame of the triclinic NaCl pair with the keys `keys`, its columns
 * species, pos and forces. */
std::string nacl_frame(const std::string &keys) {
  return std::string("2\n") + kTriclinic +
         " Properties=species:S:1:pos:R:3:forces:R:3 " + keys +
         "\nNa 0 0 0 0.1 -0.2 0.3\nCl 2.1 1.6 2.4 -0.1 0.2 -0.3\n";
}

/* A frame that the file ends inside: its lines up to its first atom line. */
std::string cut_after_first_atom(const std::string &frame) {
  return frame.substr(0, frame.find("Cl "));
}

}  // namespace

/* Frame 1: triclinic, free_energy and energy (free_energy is read), a 9-value
 * stress (stored as given), an extra column between pos and forces, a quoted
 * value with spaces, a bare key. Frame 2: a 9-value virial alone, stored as
 * -W/60. Frame 3: REF_ names, a Voigt REF_stress. Frame 4: dft_ names, the
 * column dft_force, a dft_stress and a dft_virial that agree (V = 125). */
TEST_CASE("extended XYZ: energies, forces and stresses in Tadah's units and "
          "sign, from stress, virial and prefixed names",
          "[extxyz]") {
  ScratchDir tmp("values");
  const std::string body =
      std::string("2\n") + kTriclinic +
      " Properties=species:S:1:pos:R:3:magmoms:R:1:forces:R:3"
      " energy=-6.5 free_energy=-6.6 config_type=\"rock salt\" is_bulk"
      " stress=\"0.01 0.002 -0.003 0.002 0.02 0.004 -0.003 0.004 -0.03\""
      " pbc=\"T T T\"\n"
      "Na 0 0 0 0.5 0.1 -0.2 0.3\n"
      "Cl 2.1 1.6 2.4 -0.5 -0.1 0.2 -0.3\n" +
      nacl_frame("energy=-6.4 virial=\"6 0.6 -1.2 0.6 3 0.3 -1.2 0.3 -1.8\"") +
      "2\nLattice=\"5 0 0 0 5 0 0 0 5\" "
      "Properties=species:S:1:pos:R:3:REF_forces:R:3 REF_energy=-3.25 "
      "REF_stress=\"0.1 0.2 0.3 0.04 0.05 0.06\"\n"
      "Ar 1 1 1 0.01 0.02 0.03\n"
      "Ar 3.5 3.5 3.5 -0.01 -0.02 -0.03\n"
      "1\nLattice=\"5 0 0 0 5 0 0 0 5\" "
      "Properties=species:S:1:pos:R:3:dft_force:R:3 dft_energy=-1.5 "
      "dft_stress=\"0.008 0 0 0 0.008 0 0 0 0.008\" "
      "dft_virial=\"-1 0 0 0 -1 0 0 0 -1\"\n"
      "Si 0 0 0 0 0 0\n";
  const std::string path = tmp.write("salt.extxyz", body);
  Outcome o = convert(path);
  INFO("stderr: " << o.err);
  REQUIRE_FALSE(o.error);
  REQUIRE(o.db.size() == 4);

  const Structure &s1 = o.db(0);
  CHECK(s1.energy == Approx(-6.6).margin(1e-12));
  check_matrix("cell 1", s1.cell, {{4, 0, 0}, {1, 3, 0}, {0.5, 0.5, 5}});
  REQUIRE(s1.natoms() == 2);
  CHECK(s1.atoms[0].symbol == std::string("Na"));
  CHECK(s1.atoms[1].symbol == std::string("Cl"));
  check_vec("position Cl", s1.atoms[1].position, 2.1, 1.6, 2.4);
  check_vec("force Na", s1.atoms[0].force, 0.1, -0.2, 0.3);
  check_vec("force Cl", s1.atoms[1].force, -0.1, 0.2, -0.3);
  check_matrix("stress 1", s1.stress,
               {{0.01, 0.002, -0.003}, {0.002, 0.02, 0.004}, {-0.003, 0.004, -0.03}});
  CHECK(s1.eweight == 1.0);
  CHECK(s1.fweight == 1.0);
  CHECK(s1.sweight == 1.0);
  CHECK_THAT(s1.label, Contains(path) && Contains("frame 1"));

  const Structure &s2 = o.db(1);
  CHECK(s2.energy == Approx(-6.4).margin(1e-12));
  check_matrix("stress 2 (-virial/60)", s2.stress,
               {{-0.1, -0.01, 0.02}, {-0.01, -0.05, -0.005}, {0.02, -0.005, 0.03}});
  CHECK(s2.sweight == 1.0);

  const Structure &s3 = o.db(2);
  CHECK(s3.energy == Approx(-3.25).margin(1e-12));
  check_vec("REF_forces", s3.atoms[1].force, -0.01, -0.02, -0.03);
  check_matrix("REF_stress (Voigt)", s3.stress,
               {{0.1, 0.06, 0.05}, {0.06, 0.2, 0.04}, {0.05, 0.04, 0.3}});
  CHECK(s3.fweight == 1.0);
  CHECK(s3.sweight == 1.0);

  const Structure &s4 = o.db(3);
  CHECK(s4.energy == Approx(-1.5).margin(1e-12));
  check_matrix("dft_stress", s4.stress,
               {{0.008, 0, 0}, {0, 0.008, 0}, {0, 0, 0.008}});
  CHECK(s4.fweight == 1.0);
  CHECK(o.err.empty());
}

/* A frame without forces is stored with zero forces and force priority 0,
 * one without stress or virial with zero stress and stress priority 0; a
 * frame whose pbc is F in a direction is read, with one WARNING naming pbc.
 * A last frame that the file ends inside is skipped with a WARNING, cut
 * inside its last atom line or after its first one. Before the fix of the
 * cut inside a line: the file was refused whole; REQUIRE_FALSE(o.error)
 * failed. */
TEST_CASE("extended XYZ: frames without forces or stress, a frame not "
          "periodic in every direction and a cut last frame",
          "[extxyz]") {
  ScratchDir tmp("missing");
  const std::string body =
      std::string("2\n") + kTriclinic +
      " Properties=species:S:1:pos:R:3 energy=-6.5"
      " stress=\"0.01 0 0 0 0.02 0 0 0 0.03\"\n"
      "Na 0 0 0\nCl 2.1 1.6 2.4\n" +
      nacl_frame("energy=-6.4") + "\n" +
      nacl_frame("energy=-6.3 pbc=\"T T F\" stress=\"0 0 0 0 0 0 0 0 0\"") +
      nacl_frame("energy=-6.2").substr(0, 120);
  REQUIRE(body.substr(body.size() - 10) == "Cl 2.1 1.6");
  const std::string path = tmp.write("missing.xyz", body);
  Outcome o = convert(path);
  INFO("stderr: " << o.err);
  REQUIRE_FALSE(o.error);
  REQUIRE(o.db.size() == 3);

  const Structure &no_forces = o.db(0);
  CHECK(no_forces.fweight == 0.0);
  CHECK(no_forces.sweight == 1.0);
  check_vec("force without forces", no_forces.atoms[1].force, 0, 0, 0);
  check_matrix("stress", no_forces.stress, {{0.01, 0, 0}, {0, 0.02, 0}, {0, 0, 0.03}});

  const Structure &no_stress = o.db(1);
  CHECK(no_stress.fweight == 1.0);
  CHECK(no_stress.sweight == 0.0);
  check_matrix("stress without stress", no_stress.stress,
               {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}});

  const Structure &slab = o.db(2);
  CHECK(slab.energy == Approx(-6.3).margin(1e-12));
  CHECK(slab.sweight == 1.0);
  CHECK_THAT(o.err, Contains("WARNING") && Contains("1 of 3") &&
                        Contains("pbc"));
  CHECK_THAT(o.err, Contains("last frame (4") && Contains("skipped"));

  // The same file cut at the end of the first atom line of its last frame.
  const std::string at_line =
      body.substr(0, body.size() - 120) +
      cut_after_first_atom(nacl_frame("energy=-6.2"));
  const std::string path2 = tmp.write("missing_line.xyz", at_line);
  Outcome o2 = convert(path2);
  INFO("stderr: " << o2.err);
  REQUIRE_FALSE(o2.error);
  CHECK(o2.db.size() == 3);
  CHECK_THAT(o2.err, Contains("last frame (4") && Contains("skipped"));
}

/* A frame without a Lattice or an energy is refused, and so is one whose
 * names come with two prefixes or whose stress and virial disagree; the
 * message names the file, the frame and what is missing or in conflict. */
TEST_CASE("extended XYZ: a frame without a Lattice or an energy, or with two "
          "sets of values, is refused, naming what is missing",
          "[extxyz]") {
  ScratchDir tmp("refused");
  const std::string good = nacl_frame("energy=-6.5");
  struct Case {
    const char *name;
    std::string second;
    std::vector<std::string> named;
  };
  const std::vector<Case> cases = {
      {"no_lattice.xyz",
       "2\nProperties=species:S:1:pos:R:3:forces:R:3 energy=-1\n"
       "Na 0 0 0 0 0 0\nCl 2 2 2 0 0 0\n",
       {"Lattice"}},
      {"no_energy.xyz", nacl_frame("stress=\"0 0 0 0 0 0\""), {"no energy"}},
      {"two_sets.xyz", nacl_frame("energy=-1 REF_energy=-2"),
       {"energy", "REF_energy", "two sets"}},
      {"disagree.xyz",
       nacl_frame("energy=-1 stress=\"0.1 0 0 0 0.1 0 0 0 0.1\" "
                  "virial=\"6 0 0 0 6 0 0 0 6\""),
       {"stress", "virial"}}};
  for (const auto &c : cases) {
    const std::string path = tmp.write(c.name, good + c.second);
    INFO("file " << path);
    Outcome o = convert(path);
    REQUIRE(o.error);
    INFO("message: " << *o.error);
    CHECK_THAT(*o.error, Contains(path) && Contains("frame 2") &&
                             Contains("refused"));
    for (const auto &n : c.named) CHECK_THAT(*o.error, Contains(n));
  }
}

/* A fault in the last line of the last frame of a complete file refuses the
 * file, naming the frame and the line, as in any other frame: an unknown
 * element and a force that is not a number. Only a frame that the file ends
 * before its last line is skipped as incomplete.
 * Before the fix: the last atom line of a file was taken as cut, and the
 * frame was skipped with a WARNING; REQUIRE(o.error) failed. */
TEST_CASE("extended XYZ: a fault in the last line of a complete file "
          "refuses the file",
          "[extxyz]") {
  ScratchDir tmp("last_line");
  const std::string good = nacl_frame("energy=-6.5");
  const std::string head = std::string("2\n") + kTriclinic +
                              " Properties=species:S:1:pos:R:3:forces:R:3"
                              " energy=-6.4\nNa 0 0 0 0.1 -0.2 0.3\n";
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"unknown_element.xyz", head + "Xx 2.1 1.6 2.4 -0.1 0.2 -0.3\n"},
      {"bad_force.xyz", head + "Cl 2.1 1.6 2.4 -0.1 abc -0.3\n"}};
  for (const auto &c : cases) {
    const std::string path = tmp.write(c.first, good + c.second);
    INFO("file " << path);
    Outcome o = convert(path);
    INFO("stderr: " << o.err);
    REQUIRE(o.error);
    INFO("message: " << *o.error);
    CHECK_THAT(*o.error, Contains(path) && Contains("frame 2, line 8") &&
                             Contains("refused"));
    CHECK(o.err.find("incomplete") == std::string::npos);
  }
}

/* The refusal of a file of no recognised format lists extended XYZ. */
TEST_CASE("extended XYZ: the refusal of an unrecognised file lists the "
          "format",
          "[extxyz]") {
  ScratchDir tmp("unknown");
  const std::string path = tmp.write("notes.txt", "2\nplain comment\n");
  Outcome o = convert(path);
  REQUIRE(o.error);
  CHECK_THAT(*o.error, Contains("extended XYZ"));
}
