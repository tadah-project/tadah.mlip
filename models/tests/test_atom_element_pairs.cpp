// SPDX-License-Identifier: LGPL-2.1-or-later
// The elements of ATOM and the element pairs of the descriptors.
//
// A descriptor gives a value to an atom only for the element pairs of its
// TYPE2B or TYPEMB line (D_Base::is_init_for_atoms). An element of ATOM
// that no descriptor pairs with an element of ATOM gets zero energy and
// zero force from the potential; undescribed_atom_elements() says why a
// fit refuses it, naming the element and the lines of the descriptors, and
// "" when every element is described: by `* *`, `* Fe`, `Fe *`, a pair of
// another descriptor, a descriptor that a D2_mJoin or DM_mJoin joins, or
// a D2_EAM, which reads its tables from a setfl file.

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/descriptors/atom_element_pairs.h>
#include <tadah/models/descriptors/d_all.h>

#include <string>
#include <vector>

using namespace tadah::core;
using namespace tadah::models;

namespace {

/* ATOM @p atom, a D2_Blip (two functions) for the element pairs @p
 * pairs2b and, with @p pairsmb not empty, a DM_Blip (Lmax 1, two
 * functions) for @p pairsmb; INITMB false without it. */
Context blip_context(const std::string &atom, const std::string &pairs2b,
                     const std::string &pairsmb = "") {
  PeriodicTable::initialize();
  Context c;
  c.remove("VERBOSE");
  c.add("VERBOSE", 0);
  c.add("ATOM", atom);
  c.remove("INIT2B");
  c.add("INIT2B", "true");
  c.remove("INITMB");
  c.add("INITMB", pairsmb.empty() ? "false" : "true");
  c.add("TYPE2B", "D2_Blip 2 2 " + pairs2b);
  c.add("CGRID2B", "1.0 2.0");
  c.add("SGRID2B", "0.8 0.5");
  c.add("RCUT2B", 5.0);
  if (!pairsmb.empty()) {
    c.add("TYPEMB", "DM_Blip 1 2 2 " + pairsmb);
    c.add("CGRIDMB", "1.0 2.0");
    c.add("SGRIDMB", "0.8 0.5");
    c.add("RCUTMB", 5.0);
  }
  return c;
}

/* What undescribed_atom_elements() says of blip_context(...). */
std::string refusal(const std::string &atom, const std::string &pairs2b,
                    const std::string &pairsmb = "") {
  const Context c = blip_context(atom, pairs2b, pairsmb);
  const D2_Blip d2(c);
  if (pairsmb.empty()) return undescribed_atom_elements(c, d2, DM_Dummy(c));
  return undescribed_atom_elements(c, d2, DM_Blip(c));
}

} // namespace

/* Pins: ATOM Fe Ta with `TYPE2B D2_Blip 2 2 Ta Ta` alone is refused,
 * naming Fe and the line, and so is Fe paired with an element outside ATOM
 * alone (Fe W).
 * Before the fix: no such check; tadah train wrote a potential with ATOM
 * Fe Ta that gave every Fe atom zero force and an energy that does not
 * depend on its position. */
TEST_CASE("An element of ATOM that no descriptor pairs with an element of "
          "ATOM is named with the line of the descriptor",
          "[D_Base][atom_element_pairs]") {
  const std::string expected =
      "ATOM Fe Ta, the elements of the run, has Fe, which no descriptor "
      "pairs with an element of ATOM (TYPE2B D2_Blip 2 2 Ta Ta), so the "
      "potential would give its atoms zero force and an energy that does "
      "not depend on their positions; a pair of Fe on that line, such as Fe "
      "Ta, * Fe or * *, is accepted";
  CHECK(refusal("Fe Ta", "Ta Ta") == expected);
  CHECK(refusal("Fe Ta", "Ta Ta Fe W") ==
        "ATOM Fe Ta, the elements of the run, has Fe, which no descriptor "
        "pairs with an element of ATOM (TYPE2B D2_Blip 2 2 Ta Ta Fe W), so "
        "the potential would give its atoms zero force and an energy that "
        "does not depend on their positions; a pair of Fe on that line, such "
        "as Fe Ta, * Fe or * *, is accepted");
}

