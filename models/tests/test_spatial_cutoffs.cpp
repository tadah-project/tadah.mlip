// SPDX-License-Identifier: LGPL-2.1-or-later
// test_spatial_cutoffs.cpp
//
// RCTYPE2B and RCTYPEMB name the spatial cutoff of a descriptor: a function
// that is 0 at the cutoff (or the step Cut_Dummy), as a neighbour counts
// only within it. Cut_SinInv, an inverse envelope (0 at r = 0, 1 at the
// cutoff and beyond), is registered in the same factory for the embedding
// envelope of DM_mBlipEnv; as a spatial cutoff, each term of a neighbour
// would drop from its full value to 0 as the neighbour crosses the cutoff,
// a jump of the energy and the forces. The descriptors of a model
// (DC_Selector) refuse it with a message that says why.
#include "catch2/catch.hpp"
#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/registry.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/basis_kind.h>

#include <stdexcept>
#include <string>

using tadah::core::Context;

namespace {

const std::string kTwoBody =
    "RCTYPE2B Cut_SinInv: Cut_SinInv is an inverse envelope, 1 at RCUT2B "
    "and beyond, not a cutoff. A neighbour counts only within RCUT2B, so "
    "each of its terms would drop from its full value to 0 as it crosses "
    "RCUT2B: the energy and the forces would jump there. RCTYPE2B takes "
    "Cut_Cos, Cut_CosS, Cut_Dummy, Cut_PT, Cut_Poly, Cut_Poly7, Cut_PolyS "
    "or Cut_Tanh.";

const std::string kManyBody =
    "RCTYPEMB Cut_SinInv: Cut_SinInv is an inverse envelope, 1 at RCUTMB "
    "and beyond, not a cutoff. A neighbour counts only within RCUTMB, so "
    "each of its terms would drop from its full value to 0 as it crosses "
    "RCUTMB: the energy and the forces would jump there. RCTYPEMB takes "
    "Cut_Cos, Cut_CosS, Cut_Dummy, Cut_PT, Cut_Poly, Cut_Poly7, Cut_PolyS "
    "or Cut_Tanh.";

/* A two-body H-H D2_Blip configuration, RCUT2B 4.0, cutoff @p rctype. */
Context two_body(const std::string &rctype) {
  Context c;
  c.add("ATOM", "H");
  c.add("WATOM", 1);
  c.remove("INIT2B");
  c.add("INIT2B", "true");
  c.remove("INITMB");
  c.add("INITMB", "false");
  c.add("VERBOSE", 0);
  c.add("CGRID2B", "1.0 2.0");
  c.add("SGRID2B", "2.0 2.0");
  c.remove("RCTYPE2B");
  c.add("RCTYPE2B", rctype);
  c.add("RCUT2B", 4.0);
  c.add("TYPE2B", "D2_Blip 2 2 H H");
  return c;
}

/* A many-body Ta DM_REAM configuration (knot density inside RCUTMB 5.0,
 * RHOFORM SIGNED), no two-body term, cutoff @p rctype. */
Context many_body(const std::string &rctype) {
  Context c;
  c.add("ATOM", "Ta");
  c.add("WATOM", 1);
  c.remove("INIT2B");
  c.add("INIT2B", "false");
  c.remove("INITMB");
  c.add("INITMB", "true");
  c.add("VERBOSE", 0);
  c.remove("RCTYPEMB");
  c.add("RCTYPEMB", rctype);
  c.add("RCUTMB", 5.0);
  c.add("TYPEMB", "DM_REAM");
  c.add("TYPEMB",
        tadah::models::basis_code(tadah::models::BasisKind::Knot5));
  for (int n : {6, 0, 6, 3, 0, 6, 0}) c.add("TYPEMB", n);
  c.add("TYPEMB", "Ta");
  c.add("TYPEMB", "Ta");
  c.add("CGRIDMB", "2.5 3.0 3.5 4.0 4.5 5.0");
  c.add("AMPGRIDMB", "0.09 -0.035 0.06 -0.02 0.015 -0.005");
  c.add("KDEGMB", "5 3 5 3 5 5");
  c.add("CEMBFUNC", "0.0 0.5 1.0");
  c.add("RHOFORM", "SIGNED");
  return c;
}

}  // namespace

/* Pins: a model's descriptors (DC_Selector) refuse RCTYPE2B Cut_SinInv
 * with the message kTwoBody, and are built with RCTYPE2B Cut_Cos and
 * Cut_Poly7.
 * Before the fix: built without a message, with energies and forces that
 * jump at RCUT2B. */
TEST_CASE("RCTYPE2B refuses the inverse envelope Cut_SinInv",
          "[cutoffs][spatial_cutoff]") {
  tadah::core::PeriodicTable::initialize();
  REQUIRE_THROWS_AS(tadah::models::DC_Selector(two_body("Cut_SinInv")),
                    std::invalid_argument);
  REQUIRE_THROWS_WITH(tadah::models::DC_Selector(two_body("Cut_SinInv")),
                      kTwoBody);
  REQUIRE_NOTHROW(tadah::models::DC_Selector(two_body("Cut_Cos")));
  REQUIRE_NOTHROW(tadah::models::DC_Selector(two_body("Cut_Poly7")));
}

/* Pins: a model's descriptors refuse RCTYPEMB Cut_SinInv with the message
 * kManyBody, and are built with RCTYPEMB Cut_Cos and Cut_Poly7.
 * Before the fix: built without a message. */
TEST_CASE("RCTYPEMB refuses the inverse envelope Cut_SinInv",
          "[cutoffs][spatial_cutoff]") {
  tadah::core::PeriodicTable::initialize();
  REQUIRE_THROWS_WITH(tadah::models::DC_Selector(many_body("Cut_SinInv")),
                      kManyBody);
  REQUIRE_NOTHROW(tadah::models::DC_Selector(many_body("Cut_Cos")));
  REQUIRE_NOTHROW(tadah::models::DC_Selector(many_body("Cut_Poly7")));
}

/* Pins: every value of the key is checked (one per descriptor of a
 * D2_mJoin line), every other registered cutoff is taken, and a key
 * without a value is not checked.
 * Before the fix: require_spatial_cutoffs did not exist. */
TEST_CASE("require_spatial_cutoffs checks each value of the key",
          "[cutoffs][spatial_cutoff]") {
  Context joined;
  joined.remove("RCTYPE2B");
  joined.add("RCTYPE2B", "Cut_Cos Cut_SinInv");
  REQUIRE_THROWS_WITH(
      tadah::models::require_spatial_cutoffs(joined, "RCTYPE2B"), kTwoBody);
  for (const auto &name :
       tadah::core::Registry<tadah::models::Cut_Base, double &>::names()) {
    if (name == "Cut_SinInv") continue;
    INFO(name);
    Context c;
    c.remove("RCTYPEMB");
    c.add("RCTYPEMB", name);
    REQUIRE_NOTHROW(tadah::models::require_spatial_cutoffs(c, "RCTYPEMB"));
  }
  Context none;
  none.remove("RCTYPE2B");
  REQUIRE_NOTHROW(tadah::models::require_spatial_cutoffs(none, "RCTYPE2B"));
}
