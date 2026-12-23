// SPDX-License-Identifier: LGPL-2.1-or-later
// test_dm_rho_pair.cpp
//
// DM_Base::calc_rho_pair: the density of a pair of two atoms of one species,
// added to both atoms. What it adds to atom i is what calc_rho adds for r_ij,
// and what it adds to atom j what calc_rho adds for -r_ij, for every
// many-body descriptor that evaluates the density once (radial densities:
// the same values; angular ones: each with the sign (-1)^L of its angular
// order L) and for DM_mJoin, which leaves the rule to each joined part.

#include "catch2/catch.hpp"
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/dc_selector.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using tadah::core::Context;
using tadah::core::rho_type;
using tadah::core::Vec3d;
using namespace tadah::models;

namespace {

Context parse(const std::string &text) {
  tadah::core::PeriodicTable::initialize();
  std::istringstream in("VERBOSE 0\nBIAS false\nMODEL M_BLR BF_Linear\n"
                        "ATOM Ta\nWATOM 1.3\nINIT2B false\nINITMB true\n" +
                        text);
  return tadah::core::CoreUserConfigParser().parse(in);
}

const std::string kGrid = "CGRIDMB 2.8 3.6\nSGRIDMB 1.0 1.1\n";
const std::string kEmb = "CEMBFUNC 1.0 2.0\nSEMBFUNC 1.0 1.0\n";
const std::string kCut = "RCTYPEMB Cut_Cos\nRCUTMB 4.5\n";
const std::string kReam =
    "TYPEMB DM_REAM 3 3 3 3 5 5 0 0 Ta Ta\nCGRIDMB 2.8 3.6 4.4\n"
    "SGRIDMB 3.0 3.0 3.0\nAMPGRIDMB 0.5 0.3 0.1\n"
    "CEMBFUNC -0.2 0.3 0.8 1.3 1.8\nSEMBFUNC 2.0 2.0 2.0 2.0 2.0\n"
    "RHOFORM SIGNED\n";

/* A descriptor's configuration and whether its density has an angular
 * order L > 0 (entries whose sign changes with r_ij). */
struct Entry {
  std::string config;
  bool angular;
};

const std::map<std::string, Entry> &descriptors() {
  static const std::map<std::string, Entry> m = {
      {"DM_Blip", {"TYPEMB DM_Blip 2 2 2 Ta Ta\n" + kGrid + kCut, true}},
      {"DM_EAD", {"TYPEMB DM_EAD 2 2 2 Ta Ta\n" + kGrid + kCut, true}},
      {"DM_mBlip",
       {"TYPEMB DM_mBlip 2 1 1 2 2 Ta Ta\nCGRIDMB 0.0\nSGRIDMB 0.2\n" + kEmb +
            kCut,
        true}},
      {"DM_mBlipEnv",
       {"TYPEMB DM_mBlipEnv 2 1 1 2 2 Ta Ta\nCGRIDMB 0.0\nSGRIDMB 0.2\n" +
            kEmb + "RCUTENV 4.0\n" + kCut,
        true}},
      {"DM_mSQRT",
       {"TYPEMB DM_mSQRT 2 2 2 2 2 Ta Ta\n" + kGrid + kEmb + kCut, true}},
      {"DM_PS_SQ", {"TYPEMB DM_PS_SQ 2 2 2 Ta Ta\n" + kGrid + kCut, true}},
      {"DM_OW_SQ", {"TYPEMB DM_OW_SQ 2 2 2 Ta Ta\n" + kGrid + kCut, true}},
      {"DM_GPS_SQ", {"TYPEMB DM_GPS_SQ 2 2 2 Ta Ta\n" + kGrid + kCut, true}},
      {"DM_P4PS_SQ",
       {"TYPEMB DM_P4PS_SQ 2 3 Ta Ta\nRINMB 2.2\n" + kCut, true}},
      {"DM_P4OW_SQ",
       {"TYPEMB DM_P4OW_SQ 2 3 Ta Ta\nRINMB 2.2\n" + kCut, true}},
      {"DM_BSPS_SQ", {"TYPEMB DM_BSPS_SQ 2 3 Ta Ta\n" + kCut, true}},
      {"DM_BSOW_SQ",
       {"TYPEMB DM_BSOW_SQ 2 3 Ta Ta\nRINMB 2.2\n" + kCut, true}},
      {"DM_REAM", {kReam + kCut, false}},
      {"DM_EAM",
       {"TYPEMB DM_EAM 0 Ta Ta\nSETFL tests_data/eam.alloy\n"
        "RCTYPEMB Cut_Cos\nRCUTMB 5.58190742024\n",
        false}},
      {"DM_Embed",
       {"DESCRIPTOR ta DM_Embed\nPAIRS Ta Ta\nDENSITY\nBASIS Blip5\n"
        "FORM SIGNED\nCENTRES 2.8 3.6 4.4\nETA 3 3 3\n"
        "AMPLITUDES 0.5 0.3 0.1\nCUTOFF\nTYPE Cut_Cos\nRADIUS 4.5\n"
        "ENDCUTOFF\nENDDENSITY\nEMBEDDING\nBASIS Gaussian\n"
        "CENTRES 0 0.5 1\nETA 2 2 2\nREFERENCE ZERO\nENDEMBEDDING\n"
        "ENDDESCRIPTOR\n",
        false}},
      {"DM_mJoin",
       {"TYPEMB DM_mJoin\nTYPEMB DM_mBlipEnv 2 1 1 2 2 Ta Ta\n"
        "TYPEMB DM_REAM 3 3 3 3 5 5 0 0 Ta Ta\n"
        "RCTYPEMB Cut_Cos Cut_Cos\nRCUTMB 4.5 4.0\n"
        "CGRIDMB 0.0 2.8 3.6 4.4\nSGRIDMB 0.2 3.0 3.0 3.0\n"
        "AMPGRIDMB 0.5 0.3 0.1\nCEMBFUNC 1.0 2.0 -0.2 0.3 0.8 1.3 1.8\n"
        "SEMBFUNC 1.0 1.0 2.0 2.0 2.0 2.0 2.0\nRCUTENV 4.0\n"
        "RHOFORM SIGNED\n",
        true}},
  };
  return m;
}

}  // namespace

