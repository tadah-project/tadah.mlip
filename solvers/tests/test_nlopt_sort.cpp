// SPDX-License-Identifier: LGPL-2.1-or-later
/* The sort NLopt calls is NLopt's own, whatever the C library's qsort_r
 * does. Sbplx, ISRES, ESCH and the DIRECT variants of NLopt take their next
 * step from the order a sort leaves, and neither C nor POSIX fixes the order
 * of elements that compare equal for the C library's qsort_r: glibc's leaves
 * them in their input order, musl's (a smoothsort) does not. HPO therefore
 * builds NLopt so that it sorts with its own sort, qsort_r_fallback
 * (CMakeLists.txt of HPO: HAVE_QSORT_R stays undefined in NLopt), which
 * gives one order with every C library, so a search of tadah hpo ends on the
 * same result with each. */
#include "catch2/catch.hpp"
#include "other_c_library.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

#include <stdlib.h>  // qsort_r (Linux)

// The sort of NLopt's Sbplx and the sort of NLopt's own that it calls in
// this build (src/util/qsort_r.c of NLopt). No public header of NLopt
// declares them.
extern "C" void nlopt_qsort_r(void *base, std::size_t count, std::size_t size,
                              void *thunk,
                              int (*compare)(void *, const void *,
                                             const void *));
extern "C" void qsort_r_fallback(void *base, std::size_t count,
                                 std::size_t size, void *thunk,
                                 int (*compare)(void *, const void *,
                                                const void *));

namespace {

// Sbplx sorts its coordinates by the size of their last step, largest
// first, and takes its subspaces from that order; coordinates of equal step
// are common, so another order of the equal ones gives another search.
int by_decreasing_key(void *keys, const void *a, const void *b) {
  const int ka = static_cast<const int *>(keys)[*static_cast<const int *>(a)];
  const int kb = static_cast<const int *>(keys)[*static_cast<const int *>(b)];
  return ka > kb ? -1 : (ka < kb ? 1 : 0);
}

// How many of 1800 index arrays of 2 to 10 elements with few distinct keys,
// sorted as Sbplx sorts, the sort NLopt calls (nlopt_qsort_r) leaves in
// another order than NLopt's own sort (qsort_r_fallback).
int arrays_not_sorted_as_by_nlopts_own_sort() {
  std::uint64_t s = 88172645463325252ull;  // xorshift64
  int differing = 0;
  for (int n = 2; n <= 10; ++n) {
    for (int rep = 0; rep < 200; ++rep) {
      int keys[10], p[10], q[10];
      for (int i = 0; i < n; ++i) {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        keys[i] = static_cast<int>(s % 3);
        p[i] = q[i] = i;
      }
      nlopt_qsort_r(p, static_cast<std::size_t>(n), sizeof(int), keys,
                    by_decreasing_key);
      qsort_r_fallback(q, static_cast<std::size_t>(n), sizeof(int), keys,
                       by_decreasing_key);
      if (!std::equal(p, p + n, q)) ++differing;
    }
  }
  return differing;
}

#if defined(__linux__)
int all_equal(const void *, const void *, void *) { return 0; }

// The order in which the qsort_r this process gets from the C library
// leaves four elements that compare equal ("0123": their input order).
std::string c_library_order_of_equal_elements() {
  int p[4] = {0, 1, 2, 3};
  ::qsort_r(p, 4, sizeof(int), all_equal, nullptr);
  std::string order;
  for (int i : p) order += static_cast<char>('0' + i);
  return order;
}
#endif

}  // namespace

/* Pins: the sort NLopt calls leaves every one of 1800 small index arrays in
 * the order of NLopt's own sort. The CTest entries solvers_nlopt_sort_keep_order
 * and solvers_nlopt_sort_other_order run the case with a qsort_r that keeps
 * equal elements in their input order and with one that reverses them
 * (other_c_library.c); under them the case checks first that the stand-in
 * is loaded and is the qsort_r this process gets.
 * Before the fix: fails ("778 == 0" with glibc 2.43 and in the entry that
 * keeps the input order, "1613 == 0" in the entry that reverses it): NLopt
 * called the C library's qsort_r, and the order of equal elements was the
 * library's. */
TEST_CASE("NLopt sorts with its own sort, not the C library's",
          "[nlopt][sort]") {
#if defined(__linux__)
  if (other_c_library("sort_keep")) {
    REQUIRE(other_c_library_loaded());
    REQUIRE(c_library_order_of_equal_elements() == "0123");
  }
  if (other_c_library("sort_other")) {
    REQUIRE(other_c_library_loaded());
    REQUIRE(c_library_order_of_equal_elements() == "3210");
  }
#endif
  REQUIRE(arrays_not_sorted_as_by_nlopts_own_sort() == 0);
}
