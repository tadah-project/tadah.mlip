// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef LAMMPS_STRUCTURE_WRITER_H
#define LAMMPS_STRUCTURE_WRITER_H

#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/structure_writers/structure_writer.h>

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <stdexcept>
namespace tadah {
namespace mlip {
/**
 * @brief Writes a structure as a LAMMPS data file (atom_style atomic).
 *
 * The box uses the general triclinic header (avec, bvec, cvec and abc
 * origin, which only LAMMPS versions with general triclinic boxes read):
 * avec, bvec and cvec are the rows of Structure::cell, and LAMMPS rotates
 * the box and the atoms into its own restricted orientation when it reads
 * the file. A left-handed cell is
 * written as (a0, a1, -a2) with "abc origin" a2: a right-handed basis of
 * the same lattice spanning the same parallelepiped, so every atom inside
 * the cell stays inside the box and each lattice direction keeps its
 * boundary flag. A singular cell is refused (std::runtime_error naming
 * the structure) before the file is opened.
 *
 * Atom type n is the n-th element of types(): every file declares all of
 * them (an element a structure lacks has no atoms), with their masses and
 * an "Atom Type Labels" section naming each type by its element symbol.
 * Without set_types() a file numbers the elements of its own structure in
 * alphabetical order.
 */
class LammpsStructureWriter : public StructureWriter {
public:
  LammpsStructureWriter(StructureDB& db);

  virtual void write_data(const std::string& filename, const size_t i) override;

  /** The index, a singular cell (coplanar or zero lattice vectors), and
   *  after set_types() an element that is not one of the types. */
  virtual void check(const size_t i) const override;

  /** Numbers the atom types 1, 2, ... in the order of @p symbols (element
   *  symbols, each once) in every file written after it. */
  void set_types(const std::vector<std::string>& symbols);

  /** The set_types() symbols (empty without it). */
  const std::vector<std::string>& types() const { return types_; }

  /** The element symbols of the structures @p indices of @p db, each once,
   *  in alphabetical order: the types that number the elements of these
   *  structures the same way in every file. */
  static std::vector<std::string> types_of(const StructureDB& db,
                                           const std::vector<size_t>& indices);

private:
  std::vector<std::string> types_;

};

} // namespace mlip
} // namespace tadah
#endif // LAMMPS_STRUCTURE_WRITER_H
