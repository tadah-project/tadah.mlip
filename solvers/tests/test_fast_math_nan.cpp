// SPDX-License-Identifier: LGPL-2.1-or-later
// A build with TADAH_ENABLE_FAST_MATH (cmake/TadahCompileOptions.cmake)
// compiles every source of Tadah! with -ffast-math -fno-finite-math-only.
// The case below holds in the default build and in a build with the
// option: a check with std::isfinite in the HPO library still finds a NaN
// or an infinity.
#include "catch2/catch.hpp"

#include <tadah/core/core_types.h>
#include <tadah/solvers/iter_health.h>
#include <tadah/mlip/design_matrix/column_block.h>

#include <cstdint>
#include <cstring>
#include <limits>

using tadah::core::t_type;
using tadah::solvers::compute_iter_health;
using tadah::mlip::ColumnBlock;
using tadah::mlip::ColumnLayout;

namespace {

// A value made from its bits: under -ffast-math a NaN or an infinity
// written as an expression may itself be folded.
double from_bits(std::uint64_t bits) {
  double x = 0;
  std::memcpy(&x, &bits, sizeof x);
  return x;
}

}  // namespace

/* Pins: compute_iter_health (solvers/src/iter_health.cpp), whose check is
 * `!std::isfinite(weights[c])`, reports a weight of NaN, +inf or -inf as
 * not finite, for the weights and for the block that holds it, and a
 * finite weight as finite.
 * Before the fix: passes in the default build. With iter_health.cpp
 * compiled with -ffast-math alone (GCC 13.3, -O3) it fails, 6 of 11
 * checks: std::isfinite is folded to true, and the NaN and the
 * infinities are taken for numbers. */
TEST_CASE("a build with fast math keeps NaN and infinity: a check with "
          "std::isfinite in the HPO library finds them",
          "[fast_math][nan]") {
  ColumnLayout layout;
  ColumnBlock a;
  a.descriptor_label = "D2";
  a.col_offset = 0;
  a.col_count = 2;
  ColumnBlock b;
  b.descriptor_label = "DM";
  b.col_offset = 2;
  b.col_count = 2;
  layout.blocks.push_back(a);
  layout.blocks.push_back(b);

  const double bad[] = {from_bits(UINT64_C(0x7ff8000000000000)),
                        from_bits(UINT64_C(0x7ff0000000000000)),
                        from_bits(UINT64_C(0xfff0000000000000))};
  for (const double v : bad) {
    INFO("weight " << v);
    t_type w(4);
    for (std::size_t i = 0; i < 4; ++i) w[i] = 1.0;
    w[3] = v;
    const auto rec = compute_iter_health(0, w, layout);
    CHECK(rec.weights_have_nan_inf);
    REQUIRE(rec.block_has_nan_inf.size() == 2);
    CHECK(rec.block_has_nan_inf[1]);
  }
  t_type w(4);
  for (std::size_t i = 0; i < 4; ++i) w[i] = 1.0;
  const auto rec = compute_iter_health(0, w, layout);
  CHECK_FALSE(rec.weights_have_nan_inf);
  CHECK_FALSE(rec.block_has_nan_inf[1]);
}
