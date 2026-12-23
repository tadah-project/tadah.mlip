// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/design_matrix/design_matrix_size.h>

#include <tadah/core/core_types.h>

#include <type_traits>
#include <utility>

namespace tadah {
namespace mlip {

const std::size_t DesignMatrixSize::matrix_element_bytes = sizeof(
    std::remove_reference_t<decltype(std::declval<core::phi_type &>()(0, 0))>);

void DesignMatrixSize::add(const StructureDB &stdb) {
  for (std::size_t s = 0; s < stdb.size(); ++s) {
    ++energies;
    if (force) forces += 3 * stdb(s).natoms();
    if (stress) stresses += 6;
  }
}

std::uint64_t DesignMatrixSize::bytes() const {
  return static_cast<std::uint64_t>(rows()) * cols * matrix_element_bytes;
}

}  // namespace mlip
}  // namespace tadah
