// SPDX-License-Identifier: LGPL-2.1-or-later
// test_lammps_writer_cell.cpp
//
// `tadah data write -f lammps` (LammpsStructureWriter) writes a LAMMPS
// general-triclinic data file: the edge vectors A, B, C ("avec", "bvec",
// "cvec") are the rows a0, a1, a2 of Structure::cell, and the atoms keep
// their Cartesian positions. LAMMPS refuses edge vectors with
// (A x B) . C <= 0 ("must be right-handed", "co-planar"), so:
//   - a right-handed cell is written row by row, in order;
//   - a left-handed cell (valid in Tadah, e.g. read from CASTEP) is written
//     as avec = a0, bvec = a1, cvec = -a2 with "abc origin" a2: the same
//     lattice and the same parallelepiped, right-handed, so the atoms stay
//     inside the box and each lattice direction keeps its boundary flag;
//   - a singular cell (zero or co-planar rows) is refused with
//     std::runtime_error naming the structure, before any file is written.
// The only other LAMMPS export test (test_dataset_precision.cpp) uses a
// diagonal cell, on which a transposed cell cannot be seen.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/element.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/atom.h>
#include <tadah/mlip/engines/data_write_engine.h>
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/structure_writers/lammps_structure_writer.h>
#include <tadah/mlip/task.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

using tadah::core::Element;
using tadah::core::Matrix3d;
using tadah::core::PeriodicTable;
using tadah::core::Vec3d;
using tadah::mlip::Atom;
using tadah::mlip::LammpsStructureWriter;
using tadah::mlip::Structure;
using tadah::mlip::StructureDB;
namespace fs = std::filesystem;

struct LammpsCellTempDir {
  fs::path dir;
  LammpsCellTempDir() {
    static int counter = 0;
    dir = fs::temp_directory_path() /
          ("tadah_lmpcell_" + std::to_string(::getpid()) + "_" +
           std::to_string(counter++));
    fs::create_directories(dir);
  }
  ~LammpsCellTempDir() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  std::string path(const std::string &name) const {
    return (dir / name).string();
  }
};

// What a general-triclinic LAMMPS data file says: the three edge vectors
// by keyword, whether the "abc origin" line is present, and the atoms.
struct LammpsBox {
  std::map<std::string, Vec3d> edge;  // "avec", "bvec", "cvec"
  std::map<std::string, int> edge_count;
  int origin_lines = 0;
  Vec3d origin;
  std::vector<Vec3d> atoms;
};

LammpsBox parse_lammps_data(const std::string &file) {
  LammpsBox box;
  std::ifstream in(file);
  REQUIRE(in.good());
  std::string line;
  bool in_atoms = false;
  while (std::getline(in, line)) {
    if (line.rfind("Atoms", 0) == 0) { in_atoms = true; continue; }
    std::istringstream ls(line);
    if (in_atoms) {
      double id, type, x, y, z;
      if (ls >> id >> type >> x >> y >> z) box.atoms.emplace_back(x, y, z);
      continue;
    }
    double x, y, z;
    std::string tag, tag2;
    if (!(ls >> x >> y >> z >> tag)) continue;
    if (tag == "avec" || tag == "bvec" || tag == "cvec") {
      box.edge[tag] = Vec3d(x, y, z);
      box.edge_count[tag]++;
    } else if (tag == "abc" && (ls >> tag2) && tag2 == "origin") {
      box.origin_lines++;
      box.origin = Vec3d(x, y, z);
    }
  }
  return box;
}

// Writes structure 0 of a one-structure database at 18 digits and parses it.
LammpsBox write_and_parse(const Structure &st, const LammpsCellTempDir &tmp,
                          const std::string &name) {
  StructureDB db;
  db.add(st);
  LammpsStructureWriter w(db);
  w.set_precision(18);
  const std::string file = tmp.path(name);
  w.write_data(file, 0);
  return parse_lammps_data(file);
}

double triple(const Vec3d &a, const Vec3d &b, const Vec3d &c) {
  return a * b.cross(c);
}

// Every atom lies in the written box: r - origin = u A + v B + w C with
// u, v, w in [0, 1] (LAMMPS loses an atom outside a non-periodic side).
void check_atoms_in_box(const LammpsBox &box) {
  const Vec3d A = box.edge.at("avec"), B = box.edge.at("bvec"),
              C = box.edge.at("cvec");
  const double V = triple(A, B, C);
  for (std::size_t n = 0; n < box.atoms.size(); ++n) {
    const Vec3d d = box.atoms[n] - box.origin;
    const double u = triple(d, B, C) / V, v = triple(A, d, C) / V,
                 w = triple(A, B, d) / V;
    INFO("atom " << n << " box fractions " << u << " " << v << " " << w);
    CHECK(u >= -1e-12);
    CHECK(u <= 1.0 + 1e-12);
    CHECK(v >= -1e-12);
    CHECK(v <= 1.0 + 1e-12);
    CHECK(w >= -1e-12);
    CHECK(w <= 1.0 + 1e-12);
  }
}

