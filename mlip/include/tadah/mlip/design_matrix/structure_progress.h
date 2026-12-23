// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_DESIGN_MATRIX_STRUCTURE_PROGRESS_H
#define TADAH_MLIP_DESIGN_MATRIX_STRUCTURE_PROGRESS_H

#include <atomic>
#include <chrono>
#include <cstddef>
#include <mutex>
#include <ostream>
#include <string>

namespace tadah {
namespace mlip {

/** The time @p seconds in whole seconds, as a progress line gives it:
 *  "35 s", "2 min 10 s", "1 h 0 min 5 s"; a time below 0 is "0 s". */
std::string elapsed_text(double seconds);

/** What the tenths of a StructureProgress are tenths of. */
enum class ProgressOf {
  /** The structures: each one an equal part of the loop. */
  structures,
  /** The comparisons of a loop that compares each structure with every
   *  structure before it, counted as the most there can be: k(k-1)/2 when
   *  k of the structures are done, of total(total-1)/2. */
  comparisons
};

/** The progress of a loop over @p total structures, printed on @p out as
 *  the loop goes (nullptr: nowhere): a line each time the structures done
 *  reach a further tenth of @p total,
 *
 *      <what>: 250 of 500 structures, 2 min 10 s
 *
 *  or, of ProgressOf::comparisons, each time the comparisons of the
 *  structures done reach a further tenth of those of @p total,
 *
 *      <what>: 7685 of 24301 structures, 10% of the comparisons, 1 min 40 s
 *
 *  (the tenth reached, a tenth that one structure passes over left out;
 *  of fewer than two structures, which have none, no line), with the time
 *  since the object was made (elapsed_text()). At most one line per tenth,
 *  the last one at @p total, each flushed. done() is safe to call from the
 *  threads of a parallel loop (parallel_for): the count is atomic, the
 *  lines are printed under a lock, and a line whose tenth a later count
 *  has printed already is left out, so the counts of the lines increase. */
class StructureProgress {
public:
  StructureProgress(std::ostream *out, std::string what, std::size_t total,
                    ProgressOf of = ProgressOf::structures);
  StructureProgress(const StructureProgress &) = delete;
  StructureProgress &operator=(const StructureProgress &) = delete;

  /** One more structure is done; a call beyond @p total prints nothing. */
  void done();

private:
  /** The tenth of the loop that @p k structures done reach, 0 to 10. */
  std::size_t tenth(std::size_t k) const;

  std::ostream *out_;
  const std::string what_;
  const std::size_t total_;
  const ProgressOf of_;
  const std::chrono::steady_clock::time_point start_;
  std::atomic<std::size_t> done_{0};
  std::mutex print_;
  std::size_t printed_tenth_ = 0;  // the tenth of the last line (print_)
};

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_DESIGN_MATRIX_STRUCTURE_PROGRESS_H
