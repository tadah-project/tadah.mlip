// SPDX-License-Identifier: LGPL-2.1-or-later
// test_d2_zbl_unlisted_element.cpp
//
// D2_ZBL has a screening length for the pairs of the elements of ATOM
// only: with the pairs * * (set for every element) a pair with an element
// ATOM does not list is refused, never read from an index not set.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/d2/d2_zbl.h>

#include <stdexcept>

namespace {

using tadah::core::aed_type;
using tadah::core::Context;
using tadah::core::fd_type;
using tadah::core::PeriodicTable;
using tadah::models::Cut_Cos;
using tadah::models::D2_ZBL;

/* D2_ZBL of ATOM Ta with the pairs * *. */
Context zbl_context() {
  Context c;
  c.add("ATOM", "Ta");
  c.add("WATOM", 73);
  c.add("INIT2B", "true");
  c.add("VERBOSE", 0);
  c.add("RCUT2B", 5.0);
  c.add("TYPE2B", "D2_ZBL");
  for (int k = 0; k < 4; ++k) c.add("TYPE2B", -1);
  c.add("TYPE2B", "*");
  c.add("TYPE2B", "*");
  return c;
}

}  // namespace

/* Pins: D2_ZBL of ATOM Ta with the pairs * * gives the Ta-Ta pair its
 * descriptor and refuses the pairs Ta-Nb and Nb-Nb in each evaluation
 * (calc_aed, calc_dXijdri, calc_all), naming Nb ("D2_ZBL has no screening
 * length for an atom of Nb: ATOM does not list Nb").
 * Before the fix: the screening length of Nb was read at an index of the
 * table never set (an indeterminate value: a wrong number or a
 * segmentation fault). */
TEST_CASE("D2_ZBL * * refuses a pair with an element ATOM does not list",
          "[MODELS][d2_zbl][unlisted_element]") {
  PeriodicTable::initialize();
  Context c = zbl_context();
  D2_ZBL d(c);
  Cut_Cos fc(5.0);
  d.set_fcut(&fc, false);
  aed_type aed(d.size());
  fd_type fd(d.size());
  const double r = 2.5;

  aed.set_zero();
  d.calc_aed(73, 73, r, r * r, aed);
  CHECK(aed(0) != 0.0);

  const std::string msg =
      "D2_ZBL has no screening length for an atom of Nb: ATOM does not "
      "list Nb";
  for (const auto &pair : {std::make_pair(73, 41), std::make_pair(41, 73),
                           std::make_pair(41, 41)}) {
    INFO(pair.first << "-" << pair.second);
    CHECK_THROWS_WITH(d.calc_aed(pair.first, pair.second, r, r * r, aed), msg);
    CHECK_THROWS_WITH(
        d.calc_dXijdri(pair.first, pair.second, r, r * r, fd), msg);
    CHECK_THROWS_WITH(
        d.calc_all(pair.first, pair.second, r, r * r, aed, fd), msg);
  }
}