/* Pins: with two descriptors, both lines are named; with two elements
 * undescribed, both are, and the example pairs the first with a described
 * element. */
TEST_CASE("The refusal names every undescribed element and every line of a "
          "descriptor", "[D_Base][atom_element_pairs]") {
  CHECK(refusal("Fe Ta", "Ta Ta", "Ta Ta") ==
        "ATOM Fe Ta, the elements of the run, has Fe, which no descriptor "
        "pairs with an element of ATOM (TYPE2B D2_Blip 2 2 Ta Ta; TYPEMB "
        "DM_Blip 1 2 2 Ta Ta), so the potential would give its atoms zero "
        "force and an energy that does not depend on their positions; a "
        "pair of Fe on one of these lines, such as Fe Ta, * Fe or * *, is "
        "accepted");
  CHECK(refusal("Fe Nb Ta", "Ta Ta") ==
        "ATOM Fe Nb Ta, the elements of the run, has Fe and Nb, which no "
        "descriptor pairs with an element of ATOM (TYPE2B D2_Blip 2 2 Ta "
        "Ta), so the potential would give their atoms zero force and an "
        "energy that does not depend on their positions; a pair of each on "
        "that line, such as Fe Ta, * Fe or * *, is accepted");
}

TEST_CASE("An element of ATOM that a wildcard pair or a pair of another "
          "descriptor includes is described", "[D_Base][atom_element_pairs]") {
  for (const char *pairs : {"* *", "Ta Ta * Fe", "Ta Ta Fe *", "Ta Ta Fe Ta",
                            "Fe Fe Ta Ta"}) {
    INFO("TYPE2B pairs: " << pairs);
    CHECK(refusal("Fe Ta", pairs).empty());
  }
  CHECK(refusal("Fe Ta", "Ta Ta", "Fe Fe").empty());
  CHECK(refusal("Fe Ta", "Ta Ta", "* Fe").empty());
  CHECK(refusal("Ta", "Ta Ta").empty());
}

/* Pins: with INIT2B and INITMB false the refusal says so and asks for a
 * descriptor with a pair of the element, not for a pair on a line that
 * no descriptor reads. */
TEST_CASE("Without a descriptor every element of ATOM is refused, naming "
          "the switches", "[D_Base][atom_element_pairs]") {
  Context c = blip_context("Ta", "Ta Ta");
  c.remove("INIT2B");
  c.add("INIT2B", "false");
  CHECK(undescribed_atom_elements(c, D2_Dummy(c), DM_Dummy(c)) ==
        "ATOM Ta, the elements of the run, has Ta, which no descriptor "
        "pairs with an element of ATOM (INIT2B and INITMB are false), so the "
        "potential would give its atoms zero force and an energy that does "
        "not depend on their positions; a descriptor with a pair of Ta, such "
        "as Ta Ta, * Ta or * *, is accepted");
}

TEST_CASE("A configuration without ATOM names no element",
          "[D_Base][atom_element_pairs]") {
  Context c = blip_context("Ta", "Ta Ta");
  c.remove("ATOM");
  CHECK(undescribed_atom_elements(c, D2_Blip(c), DM_Dummy(c)).empty());
}

/* Pins: a D2_mJoin and a DM_mJoin describe an element when a descriptor
 * they join pairs it. */
