// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef CASTEP_GEOM_READER_H
#define CASTEP_GEOM_READER_H

#include <tadah/mlip/structure.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/dataset_readers/castep_md_reader.h>

#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <stdexcept>
namespace tadah {
namespace mlip {

/**
 * @class CastepGeomReader
 * @brief A class for reading and parsing CASTEP .geom files.
 *
 * Implements data extraction and processing from geometry optimisation runs.
 * Data are converted from atomic units to common units:
 * eV for energy, Ångström for distance, eV/Å for force, and eV/Å³
 * for stress (the Cauchy stress, positive under tension). The '<-- S'
 * tensor holds the external pressure p of the run on its diagonal, which is
 * removed as (H - E)/V (E and the enthalpy H: the '<-- E' line). A frame
 * with a '<-- S' tensor but no enthalpy is stored without its stress
 * (stress priority 0), with one WARNING for the file.
 *
 * Example usage:
 * @code
 * StructureDB my_db;
 * // Using the basic constructor
 * CastepGeomReader reader1(my_db);
 * reader1.read_data("test.geom");
 * reader1.parse_data();
 * reader1.print_summary();
 * 
 * // Using the constructor with filename
 * CastepGeomReader reader2(my_db, "test.geom");
 * reader2.print_summary();
 * @endcode
 */
class CastepGeomReader : public CastepMDReader {
public:
  /**
   * @brief Constructs a CastepGeomReader with a StructureDB reference.
   * @param db Reference to a StructureDB object for storing parsed data.
   */
  CastepGeomReader(StructureDB& db);

  /**
   * @brief Constructs a CastepGeomReader and reads the specified file.
   * @param db Reference to a StructureDB object for storing parsed data.
   * @param filename Name of the .geom file to read.
   */
  CastepGeomReader(StructureDB& db, const std::string& filename);

private:

  /** A .geom frame has no velocities: its stress is the virial stress. */
  bool has_velocities() const override { return false; }

  /** The label of a frame: the file, as given, and the frame's step. */
  std::string get_label(std::string &) override;

};

} // namespace mlip
} // namespace tadah
#endif // CASTEP_GEOM_READER_H