void check_vec(const Vec3d &got, const Vec3d &want) {
  for (int k = 0; k < 3; ++k) {
    INFO("component " << k);
    CHECK(got[k] == Approx(want[k]).margin(1e-14));
  }
}

// Two Ta atoms at fractional (0.1, 0.2, 0.3) and (0.6, 0.7, 0.4) of `cell`.
Structure two_atoms(const std::string &label, const Matrix3d &cell) {
  Structure st;
  st.label = label;
  st.cell = cell;
  const double f[2][3] = {{0.1, 0.2, 0.3}, {0.6, 0.7, 0.4}};
  for (const auto &fi : f) {
    Vec3d r;
    for (int k = 0; k < 3; ++k)
      r[k] = fi[0] * cell(0, k) + fi[1] * cell(1, k) + fi[2] * cell(2, k);
    st.add_atom(Atom(Element("Ta"), r[0], r[1], r[2], 0.0, 0.0, 0.0));
  }
  return st;
}

}  // namespace

TEST_CASE("LAMMPS data export writes a sheared cell's rows as avec, bvec, "
          "cvec in order",
          "[lammps_writer][cell_convention]") {
  // Right-handed cells: edge vector k is row k of the cell, exactly, and
  // the Cartesian positions are written unchanged.
  PeriodicTable::initialize();
  LammpsCellTempDir tmp;
  Matrix3d sheared;  // a0 = (2.5,0,0), a1 = (0.5,2,0), a2 = (0,0,3); det 15
  sheared.load(2.5, 0.0, 0.0,
               0.5, 2.0, 0.0,
               0.0, 0.0, 3.0);
  Matrix3d triclinic;  // every entry non-zero, det 70.61
  triclinic.load(4.2, 0.3, -0.2,
                 1.3, 3.9, 0.4,
                 -0.9, 1.1, 4.6);
  for (const auto &cell : {sheared, triclinic}) {
    const Structure st = two_atoms("right-handed", cell);
    const LammpsBox box = write_and_parse(st, tmp, "right.lmp");
    for (const char *tag : {"avec", "bvec", "cvec"}) {
      INFO(tag);
      REQUIRE(box.edge_count.count(tag) == 1);
      CHECK(box.edge_count.at(tag) == 1);
    }
    CHECK(box.origin_lines == 1);
    check_vec(box.origin, Vec3d(0.0, 0.0, 0.0));
    check_vec(box.edge.at("avec"), Vec3d(cell(0, 0), cell(0, 1), cell(0, 2)));
    check_vec(box.edge.at("bvec"), Vec3d(cell(1, 0), cell(1, 1), cell(1, 2)));
    check_vec(box.edge.at("cvec"), Vec3d(cell(2, 0), cell(2, 1), cell(2, 2)));
    REQUIRE(box.atoms.size() == 2);
    for (std::size_t n = 0; n < 2; ++n) check_vec(box.atoms[n], st(n).position);
    check_atoms_in_box(box);
  }
  // Hand values of the sheared rows: a transposed cell would give
  // avec = (2.5, 0.5, 0) and bvec = (0, 2, 0).
  const LammpsBox box = write_and_parse(two_atoms("sheared", sheared), tmp,
                                        "sheared.lmp");
  check_vec(box.edge.at("avec"), Vec3d(2.5, 0.0, 0.0));
  check_vec(box.edge.at("bvec"), Vec3d(0.5, 2.0, 0.0));
  check_vec(box.edge.at("cvec"), Vec3d(0.0, 0.0, 3.0));
}

