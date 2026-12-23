// SPDX-License-Identifier: LGPL-2.1-or-later
#include "catch2/catch.hpp"
#include <tadah/models/eam/eam_lattice.h>
#include <tadah/models/eam/eam_setfl_io.h>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace tadah::models;

// The single-element guard must reject a multi-element setfl header.
TEST_CASE("EAMSetflIO rejects missing file", "[eam]") {
  EAMSetflIO io;
  REQUIRE_THROWS(io.read_setfl("tests_data/does_not_exist.alloy", "SETFL"));
}

// ---- read_setfl refuses a malformed setfl file -----------------------------

namespace {

// A valid single-element setfl file with 3-point tables (the smallest the
// spline reads), one line per header record and per table: line 4 the
// element line, 5 the grid, 6 the element record, 7-9 F(rho), rho(r) and
// z2r(r).
std::vector<std::string> setfl3_lines() {
  return {"comment 1",
          "comment 2",
          "comment 3",
          "1 Ta",
          "3 0.5 3 1.0 2.0",
          "73 180.95 3.304 bcc",
          "0 -1 -1.5",
          "1 0.5 0",
          "2 1 0"};
}

std::string joined(const std::vector<std::string> &lines) {
  std::string text;
  for (const std::string &l : lines) text += l + "\n";
  return text;
}

// The message read_setfl_text throws for `text` (named "bad.alloy"), or
// "no exception".
std::string setfl_refusal(const std::string &text) {
  EAMSetflIO io;
  try {
    io.read_setfl_text(text, "bad.alloy", "SETFL");
  } catch (const std::exception &e) {
    return e.what();
  }
  return "no exception";
}

}  // namespace

TEST_CASE("EAMSetflIO reads the smallest setfl table, 3 points",
          "[eam][setfl_read]") {
  /* Pins: a 3-point setfl file reads (nrho, drho, nr, dr, rcut, Z, mass,
   * a, lattice, the tables) and splines, and the splines pass through the
   * table values (F at rho = drho is the second F value, -1; rho(r) at
   * r = 2 dr the third, 0).
   * Before the fix: passes as well (a pin of the floor the fix keeps). */
  EAMSetflIO io;
  io.read_setfl_text(joined(setfl3_lines()), "ok.alloy", "SETFL");
  CHECK(io.nrho() == 3);
  CHECK(io.drho() == 0.5);
  CHECK(io.nr() == 3);
  CHECK(io.dr() == 1.0);
  CHECK(io.rcut() == 2.0);
  CHECK(io.atomic_number() == 73);
  CHECK(io.atomic_mass() == 180.95);
  CHECK(io.lattice_param() == 3.304);
  CHECK(io.lattice() == "bcc");
  CHECK(io.element() == "Ta");
  CHECK(io.frho() == std::vector<double>{0, -1, -1.5});
  CHECK(io.rhor() == std::vector<double>{1, 0.5, 0});
  CHECK(io.z2r() == std::vector<double>{2, 1, 0});
  io.build_splines();
  CHECK(io.F_tab(0.5) == -1.0);
  CHECK(io.rho_tab(2.0) == 0.0);
}

TEST_CASE("EAMSetflIO::F_tab continues linearly above the last density",
          "[eam]") {
  /* Pins: above rhomax() F_tab is the last F value plus the slope there
   * times the excess density, as pair_style eam/alloy of LAMMPS. In the
   * 3-point file F(rhomax = 1) is -1.5 and the slope of the spline there,
   * the difference of the last two values over drho, is -1.
   * Before the fix: F_tab was -1.5 at every density above 1. */
  EAMSetflIO io;
  io.read_setfl_text(joined(setfl3_lines()), "ok.alloy", "SETFL");
  io.build_splines();
  REQUIRE(io.rhomax() == 1.0);
  CHECK(io.F_tab(1.0) == Approx(-1.5).epsilon(1e-14));
  CHECK(io.F_tab(1.25) == Approx(-1.75).epsilon(1e-14));
  CHECK(io.F_tab(3.0) == Approx(-3.5).epsilon(1e-14));
}

