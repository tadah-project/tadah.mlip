// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_DESIGN_MATRIX_SIZE_H
#define TADAH_MLIP_DESIGN_MATRIX_SIZE_H

#include <tadah/mlip/structure_db.h>

#include <cstddef>
#include <cstdint>

namespace tadah {
namespace mlip {

/**
 * @brief The size of the design matrix of a fit, as its build allocates
 *        it: DesignMatrix::calc_mn() takes its rows from add() and
 *        rows().
 *
 * The rows are, for each structure in order, one for its energy, three
 * for each of its atoms with FORCE true and six for its stress with
 * STRESS true; then one for each column, which hold the ridge of LAMBDA
 * (zero rows without it). Each matrix holds rows() x cols numbers of
 * matrix_element_bytes bytes; a fit holds @c matrices of them: the
 * design matrix and, in a build that keeps the rows without their
 * factors (wcopy true), its copy (DesignMatrixWorkspace::allocate()).
 */
struct DesignMatrixSize {
  /** The bytes of one number of the matrix (core::phi_type). */
  static const std::size_t matrix_element_bytes;

  bool force = false;         ///< FORCE: the force rows
  bool stress = false;        ///< STRESS: the stress rows
  std::size_t cols = 0;       ///< the columns, and the ridge rows
  /** The matrices of this size that the fit holds: 1, 2 with the copy,
   *  0 for a fit that builds none. */
  std::size_t matrices = 0;
  std::size_t energies = 0;   ///< the energy rows, one for each structure
  std::size_t forces = 0;     ///< the force rows, three for each atom
  std::size_t stresses = 0;   ///< the stress rows, six for each structure

  /** Adds the rows of the structures of @p stdb. */
  void add(const StructureDB &stdb);

  /** The rows of the structures. */
  std::size_t data_rows() const { return energies + forces + stresses; }

  /** The rows of the matrix: those of the structures and the ridge. */
  std::size_t rows() const { return data_rows() + cols; }

  /** The bytes of one matrix. */
  std::uint64_t bytes() const;
};

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_DESIGN_MATRIX_SIZE_H
