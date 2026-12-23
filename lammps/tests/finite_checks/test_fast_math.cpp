// SPDX-License-Identifier: LGPL-2.1-or-later
// Compiled with -ffast-math, as a LAMMPS build may compile the pair style,
// together with a copy of models/src/embed_kernel.cpp (lammps/tests/
// CMakeLists.txt): the checks below run as they run in such a pair style.
#include "catch2/catch.hpp"
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/finite.h>
#include <tadah/core/maths.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/descriptors/dm/embed_kernel.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/tadah.lammps/eam_collapse.h>
#include <tadah/tadah.lammps/radial_table.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

#if !defined(__FINITE_MATH_ONLY__) || __FINITE_MATH_ONLY__ != 1
#error "this test is compiled with -ffast-math (finite math only)"
#endif

using namespace tadah::core;
using namespace tadah::models;

namespace {
// The values are made from their bits: under -ffast-math a NaN or an
// infinity written as an expression may itself be folded.
double from_bits(std::uint64_t bits) {
  double x = 0;
  std::memcpy(&x, &bits, sizeof x);
  return x;
}
const double kNaN = from_bits(UINT64_C(0x7ff8000000000000));
const double kNegNaN = from_bits(UINT64_C(0xfff8000000000001));
const double kInf = from_bits(UINT64_C(0x7ff0000000000000));
const double kNegInf = from_bits(UINT64_C(0xfff0000000000000));

// f(r) = (r - 5)^3 and its derivative, but NaN where r is in (from, to). The
// bits are read at run time, so that the compiler cannot see a NaN.
volatile std::uint64_t nan_bits = UINT64_C(0x7ff8000000000000);
struct NaNBetween {
  double from, to;
  void operator()(double r, double &v, double &d) const {
    v = (r - 5.0) * (r - 5.0) * (r - 5.0);
    d = 3.0 * (r - 5.0) * (r - 5.0);
    if (r > from && r < to) {
      const std::uint64_t bits = nan_bits;
      std::memcpy(&v, &bits, sizeof v);
      std::memcpy(&d, &bits, sizeof d);
    }
  }
};

// A DM_Embed descriptor (Blip5 density, Gaussian embedding), as in
// models/tests/test_dm_embed.cpp.
EmbedSpec embed_spec() {
  PeriodicTable::initialize();
  std::istringstream in(
      "VERBOSE 0\nINIT2B false\nINITMB true\nATOM Ta\n"
      "MODEL M_BLR BF_Linear\nDESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\n"
      "DENSITY\nBASIS Blip5\nFORM NONNEG\nCENTRES 1 2\nETA 2 2\n"
      "AMPLITUDES 0.4 0.2\nCUTOFF\nTYPE Cut_Poly\nRADIUS 6\nENDCUTOFF\n"
      "ENDDENSITY\nEMBEDDING\nBASIS Gaussian\nCENTRES 0 0.5 1\nETA 2 2 2\n"
      "REFERENCE ZERO\nENVELOPE\nTYPE OFF\nENDENVELOPE\nENDEMBEDDING\n"
      "ENDDESCRIPTOR\n");
  return embed_specs(CoreUserConfigParser().parse(in)).at(0);
}
}  // namespace

TEST_CASE("Under -ffast-math is_finite refuses NaN and the infinities",
          "[fast-math]") {
  REQUIRE_FALSE(is_finite(kNaN));
  REQUIRE_FALSE(is_finite(kNegNaN));
  REQUIRE_FALSE(is_finite(kInf));
  REQUIRE_FALSE(is_finite(kNegInf));
  REQUIRE(is_finite(0.0));
  REQUIRE(is_finite(-0.0));
  REQUIRE(is_finite(std::numeric_limits<double>::max()));
  REQUIRE(is_finite(-std::numeric_limits<double>::max()));
  REQUIRE(is_finite(std::numeric_limits<double>::denorm_min()));
}

