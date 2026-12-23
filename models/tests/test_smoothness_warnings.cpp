// SPDX-License-Identifier: LGPL-2.1-or-later
// test_smoothness_warnings.cpp
//
// A model below C^3 warns once per process of each part below C^3, where
// every model is built (DC_Selector: tadah train and each candidate of a
// nested fit, tadah predict, pair_style tadah, tadah expand), from a
// configuration and from a potential file alike; a C^3 model does not
// warn.
//
// Each warning is a WARNING of the Logger, given once per process
// (log_warning_once: shown at the level WARNING, the default of the tadah
// CLI, and not at ERROR, VERBOSE 0), and, while a
// core::IgnoredKeyNoticeCapture lives, a notice to it, once per capture,
// as pair_style tadah collects the notices of each pair_coeff and writes
// them as LAMMPS warnings. Each case builds the model of a configuration
// file and of a potential file of the same lines twice each: at the level
// ERROR (no warning, the key not used up), at the level WARNING (once in
// the process: none when the process gave it before the case, as when the
// cases run in one process), and under a capture (once in each capture).
#include "catch2/catch.hpp"
#include "synthetic_setfl.h"

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/logger.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/eam/eam_expand.h>
#include <tadah/models/eam/eam_setfl_io.h>
#include <tadah/models/descriptors/warn_once.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>
#include <unistd.h>

using tadah::core::Context;
using tadah::core::IgnoredKeyNoticeCapture;
using tadah::models::DC_Selector;

