// SPDX-License-Identifier: LGPL-2.1-or-later
// tadah_native_tolerance.hpp -- the comparison of exact results in a build
// whose compiler may fuse multiply-adds or compiles fast math
// (cmake/TadahCompileOptions.cmake).
//
// A compiler told it may use FMA (-march=native on a processor with it, as
// TADAH_MARCH_NATIVE gives, or a baseline such as -march=x86-64-v3 in
// CMAKE_CXX_FLAGS) may fuse a multiply and an add into one instruction,
// which rounds once where the two operations round twice. The same
// expression compiled in two places (two units, two inlined copies, a
// test's own reference) may then be fused in one and not in the other, and
// a value may differ in its last bits from a golden value that a build
// without FMA recorded. Fast math (-ffast-math, as TADAH_ENABLE_FAST_MATH
// gives with -fno-finite-math-only, or in CMAKE_CXX_FLAGS) lets the
// compiler reorder sums and contract multiplies and adds in the same way.
// A test that compares bits in the default build compares within a
// tolerance in such a build: measured in the builds it applies to, stated
// where it is used, with its reason; a tolerance that fast math needs
// beyond what FMA needs applies under fast_math only.
//
// Which build is such a build follows from what the compiler was told for
// the sources of Tadah!, as the configure found it with their flags: the
// definitions TADAH_BUILD_FMA (the compiler defines __FMA__) and
// TADAH_BUILD_FAST_MATH (TADAH_ENABLE_FAST_MATH, or fast math in
// CMAKE_CXX_FLAGS); not from this program's own flags, which may differ
// from those of the libraries it tests (a test program compiled with
// -march=native on purpose).
//
// The default build (neither) compares bit for bit, as the tests did
// before the options.
#ifndef TADAH_NATIVE_TOLERANCE_HPP
#define TADAH_NATIVE_TOLERANCE_HPP

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace tadah_test {

// The compiler may fuse multiply-adds into FMA instructions.
#ifdef TADAH_BUILD_FMA
inline constexpr bool fma_contraction = true;
#else
inline constexpr bool fma_contraction = false;
#endif

// The compiler compiles fast math.
#ifdef TADAH_BUILD_FAST_MATH
inline constexpr bool fast_math = true;
#else
inline constexpr bool fast_math = false;
#endif

// A build whose results may differ in the last bits from the default one.
inline constexpr bool inexact_build = fma_contraction || fast_math;

// Whether a zero keeps its sign: -ffast-math includes -fno-signed-zeros,
// under which the compiler may give a zero of either sign (a literal -0.0
// among them). A test of the sign of a zero holds where this is true.
inline constexpr bool signed_zeros = !fast_math;

// The distance of a and b in units in the last place: the number of
// doubles between them, across zero (+0 and -0 are 0 apart); the largest
// value when either is a NaN.
inline std::uint64_t ulp_distance(double a, double b) {
  if (std::isnan(a) || std::isnan(b))
    return std::numeric_limits<std::uint64_t>::max();
  auto ordered = [](double x) {
    std::int64_t i;
    std::memcpy(&i, &x, sizeof i);
    return i < 0 ? std::numeric_limits<std::int64_t>::min() - i : i;
  };
  const std::int64_t ia = ordered(a), ib = ordered(b);
  return ia > ib ? static_cast<std::uint64_t>(ia) - static_cast<std::uint64_t>(ib)
                 : static_cast<std::uint64_t>(ib) - static_cast<std::uint64_t>(ia);
}

// a and b are the same value: bit for bit in the default build; within
// `ulps` units in the last place in an inexact build.
inline bool same_bits(double a, double b, std::uint64_t ulps) {
  if (!inexact_build) {
    std::uint64_t ba, bb;
    std::memcpy(&ba, &a, sizeof ba);
    std::memcpy(&bb, &b, sizeof bb);
    return ba == bb;
  }
  return ulp_distance(a, b) <= ulps;
}

// a and b are the same value: a == b in the default build; in an inexact
// build within `rel` of the larger magnitude, or within `abs` (for values
// that cancel to near zero).
inline bool same_value(double a, double b, double rel, double abs = 0.0) {
  if (!inexact_build) return a == b;
  const double d = std::fabs(a - b);
  return d <= abs || d <= rel * std::fmax(std::fabs(a), std::fabs(b));
}

}  // namespace tadah_test

#endif  // TADAH_NATIVE_TOLERANCE_HPP
