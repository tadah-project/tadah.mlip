// SPDX-License-Identifier: LGPL-2.1-or-later
// A build with TADAH_ENABLE_FAST_MATH (cmake/TadahCompileOptions.cmake)
// compiles every source of Tadah! with -ffast-math -fno-finite-math-only,
// and links nothing with -ffast-math. The cases below hold in the default
// build and in a build with the option: NaN and infinity keep their
// meaning in a unit compiled with it, a NaN is refused as in the default
// build, and subnormal numbers are not flushed to zero. A check with
// std::isfinite in a library: solvers/tests/test_fast_math_nan.cpp.
#include "catch2/catch.hpp"
#include <tadah/core/context.h>

#include <cfloat>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

using tadah::core::Context;

namespace {

// A value the compiler cannot see through (read from a volatile).
double opaque(double x) {
  volatile double v = x;
  return v;
}

}  // namespace

/* Pins: this unit's std::isnan, std::isinf and std::isfinite tell NaN and
 * infinity from a number, and Context::set_component_cutoffs refuses a
 * radius of NaN, +inf and -inf with "Component spatial radii must be
 * finite and positive".
 * Before the fix: passes in the default build. With this file compiled
 * with -ffast-math alone (GCC 13.3, -O3) it fails, 5 of 10 checks:
 * std::isnan, std::isinf and std::isfinite are folded (a NaN is not a
 * NaN, an infinity is finite). */
TEST_CASE("a build with fast math keeps NaN and infinity: a NaN is refused "
          "as in the default build",
          "[fast_math][nan]") {
  const double nan = opaque(std::numeric_limits<double>::quiet_NaN());
  const double inf = opaque(std::numeric_limits<double>::infinity());

  CHECK(std::isnan(nan));
  CHECK(std::isinf(inf));
  CHECK(std::isinf(-inf));
  CHECK_FALSE(std::isfinite(nan));
  CHECK_FALSE(std::isfinite(inf));
  CHECK(std::isfinite(opaque(1.0)));

  for (const double radius : {nan, inf, -inf}) {
    INFO("radius " << radius);
    Context c;
    CHECK_THROWS_WITH(c.set_component_cutoffs({radius}),
                      "Component spatial radii must be finite and positive");
  }
  Context c;
  CHECK_NOTHROW(c.set_component_cutoffs({opaque(4.0)}));
}

/* Pins: half of the smallest normal double is a subnormal number above
 * zero: the start file that a link with -ffast-math adds (GCC's
 * crtfastmath.o, which flushes subnormal numbers to zero for the whole
 * process) is not in this program.
 * Before the fix: passes in the default build; fails, both checks, in
 * test_core linked with -ffast-math (GCC 13.3, x86-64). */
TEST_CASE("a build with fast math does not flush subnormal numbers to zero",
          "[fast_math][subnormal]") {
  const double half = opaque(DBL_MIN) / 2.0;
  CHECK(half > 0.0);
  CHECK(std::fpclassify(half) == FP_SUBNORMAL);
}
