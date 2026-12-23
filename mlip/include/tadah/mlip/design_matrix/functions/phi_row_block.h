// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_PHI_ROW_BLOCK_H
#define TADAH_MLIP_PHI_ROW_BLOCK_H

#include <tadah/core/core_types.h>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace tadah {
namespace mlip {

/** \brief A few rows of the design matrix, accumulated apart from it.
 *
 *  The design matrix is stored by columns, its leading dimension the row
 *  count. Entries of one row lie rows*8 bytes apart; when the row count is
 *  a multiple of 512 they lie a multiple of 4 KiB apart and map to one set
 *  of the L1 data cache. Adding a neighbour pair's contribution to every
 *  column of a row then evicts the lines the next pair needs: the
 *  assembly of force and stress rows ran 4 to 20 times slower.
 *
 *  A calc_phi_*_row(s) function adds its contributions here instead,
 *  where a row is contiguous, and add_to() adds each entry to the design
 *  matrix once, column by column. The design matrix keeps its layout, so
 *  no reader of it changes. An entry becomes its starting value plus the
 *  sum of the contributions, summed in the order of the direct additions;
 *  the assembly starts from zero. */
class PhiRowBlock {
public:
  PhiRowBlock(std::size_t nrows, std::size_t ncols)
      : nrows_(nrows), ncols_(ncols), buf_(nrows * ncols, 0.0) {}

  double &operator()(std::size_t k, std::size_t d) {
    return buf_[k * ncols_ + d];
  }

  /** Add row k to row `row + k` of Phi, for every k, and zero the block. */
  void add_to(tadah::core::phi_type &Phi, std::size_t row) {
    for (std::size_t d = 0; d < ncols_; ++d)
      for (std::size_t k = 0; k < nrows_; ++k)
        Phi(row + k, d) += buf_[k * ncols_ + d];
    std::fill(buf_.begin(), buf_.end(), 0.0);
  }

private:
  std::size_t nrows_;
  std::size_t ncols_;
  std::vector<double> buf_;
};

} // namespace mlip
} // namespace tadah
#endif