/* Pins: for each many-body descriptor, calc_rho_pair adds to rhoi and rhoj,
 * over two pairs in turn (it adds to what they hold), what calc_rho adds
 * to them for r_ij and for -r_ij, entry by entry to 1e-15 of the largest
 * entry (the same floating-point operations; only a multiply-add the
 * compiler contracts in one and not the other can differ, by a rounding).
 * A descriptor with an angular order L > 0 has entries of opposite signs
 * in rhoi and rhoj, so the sign of each entry is checked.
 * Before the fix: DM_Base had no calc_rho_pair. */
TEST_CASE("calc_rho_pair adds the density of a pair of one species to both "
          "atoms",
          "[dm][rho_pair]") {
  const int Z = 73;
  const std::vector<Vec3d> pairs = {Vec3d(1.7, -0.9, 2.1),
                                    Vec3d(-2.3, 1.4, 0.6)};
  for (const auto &[name, entry] : descriptors()) {
    INFO(name);
    Context c = parse(entry.config);
    DC_Selector s(c);
    const DM_Base &d = *s.dmb;
    REQUIRE(d.label() == name);

    rho_type rhoi, rhoj, wanti, wantj;
    for (rho_type *r : {&rhoi, &rhoj, &wanti, &wantj}) {
      r->resize(s.density_size());
      r->set_zero();
    }
    for (const Vec3d &v : pairs) {
      const double rsq = v * v;
      const double r = std::sqrt(rsq);
      REQUIRE(r < d.get_rcut());
      d.calc_rho_pair(Z, r, rsq, v, rhoi, rhoj);
      d.calc_rho(Z, Z, r, rsq, v, wanti);
      d.calc_rho(Z, Z, r, rsq, -v, wantj);
    }

    const std::size_t n = d.rhoi_size();
    double scale = 0.0;
    bool opposite = false;
    for (std::size_t k = 0; k < n; ++k) {
      scale = std::max({scale, std::fabs(wanti(k)), std::fabs(wantj(k))});
      if (wanti(k) != 0.0 && wanti(k) == -wantj(k)) opposite = true;
    }
    REQUIRE(scale > 0.0);
    CHECK(opposite == entry.angular);
    for (std::size_t k = 0; k < s.density_size(); ++k) {
      INFO("entry " << k << " of " << s.density_size());
      CHECK(std::fabs(rhoi(k) - wanti(k)) <= 1e-15 * scale);
      CHECK(std::fabs(rhoj(k) - wantj(k)) <= 1e-15 * scale);
    }
  }
}
