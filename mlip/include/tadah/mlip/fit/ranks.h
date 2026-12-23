// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_RANKS_H
#define TADAH_MLIP_FIT_RANKS_H

#include <functional>

namespace tadah {
namespace mlip {
namespace fit {

/**
 * @brief The MPI ranks the program runs on: how many, and which one this
 *        process is.
 */
struct Ranks {
  int size = 1;  ///< the number of ranks, at least 1
  int rank = 0;  ///< the rank of this process, from 0 to size - 1
};

/**
 * @brief Gives the ranks of the program.
 *
 * MLIP links no MPI: the application, which may, sets the hook
 * (set_rank_hook); tadah sets one built on the optional module's MPI
 * functions.
 */
using RankHook = std::function<Ranks()>;

/**
 * @brief Sets the hook that program_ranks() asks, replacing an earlier
 *        one; an empty function removes it.
 */
void set_rank_hook(RankHook hook);

/**
 * @brief The ranks of the program: the hook's answer, or one rank (size 1,
 *        rank 0) when no hook is set.
 */
Ranks program_ranks();

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_RANKS_H