/* Pins: the lattice label of the element record reads in any case:
 * lattice() is the label in lower case, which the crystal routines
 * (eam_lattice::supported) and tadah expand take ("BCC" and "Bcc" read
 * "bcc", "FCC" "fcc", "hcp" "hcp"), and lattice_raw() the label as the
 * file writes it. Setfl files write the label in either case.
 * Before the fix: fails, "BCC" == "bcc": lattice() was the label as
 * written, and a table whose header says "BCC" gave tadah expand no
 * crystal. */
TEST_CASE("EAMSetflIO reads the lattice label in either case",
          "[eam][setfl_read]") {
  for (const auto &[written, read] :
       std::vector<std::pair<std::string, std::string>>{{"BCC", "bcc"},
                                                        {"Bcc", "bcc"},
                                                        {"FCC", "fcc"},
                                                        {"hcp", "hcp"}}) {
    INFO("label " << written);
    std::vector<std::string> lines = setfl3_lines();
    lines[5] = "73 180.95 3.304 " + written;
    EAMSetflIO io;
    io.read_setfl_text(joined(lines), "case.alloy", "SETFL");
    CHECK(io.lattice() == read);
    CHECK(eam_lattice::supported(io.lattice()));
    CHECK(io.lattice_raw() == written);
    CHECK(io.lattice_param() == 3.304);
  }
}

TEST_CASE("EAMSetflIO skips '#' comments and blank lines after line 3, as "
          "LAMMPS does",
          "[eam][setfl_read]") {
  /* Pins: from line 4 on, '#' starts a comment and a line with no words is
   * skipped (LAMMPS' TextFileReader::next_line, which pair eam/alloy reads
   * the file with); lines 1-3 are comments whatever they hold. A file with
   * comment lines, trailing comments, blank lines and CRLF line ends reads
   * as the plain file does, value for value.
   * Before the fix: the commented file was refused, its line 4 being a
   * comment: "EAMSetflIO: malformed setfl header in 'commented.alloy' (line
   * 4 must start with the number of element types)." (the CRLF file read). */
  EAMSetflIO plain;
  plain.read_setfl_text(joined(setfl3_lines()), "plain.alloy", "SETFL");

  const std::string commented =
      "comment 1 # lines 1-3 are comments whatever they hold\n"
      "\n"
      "\n"
      "# the element line follows\n"
      "1 Ta   # Ta only\n"
      "\n"
      "3 0.5 3 1.0 2.0\n"
      "73 180.95 3.304 bcc # Z mass a lattice\n"
      "# F(rho)\n"
      "0 -1 -1.5\n"
      "\n"
      "1 0.5 0 # rho(r)\n"
      "2 1 0\n"
      "\n";
  std::string crlf;
  for (const std::string &l : setfl3_lines()) crlf += l + "\r\n";

  for (const auto &[name, text] :
       {std::pair<std::string, std::string>{"commented.alloy", commented},
        {"crlf.alloy", crlf}}) {
    INFO(name);
    EAMSetflIO io;
    REQUIRE_NOTHROW(io.read_setfl_text(text, name, "SETFL"));
    CHECK(io.nrho() == plain.nrho());
    CHECK(io.drho() == plain.drho());
    CHECK(io.nr() == plain.nr());
    CHECK(io.dr() == plain.dr());
    CHECK(io.rcut() == plain.rcut());
    CHECK(io.atomic_number() == plain.atomic_number());
    CHECK(io.atomic_mass() == plain.atomic_mass());
    CHECK(io.lattice_param() == plain.lattice_param());
    CHECK(io.lattice() == plain.lattice());
    CHECK(io.element() == plain.element());
    CHECK(io.frho() == plain.frho());
    CHECK(io.rhor() == plain.rhor());
    CHECK(io.z2r() == plain.z2r());
  }
}