// Pins: the inverse of a cell refuses a determinant that is not finite.
// With Clang 21 before the bits of is_finite were hidden from the compiler:
// fails, no exception, as the test above does there.
TEST_CASE("Under -ffast-math the inverse of a matrix refuses a determinant "
          "that is not finite", "[fast-math]") {
  for (const double x : {kNaN, kInf}) {
    Matrix3d m;
    m.set_zero();
    m(0, 0) = x;
    m(1, 1) = m(2, 2) = 1.0;
    REQUIRE_THROWS_AS(m.inverse(), std::domain_error);
  }
}

// Pins: the embedding of DM_Embed, which the pair style evaluates at each
// atom in every step, refuses a total density that is NaN or infinite.
// Before the fix: fails; its check was !std::isfinite(q), which GCC folds
// to false under -ffast-math, so the NaN went on into the energy.
TEST_CASE("Under -ffast-math DM_Embed refuses a total density that is not "
          "finite", "[fast-math]") {
  const EmbedEvaluator e(embed_spec());
  t_type weights(3);
  for (std::size_t m = 0; m < 3; ++m) weights(m) = m + 1.0;
  double v = 0, d = 0;
  REQUIRE_NOTHROW(e.embedding(0, 0.25));
  REQUIRE_NOTHROW(e.embedding_sum(weights, 0, 0.25, v, d));
  for (const double q : {kNaN, kNegNaN, kInf, kNegInf}) {
    CAPTURE(q);
    REQUIRE_THROWS_WITH(e.embedding(0, q),
                        "DM_Embed: total density must be finite");
    REQUIRE_THROWS_WITH(e.embedding_sum(weights, 0, q, v, d),
                        "DM_Embed: total density must be finite");
  }
}

// Pins: a radial table of a function that is NaN in a part of [0, rc], from
// 3 up or only between two nodes, is refused. With Clang 21 before the table
// used core::is_finite: fails, the function that is NaN from 3 up has a table.
TEST_CASE("Under -ffast-math a function that is NaN in a part of its range "
          "has no radial table", "[fast-math]") {
  const double rc = 5.0;
  const double dr = rc / (tadah::kRadialTableNodes - 1);
  tadah::RadialTable tab;
  const auto build = [&](const NaNBetween &f) {
    return tadah::build_radial_table(
        tab, 1, rc,
        [&](double r, double *v, double *d) { f(r, v[0], d[0]); },
        tadah::RadialKernel::Portable);
  };
  REQUIRE(build({9.0, 9.0}).ok);
  for (const NaNBetween &f : {NaNBetween{3.0, 9.0},
                              NaNBetween{1000.6 * dr, 1000.7 * dr}}) {
    CAPTURE(f.from, f.to);
    const tadah::RadialTableCheck chk = build(f);
    REQUIRE_FALSE(chk.ok);
    REQUIRE_FALSE(chk.finite);
    REQUIRE(tab.nr == 0);
  }
}

// Pins: the table of a pair, density or embedding function of a collapsed
// model is certified only above the range in which the function is NaN, and
// nowhere when it is NaN at the upper edge. With Clang 21 before the check
// used core::is_finite: fails, the table is certified where it is NaN.
TEST_CASE("Under -ffast-math the table of a collapsed model is not certified "
          "where its function is NaN", "[fast-math]") {
  const double top = 5.0;
  const int nr = 2048;
  const double dr = top / (nr - 1);
  for (const bool embedding : {false, true}) {
    CAPTURE(embedding);
    const auto certify = [&](const NaNBetween &f) {
      tadah::EamRadialTable tab;
      if (embedding)
        tadah::sample_embed_table(tab, top, nr, f, tadah::TableOrder::Septic);
      else
        tadah::sample_table(tab, top, nr, f, tadah::TableOrder::Septic);
      return tadah::certify_table(tab, f);
    };
    REQUIRE(certify({9.0, 9.0}).r_lo <= dr);
    const tadah::TableCertificate edge = certify({3.0, 9.0});
    REQUIRE(edge.n == 0);
    REQUIRE(edge.r_lo == edge.r_hi);
    // at nodes, and only between two of them
    REQUIRE(certify({1.0, 3.0}).r_lo >= 3.0);
    REQUIRE(certify({1000.6 * dr, 1000.7 * dr}).r_lo >= 1000.7 * dr);
  }
}