TEST_CASE("LAMMPS data export writes a left-handed cell as avec, bvec, "
          "-cvec from origin a2",
          "[lammps_writer][cell_handedness]") {
  // Left-handed rows are a valid Tadah cell but LAMMPS rejects them. The
  // export writes a0, a1, -a2 with "abc origin" a2: the same lattice and
  // the same parallelepiped, now right-handed, with the same volume, the
  // atoms at the same Cartesian positions and inside the box. With origin 0
  // an atom at fractional f2 of the cell sat at -f2 along the written C,
  // outside the box: LAMMPS wraps it only if that direction is periodic
  // and loses it under a non-periodic boundary ("Did not assign all atoms
  // correctly").
  PeriodicTable::initialize();
  LammpsCellTempDir tmp;
  const double s = 4.9343;
  Matrix3d md_stress;  // the md_stress.castep rows, det = -2 s^3
  md_stress.load(s, s, 0.0,
                 s, 0.0, s,
                 0.0, s, s);
  Matrix3d swapped;  // the triclinic cell above with rows 1, 2 swapped
  swapped.load(4.2, 0.3, -0.2,
               -0.9, 1.1, 4.6,
               1.3, 3.9, 0.4);
  for (const auto &cell : {md_stress, swapped}) {
    const Vec3d a0(cell(0, 0), cell(0, 1), cell(0, 2));
    const Vec3d a1(cell(1, 0), cell(1, 1), cell(1, 2));
    const Vec3d a2(cell(2, 0), cell(2, 1), cell(2, 2));
    REQUIRE(triple(a0, a1, a2) < 0.0);
    const Structure st = two_atoms("left-handed", cell);
    const LammpsBox box = write_and_parse(st, tmp, "left.lmp");
    REQUIRE(box.edge.size() == 3);
    check_vec(box.edge.at("avec"), a0);
    check_vec(box.edge.at("bvec"), a1);
    check_vec(box.edge.at("cvec"), -a2);
    check_vec(box.origin, a2);
    const double t = triple(box.edge.at("avec"), box.edge.at("bvec"),
                            box.edge.at("cvec"));
    CHECK(t > 0.0);
    CHECK(t == Approx(-triple(a0, a1, a2)));
    REQUIRE(box.atoms.size() == 2);
    for (std::size_t n = 0; n < 2; ++n) check_vec(box.atoms[n], st(n).position);
    check_atoms_in_box(box);
  }
}

TEST_CASE("LAMMPS data export refuses a singular cell",
          "[lammps_writer][cell_handedness]") {
  // A zero cell (a non-periodic structure) or co-planar rows cannot be a
  // LAMMPS box. The writer throws std::runtime_error naming the structure
  // and writes no file (it used to write a data file LAMMPS rejects).
  PeriodicTable::initialize();
  LammpsCellTempDir tmp;
  Matrix3d coplanar;  // a2 = a0 + a1
  coplanar.load(3.0, 0.0, 0.0,
                0.0, 3.0, 0.0,
                3.0, 3.0, 0.0);
  struct Case { const char *label; Matrix3d cell; };
  for (const Case &c : {Case{"zero-cell", Matrix3d()},
                        Case{"coplanar-cell", coplanar}}) {
    INFO(c.label);
    Structure st;
    st.label = c.label;
    st.cell = c.cell;
    st.add_atom(Atom(Element("Ta"), 0.5, 0.5, 0.5, 0.0, 0.0, 0.0));
    StructureDB db;
    db.add(st);
    LammpsStructureWriter w(db);
    const std::string file = tmp.path(std::string(c.label) + ".lmp");
    CHECK_THROWS_AS(w.write_data(file, 0), std::runtime_error);
    CHECK_THROWS_WITH(w.write_data(file, 0), Catch::Contains(c.label));
    CHECK_FALSE(fs::exists(file));
  }
}

namespace {

// The atom types of a LAMMPS data file: the "atom types" count, the
// "Atom Type Labels" section (type -> label), the Masses section (type ->
// mass) and the type of every atom, in order.
struct LammpsTypes {
  int ntypes = -1;
  std::map<int, std::string> label;
  std::map<int, double> mass;
  std::vector<int> atom_type;
};

LammpsTypes parse_lammps_types(const std::string &file) {
  LammpsTypes t;
  std::ifstream in(file);
  REQUIRE(in.good());
  std::string line, section;
  while (std::getline(in, line)) {
    if (line == "Atom Type Labels" || line == "Masses" ||
        line.rfind("Atoms", 0) == 0) {
      section = line.substr(0, 5) == "Atoms" ? "Atoms" : line;
      continue;
    }
    std::istringstream ls(line);
    int n;
    if (section.empty()) {
      std::string w1, w2;
      if (ls >> n >> w1 >> w2 && w1 == "atom" && w2 == "types") t.ntypes = n;
      continue;
    }
    if (!(ls >> n)) continue;
    if (section == "Atom Type Labels") {
      ls >> t.label[n];
    } else if (section == "Masses") {
      ls >> t.mass[n];
    } else {
      int type;
      if (ls >> type) t.atom_type.push_back(type);
    }
  }
  return t;
}

Structure cubic(const std::string &label,
                const std::vector<std::string> &symbols) {
  Structure st;
  st.label = label;
  st.cell.load(6.0, 0.0, 0.0, 0.0, 6.0, 0.0, 0.0, 0.0, 6.0);
  double x = 0.5;
  for (const auto &s : symbols) {
    st.add_atom(Atom(Element(s), x, x, x, 0.0, 0.0, 0.0));
    x += 1.0;
  }
  return st;
}

}  // namespace