TEST_CASE("EAMSetflIO reads a header record that spans lines, as LAMMPS "
          "joins it",
          "[eam][setfl_read]") {
  /* Pins: a header record may span lines, as LAMMPS' next_values joins
   * lines until they hold the record's words: the grid record written as
   * '3 0.5 3' and '1.0 2.0', and the element record as '73' and '180.95
   * 3.304 bcc', read the values of the plain file, value for value.
   * Before the fix: passes as well (a pin: operator>> read across lines). */
  EAMSetflIO plain;
  plain.read_setfl_text(joined(setfl3_lines()), "plain.alloy", "SETFL");
  std::vector<std::string> l = setfl3_lines();
  l[4] = "3 0.5 3";
  l.insert(l.begin() + 5, "1.0 2.0");
  l[6] = "73";
  l.insert(l.begin() + 7, "180.95 3.304 bcc");
  REQUIRE(l.size() == 11);
  EAMSetflIO io;
  REQUIRE_NOTHROW(io.read_setfl_text(joined(l), "split.alloy", "SETFL"));
  CHECK(io.nrho() == plain.nrho());
  CHECK(io.drho() == plain.drho());
  CHECK(io.nr() == plain.nr());
  CHECK(io.dr() == plain.dr());
  CHECK(io.rcut() == plain.rcut());
  CHECK(io.atomic_number() == plain.atomic_number());
  CHECK(io.atomic_mass() == plain.atomic_mass());
  CHECK(io.lattice_param() == plain.lattice_param());
  CHECK(io.lattice() == plain.lattice());
  CHECK(io.element() == plain.element());
  CHECK(io.frho() == plain.frho());
  CHECK(io.rhor() == plain.rhor());
  CHECK(io.z2r() == plain.z2r());
}

TEST_CASE("EAMSetflIO refuses an element record split after its mass, as "
          "LAMMPS does not read it",
          "[eam][setfl_read]") {
  /* Pins: the element record 'Z mass a lattice' ends at the end of the line
   * that holds its mass, as LAMMPS' pair eam/alloy reads it (next_values(2)
   * joins lines until they hold Z and the mass; the F(rho) table starts on
   * the next line): a record split after the mass ('73 180.95' and '3.304
   * bcc'), after the lattice constant ('73 180.95 3.304' and 'bcc') or
   * over three lines ('73', '180.95', '3.304 bcc') is refused, naming the
   * line (or lines) of the record LAMMPS reads and its words:
   * "SETFL file 'bad.alloy', line 6: the element record is 'Z mass a
   * lattice', it has 2 words: LAMMPS (pair eam/alloy) reads the record to
   * the end of the line of its mass, and the F(rho) table from the next
   * line" ("... it has 2 words on lines 6-7: ..." for the third; the
   * messages name the file with the key that names it, SETFL here).
   * A record split before the mass ('73' and '180.95 3.304 bcc', the pin
   * above) still reads, as it does in LAMMPS. pair eam/alloy of the
   * LAMMPS library refuses the three split files of a 20-point Ta table
   * ("Not a valid floating-point number: 'bcc'
   * (src/MANYBODY/pair_eam_alloy.cpp:174)") and reads the one split before
   * the mass.
   * Before the fix: all three were read as the one-line record (the reader
   * joined lines until it had the record's 4 words). */
  const std::string at = "SETFL file 'bad.alloy', line ";
  const std::string lammps =
      ": LAMMPS (pair eam/alloy) reads the record to the end of the line of "
      "its mass, and the F(rho) table from the next line";
  struct Case {
    std::vector<std::string> record;
    std::string message;
  };
  const std::vector<Case> cases = {
      {{"73 180.95", "3.304 bcc"},
       at + "6: the element record is 'Z mass a lattice', it has 2 words" +
           lammps},
      {{"73 180.95 3.304", "bcc"},
       at + "6: the element record is 'Z mass a lattice', it has 3 words" +
           lammps},
      {{"73", "180.95", "3.304 bcc"},
       at + "6: the element record is 'Z mass a lattice', it has 2 words on "
            "lines 6-7" + lammps},
  };
  for (const Case &c : cases) {
    std::vector<std::string> l = setfl3_lines();
    l.erase(l.begin() + 5);
    l.insert(l.begin() + 5, c.record.begin(), c.record.end());
    INFO(joined(l));
    CHECK(setfl_refusal(joined(l)) == c.message);
  }
  std::vector<std::string> l = setfl3_lines();
  l[5] = "73";
  l.insert(l.begin() + 6, "180.95 3.304 bcc");
  CHECK(setfl_refusal(joined(l)) == "no exception");
}

