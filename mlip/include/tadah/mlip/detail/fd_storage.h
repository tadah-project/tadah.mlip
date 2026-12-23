// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_DETAIL_FD_STORAGE_H
#define TADAH_MLIP_DETAIL_FD_STORAGE_H

#include <cstddef>

namespace tadah {
namespace mlip {
namespace detail {

/* The values of the force descriptors of one structure (StDescriptors::fd),
 * in one buffer, which its fd_type objects view.
 *
 * The buffer comes from a pool of the thread that constructs the storage
 * and goes back to the pool of the thread that destroys it. Each thread's
 * pool keeps one buffer, the largest given back to it, and frees the
 * others; so a loop that computes the descriptors of one structure after
 * another on a thread, as the design matrix of every evaluation of a
 * nested fit does, allocates only when a structure needs more than every
 * one before it. A pool holds no more than the largest storage of its
 * thread did, and frees it when the thread ends.
 *
 * Moving a storage moves its buffer (views of it stay valid); a copy
 * holds none (the fd_type copies of a StDescriptors copy own their
 * values). */
class FdStorage {
 public:
  FdStorage() noexcept = default;
  /* A buffer of at least @p n values, the first n set to 0. */
  explicit FdStorage(std::size_t n);
  ~FdStorage();
  FdStorage(FdStorage &&other) noexcept;
  FdStorage &operator=(FdStorage &&other) noexcept;
  FdStorage(const FdStorage &) noexcept {}
  FdStorage &operator=(const FdStorage &other) noexcept;

  double *data() noexcept { return data_; }
  const double *data() const noexcept { return data_; }
  std::size_t capacity() const noexcept { return capacity_; }

  /* The buffers the calling thread has allocated so far (for tests). */
  static std::size_t allocations() noexcept;

 private:
  void release() noexcept;
  double *data_ = nullptr;
  std::size_t capacity_ = 0;
};

}  // namespace detail
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_DETAIL_FD_STORAGE_H
