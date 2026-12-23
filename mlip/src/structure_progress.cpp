// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/design_matrix/structure_progress.h>

#include <cmath>
#include <utility>

namespace tadah {
namespace mlip {

std::string elapsed_text(double seconds) {
  const long long total =
      seconds > 0.0 ? static_cast<long long>(std::floor(seconds)) : 0;
  const long long h = total / 3600, min = total % 3600 / 60, s = total % 60;
  std::string text;
  if (h > 0)
    text += std::to_string(h) + " h ";
  if (h > 0 || min > 0)
    text += std::to_string(min) + " min ";
  return text + std::to_string(s) + " s";
}

StructureProgress::StructureProgress(std::ostream *out, std::string what,
                                     std::size_t total, ProgressOf of)
    : out_(out), what_(std::move(what)), total_(total), of_(of),
      start_(std::chrono::steady_clock::now()) {}

std::size_t StructureProgress::tenth(std::size_t k) const {
  if (of_ == ProgressOf::structures)
    return 10 * k / total_;
  // Of comparisons: the tenths t that k(k-1) reaches of all =
  // total(total-1), 10 k(k-1) >= t all. The least k(k-1) of tenth t, t all
  // / 10 rounded up, is computed as t (all / 10) + (t (all % 10) + 9) / 10,
  // all itself at t = 10: the products 10 k(k-1) and t all would leave the
  // range of std::size_t first.
  if (k < 2)
    return 0;
  const std::size_t pairs = k * (k - 1);
  const std::size_t all = total_ * (total_ - 1);
  std::size_t t = 0;
  while (t < 10 &&
         pairs >= (t + 1) * (all / 10) + ((t + 1) * (all % 10) + 9) / 10)
    ++t;
  return t;
}

void StructureProgress::done() {
  if (!out_)
    return;
  const std::size_t k = done_.fetch_add(1) + 1;
  if (k > total_)
    return;
  // The tenth that this structure reaches, if it reaches one.
  const std::size_t reached = tenth(k);
  if (reached == tenth(k - 1))
    return;
  const double seconds = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - start_)
                             .count();
  std::lock_guard<std::mutex> lock(print_);
  if (reached <= printed_tenth_)
    return;
  printed_tenth_ = reached;
  *out_ << what_ << ": " << k << " of " << total_
        << (total_ == 1 ? " structure, " : " structures, ");
  if (of_ == ProgressOf::comparisons)
    *out_ << 10 * reached << "% of the comparisons, ";
  *out_ << elapsed_text(seconds) << std::endl;
}

}  // namespace mlip
}  // namespace tadah