TEST_CASE("EAMSetflIO: a refused file leaves an object that holds a file as "
          "it was",
          "[eam][setfl_read]") {
  /* Pins: read_setfl_text of a refused file into an EAMSetflIO that holds a
   * file throws and leaves it as it was: after the 3-point Ta file
   * (ok.alloy), a file of another element and grid (Nb, Z 41, nrho 3 drho
   * 0.25, nr 3 dr 0.5 rcut 1.0) that ends before its z2r table is refused,
   * and the object still has ok.alloy's path, element, header and tables,
   * and splines them.
   * Before the fix: the refused read had written the path, the element and
   * the header into the object before it threw ("EAMSetflIO: truncated
   * tabulated data in: bad.alloy"): path 'bad.alloy', element 'Nb', Z 41,
   * drho 0.25 and so on, with the tables of ok.alloy. */
  EAMSetflIO io;
  io.read_setfl_text(joined(setfl3_lines()), "ok.alloy", "SETFL");
  std::vector<std::string> bad = setfl3_lines();
  bad[3] = "1 Nb";
  bad[4] = "3 0.25 3 0.5 1.0";
  bad[5] = "41 92.906 3.30 bcc";
  bad.pop_back();  // no z2r table
  CHECK_THROWS_AS(io.read_setfl_text(joined(bad), "bad.alloy", "SETFL"),
                  std::runtime_error);
  CHECK(io.path() == "ok.alloy");
  CHECK(io.element() == "Ta");
  CHECK(io.atomic_number() == 73);
  CHECK(io.atomic_mass() == 180.95);
  CHECK(io.lattice_param() == 3.304);
  CHECK(io.lattice() == "bcc");
  CHECK(io.nrho() == 3);
  CHECK(io.drho() == 0.5);
  CHECK(io.nr() == 3);
  CHECK(io.dr() == 1.0);
  CHECK(io.rcut() == 2.0);
  CHECK(io.frho() == std::vector<double>{0, -1, -1.5});
  CHECK(io.rhor() == std::vector<double>{1, 0.5, 0});
  CHECK(io.z2r() == std::vector<double>{2, 1, 0});
  io.build_splines();
  CHECK(io.F_tab(0.5) == -1.0);
}