namespace {

/* A scratch directory unique to this process, removed with its files. */
class Scratch {
public:
  Scratch()
      : dir_(std::filesystem::temp_directory_path() /
             ("tadah_models_smoothness_" + std::to_string(::getpid()))) {
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
    std::filesystem::create_directories(dir_);
  }
  ~Scratch() {
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
  }
  Scratch(const Scratch &) = delete;
  Scratch &operator=(const Scratch &) = delete;
  std::string write(const std::string &name, const std::string &body) const {
    const auto p = dir_ / name;
    std::ofstream os(p);
    os << body;
    os.close();
    REQUIRE_FALSE(os.fail());
    return p.string();
  }

private:
  std::filesystem::path dir_;
};

/* Captures std::cout, where the Logger writes, while it lives, with the
 * Logger at @p level. */
class CoutCapture {
public:
  explicit CoutCapture(tadah::core::LogLevel level)
      : old_(std::cout.rdbuf(out_.rdbuf())),
        level_(tadah::core::Logger::instance().getLogLevel()) {
    tadah::core::Logger::instance().setLogLevel(level);
  }
  ~CoutCapture() {
    tadah::core::Logger::instance().setLogLevel(level_);
    std::cout.rdbuf(old_);
  }
  CoutCapture(const CoutCapture &) = delete;
  CoutCapture &operator=(const CoutCapture &) = delete;
  std::string str() const { return out_.str(); }

private:
  std::ostringstream out_;
  std::streambuf *old_;
  tadah::core::LogLevel level_;
};

std::size_t occurrences(const std::string &text, const std::string &needle) {
  std::size_t n = 0;
  for (std::size_t p = text.find(needle); p != std::string::npos;
       p = text.find(needle, p + needle.size()))
    ++n;
  return n;
}

std::size_t occurrences(const std::vector<std::string> &v,
                        const std::string &needle) {
  return static_cast<std::size_t>(std::count(v.begin(), v.end(), needle));
}

std::string joined(const std::vector<std::string> &v) {
  std::string s;
  for (const auto &x : v) s += x + "\n";
  return s;
}

/* The configuration file and the potential file of the lines @p body. */
struct Files {
  Context config, potential;
};

Files files(const Scratch &dir, const std::string &body) {
  tadah::core::PeriodicTable::initialize();
  const std::string c = dir.write("model.train", "ATOM Ta\n" + body);
  const std::string p = dir.write(
      "model.tadah", "POTENTIAL_FORMAT 1\nATOM Ta\n" + body + "WEIGHTS 0.1\n");
  return {tadah::core::CoreUserConfigParser().parse(c),
          tadah::core::parse_potential_file(p)};
}

/* The models of @p body, each built twice, warn @p warning (key @p key):
 * not at the level ERROR, once in the process at the level WARNING, and
 * once in a capture of each. */
void check_warns_once(const std::string &body, const std::string &key,
                      const std::string &warning) {
  Scratch dir;
  const Files f = files(dir, body);
  {
    CoutCapture out(tadah::core::LogLevel::ERROR);
    for (int k = 0; k < 2; ++k) DC_Selector s(f.config);
    for (int k = 0; k < 2; ++k) DC_Selector s(f.potential);
    INFO(out.str());
    CHECK(occurrences(out.str(), warning) == 0u);
  }
  const bool before = tadah::models::warning_logged_once(key);
  {
    CoutCapture out(tadah::core::LogLevel::WARNING);
    for (int k = 0; k < 2; ++k) DC_Selector s(f.config);
    for (int k = 0; k < 2; ++k) DC_Selector s(f.potential);
    INFO(out.str());
    INFO("given before this case: " << (before ? "yes" : "no"));
    CHECK(occurrences(out.str(), "WARNING: " + warning + "\n") ==
          (before ? 0u : 1u));
  }
  CHECK(tadah::models::warning_logged_once(key));
  for (const Context *c : {&f.config, &f.potential}) {
    IgnoredKeyNoticeCapture cap;
    for (int k = 0; k < 2; ++k) DC_Selector s(*c);
    INFO(joined(cap.notices()));
    CHECK(occurrences(cap.notices(), warning) == 1u);
  }
}

/* The model of @p body gives no notice of a part below C^3. */
void check_no_warning(const Context &c) {
  IgnoredKeyNoticeCapture cap;
  DC_Selector s(c);
  INFO(joined(cap.notices()));
  for (const std::string &n : cap.notices()) {
    CHECK(n.find(" C^") == std::string::npos);
    CHECK(n.find("discontinuous at") == std::string::npos);
  }
}

const std::string kTwoBody = "INIT2B true\nINITMB false\n";
const std::string kManyBody = "INIT2B false\nINITMB true\n";

/* A D2_Blip5 bump of centre @p c and eta 1 (support c +- 3) under
 * @p cutoff at RCUT2B 5. */
std::string blip5(const std::string &cutoff, double c) {
  return kTwoBody + "TYPE2B D2_Blip5 1 1 Ta Ta\nRCTYPE2B " + cutoff +
         "\nRCUT2B 5\nCGRID2B " + std::to_string(c) + "\nSGRID2B 1\n";
}

/* A DM_Embed block t: a Blip5 density (support ends 4.5) under Cut_PT at
 * 6, and the embedding @p embedding (BASIS and its lines). */
std::string embed(const std::string &embedding) {
  return "INIT2B false\n"
         "DESCRIPTOR t DM_Embed\n"
         "  PAIRS Ta Ta\n"
         "  DENSITY\n"
         "    BASIS Blip5\n"
         "    FORM NONNEG\n"
         "    CENTRES 1.0 2.5\n"
         "    ETA 1.5 1.5\n"
         "    AMPLITUDES 0.4 0.2\n"
         "    CUTOFF\n"
         "      TYPE Cut_PT\n"
         "      RADIUS 6.0\n"
         "    ENDCUTOFF\n"
         "  ENDDENSITY\n"
         "  EMBEDDING\n" +
         embedding +
         "    REFERENCE ZERO\n"
         "  ENDEMBEDDING\n"
         "ENDDESCRIPTOR\n";
}

const std::string kBlip5Embedding =
    "    BASIS Blip5\n    CENTRES 0.0 1.0 2.0\n    ETA 1 1 1\n";

}  // namespace