TEST_CASE("tadah data write -f lammps numbers the atom types the same way "
          "in every file, names them and prints the numbering",
          "[lammps_writer][atom_types]") {
  // Three structures whose elements first appear in different orders, and
  // one without Nb. Every file numbers Nb 1 and Ta 2 (alphabetical over
  // the structures written) and labels them; the numbering in the order
  // of first appearance swapped them between files.
  PeriodicTable::initialize();
  LammpsCellTempDir tmp;
  const std::vector<std::vector<std::string>> elements = {
      {"Ta", "Nb", "Ta"}, {"Nb", "Ta"}, {"Ta", "Ta"}};
  const std::string db_file = tmp.path("db.tadah");
  {
    StructureDB db;
    for (std::size_t k = 0; k < elements.size(); ++k)
      db.add(cubic("S" + std::to_string(k + 1), elements[k]));
    db.dump_to_file(db_file, /*append=*/false, 18);
  }
  tadah::core::Context c;
  c.add("DBFILE", db_file);
  c.add("INDEX", "1-3");
  for (std::size_t k = 0; k < elements.size(); ++k)
    c.add("OUTFILE", tmp.path("s" + std::to_string(k + 1) + ".data"));
  c.add("FORMAT", "lammps");
  std::ostringstream captured;
  std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
  try {
    tadah::mlip::Task task("data.write", c);
    tadah::mlip::engines::DataWriteEngine engine;
    engine.run(task);
  } catch (...) {
    std::cout.rdbuf(old_buf);
    throw;
  }
  std::cout.rdbuf(old_buf);
  CHECK(captured.str().find("Atom types of the LAMMPS data files: 1 Nb, "
                            "2 Ta\n") != std::string::npos);

  const std::map<std::string, int> want = {{"Nb", 1}, {"Ta", 2}};
  for (std::size_t k = 0; k < elements.size(); ++k) {
    INFO("structure S" << k + 1);
    const LammpsTypes t =
        parse_lammps_types(tmp.path("s" + std::to_string(k + 1) + ".data"));
    CHECK(t.ntypes == 2);
    CHECK(t.label == std::map<int, std::string>{{1, "Nb"}, {2, "Ta"}});
    REQUIRE(t.mass.size() == 2);
    CHECK(t.mass.at(1) == PeriodicTable::get_mass(Element("Nb")));
    CHECK(t.mass.at(2) == PeriodicTable::get_mass(Element("Ta")));
    REQUIRE(t.atom_type.size() == elements[k].size());
    for (std::size_t a = 0; a < elements[k].size(); ++a) {
      INFO("atom " << a + 1 << " " << elements[k][a]);
      CHECK(t.atom_type[a] == want.at(elements[k][a]));
    }
  }
}

TEST_CASE("LAMMPS data export: the set types number every file, and a "
          "structure with another element is refused",
          "[lammps_writer][atom_types]") {
  PeriodicTable::initialize();
  LammpsCellTempDir tmp;
  StructureDB db;
  db.add(cubic("NbTa", {"Ta", "Nb"}));
  db.add(cubic("TaW", {"W", "Ta"}));
  CHECK(LammpsStructureWriter::types_of(db, {0, 1}) ==
        std::vector<std::string>{"Nb", "Ta", "W"});
  LammpsStructureWriter w(db);
  // Without set_types(): the structure's own elements, alphabetically.
  const LammpsTypes own = [&] {
    w.write_data(tmp.path("own.data"), 0);
    return parse_lammps_types(tmp.path("own.data"));
  }();
  CHECK(own.label == std::map<int, std::string>{{1, "Nb"}, {2, "Ta"}});
  CHECK(own.atom_type == std::vector<int>{2, 1});

  w.set_types({"Ta", "W"});
  w.write_data(tmp.path("set.data"), 1);
  const LammpsTypes set = parse_lammps_types(tmp.path("set.data"));
  CHECK(set.label == std::map<int, std::string>{{1, "Ta"}, {2, "W"}});
  CHECK(set.atom_type == std::vector<int>{2, 1});
  CHECK_THROWS_WITH(w.check(0), Catch::Contains("'NbTa'") &&
                                    Catch::Contains("element Nb"));
  CHECK_THROWS_AS(w.write_data(tmp.path("refused.data"), 0),
                  std::runtime_error);
  CHECK_FALSE(fs::exists(tmp.path("refused.data")));
}