TEST_CASE("EAMSetflIO refuses a malformed setfl file, naming the file, the "
          "line and the field",
          "[eam][setfl_read]") {
  /* Pins: read_setfl_text throws std::runtime_error with exactly these
   * messages for each defect of the 3-point file: a count that is not a
   * whole number from 3 to 2147483647 (the spline that LAMMPS and tadah fit
   * through a table reads its third point), a spacing or cutoff that is not
   * a positive finite number, a header record with a field too many or too
   * few, a table value that is not a finite decimal number, a table shorter
   * than its count (also a count absurd for the file, without allocating
   * it), and a table whose last line holds values of the next one (LAMMPS
   * drops them). Lines after the z2r table are not read, as LAMMPS does not
   * read them.
   * Before the fix: read without an exception: nrho 2 and nr 1 (a 1- or
   * 2-point table makes build_splines read past its end), drho 0, dr -1.0,
   * rcut 0, an element line '1 Ta W', '1' (no element) or '1.0 Ta', an
   * element record with a fifth word (read as the first F value: every
   * table shifted by one value) and the values past a table's end; '3.0',
   * '2147483648', nan, inf, 1e400, '1.0D-03', '0x1p0', a 6-word grid line,
   * a 3-word element record and a file that ends failed as "EAMSetflIO:
   * malformed setfl header in: bad.alloy" or "EAMSetflIO: truncated
   * tabulated data in: bad.alloy" (a file of 3 lines: "... (line 4 must
   * start with the number of element types)."), naming neither the line
   * nor the field; nr -3 threw std::length_error ("vector::_M_default_append").
   * A line after the z2r table was not read either (that check passes).
   * The 3-word element record ('73 180.95 3.304') is refused as an element
   * record that ends at the end of the line of its mass (as LAMMPS reads
   * it, see the next test); until core hygiene 3 it was joined with the
   * F(rho) line and refused as "... it has 6 words on lines 6-7". */
  const std::string at = "SETFL file 'bad.alloy', line ";
  const std::string spline =
      " (the cubic spline that LAMMPS and tadah fit through a table reads "
      "its third point)";
  struct Case {
    int line;               // 1-based line of setfl3_lines() replaced
    std::string text;       // its new text
    std::string message;
  };
  const std::vector<Case> cases = {
      {4, "1 Ta W",
       at + "4: the element line of a file of 1 element type is '1 <symbol>', "
            "it has 3 words"},
      {4, "1",
       at + "4: the element line of a file of 1 element type is '1 <symbol>', "
            "it has 1 word"},
      {4, "1.0 Ta",
       at + "4: the element line must start with the number of element "
            "types, got '1.0'"},
      {5, "2 0.5 3 1.0 2.0",
       at + "5: nrho must be a whole number from 3 to 2147483647" + spline +
           ", got '2'"},
      {5, "3 0.5 1 1.0 2.0",
       at + "5: nr must be a whole number from 3 to 2147483647" + spline +
           ", got '1'"},
      {5, "3 0.5 -3 1.0 2.0",
       at + "5: nr must be a whole number from 3 to 2147483647" + spline +
           ", got '-3'"},
      {5, "3.0 0.5 3 1.0 2.0",
       at + "5: nrho must be a whole number from 3 to 2147483647" + spline +
           ", got '3.0'"},
      {5, "2147483648 0.5 3 1.0 2.0",
       at + "5: nrho must be a whole number from 3 to 2147483647" + spline +
           ", got '2147483648'"},
      {5, "3 0 3 1.0 2.0",
       at + "5: drho must be a positive finite number, got '0'"},
      {5, "3 0.5 3 -1.0 2.0",
       at + "5: dr must be a positive finite number, got '-1.0'"},
      {5, "3 0.5 3 nan 2.0",
       at + "5: dr must be a positive finite number, got 'nan'"},
      {5, "3 0.5 3 1.0 0",
       at + "5: rcut must be a positive finite number, got '0'"},
      {5, "3 0.5 3 1.0 1e400",
       at + "5: rcut must be a positive finite number, got '1e400'"},
      {5, "3 0.5 3 1.0 2.0 7",
       at + "5: the grid line is 'nrho drho nr dr rcut', it has 6 words"},
      {6, "73 180.95 3.304",
       at + "6: the element record is 'Z mass a lattice', it has 3 words: "
            "LAMMPS (pair eam/alloy) reads the record to the end of the line "
            "of its mass, and the F(rho) table from the next line"},
      {6, "73 180.95 3.304 bcc 1",
       at + "6: the element record is 'Z mass a lattice', it has 5 words"},
      {6, "73.0 180.95 3.304 bcc",
       at + "6: the atomic number must be a whole number, got '73.0'"},
      {6, "73 heavy 3.304 bcc",
       at + "6: the mass must be a finite number, got 'heavy'"},
      {6, "73 180.95 inf bcc",
       at + "6: the lattice constant must be a finite number, got 'inf'"},
      {7, "0 nan -1.5",
       at + "7: value 2 of the F(rho) table, 'nan', is not a finite number"},
      {8, "1 0.5 1.0D-03",
       at + "8: value 3 of the rho(r) table, '1.0D-03', is not a finite "
            "number"},
      {9, "2 0x1p0 0",
       at + "9: value 2 of the z2r(r) table, '0x1p0', is not a finite "
            "number"},
      {9, "2 1 1e400",
       at + "9: value 3 of the z2r(r) table, '1e400', is not a finite "
            "number"},
      {7, "0 -1 -1.5 1",
       at + "7: the F(rho) table of nrho = 3 values ends with word 3 of this "
            "line, which has 4: each table starts on a new line (LAMMPS "
            "drops the rest of a table's last line)"},
      {8, "1 0.5 0 2 1 0",
       at + "8: the rho(r) table of nr = 3 values ends with word 3 of this "
            "line, which has 6: each table starts on a new line (LAMMPS "
            "drops the rest of a table's last line)"},
      {9, "2 1 0 0",
       at + "9: the z2r(r) table of nr = 3 values ends with word 3 of this "
            "line, which has 4: each table starts on a new line (LAMMPS "
            "drops the rest of a table's last line)"},
  };
  for (const Case &c : cases) {
    std::vector<std::string> lines = setfl3_lines();
    lines[static_cast<std::size_t>(c.line - 1)] = c.text;
    INFO("line " << c.line << ": '" << c.text << "'");
    CHECK(setfl_refusal(joined(lines)) == c.message);
  }

  // The file ends: inside a table, before a header record, and with a count
  // the file cannot hold (no table of that size is allocated).
  const std::string ends = "SETFL file 'bad.alloy': the file ends ";
  std::vector<std::string> lines = setfl3_lines();
  lines.pop_back();
  CHECK(setfl_refusal(joined(lines)) ==
        ends + "inside the z2r(r) table, after 0 of its nr = 3 values");
  lines = setfl3_lines();
  lines[8] = "2 1";
  CHECK(setfl_refusal(joined(lines)) ==
        ends + "inside the z2r(r) table, after 2 of its nr = 3 values");
  lines = setfl3_lines();
  lines[4] = "1000000 0.5 3 1.0 2.0";
  CHECK(setfl_refusal(joined(lines)) ==
        ends + "inside the F(rho) table, after 9 of its nrho = 1000000 "
               "values");
  lines = setfl3_lines();
  lines.resize(4);
  CHECK(setfl_refusal(joined(lines)) ==
        ends + "before the grid line ('nrho drho nr dr rcut')");
  lines.resize(3);
  CHECK(setfl_refusal(joined(lines)) ==
        ends + "before the element line (the number of element types and "
               "their names)");
  lines = setfl3_lines();
  lines.resize(5);
  lines.push_back("73 180.95");
  CHECK(setfl_refusal(joined(lines)) ==
        ends + "inside the element record ('Z mass a lattice'), which has "
               "2 of its 4 words");

  // Lines after the z2r table are not read (LAMMPS does not read them).
  lines = setfl3_lines();
  lines.push_back("this line is not read");
  CHECK(setfl_refusal(joined(lines)) == "no exception");
}