/* Pins, for each class below C^3, the warning and that it comes once per
 * process (once per capture), from a configuration and from a potential
 * file:
 *  - D2_Blip: C^2 at its knots (the cubic blip), D2_Blip5 is C^4;
 *  - Cut_Cos, Cut_CosS (C^1), Cut_Poly, Cut_PolyS, Cut_Tanh (C^2) at RCUT2B
 *    with a bump reaching past it, Cut_CosS (C^1) and Cut_PolyS (C^2) at
 *    their inner radius with a bump across it;
 *  - a Gaussian density under Cut_Cos: C^1 at RCUTMB;
 *  - DM_mBlipEnv: C^1 at RCUTENV (its envelope) and C^2 at its embedding
 *    knots;
 *  - knots of degree 3 (KDEG2B 3): C^2 at the knots;
 *  - a WendlandC2 embedding: C^2 at its knots (its centres);
 *  - the SinInv (C^1) and Smoothstep2 (C^2) envelopes at their CUTOFF;
 *  - F_SQRT and F_RLR (DM_mSQRT, DM_mRLR): C^0 at a density of 0;
 *  - Cut_Dummy with the Gaussian basis of D2_BP: discontinuous at RCUT2B.
 * Before the fix: no such warning. */
TEST_CASE("a model below C^3 warns once of each part below C^3",
          "[smoothness][warning]") {
  SECTION("D2_Blip") {
    check_warns_once(kTwoBody + "TYPE2B D2_Blip 2 2 Ta Ta\n"
                                "RCTYPE2B Cut_Dummy\nRCUT2B 5\n"
                                "CGRID2B 2 3\nSGRID2B 2 2\n",
                     "smoothness: D2_Blip (TYPE2B): C^2 at its knots",
                     "D2_Blip (TYPE2B): C^2 at its knots; D2_Blip5 with "
                     "SGRID2B x1.5 is C^4");
  }
  const std::string past =
      ", which 1 pair basis function reaches past; functions that end "
      "inside RCUT2B, or the cutoff Cut_Poly7 or Cut_PT, give C^3";
  for (const auto &[cutoff, order] :
       {std::pair<std::string, int>{"Cut_Cos", 1}, {"Cut_CosS", 1},
        {"Cut_Poly", 2}, {"Cut_PolyS", 2}, {"Cut_Tanh", 2}}) {
    SECTION(cutoff + " with a basis function past RCUT2B") {
      check_warns_once(blip5(cutoff, 4.0),
                       "smoothness: RCTYPE2B " + cutoff + " at RCUT2B",
                       "RCTYPE2B " + cutoff + ": C^" + std::to_string(order) +
                           " at RCUT2B" + past);
    }
  }
  for (const auto &[cutoff, order] :
       {std::pair<std::string, int>{"Cut_CosS", 1}, {"Cut_PolyS", 2}}) {
    SECTION(cutoff + " with a basis function across its inner radius") {
      // support -1.5 to 4.5: inside RCUT2B 5, across 4
      check_warns_once(blip5(cutoff, 1.5),
                       "smoothness: RCTYPE2B " + cutoff +
                           " at its inner radius",
                       "RCTYPE2B " + cutoff + ": C^" + std::to_string(order) +
                           " at its inner radius 4, where 1 pair basis "
                           "function does not vanish; the cutoff Cut_Poly7 "
                           "or Cut_PT gives C^3");
    }
  }
  SECTION("a Gaussian density under Cut_Cos") {
    check_warns_once(kManyBody + "TYPEMB DM_EAD 0 2 2 Ta Ta\n"
                                 "RCTYPEMB Cut_Cos\nRCUTMB 5\n"
                                 "CGRIDMB 2 3\nSGRIDMB 1 1\n",
                     "smoothness: RCTYPEMB Cut_Cos at RCUTMB",
                     "RCTYPEMB Cut_Cos: C^1 at RCUTMB, where the Gaussian "
                     "density does not vanish; the cutoff Cut_Poly7 or "
                     "Cut_PT gives C^3");
  }
  SECTION("DM_mBlipEnv") {
    check_warns_once(kManyBody + "TYPEMB DM_mBlipEnv 0 1 1 5 5 Ta Ta\n"
                                 "RCTYPEMB Cut_PT\nRCUTMB 5\n"
                                 "CGRIDMB 2.88\nSGRIDMB 8.0\n"
                                 "CEMBFUNC 0.5 0.75 1.0 1.25 1.5\n"
                                 "SEMBFUNC 2.0 2.0 2.0 2.0 2.0\n"
                                 "RCUTENV 0.6\n",
                     "smoothness: DM_mBlipEnv (TYPEMB): C^1 at RCUTENV and "
                     "C^2 at its embedding knots",
                     "DM_mBlipEnv (TYPEMB): C^1 at RCUTENV and C^2 at its "
                     "embedding knots; " "DM_Embed is C^4 with a DESCRIPTOR block of a Gaussian density (CENTRES, "
                     "ETA and CUTOFF RADIUS as CGRIDMB, SGRIDMB and RCUTMB, "
                     "CUTOFF TYPE Cut_Poly7) and a Blip5 embedding (ETA 1 "
                     "over the spacing of its CENTRES, REFERENCE ZERO)");
  }
  SECTION("knots of degree 3") {
    check_warns_once(kTwoBody + "TYPE2B D2_Knot5 2 2 Ta Ta\n"
                                "RCTYPE2B Cut_Dummy\nRCUT2B 4.4\n"
                                "CGRID2B 3.4 4.4\nKDEG2B 3 5\n",
                     "smoothness: D2_Knot5 (KDEG2B): C^2 at its knots of "
                     "degree 3",
                     "D2_Knot5 (KDEG2B): C^2 at its knots of degree 3; "
                     "KDEG2B 5 is C^4");
  }
  SECTION("a WendlandC2 embedding") {
    check_warns_once(embed("    BASIS WendlandC2\n    CENTRES 0.0 1.0 2.0\n"
                           "    ETA 1 1 1\n"),
                     "smoothness: DM_Embed t EMBEDDING BASIS WendlandC2: C^2 "
                     "at its knots",
                     "DM_Embed t EMBEDDING BASIS WendlandC2: C^2 at its "
                     "knots; BASIS WendlandC4 is C^4");
  }
  for (const auto &[envelope, order] :
       {std::pair<std::string, int>{"SinInv", 1}, {"Smoothstep2", 2}}) {
    SECTION("the " + envelope + " envelope") {
      check_warns_once(embed(kBlip5Embedding + "    ENVELOPE\n      TYPE " +
                             envelope +
                             "\n      CUTOFF 1.0\n    ENDENVELOPE\n"),
                       "smoothness: DM_Embed t ENVELOPE TYPE " + envelope +
                           ": C^" + std::to_string(order) + " at its CUTOFF",
                       "DM_Embed t ENVELOPE TYPE " + envelope + ": C^" +
                           std::to_string(order) +
                           " at its CUTOFF; TYPE Smoothstep4 is C^4 there, "
                           "and TYPE OFF C^inf");
    }
  }
  SECTION("F_SQRT") {
    check_warns_once(kManyBody + "TYPEMB DM_mSQRT 0 2 2 0 2 Ta Ta\n"
                                 "RCTYPEMB Cut_PT\nRCUTMB 5\n"
                                 "CGRIDMB 2 3\nSGRIDMB 1 1\nSEMBFUNC 1 1\n",
                     "smoothness: DM_mSQRT (TYPEMB): C^0 at a density of 0",
                     "DM_mSQRT (TYPEMB): C^0 at a density of 0; " "DM_Embed is C^4 with a DESCRIPTOR block of a Gaussian density (CENTRES, "
                     "ETA and CUTOFF RADIUS as CGRIDMB, SGRIDMB and RCUTMB, "
                     "CUTOFF TYPE Cut_Poly7) and a Blip5 embedding (ETA 1 "
                     "over the spacing of its CENTRES, REFERENCE ZERO)");
  }
  SECTION("F_RLR") {
    check_warns_once(kManyBody + "TYPEMB DM_mRLR 0 2 2 2 2 Ta Ta\n"
                                 "RCTYPEMB Cut_PT\nRCUTMB 5\n"
                                 "CGRIDMB 2 3\nSGRIDMB 1 1\n"
                                 "CEMBFUNC 1 1\nSEMBFUNC 1 1\n",
                     "smoothness: DM_mRLR (TYPEMB): C^0 at a density of 0",
                     "DM_mRLR (TYPEMB): C^0 at a density of 0; " "DM_Embed is C^4 with a DESCRIPTOR block of a Gaussian density (CENTRES, "
                     "ETA and CUTOFF RADIUS as CGRIDMB, SGRIDMB and RCUTMB, "
                     "CUTOFF TYPE Cut_Poly7) and a Blip5 embedding (ETA 1 "
                     "over the spacing of its CENTRES, REFERENCE ZERO)");
  }
  SECTION("Cut_Dummy with a non-compact basis") {
    check_warns_once(kTwoBody + "TYPE2B D2_BP 2 2 Ta Ta\n"
                                "RCTYPE2B Cut_Dummy\nRCUT2B 5\n"
                                "CGRID2B 2 3\nSGRID2B 1 1\n",
                     "smoothness: RCTYPE2B Cut_Dummy at RCUT2B",
                     "RCTYPE2B Cut_Dummy: discontinuous at RCUT2B, where the "
                     "Gaussian pair basis functions do not vanish; the "
                     "cutoff Cut_Poly7 or Cut_PT gives C^3");
  }
}

