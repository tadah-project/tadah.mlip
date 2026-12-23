// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/structure_writers/lammps_structure_writer.h>

#include <algorithm>
#include <cmath>
#include <set>
namespace tadah {
namespace mlip {

LammpsStructureWriter::LammpsStructureWriter(StructureDB& db) : StructureWriter(db) {}

void LammpsStructureWriter::set_types(const std::vector<std::string>& symbols) {
  types_ = symbols;
}

std::vector<std::string> LammpsStructureWriter::types_of(
    const StructureDB& db, const std::vector<size_t>& indices) {
  std::set<std::string> symbols;  // alphabetical
  for (size_t i : indices)
    for (const auto &atom : db(i)) symbols.insert(atom.symbol);
  return {symbols.begin(), symbols.end()};
}

void LammpsStructureWriter::check(const size_t i) const {
  StructureWriter::check(i);
  const Structure &st = stdb(i);
  const core::Vec3d a0 = st.cell.row(0), a1 = st.cell.row(1),
                    a2 = st.cell.row(2);
  const double det = a0 * a1.cross(a2);
  if (!(std::fabs(det) > 1e-12 * a0.norm() * a1.norm() * a2.norm())) {
    throw std::runtime_error("LAMMPS data export: structure '" + st.label +
                             "' has a singular cell (coplanar or zero "
                             "lattice vectors).");
  }
  if (types_.empty()) return;
  for (const auto &atom : st) {
    if (std::find(types_.begin(), types_.end(), atom.symbol) == types_.end())
      throw std::runtime_error("LAMMPS data export: structure '" + st.label +
                               "' has the element " + atom.symbol +
                               ", which is not one of the atom types.");
  }
}

void LammpsStructureWriter::write_data(const std::string& filename, const size_t i) {

  check(i);

  const Structure &st = stdb(i);

  // The rows of the cell are the lattice vectors. A LAMMPS general
  // triclinic box needs a right-handed, non-degenerate (avec, bvec, cvec):
  // a left-handed cell is written as (a0, a1, -a2) from origin a2, the
  // same parallelepiped (so every atom stays inside the box and each
  // lattice direction keeps its boundary flag), and a singular cell is
  // refused (check()).
  const core::Vec3d a0 = st.cell.row(0), a1 = st.cell.row(1),
                    a2 = st.cell.row(2);
  const double det = a0 * a1.cross(a2);
  const double csign = det < 0.0 ? -1.0 : 1.0;

  std::ofstream file(filename);
  if (!file.is_open()) {
    throw std::runtime_error("Could not open the file: " + filename);
  }
 
  // Atom type n is the n-th of types_, or of the structure's own elements
  // in alphabetical order without set_types().
  const std::vector<std::string> symbols =
      types_.empty() ? types_of(stdb, {i}) : types_;
  std::map<std::string, size_t> type;
  for (size_t n = 0; n < symbols.size(); ++n) type[symbols[n]] = n + 1;

  // BEGIN OF LAMMPS HEADER
  file << st.label << std::endl;
  file << std::endl;
  file << st.natoms() << " atoms" << std::endl;
  file << symbols.size() << " atom types" << std::endl;
  file << std::endl;

  // General triclinic box format. Reals are written with NUMERIC
  // significant digits (read_data parses E-notation; 18 is exact).
  std::vector<std::string> abcvec = {"avec", "bvec", "cvec"};
  for (int i=0; i<3; ++i) {
    const double f = (i == 2) ? csign : 1.0;
    put_sig(file, f * st.cell(i,0));
    put_sig(file, f * st.cell(i,1));
    put_sig(file, f * st.cell(i,2));
    file << "    " << abcvec[i];
    file << std::endl;
  }
  if (csign < 0.0) {
    put_sig(file, st.cell(2,0));
    put_sig(file, st.cell(2,1));
    put_sig(file, st.cell(2,2));
    file << "    abc origin" << std::endl;
  } else {
    file << "    0.0 0.0 0.0 abc origin" << std::endl;
  }
  // END LAMMPS HEADER

  // BEGIN LAMMPS BODY
  // The labels let LAMMPS check the types (pair_coeff, labelmap).
  file << std::endl;
  file << "Atom Type Labels" << std::endl;
  file << std::endl;
  for (size_t n = 0; n < symbols.size(); ++n) {
    file << n + 1 << " " << symbols[n] << std::endl;
  }

  file << std::endl;
  file << "Masses" << std::endl;
  file << std::endl;
  for (size_t n = 0; n < symbols.size(); ++n) {
    file << n + 1 << " ";
    put_sig(file, tadah::core::PeriodicTable::get_mass(symbols[n]), false);
    file << "    # " << symbols[n] << std::endl;
  }

  file << std::endl;
  file << "Atoms # atomic" << std::endl;
  file << std::endl;
  // atomic: atom-ID [int, 1-Natoms]    atom-type [int, 1-Ntype]    x y z

  size_t idx=1;
  for (const auto &atom : st) {
    file << std::right << std::setw(w) << idx;
    file << std::right << std::setw(w) << type[atom.symbol];
    put_sig(file, atom.position(0));
    put_sig(file, atom.position(1));
    put_sig(file, atom.position(2));
    file << std::endl;
    idx++;
  }
  // END LAMMPS BODY
  
  file.close();
  // A write can fail after the file opened (a full disk).
  if (file.fail()) throw std::runtime_error("Could not write the file: " + filename);
}
} // namespace mlip
} // namespace tadah