// ---- the r tables reach the cutoff -----------------------------------------

namespace {

// A single-element setfl text with the grid line `grid` (nrho drho nr dr
// rcut) and tables of nrho and nr zeros, one value per line.
std::string zero_setfl(const std::string &grid, int nrho, int nr) {
  std::ostringstream os;
  os << "comment 1\ncomment 2\ncomment 3\n1 Ta\n" << grid
     << "\n73 180.95 3.304 bcc\n";
  for (int i = 0; i < nrho; ++i) os << "0\n";
  for (int t = 0; t < 2; ++t)
    for (int i = 0; i < nr; ++i) os << "0\n";
  return os.str();
}

}  // namespace

TEST_CASE("EAMSetflIO refuses a grid whose r tables end more than one step "
          "before the cutoff, or whose index at the cutoff is no int",
          "[eam][setfl_read]") {
  /* Pins: LAMMPS (pair_style eam/alloy, PairEAM::compute) and tadah
   * (EAMSetflIO::eval_value, D2_EAM, DM_EAM) evaluate a distance r below
   * rcut at the spline index p = r / dr + 1, converted to int and clamped
   * to the table's last interval: a table holds r = 0, dr, ...,
   * (nr - 1) dr, and every r past its last point takes its last value.
   * read_setfl_text refuses, at the grid line and before the tables:
   *  - r tables whose last point is more than one step before rcut,
   *    nr x dr < rcut x (1 - 1e-4) (the setfl files that put the cutoff
   *    one step past the last point, rcut = nr x dr, are read; 1e-4 of
   *    rcut absorbs the rounding of the decimals): "... line 5: the r
   *    tables do not reach the cutoff: nr = 3 points dr = 0.5 apart end at
   *    r = (nr - 1) x dr = 1, and rcut = 2 lies more than one step past
   *    their last point (nr x dr = 1.5); LAMMPS (pair_style eam/alloy) and
   *    tadah would take each table's last value for every r from 1 to 2.
   *    Correct nr, dr or rcut on the grid line ('nrho drho nr dr rcut')."
   *    -- dr = 1e-300 with rcut 2 likewise;
   *  - rcut / dr above 2147483647, where p is past an int for r near rcut
   *    (a grid that passes the first rule only with nr near INT_MAX).
   * Pins of files that are read: the cutoff one step past the last point
   * (rcut = nr x dr), at the end of the tables, before it (the tables
   * reach past rcut), within 1e-4 of rcut past the one step (3.0003 for
   * nr x dr = 3; 3.0004 is refused), and the grids of real potentials: a
   * Mendelev eam.fs (10000 x 5.3e-4, rcut 5.3), Zhou's Al (10001 points,
   * rcut = nr x dr in the decimals), NiO.eam.fs, whose nr x dr is 8.9e-16
   * below rcut in double.
   * Before the fix: every one of these files was read, so the refusals
   * fail ("no exception"): the dr = 1e-300 file then evaluated every r > 0
   * at an index past int (undefined). */
  const std::string at = "SETFL file 'bad.alloy', line 5: ";
  const auto with_grid = [](const std::string &grid) {
    std::vector<std::string> lines = setfl3_lines();
    lines[4] = grid;
    return joined(lines);
  };
  CHECK(setfl_refusal(with_grid("3 0.5 3 0.5 2.0")) ==
        at + "the r tables do not reach the cutoff: nr = 3 points dr = 0.5 "
             "apart end at r = (nr - 1) x dr = 1, and rcut = 2 lies more "
             "than one step past their last point (nr x dr = 1.5); LAMMPS "
             "(pair_style eam/alloy) and tadah would take each table's last "
             "value for every r from 1 to 2. Correct nr, dr or rcut on the "
             "grid line ('nrho drho nr dr rcut').");
  CHECK(setfl_refusal(with_grid("3 0.5 3 1e-300 2.0")) ==
        at + "the r tables do not reach the cutoff: nr = 3 points dr = "
             "1e-300 apart end at r = (nr - 1) x dr = 2e-300, and rcut = 2 "
             "lies more than one step past their last point (nr x dr = "
             "3e-300); LAMMPS (pair_style eam/alloy) and tadah would take "
             "each table's last value for every r from 2e-300 to 2. Correct "
             "nr, dr or rcut on the grid line ('nrho drho nr dr rcut').");
  CHECK(setfl_refusal(with_grid("3 0.5 3 1.0 3.0004")) ==
        at + "the r tables do not reach the cutoff: nr = 3 points dr = 1 "
             "apart end at r = (nr - 1) x dr = 2, and rcut = 3.0004 lies "
             "more than one step past their last point (nr x dr = 3); "
             "LAMMPS (pair_style eam/alloy) and tadah would take each "
             "table's last value for every r from 2 to 3.0004. Correct nr, "
             "dr or rcut on the grid line ('nrho drho nr dr rcut').");
  CHECK(setfl_refusal(with_grid("3 0.5 2147483647 1.0 2147483647.5")) ==
        at + "rcut / dr = 2.1474836475e+09 is above 2147483647: the spline "
             "index of a distance r below rcut, r / dr + 1, which LAMMPS "
             "(pair_style eam/alloy) and tadah compute as an int, would not "
             "fit one. Correct nr, dr or rcut on the grid line ('nrho drho "
             "nr dr rcut').");

  // read: the cutoff one step past the last point, at it, before it
  for (const std::string grid :
       {"3 0.5 3 1.0 3.0", "3 0.5 3 1.0 2.0", "3 0.5 3 1.0 1.5",
        "3 0.5 3 1.0 3.0003"}) {
    INFO("grid " << grid);
    CHECK(setfl_refusal(with_grid(grid)) == "no exception");
  }
  // the grids of real potentials
  REQUIRE(10000 * 6e-4 < 6.0);
  for (const auto &[grid, nrho, nr] :
       std::vector<std::tuple<std::string, int, int>>{
           {"10000 3.00000000000000E-0002 10000 5.30000000000000E-0004 "
            "5.30000000000000E+0000", 10000, 10000},
           {"10001 0.00559521603477821424 10001 0.00101014898510148996 "
            "10.10250000000000092371", 10001, 10001},
           {"10000 2.00000000000000E-0002 10000 6.00000000000000E-0004 "
            "6.00000000000000E+0000", 10000, 10000}}) {
    INFO("grid " << grid);
    EAMSetflIO io;
    CHECK_NOTHROW(
        io.read_setfl_text(zero_setfl(grid, nrho, nr), "real", "SETFL"));
  }
}