TEST_CASE("A D2_mJoin or DM_mJoin describes an element that a descriptor "
          "it joins describes", "[D_Base][mjoin][atom_element_pairs]") {
  PeriodicTable::initialize();
  auto d2_mjoin = [](const std::string &pairs2) {
    Context c;
    c.remove("VERBOSE");
    c.add("VERBOSE", 0);
    c.add("ATOM", "Fe Ta");
    c.remove("INIT2B");
    c.add("INIT2B", "true");
    c.add("RCTYPE2B", "Cut_Cos");
    c.add("RCTYPE2B", "Cut_Cos");
    c.add("RCUT2B", 5.0);
    c.add("RCUT2B", 5.0);
    c.add("TYPE2B", "D2_mJoin D2_Blip 1 1 Ta Ta D2_Blip 1 1 " + pairs2);
    c.add("CGRID2B", "1.0 2.0");
    c.add("SGRID2B", "0.8 0.5");
    return c;
  };
  auto dm_mjoin = [](const std::string &pairs2) {
    Context c;
    c.remove("VERBOSE");
    c.add("VERBOSE", 0);
    c.add("ATOM", "Fe Ta");
    c.remove("INITMB");
    c.add("INITMB", "true");
    c.add("RCTYPEMB", "Cut_Cos");
    c.add("RCTYPEMB", "Cut_Cos");
    c.add("RCUTMB", 5.0);
    c.add("RCUTMB", 5.0);
    c.add("TYPEMB", "DM_mJoin DM_Blip 0 1 1 Ta Ta DM_Blip 1 1 1 " + pairs2);
    c.add("CGRIDMB", "1.0 2.0");
    c.add("SGRIDMB", "0.8 0.5");
    return c;
  };
  {
    Context c = d2_mjoin("Fe Ta");
    const D2_mJoin d2(c);
    CHECK(undescribed_atom_elements(c, d2, DM_Dummy(c)).empty());
  }
  {
    Context c = d2_mjoin("Ta Ta");
    const D2_mJoin d2(c);
    const std::string r = undescribed_atom_elements(c, d2, DM_Dummy(c));
    CHECK(r.rfind("ATOM Fe Ta, the elements of the run, has Fe, which no "
                  "descriptor pairs with an element of ATOM (TYPE2B "
                  "D2_mJoin D2_Blip 1 1 Ta Ta D2_Blip 1 1 Ta Ta), ",
                  0) == 0);
  }
  {
    Context c = dm_mjoin("* Fe");
    const DM_mJoin dm(c);
    CHECK(undescribed_atom_elements(c, D2_Dummy(c), dm).empty());
  }
  {
    Context c = dm_mjoin("Ta Ta");
    const DM_mJoin dm(c);
    CHECK_FALSE(undescribed_atom_elements(c, D2_Dummy(c), dm).empty());
  }
}

/* Pins: D2_EAM, which reads its tables from the setfl file of SETFL,
 * describes the elements of its TYPE2B pairs (Ta of a Ta file), and an
 * element of ATOM outside them is refused. */
TEST_CASE("A D2_EAM of a setfl file describes the elements of its pairs",
          "[D_Base][eam][atom_element_pairs]") {
  PeriodicTable::initialize();
  auto eam = [](const std::string &atom) {
    Context c;
    c.add("ATOM", atom);
    c.remove("INIT2B");
    c.add("INIT2B", "true");
    c.add("TYPE2B", "D2_EAM 0 Ta Ta");
    c.add("RCUT2B", 5.58190742024);
    c.add("SETFL", "tests_data/eam.alloy");
    return c;
  };
  {
    Context c = eam("Ta");
    CHECK(undescribed_atom_elements(c, D2_EAM(c), DM_Dummy(c)).empty());
  }
  {
    Context c = eam("Fe Ta");
    CHECK(undescribed_atom_elements(c, D2_EAM(c), DM_Dummy(c)) ==
          "ATOM Fe Ta, the elements of the run, has Fe, which no descriptor "
          "pairs with an element of ATOM (TYPE2B D2_EAM 0 Ta Ta), so the "
          "potential would give its atoms zero force and an energy that "
          "does not depend on their positions; a pair of Fe on that line, "
          "such as Fe Ta, * Fe or * *, is accepted");
  }
}
