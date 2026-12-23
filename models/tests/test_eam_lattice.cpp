// SPDX-License-Identifier: LGPL-2.1-or-later
#include "catch2/catch.hpp"
#include <tadah/models/eam/eam_lattice.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

using namespace tadah::models;

TEST_CASE("eam_lattice nearest-neighbour distances", "[eam_lattice]") {
  const double a = 3.30;
  REQUIRE(eam_lattice::nn_distance("bcc", a) ==
          Approx(a * std::sqrt(3.0) / 2.0));
  REQUIRE(eam_lattice::nn_distance("fcc", a) == Approx(a / std::sqrt(2.0)));
  REQUIRE(eam_lattice::nn_distance("hcp", a) == Approx(a));
  // unknown falls back to bcc
  REQUIRE(eam_lattice::nn_distance("dia", a) ==
          Approx(a * std::sqrt(3.0) / 2.0));
}

TEST_CASE("eam_lattice neighbour multiplicities and counts", "[eam_lattice]") {
  const double a = 3.0;
  auto count_at = [](const std::vector<double> &d, double r) {
    return std::count_if(d.begin(), d.end(), [&](double x) {
      return std::fabs(x - r) < 1e-6;
    });
  };

  SECTION("bcc: 8 first + 6 second neighbours") {
    auto d = eam_lattice::neighbour_distances("bcc", a, 1.05 * a);
    REQUIRE(count_at(d, a * std::sqrt(3.0) / 2.0) == 8);
    REQUIRE(count_at(d, a) == 6);
    REQUIRE(d.size() == 14);
  }
  SECTION("fcc: 12 first neighbours") {
    auto d = eam_lattice::neighbour_distances("fcc", a, 0.99 * a);
    REQUIRE(count_at(d, a / std::sqrt(2.0)) == 12);
    REQUIRE(d.size() == 12);
  }
  SECTION("hcp (ideal c/a): 12 first neighbours") {
    auto d = eam_lattice::neighbour_distances("hcp", a, 1.01 * a);
    REQUIRE(count_at(d, a) == 12);
    REQUIRE(d.size() == 12);
  }
  SECTION("all distances within cutoff and positive") {
    for (const char *lat : {"bcc", "fcc", "hcp"}) {
      auto d = eam_lattice::neighbour_distances(lat, a, 2.5 * a);
      REQUIRE(!d.empty());
      for (double x : d) {
        REQUIRE(x > 0.0);
        REQUIRE(x <= 2.5 * a);
      }
    }
  }
}

TEST_CASE("eam_lattice supported()", "[eam_lattice]") {
  REQUIRE(eam_lattice::supported("bcc"));
  REQUIRE(eam_lattice::supported("fcc"));
  REQUIRE(eam_lattice::supported("hcp"));
  REQUIRE(!eam_lattice::supported("dia"));
  REQUIRE(!eam_lattice::supported(""));
  // supported() expects the canonical lower-case form (the setfl reader
  // normalises the header label); raw upper case is intentionally not matched.
  REQUIRE(!eam_lattice::supported("FCC"));
}

/* Pins: neighbour_distances(lattice, a, rcut) enumerates a cube of
 * ceil(rcut / a) + 1 cells each way (a the cell's shortest edge for bcc
 * and fcc) with an int index, and refuses a cube that index cannot reach
 * -- rcut / a not finite or above 2147483645 -- with std::invalid_argument
 * naming the lattice, a, rcut and rcut / a: "eam_lattice::neighbour_
 * distances: the neighbours of the fcc lattice of lattice constant a =
 * 1e-300 within r = 5 lie up to 4.9999999999999997e+300 lattice vectors
 * away, more than the enumeration's int index reaches (2147483645)"; a = 0
 * (rcut / a infinite) likewise, and an hcp lattice too. A cube it reaches
 * is enumerated as before (fcc a = 3: 12 first neighbours).
 * Before the fix: ceil(rcut / a) + 1 was converted to int unchecked, which
 * is undefined above INT_MAX; on x86-64 it gave INT_MIN + 1, the loops ran
 * no iteration and the function returned no neighbour: no exception is
 * thrown and the checks fail. */
TEST_CASE("eam_lattice neighbour_distances refuses a cube its int index "
          "cannot enumerate",
          "[eam_lattice]") {
  const auto refusal = [](const std::string &lattice, double a, double rcut) {
    try {
      (void)eam_lattice::neighbour_distances(lattice, a, rcut);
    } catch (const std::invalid_argument &e) {
      return std::string(e.what());
    }
    return std::string("no exception");
  };
  CHECK(refusal("fcc", 1e-300, 5.0) ==
        "eam_lattice::neighbour_distances: the neighbours of the fcc "
        "lattice of lattice constant a = 1e-300 within r = 5 lie up to "
        "4.9999999999999997e+300 lattice vectors away, more than the "
        "enumeration's int index reaches (2147483645)");
  CHECK(refusal("bcc", 0.0, 5.0) ==
        "eam_lattice::neighbour_distances: the neighbours of the bcc "
        "lattice of lattice constant a = 0 within r = 5 lie up to inf "
        "lattice vectors away, more than the enumeration's int index "
        "reaches (2147483645)");
  CHECK_THROWS_AS(eam_lattice::neighbour_distances("hcp", 1e-300, 5.0),
                  std::invalid_argument);
  CHECK(eam_lattice::neighbour_distances("fcc", 3.0, 0.99 * 3.0).size() == 12);
}
