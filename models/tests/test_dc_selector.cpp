// SPDX-License-Identifier: LGPL-2.1-or-later
// test_dc_selector.cpp
//
// DC_Selector owns the cutoffs and descriptors of a model, and a descriptor
// can own its cutoff function: neither can be copied, and a DC_Selector is
// moved with all that it holds.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/d2/d2_lj.h>
#include <tadah/models/descriptors/d2/d2_zbl.h>
#include <tadah/models/descriptors/dm/dm_dummy.h>

#include <cstddef>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using tadah::core::Context;
using tadah::models::D2_LJ;
using tadah::models::D2_ZBL;
using tadah::models::D_Base;
using tadah::models::DC_Selector;
using tadah::models::DM_Dummy;

/* A model of Ta with an intercept, the pair descriptor line @p type2b and
 * the many-body descriptor DM_Blip. */
Context model_context(const std::string &type2b) {
  tadah::core::PeriodicTable::initialize();
  std::istringstream in(
      "VERBOSE 0\nATOM Ta\nMODEL M_BLR BF_Linear\nBIAS true\n"
      "INIT2B true\nTYPE2B " + type2b + "\nRCTYPE2B Cut_Cos\nRCUT2B 5.0\n"
      "INITMB true\nTYPEMB DM_Blip 1 1 1 Ta Ta\nRCTYPEMB Cut_Cos\n"
      "RCUTMB 4.0\nCGRIDMB 1.0\nSGRIDMB 1.0\n");
  return tadah::core::CoreUserConfigParser().parse(in);
}

/* What a DC_Selector holds. */
struct Held {
  int bias;
  std::size_t dsize, rsize;
  const void *c2b, *cmb, *d2b, *dmb;
  explicit Held(const DC_Selector &s)
      : bias(s.bias), dsize(s.dsize), rsize(s.rsize), c2b(s.c2b), cmb(s.cmb),
        d2b(s.d2b), dmb(s.dmb) {}
  bool operator==(const Held &o) const {
    return bias == o.bias && dsize == o.dsize && rsize == o.rsize &&
           c2b == o.c2b && cmb == o.cmb && d2b == o.d2b && dmb == o.dmb;
  }
};

}  // namespace

/* Pins: a program that copies a DC_Selector or a descriptor does not
 * compile.
 * Before the fix: both compiled; the copy of a DC_Selector was empty, an
 * assignment took the pointers of its right side, and the copy of a
 * descriptor freed the memory of the original (D2_ZBL its screening
 * lengths, any descriptor the cutoff function it owns). */
TEST_CASE("A DC_Selector and a descriptor cannot be copied",
          "[MODELS][dc_selector]") {
  CHECK_FALSE(std::is_copy_constructible<DC_Selector>::value);
  CHECK_FALSE(std::is_copy_assignable<DC_Selector>::value);
  CHECK_FALSE(std::is_assignable<DC_Selector &, DC_Selector &>::value);
  CHECK_FALSE(std::is_copy_constructible<D2_ZBL>::value);
  CHECK_FALSE(std::is_copy_assignable<D2_ZBL>::value);
  // every descriptor, through its base
  CHECK_FALSE(std::is_copy_assignable<D_Base>::value);
  CHECK_FALSE(std::is_copy_constructible<D2_LJ>::value);
  CHECK_FALSE(std::is_copy_constructible<DM_Dummy>::value);
}

/* Pins: a DC_Selector constructed or assigned from a moved one holds the
 * same cutoffs, descriptors, bias, dsize and rsize, the one moved from is
 * as a default-constructed one, and a std::vector that grows keeps what its
 * elements hold.
 * Before the fix: the one constructed from it was empty (null pointers,
 * sizes 0), and the assignment did not compile. */
TEST_CASE("A moved DC_Selector holds the descriptors and sizes of the original",
          "[MODELS][dc_selector]") {
  const Context lj = model_context("D2_LJ Ta Ta");
  const Context zbl = model_context("D2_ZBL -1 -1 -1 -1 Ta Ta");
  const Held empty{DC_Selector()};

  DC_Selector a(lj);
  const Held of_a(a);
  REQUIRE(a.bias == 1);
  REQUIRE(a.dsize == 1 + a.d2b->size() + a.dmb->size());
  REQUIRE(a.dmb->size() > 0);
  REQUIRE(a.rsize > 0);

  DC_Selector b(std::move(a));
  CHECK(Held(b) == of_a);
  CHECK(Held(a) == empty);
  REQUIRE(b.d2b);
  CHECK(b.d2b->label() == "D2_LJ");

  DC_Selector c(zbl);  // what it holds is released by the assignment
  c = std::move(b);
  CHECK(Held(c) == of_a);
  CHECK(Held(b) == empty);

  std::vector<DC_Selector> v;
  v.emplace_back(lj);
  const Held first(v[0]);
  v.reserve(v.capacity() + 1);  // moves the element to new storage
  v.emplace_back(zbl);
  CHECK(Held(v[0]) == first);
  REQUIRE(v[0].d2b);
  CHECK(v[0].d2b->label() == "D2_LJ");
  REQUIRE(v[1].d2b);
  CHECK(v[1].d2b->label() == "D2_ZBL");
}
