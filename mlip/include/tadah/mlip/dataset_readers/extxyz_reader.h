// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_EXTXYZ_READER_H
#define TADAH_MLIP_EXTXYZ_READER_H

#include <tadah/mlip/dataset_readers/dataset_reader.h>
#include <tadah/mlip/structure_db.h>

#include <fstream>
#include <string>

namespace tadah {
namespace mlip {

/**
 * @class ExtxyzReader
 * @brief Reads an extended XYZ file (ASE and libatoms): one structure per
 *        frame.
 *
 * A frame is an atom-count line, a comment line of `key=value` pairs (a value
 * quoted with "..." or {...}; a key without a value is true) and one line per
 * atom whose columns `Properties` gives (default `species:S:1:pos:R:3`).
 * Frames follow one another; blank lines between them are skipped.
 *
 * Read per frame, in eV and Angstrom (the file records no units):
 *  - the cell: `Lattice`, nine numbers, the vectors a, b and c;
 *  - the species and Cartesian positions: the columns `species` and `pos`;
 *  - the energy: `free_energy`, else `energy` (the free energy is the one
 *    whose gradient the forces are, as the VASP and CASTEP readers take);
 *  - the forces: the column `forces` or `force`;
 *  - the stress: `stress` (nine values, or six in Voigt order xx yy zz yz
 *    xz xy), the Cauchy stress positive under tension, stored as given; or
 *    `virial` W (nine or six values, eV), stored as -W/V. A frame with both
 *    stores the stress when the two agree within 1e-6 eV/A^3 in every entry
 *    and is refused otherwise.
 * Each name may carry the prefix REF_, DFT_ or dft_ (REF_energy, dft_virial);
 * a frame whose names come with two prefixes (energy and REF_energy) is
 * refused, naming both.
 *
 * A frame without forces is stored with zero forces and force priority 0, one
 * without a stress or virial with zero stress and stress priority 0 (one INFO
 * line per file each). A frame without an energy or without a Lattice is
 * refused; a frame whose `pbc` is not periodic in all three directions is
 * read as periodic in all three, with one WARNING per file. A malformed frame
 * is an error naming the file, the frame (1-based) and the line; a last frame
 * that the file ends inside is skipped with one WARNING.
 */
class ExtxyzReader : public DatasetReader {
public:
  /** @brief A reader that read_data() gives a file. */
  explicit ExtxyzReader(StructureDB &db);

  /** @brief A reader of the file @p filename (opened here). */
  ExtxyzReader(StructureDB &db, const std::string &filename);

  /**
   * @brief Opens the file that parse_data() reads.
   * @throws std::runtime_error if the file cannot be opened.
   */
  void read_data(const std::string &filename) override;

  /** @brief Reads the frames of the file, one at a time, and stores them. */
  void parse_data() override;

  void print_summary() const override;
  std::string get_summary() const override;

  /**
   * @brief Whether the file looks like an extended XYZ file: its first line is
   *        an atom count alone and its second holds `Lattice=` or
   *        `Properties=`.
   */
  static bool is_extxyz(const std::string &first_line,
                        const std::string &second_line);

private:
  std::ifstream file_;
  std::string filename_;
};

} // namespace mlip
} // namespace tadah

#endif // TADAH_MLIP_EXTXYZ_READER_H