/* Pins: no notice of a part below C^3 for C^3 models: D2_Blip5 whose
 * supports end inside RCUT2B (or at it: C^4) under Cut_Dummy, D2_BP under
 * Cut_PT, a DM_Embed block of a Blip5 density and embedding without an
 * envelope, and the potential of tadah expand (D2_Blip5 and DM_Embed under
 * Cut_Dummy and CUTOFF NONE, every support ending at its cutoff). */
TEST_CASE("a C^3 model does not warn", "[smoothness][warning]") {
  Scratch dir;
  SECTION("D2_Blip5 ending inside RCUT2B under Cut_Dummy") {
    const Files f = files(dir, kTwoBody + "TYPE2B D2_Blip5 2 2 Ta Ta\n"
                                          "RCTYPE2B Cut_Dummy\nRCUT2B 5\n"
                                          "CGRID2B 1.5 3\nSGRID2B 1.5 1.5\n");
    check_no_warning(f.config);
    check_no_warning(f.potential);
  }
  SECTION("D2_BP under Cut_PT") {
    const Files f = files(dir, kTwoBody + "TYPE2B D2_BP 2 2 Ta Ta\n"
                                          "RCTYPE2B Cut_PT\nRCUT2B 5\n"
                                          "CGRID2B 2 3\nSGRID2B 1 1\n");
    check_no_warning(f.config);
    check_no_warning(f.potential);
  }
  SECTION("DM_Embed of Blip5 functions") {
    const Files f = files(dir, embed(kBlip5Embedding));
    check_no_warning(f.config);
    check_no_warning(f.potential);
  }
  SECTION("the potential of tadah expand") {
    namespace ex = tadah::models::eam_expand;
    tadah::core::PeriodicTable::initialize();
    const std::string table_path =
        dir.write("expand.eam.alloy", "");  // the path, written below
    synthetic_setfl::write(table_path);
    tadah::models::EAMSetflIO table;
    table.read_setfl(table_path, "EAM");
    table.build_splines();
    ex::Settings s;
    s.lattice = "bcc";
    s.a0 = 3.3;
    const ex::Result res = ex::Expansion(table, s).run();
    std::ostringstream os;
    ex::potential(res, "Ta").write_potential(os, 17);
    const std::string pot = dir.write("expand.tadah", os.str());
    check_no_warning(tadah::core::parse_potential_file(pot));
  }
}
