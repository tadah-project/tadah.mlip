// SPDX-License-Identifier: LGPL-2.1-or-later
// test_solver_memory.cpp
//
// The memory of the solve of OALGO 3 (SVD_EVIDENCE): beside the design
// matrix it is given, which the decomposition overwrites, it holds the
// matrix U of the decomposition, as large as the design matrix, and no
// other array of that size.
//
// The executable replaces the global operator new, to count the large
// arrays that a solve allocates: it is an executable of its own, so that no
// other test runs with it.

#define CATCH_CONFIG_MAIN
#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/models/linear_regressor.h>
#include <tadah/models/memory/models_workspace_manager.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>
#include <string>

namespace {

std::atomic<std::size_t> g_large{0};  // the size counted from; 0: none
std::atomic<int> g_count{0};

}  // namespace

void *operator new(std::size_t n) {
  const std::size_t large = g_large.load(std::memory_order_relaxed);
  if (large != 0 && n >= large)
    g_count.fetch_add(1, std::memory_order_relaxed);
  if (void *p = std::malloc(n == 0 ? 1 : n)) return p;
  throw std::bad_alloc();
}
// Not inlined: GCC warns of a free() that it sees beside an operator new.
[[gnu::noinline]] void operator delete(void *p) noexcept { std::free(p); }
[[gnu::noinline]] void operator delete(void *p, std::size_t) noexcept {
  std::free(p);
}

namespace {

using tadah::core::Context;
using tadah::core::phi_type;
using tadah::core::t_type;
using tadah::models::LinearRegressor;
using tadah::models::memory::ModelsWorkspaceManager;

constexpr std::size_t kData = 2000;
constexpr std::size_t kCols = 20;
constexpr std::size_t kRows = kData + kCols;  // with the ridge rows

/* The arrays of the size of the design matrix or larger that one
 * LinearRegressor::train of OALGO 3 with @p lambda allocates, on 2000 data
 * rows and 20 columns; @p ws is the caller's, as in a nested fit. */
int large_arrays(const std::string &lambda, ModelsWorkspaceManager &ws) {
  phi_type Phi(kRows, kCols);
  Phi.set_zero();
  t_type T(kRows), w(kCols);
  for (std::size_t i = 0; i < kRows; ++i) T[i] = 0.0;
  for (std::size_t i = 0; i < kData; ++i) {
    const double x = static_cast<double>(i);
    for (std::size_t j = 0; j < kCols; ++j) {
      Phi(i, j) = std::sin(1.0 + 0.37 * x * static_cast<double>(j + 1));
      T[i] += Phi(i, j) / static_cast<double>(j + 1);
    }
    T[i] += 0.05 * std::sin(1.7 * x + 0.3);
  }
  Context c;
  c.add("VERBOSE", 0);
  c.add("OALGO", 3);
  c.add("LAMBDA", lambda);
  g_count = 0;
  g_large = kRows * kCols * sizeof(double);
  LinearRegressor::train(c, Phi, T, w, ws);
  g_large = 0;
  REQUIRE(w[0] == Approx(1.0).epsilon(0.05));
  return g_count;
}

}  // namespace

/* Pins: a solve of OALGO 3 allocates one array of the size of the design
 * matrix, the U of its decomposition, for LAMBDA 0, a fixed LAMBDA and the
 * evidence approximation (LAMBDA -1), and as many in a second solve with
 * the same workspace manager.
 * Before the fix: 2, 2 and 3 in the first solve: the workspace of
 * Algorithm::Pseudoinverse, with a U of its own that nothing read, was
 * allocated for one short vector, and by the evidence approximation once
 * more. */
TEST_CASE("OALGO 3 allocates one array of the size of the design matrix",
          "[oalgo3][memory]") {
  for (const std::string lambda : {"0", "1e-3", "-1"}) {
    INFO("LAMBDA " << lambda);
    ModelsWorkspaceManager ws;
    CHECK(large_arrays(lambda, ws) == 1);
    CHECK(large_arrays(lambda, ws) == 1);
  }
}
