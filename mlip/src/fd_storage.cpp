// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/detail/fd_storage.h>

#include <algorithm>
#include <cstdlib>
#include <new>

namespace tadah {
namespace mlip {
namespace detail {

namespace {

/* The pool of a thread: one buffer. Trivially destructible, so a storage
 * destroyed after the thread's thread-local objects (a static object at
 * program exit) still reads them: `closed` then says the pool is gone and
 * the buffer is freed. */
thread_local double *t_data = nullptr;
thread_local std::size_t t_capacity = 0;
thread_local std::size_t t_allocations = 0;
thread_local bool t_closed = false;

/* Frees the pool's buffer when the thread ends. */
struct PoolCloser {
  ~PoolCloser() {
    std::free(t_data);
    t_data = nullptr;
    t_capacity = 0;
    t_closed = true;
  }
};
thread_local PoolCloser t_closer;

}  // namespace

FdStorage::FdStorage(std::size_t n) {
  if (n == 0) return;
  if (t_capacity >= n) {
    data_ = t_data;
    capacity_ = t_capacity;
    t_data = nullptr;
    t_capacity = 0;
  } else {
    // The pool's buffer is too small: freed, not kept beside a new one.
    std::free(t_data);
    t_data = nullptr;
    t_capacity = 0;
    data_ = static_cast<double *>(std::malloc(n * sizeof(double)));
    if (data_ == nullptr) throw std::bad_alloc();
    capacity_ = n;
    ++t_allocations;
  }
  std::fill(data_, data_ + n, 0.0);
}

FdStorage::~FdStorage() { release(); }

FdStorage::FdStorage(FdStorage &&other) noexcept
    : data_(other.data_), capacity_(other.capacity_) {
  other.data_ = nullptr;
  other.capacity_ = 0;
}

FdStorage &FdStorage::operator=(FdStorage &&other) noexcept {
  if (this != &other) {
    release();
    data_ = other.data_;
    capacity_ = other.capacity_;
    other.data_ = nullptr;
    other.capacity_ = 0;
  }
  return *this;
}

FdStorage &FdStorage::operator=(const FdStorage &other) noexcept {
  if (this != &other) release();
  return *this;
}

void FdStorage::release() noexcept {
  if (data_ == nullptr) return;
  if (!t_closed && capacity_ > t_capacity) {
    (void)&t_closer;  // constructs it, so that the thread's end frees the pool
    std::free(t_data);
    t_data = data_;
    t_capacity = capacity_;
  } else {
    std::free(data_);
  }
  data_ = nullptr;
  capacity_ = 0;
}

std::size_t FdStorage::allocations() noexcept { return t_allocations; }

}  // namespace detail
}  // namespace mlip
}  // namespace tadah
