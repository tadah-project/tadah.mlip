// SPDX-License-Identifier: LGPL-2.1-or-later
#include "tadah_native_tolerance.hpp"
#include "catch2/catch.hpp"
#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/core/logger.h>
#include <tadah/core/number_format.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/eam/pot_curve_edit.h>
#include <tadah/models/descriptors/basis_dispatch.h>
#include <tadah/models/descriptors/d2/d2_knot5.h>
#include <tadah/models/descriptors/dm/dm_ream.h>
#include <tadah/models/descriptors/dm/embf0.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace tadah::models;
using namespace tadah::models::potedit;
using tadah::core::Context;

namespace {

struct EditFixture {
  EditFixture() { tadah::core::PeriodicTable::initialize(); }
};

void add_common(Context &c, const std::string &el) {
  c.add("MODEL", "M_BLR");
  c.add("MODEL", "BF_Linear");
  c.add("ATOM", el);
  c.add("WATOM", 1.0);
  c.add("BIAS", "false");
  c.add("NORM", "false");
  c.add("FORCE", "false");
  c.add("STRESS", "false");
  c.add("LAMBDA", 0);
  c.add("OALGO", 2);
}

// A knot-family potential (deliberately UNSORTED grids — layouts are
// positional).
Context make_knot_pot() {
  Context c;
  add_common(c, "Ta");
  c.add("INIT2B", "true");
  c.add("TYPE2B", "D2_Knot5");
  c.add("TYPE2B", 3);
  c.add("TYPE2B", 0);
  c.add("TYPE2B", "Ta");
  c.add("TYPE2B", "Ta");
  for (double v : {5.0, 3.0, 4.2}) c.add("CGRID2B", v);
  c.add("RCUT2B", 5.0);  // == max knot (self-consistent)
  c.add("RCTYPE2B", "Cut_Dummy");
  c.add("INITMB", "true");
  c.add("TYPEMB", "DM_REAM");
  c.add("TYPEMB", 2);  // bcode Knot5
  c.add("TYPEMB", 2);  // nC
  c.add("TYPEMB", 0);  // nS
  c.add("TYPEMB", 2);  // nAmp
  c.add("TYPEMB", 3);  // nEc
  c.add("TYPEMB", 0);  // nEs
  c.add("TYPEMB", 0);  // nKd
  c.add("TYPEMB", 0);  // nKe
  c.add("TYPEMB", "Ta");
  c.add("TYPEMB", "Ta");
  for (double v : {4.8, 2.5}) c.add("CGRIDMB", v);
  for (double v : {0.01, -1.2}) c.add("AMPGRIDMB", v);
  c.add("RHOFORM", "SIGNED");  // a negative amplitude: SIGNED only
  for (double v : {0.9, -2.9, 0.1}) c.add("CEMBFUNC", v);
  c.add("RCUTMB", 4.8);
  c.add("RCTYPEMB", "Cut_Dummy");
  for (double v : {1.5, -900.0, 12.0, 220.0, -160.0, 5300.0})
    c.add("WEIGHTS", v);
  c.add("FIXINDEX", "1-6");
  for (double v : {1.5, -900.0, 12.0, 220.0, -160.0, 5300.0})
    c.add("FIXWEIGHT", v);
  return c;
}

// Blip-family pot (bcode 0, width keys everywhere).
Context make_blip_pot() {
  Context c;
  add_common(c, "Cu");
  c.add("INIT2B", "true");
  c.add("TYPE2B", "D2_Blip");
  c.add("TYPE2B", 3);
  c.add("TYPE2B", 3);
  c.add("TYPE2B", "Cu");
  c.add("TYPE2B", "Cu");
  for (double v : {5.0, 3.0, 4.2}) c.add("CGRID2B", v);
  for (double v : {1.2, 1.0, 1.4}) c.add("SGRID2B", v);
  c.add("RCUT2B", 5.0);
  c.add("RCTYPE2B", "Cut_Dummy");
  c.add("INITMB", "true");
  c.add("TYPEMB", "DM_REAM");
  c.add("TYPEMB", 0);  // bcode Blip
  c.add("TYPEMB", 2);
  c.add("TYPEMB", 2);
  c.add("TYPEMB", 2);
  c.add("TYPEMB", 3);
  c.add("TYPEMB", 3);
  c.add("TYPEMB", 0);
  c.add("TYPEMB", 0);
  c.add("TYPEMB", "Cu");
  c.add("TYPEMB", "Cu");
  for (double v : {4.8, 2.5}) c.add("CGRIDMB", v);
  for (double v : {1.0, 1.1}) c.add("SGRIDMB", v);
  for (double v : {0.01, -1.2}) c.add("AMPGRIDMB", v);
  c.add("RHOFORM", "SIGNED");  // a negative amplitude: SIGNED only
  for (double v : {0.9, 2.9, 0.1}) c.add("CEMBFUNC", v);
  for (double v : {1.5, 2.0, 1.8}) c.add("SEMBFUNC", v);
  c.add("RCUTMB", 4.8);
  c.add("RCTYPEMB", "Cut_Dummy");
  for (double v : {1.5, -900.0, 12.0, 220.0, -160.0, 5300.0})
    c.add("WEIGHTS", v);
  c.add("FIXINDEX", "1-6");
  for (double v : {1.5, -900.0, 12.0, 220.0, -160.0, 5300.0})
    c.add("FIXWEIGHT", v);
  return c;
}

// Pure two-body knot pot (the seed shape of a two-body nested fit: TYPE2B only, no
// TYPEMB/INITMB anywhere, WEIGHTS = one per pair basis function).
Context make_pure2b_pot() {
  Context c;
  add_common(c, "Kr");
  c.add("INIT2B", "true");
  c.add("TYPE2B", "D2_Knot5");
  c.add("TYPE2B", 3);
  c.add("TYPE2B", 0);
  c.add("TYPE2B", "Kr");
  c.add("TYPE2B", "Kr");
  for (double v : {5.0, 3.0, 4.2}) c.add("CGRID2B", v);
  c.add("RCUT2B", 5.0);
  c.add("RCTYPE2B", "Cut_Dummy");
  for (double v : {1.5, -900.0, 12.0}) c.add("WEIGHTS", v);
  c.add("FIXINDEX", "1-3");
  for (double v : {1.5, -900.0, 12.0}) c.add("FIXWEIGHT", v);
  return c;
}

// Knot pair channel + a FOREIGN (non-DM_REAM) many-body descriptor: the
// pair block is the WEIGHTS prefix; the many-body tail must ride along
// opaquely and every MB key must survive untouched.
Context make_foreign_mb_pot() {
  Context c;
  add_common(c, "Ta");
  c.add("INIT2B", "true");
  c.add("TYPE2B", "D2_Knot5");
  c.add("TYPE2B", 3);
  c.add("TYPE2B", 0);
  c.add("TYPE2B", "Ta");
  c.add("TYPE2B", "Ta");
  for (double v : {5.0, 3.0, 4.2}) c.add("CGRID2B", v);
  c.add("RCUT2B", 5.0);
  c.add("RCTYPE2B", "Cut_Dummy");
  c.add("INITMB", "true");
  c.add("TYPEMB", "DM_Blip");
  c.add("TYPEMB", 2);
  c.add("TYPEMB", 2);
  c.add("TYPEMB", "Ta");
  c.add("TYPEMB", "Ta");
  c.add("CGRIDMB", "2.5 4.0");
  c.add("SGRIDMB", "1.0 1.2");
  c.add("RCUTMB", 4.6);
  c.add("RCTYPEMB", "Cut_Cos");
  // WEIGHTS = [3 pair | 2 many-body]
  for (double v : {1.5, -900.0, 12.0, 7.0, -3.0}) c.add("WEIGHTS", v);
  c.add("FIXINDEX", "1-5");
  for (double v : {1.5, -900.0, 12.0, 7.0, -3.0}) c.add("FIXWEIGHT", v);
  return c;
}

}  // namespace

TEST_CASE_METHOD(EditFixture,
                 "potedit: bump_channel_halfwidth and the cutoff-kind probe",
                 "[potedit][rcut]") {
  SECTION("half-width table") {
    Context blip = make_blip_pot();  // D2_Blip + DM_REAM bcode 0
    REQUIRE(bump_channel_halfwidth(blip, "2B") == 2.0);
    REQUIRE(bump_channel_halfwidth(blip, "MB") == 2.0);

    Context blip5 = make_blip_pot();
    blip5.remove("TYPE2B");
    blip5.add("TYPE2B", "D2_Blip5");
    blip5.add("TYPE2B", 3);
    blip5.add("TYPE2B", 3);
    blip5.add("TYPE2B", "Cu");
    blip5.add("TYPE2B", "Cu");
    REQUIRE(bump_channel_halfwidth(blip5, "2B") == 3.0);

    Context mb5 = make_blip_pot();
    mb5.remove("TYPEMB");
    mb5.add("TYPEMB", "DM_REAM");
    mb5.add("TYPEMB", 3);  // bcode Blip5
    for (int v : {2, 2, 2, 3, 3, 0, 0}) mb5.add("TYPEMB", v);
    mb5.add("TYPEMB", "Cu");
    mb5.add("TYPEMB", "Cu");
    REQUIRE(bump_channel_halfwidth(mb5, "MB") == 3.0);

    Context knot = make_knot_pot();  // D2_Knot5 + DM_REAM bcode 2
    REQUIRE_FALSE(bump_channel_halfwidth(knot, "2B").has_value());
    REQUIRE_FALSE(bump_channel_halfwidth(knot, "MB").has_value());
    Context empty;
    REQUIRE_FALSE(bump_channel_halfwidth(empty, "2B").has_value());
  }
  SECTION("cutoff-kind probe") {
    Context blip = make_blip_pot();
    REQUIRE(channel_cutoff_is_discontinuous(blip, "2B"));  // Cut_Dummy
    Context foreign = make_foreign_mb_pot();
    REQUIRE_FALSE(channel_cutoff_is_discontinuous(foreign, "MB"));  // Cut_Cos
    Context absent = make_blip_pot();
    absent.remove("RCTYPE2B");  // descriptor ctor default is Cut_Dummy
    REQUIRE(channel_cutoff_is_discontinuous(absent, "2B"));
    Context smooth = make_blip_pot();
    smooth.remove("RCTYPE2B");
    smooth.add("RCTYPE2B", "Cut_Poly");
    REQUIRE_FALSE(channel_cutoff_is_discontinuous(smooth, "2B"));
  }
}

TEST_CASE_METHOD(EditFixture, "potedit: derived/normalized knot RCUT",
                 "[potedit]") {
  SECTION("knot channels derive, blip channels return nullopt") {
    Context k = make_knot_pot();
    REQUIRE(derived_knot_rcut(k, "2B").value() == Approx(5.0));
    REQUIRE(derived_knot_rcut(k, "MB").value() == Approx(4.8));
    Context b = make_blip_pot();
    REQUIRE(!derived_knot_rcut(b, "2B").has_value());
    REQUIRE(!derived_knot_rcut(b, "MB").has_value());
  }
  SECTION("normalize rewrites a stale stated RCUT and is idempotent") {
    Context k = make_knot_pot();
    k.remove("RCUT2B");
    k.add("RCUT2B", 5.3);  // stale: table cutoff instead of max knot
    REQUIRE(normalize_knot_rcut(k, "test"));
    REQUIRE(k.get<double>("RCUT2B") == Approx(5.0));
    REQUIRE(k.get<double>("RCUTMB") == Approx(4.8));  // was consistent
    REQUIRE(k.get<double>("RCUT2BMAX") == Approx(5.0));  // internal key
    REQUIRE_FALSE(normalize_knot_rcut(k, "test"));  // second call: no-op
  }
  SECTION("blip pots are never modified") {
    Context b = make_blip_pot();
    REQUIRE_FALSE(normalize_knot_rcut(b, "test"));
    REQUIRE(b.get<double>("RCUT2B") == 5.0);
  }
  SECTION("a consistent stated RCUT is left alone") {
    Context k = make_knot_pot();
    REQUIRE_FALSE(normalize_knot_rcut(k, "test"));
    REQUIRE(k.get<double>("RCUT2B") == 5.0);
  }
}

/* Pins: normalize_knot_rcut with a list of notes rewrites the stated
 * cutoff as the logging form does and hands the caller the message instead
 * of logging it (tadah hpo journals it as a WARNING of the run): a stale
 * RCUT2B 5.3 gives one note of level WARNING, "test: RCUT2B 5.3 is above
 * the largest knot (5): the knot basis vanishes at its largest knot, so the
 * cutoff of a D2_Knot5 line is 5, which the CGRID2B knot positions set."
 * (the text the logging form prints), and nothing on standard output; a gap of
 * 3e-13 one note of level INFO; a consistent cutoff none.
 * Before the fix: there was no such form (the case does not compile
 * against the header without it). */
TEST_CASE_METHOD(EditFixture,
                 "potedit: normalize_knot_rcut hands its notes to a caller "
                 "that journals them",
                 "[potedit][notes]") {
  auto &log = tadah::core::Logger::instance();
  const auto old_level = log.getLogLevel();
  log.setLogLevel(tadah::core::LogLevel::INFO);
  const auto normalize = [](Context &k, std::vector<KnotRcutNote> &notes,
                            std::string &printed) {
    std::ostringstream captured;
    std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
    const bool changed = normalize_knot_rcut(k, "test", notes);
    std::cout.rdbuf(old_buf);
    printed = captured.str();
    return changed;
  };
  std::string printed;
  {
    Context k = make_knot_pot();
    k.remove("RCUT2B");
    k.add("RCUT2B", 5.3);
    std::vector<KnotRcutNote> notes;
    REQUIRE(normalize(k, notes, printed));
    CHECK(k.get<double>("RCUT2B") == 5.0);
    REQUIRE(notes.size() == 1u);
    CHECK(notes[0].level == tadah::core::LogLevel::WARNING);
    CHECK(notes[0].text ==
          "test: RCUT2B 5.3 is above the largest knot (5): the knot basis "
          "vanishes at its largest knot, so the cutoff of a D2_Knot5 line is "
          "5, which the CGRID2B knot positions set.");
    CHECK(printed.empty());
  }
  {
    Context k = make_knot_pot();
    k.remove("RCUT2B");
    k.add("RCUT2B", 5.0 + 3e-13);
    std::vector<KnotRcutNote> notes;
    REQUIRE(normalize(k, notes, printed));
    REQUIRE(notes.size() == 1u);
    CHECK(notes[0].level == tadah::core::LogLevel::INFO);
    CHECK(printed.empty());
  }
  {
    Context k = make_knot_pot();
    std::vector<KnotRcutNote> notes;
    REQUIRE_FALSE(normalize(k, notes, printed));
    CHECK(notes.empty());
  }
  log.setLogLevel(old_level);
}

TEST_CASE_METHOD(EditFixture,
                 "potedit: normalize_knot_rcut rewrites ANY difference "
                 "exactly, WARNING only above 1e-9 relative",
                 "[potedit][lossless]") {
  // Every consumer (train, predict, hpo) must evaluate the
  // same cutoff as hpo's per-evaluation derivation, so no dead band: a
  // stated value 3e-13 off (the <= 1.5.0 12-decimal CGRID gap) is fixed
  // too, quietly (INFO); a real mismatch still warns.
  auto &log = tadah::core::Logger::instance();
  const auto old_level = log.getLogLevel();
  log.setLogLevel(tadah::core::LogLevel::WARNING);
  auto normalize_capturing = [](Context &k, std::string &out) {
    std::ostringstream captured;
    std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
    const bool changed = normalize_knot_rcut(k, "test");
    std::cout.rdbuf(old_buf);
    out = captured.str();
    return changed;
  };
  std::string text;
  for (double off : {3e-13, -3e-13, 1e-11, -1e-11}) {
    INFO("offset " << off);
    Context k = make_knot_pot();
    k.remove("RCUT2B");
    k.add("RCUT2B", 5.0 + off);
    REQUIRE(normalize_capturing(k, text));
    CHECK(k.get<double>("RCUT2B") == 5.0);    // exact, not Approx
    CHECK(k.get<double>("RCUT2BMAX") == 5.0);
    CHECK(text.find("WARNING") == std::string::npos);
    REQUIRE_FALSE(normalize_capturing(k, text));  // idempotent
  }
  for (double off : {1e-8, -1e-8, 0.3}) {
    INFO("offset " << off);
    Context k = make_knot_pot();
    k.remove("RCUT2B");
    k.add("RCUT2B", 5.0 + off);
    REQUIRE(normalize_capturing(k, text));
    CHECK(k.get<double>("RCUT2B") == 5.0);
    CHECK(text.find("RCUT2B") != std::string::npos);
    // the stated value is printed exactly (it may differ in digit 13)
    CHECK(text.find(tadah::core::format_roundtrip(5.0 + off)) !=
          std::string::npos);
  }
  log.setLogLevel(old_level);
}

TEST_CASE_METHOD(EditFixture,
                 "potedit: normalize_knot_rcut under a smooth cutoff warns "
                 "that pair_style tadah reads the stated RCUT",
                 "[potedit][lossless]") {
  // Under a smooth RCTYPE the cutoff enters f_c(r) of every pair, and the
  // LAMMPS plugin (never modified) reads the stated RCUT: a legacy knot pot
  // with a 3e-13 gap then predicts differently in LAMMPS than in
  // tadah train and tadah predict. That must be visible at the default level; under
  // Cut_Dummy (prediction-exact) it stays INFO without the note.
  auto &log = tadah::core::Logger::instance();
  const auto old_level = log.getLogLevel();
  log.setLogLevel(tadah::core::LogLevel::WARNING);
  auto normalize_capturing = [](Context &k, std::string &out) {
    std::ostringstream captured;
    std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
    const bool changed = normalize_knot_rcut(k, "test");
    std::cout.rdbuf(old_buf);
    out = captured.str();
    return changed;
  };
  std::string text;
  for (const char *rctype : {"Cut_Cos", "Cut_Poly"}) {
    for (double off : {3e-13, -3e-13, 0.3}) {
      INFO(rctype << " offset " << off);
      Context k = make_knot_pot();
      k.remove("RCTYPE2B");
      k.add("RCTYPE2B", rctype);
      k.remove("RCUT2B");
      k.add("RCUT2B", 5.0 + off);
      REQUIRE(normalize_capturing(k, text));
      CHECK(k.get<double>("RCUT2B") == 5.0);
      CHECK(text.find("WARNING") != std::string::npos);
      CHECK(text.find("pair_style tadah") != std::string::npos);
      CHECK(text.find(tadah::core::format_roundtrip(5.0 + off)) !=
            std::string::npos);
      CHECK(text.find(", LAMMPS differs from tadah train and tadah predict "
                      "(relative RCUT2B gap ") != std::string::npos);
      CHECK(text.find(") until the potential is re-written — a potential "
                      "written by tadah train carries the derived value.") !=
            std::string::npos);
      REQUIRE_FALSE(normalize_capturing(k, text));  // idempotent, silent
      CHECK(text.empty());
    }
  }
  // the many-body knot channel follows its own RCTYPEMB
  {
    Context k = make_knot_pot();
    k.remove("RCTYPEMB");
    k.add("RCTYPEMB", "Cut_Cos");
    k.remove("RCUTMB");
    k.add("RCUTMB", 4.8 + 3e-13);
    REQUIRE(normalize_capturing(k, text));
    CHECK(text.find("WARNING") != std::string::npos);
    CHECK(text.find("RCUTMB") != std::string::npos);
    CHECK(text.find("pair_style tadah") != std::string::npos);
  }
  // hard cutoff: sub-1e-9 gap stays below WARNING, and no LAMMPS note
  {
    Context k = make_knot_pot();  // RCTYPE2B Cut_Dummy
    k.remove("RCUT2B");
    k.add("RCUT2B", 5.0 + 3e-13);
    log.setLogLevel(tadah::core::LogLevel::INFO);
    REQUIRE(normalize_capturing(k, text));
    CHECK(text.find("INFO") != std::string::npos);
    CHECK(text.find("WARNING") == std::string::npos);
    CHECK(text.find("pair_style tadah") == std::string::npos);
  }
  log.setLogLevel(old_level);
}

/* Pins: the message of normalize_knot_rcut says that the cutoff of a knot
 * channel is its largest knot, which the knot positions set, in impersonal
 * words: on the knot potential (D2_Knot5 knots up to 5, a knot DM_REAM
 * density up to 4.8, Cut_Dummy), "test: RCUT2B 2 is below the largest knot
 * (5): the cutoff of a D2_Knot5 line is its largest knot, 5, which the
 * CGRID2B knot positions set.", "test: RCUT2B 5.3 is above the largest knot
 * (5): the knot basis vanishes at its largest knot, so the cutoff of a
 * D2_Knot5 line is 5, which the CGRID2B knot positions set." and, without
 * RCUTMB, "test: RCUTMB is missing: the cutoff of a knot DM_REAM density is
 * its largest knot, 4.8, which the CGRIDMB knot positions set."; no message
 * says "truncated", "SMALLER" or "To change".
 * Before the fix: "RCUT2B 2 is SMALLER than the largest knot (5) -- knots
 * beyond RCUT2B were silently truncated; using the derived value 5. To
 * change the effective cutoff, move the CGRID2B knot positions.", while no
 * knot is truncated (the cutoff is replaced before any use) and the last
 * sentence addresses the reader. */
TEST_CASE_METHOD(EditFixture,
                 "potedit: normalize_knot_rcut says that the cutoff of a "
                 "knot channel is its largest knot",
                 "[potedit]") {
  auto &log = tadah::core::Logger::instance();
  const auto old_level = log.getLogLevel();
  log.setLogLevel(tadah::core::LogLevel::WARNING);
  auto normalize_capturing = [](Context &k) {
    std::ostringstream captured;
    std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
    const bool changed = normalize_knot_rcut(k, "test");
    std::cout.rdbuf(old_buf);
    REQUIRE(changed);
    return captured.str();
  };
  std::vector<std::string> texts;
  {
    Context k = make_knot_pot();
    k.remove("RCUT2B");
    k.add("RCUT2B", 2.0);
    texts.push_back(normalize_capturing(k));
    CHECK(k.get<double>("RCUT2B") == 5.0);
    CHECK(texts.back().find(
              "test: RCUT2B 2 is below the largest knot (5): the cutoff of a "
              "D2_Knot5 line is its largest knot, 5, which the CGRID2B knot "
              "positions set.") != std::string::npos);
  }
  {
    Context k = make_knot_pot();
    k.remove("RCUT2B");
    k.add("RCUT2B", 5.3);
    texts.push_back(normalize_capturing(k));
    CHECK(texts.back().find(
              "test: RCUT2B 5.3 is above the largest knot (5): the knot "
              "basis vanishes at its largest knot, so the cutoff of a "
              "D2_Knot5 line is 5, which the CGRID2B knot positions set.") !=
          std::string::npos);
  }
  {
    Context k = make_knot_pot();
    k.remove("RCUTMB");
    texts.push_back(normalize_capturing(k));
    CHECK(k.get<double>("RCUTMB") == 4.8);
    CHECK(texts.back().find(
              "test: RCUTMB is missing: the cutoff of a knot DM_REAM density "
              "is its largest knot, 4.8, which the CGRIDMB knot positions "
              "set.") != std::string::npos);
  }
  for (const auto &text : texts) {
    INFO(text);
    CHECK(text.find("WARNING") != std::string::npos);
    CHECK(text.find("truncated") == std::string::npos);
    CHECK(text.find("SMALLER") == std::string::npos);
    CHECK(text.find("To change") == std::string::npos);
  }
  log.setLogLevel(old_level);
}

TEST_CASE_METHOD(EditFixture,
                 "potedit: derived/normalized knot RCUT of a pure two-body "
                 "potential",
                 "[potedit]") {
  SECTION("derived/normalized RCUT works without a many-body term") {
    Context k = make_pure2b_pot();
    k.remove("RCUT2B");
    k.add("RCUT2B", 6.3);  // stale headroom-style value
    REQUIRE(derived_knot_rcut(k, "2B").value() == Approx(5.0));
    REQUIRE(!derived_knot_rcut(k, "MB").has_value());
    REQUIRE(normalize_knot_rcut(k, "test"));
    REQUIRE(k.get<double>("RCUT2B") == Approx(5.0));
  }
}

/* Pins: normalize_knot_rcut derives the cutoff of each knot descriptor of
 * a joined line from its own knots, as that of a line of one knot
 * descriptor, so that the fits (tadah train, analysis check_bounds and hpo)
 * agree on it (a potential keeps its stated cutoffs:
 * normalize_potential_knot_rcut): TYPE2B D2_mJoin of D2_Knot5 (knots 2.5
 * 3.5 4.5) and D2_Blip with RCUT2B 5.3 5 becomes RCUT2B 4.5 5 (the
 * D2_Blip's 5 kept, RCUT2BMAX 5), with one WARNING naming the descriptor
 * and the entry of the key, as an OPTIM line numbers the whole key, "test:
 * TYPE2B descriptor 1 (D2_Knot5): RCUT2B (1) 5.3 is above the largest knot
 * (4.5): the knot basis vanishes at its largest knot, so the cutoff of a
 * D2_Knot5 descriptor is 4.5, which the CGRID2B knot positions set."; a
 * second call, and a joined line whose knot cutoff is its largest knot,
 * change nothing. TYPEMB DM_mJoin of DM_Blip and a knot DM_REAM density
 * (knots 4.6 3.0) with RCUTMB 5 5.2 becomes RCUTMB 5 4.6, its WARNING
 * "test: TYPEMB descriptor 2 (DM_REAM): RCUTMB (2) 5.2 is above the largest
 * knot (4.6): ... the cutoff of a knot DM_REAM density is 4.6, ...".
 * Before the fix: a joined line was left as stated (derived_knot_rcut
 * reads the line's first value, D2_mJoin): no change, no note; then the
 * note said "RCUT2B 5.3" and "the cutoff of a D2_Knot5 line", a line the
 * descriptor is not, without the entry. */
TEST_CASE("potedit: normalize_knot_rcut derives the cutoff of each knot "
          "descriptor of a joined line",
          "[potedit][notes][join]") {
  auto joined = [](const char *rcut) {
    Context c;
    c.add("ATOM", "Ta");
    c.add("INIT2B", "true");
    c.add("INITMB", "false");
    c.add("TYPE2B", "D2_mJoin D2_Knot5 3 3 Ta Ta D2_Blip 3 3 Ta Ta");
    c.add("RCTYPE2B", "Cut_Dummy Cut_Dummy");
    c.add("RCUT2B", rcut);
    c.add("CGRID2B", "2.5 3.5 4.5 2.5 3.0 3.5");
    c.add("KDEG2B", "5 5 5");
    c.add("SGRID2B", "2 2 2");
    return c;
  };
  Context k = joined("5.3 5.0");
  std::vector<KnotRcutNote> notes;
  REQUIRE(normalize_knot_rcut(k, "test", notes));
  REQUIRE(k.size("RCUT2B") == 2u);
  CHECK(k.get<double>("RCUT2B", 0) == 4.5);
  CHECK(k.get<double>("RCUT2B", 1) == 5.0);
  CHECK(k.get<double>("RCUT2BMAX") == 5.0);
  REQUIRE(notes.size() == 1u);
  CHECK(notes[0].level == tadah::core::LogLevel::WARNING);
  CHECK(notes[0].text ==
        "test: TYPE2B descriptor 1 (D2_Knot5): RCUT2B (1) 5.3 is above the "
        "largest knot (4.5): the knot basis vanishes at its largest knot, so "
        "the cutoff of a D2_Knot5 descriptor is 4.5, which the CGRID2B knot "
        "positions set.");
  notes.clear();
  CHECK_FALSE(normalize_knot_rcut(k, "test", notes));
  CHECK(notes.empty());
  Context same = joined("4.5 5.0");
  CHECK_FALSE(normalize_knot_rcut(same, "test", notes));
  CHECK(notes.empty());

  Context mb;
  mb.add("ATOM", "Ta");
  mb.add("INIT2B", "false");
  mb.add("INITMB", "true");
  mb.add("TYPEMB", "DM_mJoin DM_Blip 0 2 2 Ta Ta DM_REAM 2 2 0 2 3 0 0 0 "
                   "Ta Ta");
  mb.add("RCTYPEMB", "Cut_Dummy Cut_Dummy");
  mb.add("RCUTMB", "5.0 5.2");
  mb.add("CGRIDMB", "2.5 3.5 4.6 3.0");
  mb.add("SGRIDMB", "1.0 1.0");
  mb.add("AMPGRIDMB", "0.4 0.2");
  mb.add("CEMBFUNC", "0.0 0.5 1.0");
  REQUIRE(normalize_knot_rcut(mb, "test", notes));
  REQUIRE(mb.size("RCUTMB") == 2u);
  CHECK(mb.get<double>("RCUTMB", 0) == 5.0);
  CHECK(mb.get<double>("RCUTMB", 1) == 4.6);
  REQUIRE(notes.size() == 1u);
  CHECK(notes[0].text ==
        "test: TYPEMB descriptor 2 (DM_REAM): RCUTMB (2) 5.2 is above the "
        "largest knot (4.6): the knot basis vanishes at its largest knot, so "
        "the cutoff of a knot DM_REAM density is 4.6, which the CGRIDMB knot "
        "positions set.");
}

/* Pins: normalize_potential_knot_rcut, the form for a potential that tadah
 * predict evaluates with its coefficients, keeps the
 * stated cutoffs of a joined line, with which those coefficients were
 * fitted (Tadah! 1.5.0 fitted a joined line at its stated cutoffs and
 * wrote them), and derives that of a line of one knot descriptor as
 * normalize_knot_rcut does (every fit of such a line derives it): TYPE2B
 * D2_mJoin of D2_Knot5 (knots 2.5 3.5 4.5) and D2_Blip with RCUT2B 5.3 5
 * under Cut_Cos stays RCUT2B 5.3 5 (RCUT2BMAX 5.3), nothing logged and
 * false returned; a D2_Knot5 line alone with RCUT2B 5.3 and knots up to 5
 * becomes RCUT2B 5 with its WARNING ("test: RCUT2B 5.3 is above the
 * largest knot (5): ..."), true returned.
 * Before the fix: there was no such form (the case does not compile
 * against the header without it); predict called
 * normalize_knot_rcut, which made the joined line RCUT2B 4.5 5. */
TEST_CASE("potedit: normalize_potential_knot_rcut keeps the stated cutoffs "
          "of a joined line of a potential",
          "[potedit][notes][join]") {
  auto &log = tadah::core::Logger::instance();
  const auto old_level = log.getLogLevel();
  log.setLogLevel(tadah::core::LogLevel::INFO);
  const auto normalize = [](Context &k, std::string &printed) {
    std::ostringstream captured;
    std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
    const bool changed = normalize_potential_knot_rcut(k, "test");
    std::cout.rdbuf(old_buf);
    printed = captured.str();
    return changed;
  };
  std::string printed;
  {
    Context c;
    c.add("ATOM", "Ta");
    c.add("INIT2B", "true");
    c.add("INITMB", "false");
    c.add("TYPE2B", "D2_mJoin D2_Knot5 3 3 Ta Ta D2_Blip 3 3 Ta Ta");
    c.add("RCTYPE2B", "Cut_Cos Cut_Cos");
    c.add("RCUT2B", "5.3 5.0");
    c.add("CGRID2B", "2.5 3.5 4.5 2.5 3.0 3.5");
    c.add("KDEG2B", "5 5 5");
    c.add("SGRID2B", "2 2 2");
    CHECK_FALSE(normalize(c, printed));
    REQUIRE(c.size("RCUT2B") == 2u);
    CHECK(c.get<double>("RCUT2B", 0) == 5.3);
    CHECK(c.get<double>("RCUT2B", 1) == 5.0);
    CHECK(c.get<double>("RCUT2BMAX") == 5.3);
    CHECK(printed.empty());
  }
  {
    Context k = make_knot_pot();
    k.remove("RCUT2B");
    k.add("RCUT2B", 5.3);
    CHECK(normalize(k, printed));
    CHECK(k.get<double>("RCUT2B") == 5.0);
    CHECK_THAT(printed,
               Catch::Matchers::Contains(
                   "WARNING: test: RCUT2B 5.3 is above the largest knot (5): "
                   "the knot basis vanishes at its largest knot"));
  }
  log.setLogLevel(old_level);
}

/* Pins: under a smooth cutoff the note of a knot descriptor of a joined
 * line says only what the fit does: normalize_knot_rcut on TYPE2B D2_mJoin
 * of D2_Knot5 (knots 2.5 3.5 4.5) and D2_Blip with RCUT2B 5.3 5 under
 * Cut_Cos gives one WARNING, "test: TYPE2B descriptor 1 (D2_Knot5): RCUT2B
 * (1) 5.3 is above the largest knot (4.5): the knot basis vanishes at its
 * largest knot, so the cutoff of a D2_Knot5 descriptor is 4.5, which the
 * CGRID2B knot positions set.", without the note of a line of one knot
 * descriptor that pair_style tadah reads the stated cutoff and differs from
 * tadah predict on a potential file stating it: tadah predict takes the
 * stated cutoffs of a joined line too
 * (normalize_potential_knot_rcut).
 * Before the fix: the WARNING went on with "Under the smooth RCTYPE2B the
 * cutoff value enters every pair term, and pair_style tadah (LAMMPS) reads
 * the stated RCUT2B without re-deriving it: on a potential file stating
 * 5.3, LAMMPS differs from tadah train/predict/hpo ..."; then it said
 * "RCUT2B 5.3" and "the cutoff of a D2_Knot5 line", without the entry. */
TEST_CASE("potedit: the note of a knot descriptor of a joined line under a "
          "smooth cutoff says what the fit does",
          "[potedit][notes][join]") {
  Context c;
  c.add("ATOM", "Ta");
  c.add("INIT2B", "true");
  c.add("INITMB", "false");
  c.add("TYPE2B", "D2_mJoin D2_Knot5 3 3 Ta Ta D2_Blip 3 3 Ta Ta");
  c.add("RCTYPE2B", "Cut_Cos Cut_Cos");
  c.add("RCUT2B", "5.3 5.0");
  c.add("CGRID2B", "2.5 3.5 4.5 2.5 3.0 3.5");
  c.add("KDEG2B", "5 5 5");
  c.add("SGRID2B", "2 2 2");
  std::vector<KnotRcutNote> notes;
  REQUIRE(normalize_knot_rcut(c, "test", notes));
  CHECK(c.get<double>("RCUT2B", 0) == 4.5);
  REQUIRE(notes.size() == 1u);
  CHECK(notes[0].level == tadah::core::LogLevel::WARNING);
  CHECK(notes[0].text ==
        "test: TYPE2B descriptor 1 (D2_Knot5): RCUT2B (1) 5.3 is above the "
        "largest knot (4.5): the knot basis vanishes at its largest knot, so "
        "the cutoff of a D2_Knot5 descriptor is 4.5, which the CGRID2B knot "
        "positions set.");
}

namespace {
/* A D2_Blip5 line of 17 bumps, centres 2 to 6 A and eta 3 (support
 * half-width 1 A: the last support ends at 7 A), at the stated RCUT2B
 * `rcut` under the cutoff `rctype`. */
Context make_blip5_line(double rcut, const char *rctype = "Cut_Dummy") {
  Context c;
  add_common(c, "Ta");
  c.add("INIT2B", "true");
  c.add("INITMB", "false");
  c.add("TYPE2B", "D2_Blip5 17 17 Ta Ta");
  c.add("CGRID2B", "LIN 17 2.0 6.0");
  c.add("SGRID2B", "LIN 17 3.0 3.0");
  c.add("RCUT2B", rcut);
  c.add("RCTYPE2B", rctype);
  return c;
}
}  // namespace

/* Pins: under Cut_Dummy the cutoff a fit derives for a D2_Blip5 line is the
 * end of its last support, max(c + 3/eta): 7 for centres 2 to 6 and eta 3.
 * normalize_knot_rcut rewrites a stated RCUT2B 7.246 to 7 with one WARNING,
 * "test: RCUT2B 7.246 is above the end of the last support (7): every bump
 * vanishes at the end of its support, so under Cut_Dummy the cutoff of a
 * D2_Blip5 line is 7, which the CGRID2B centres and SGRID2B widths set.",
 * and a stated 6.5 with "test: RCUT2B 6.5 is below the end of the last
 * support (7): under Cut_Dummy the cutoff of a D2_Blip5 line is the end of
 * its last support, 7, ..."; a D2_Blip5 of a joined line takes its own
 * entry ("TYPE2B descriptor 2 (D2_Blip5): RCUT2B (2) 5 is above ... of a
 * D2_Blip5 descriptor is 4.5"). Nothing is derived under a smooth cutoff
 * (Cut_Cos), for D2_Blip, or for a width <= 0 (the descriptor's own error).
 * Before the fix: no cutoff was derived for a bump line, and RCUT2B stayed
 * as stated. */
TEST_CASE_METHOD(EditFixture,
                 "potedit: under Cut_Dummy the cutoff of a D2_Blip5 line is "
                 "the end of its last support",
                 "[potedit][notes][support]") {
  {
    Context c = make_blip5_line(7.246);
    CHECK(derived_support_rcut(c, "2B") == std::optional<double>(7.0));
    CHECK(derived_rcut(c, "2B") == std::optional<double>(7.0));
    CHECK_FALSE(derived_knot_rcut(c, "2B").has_value());
    CHECK_FALSE(derived_support_rcut(c, "MB").has_value());
    std::vector<KnotRcutNote> notes;
    REQUIRE(normalize_knot_rcut(c, "test", notes));
    CHECK(c.get<double>("RCUT2B") == 7.0);
    CHECK(c.get<double>("RCUTMAX") == 7.0);
    REQUIRE(notes.size() == 1u);
    CHECK(notes[0].level == tadah::core::LogLevel::WARNING);
    CHECK(notes[0].text ==
          "test: RCUT2B 7.246 is above the end of the last support (7): "
          "every bump vanishes at the end of its support, so under Cut_Dummy "
          "the cutoff of a D2_Blip5 line is 7, which the CGRID2B centres and "
          "SGRID2B widths set.");
    notes.clear();
    CHECK_FALSE(normalize_knot_rcut(c, "test", notes));
    CHECK(notes.empty());
  }
  {
    Context c = make_blip5_line(6.5);
    std::vector<KnotRcutNote> notes;
    REQUIRE(normalize_knot_rcut(c, "test", notes));
    CHECK(c.get<double>("RCUT2B") == 7.0);
    REQUIRE(notes.size() == 1u);
    CHECK(notes[0].text ==
          "test: RCUT2B 6.5 is below the end of the last support (7): under "
          "Cut_Dummy the cutoff of a D2_Blip5 line is the end of its last "
          "support, 7, which the CGRID2B centres and SGRID2B widths set.");
  }
  {
    Context c;
    add_common(c, "Ta");
    c.add("INIT2B", "true");
    c.add("INITMB", "false");
    c.add("TYPE2B", "D2_mJoin D2_Knot5 3 3 Ta Ta D2_Blip5 3 3 Ta Ta");
    c.add("RCTYPE2B", "Cut_Dummy Cut_Dummy");
    c.add("RCUT2B", "4.5 5.0");
    c.add("CGRID2B", "2.5 3.5 4.5 2.5 3.0 3.5");
    c.add("KDEG2B", "5 5 5");
    c.add("SGRID2B", "3 3 3");
    std::vector<KnotRcutNote> notes;
    REQUIRE(normalize_knot_rcut(c, "test", notes));
    CHECK(c.get<double>("RCUT2B", 0) == 4.5);
    CHECK(c.get<double>("RCUT2B", 1) == 4.5);
    REQUIRE(notes.size() == 1u);
    CHECK(notes[0].text ==
          "test: TYPE2B descriptor 2 (D2_Blip5): RCUT2B (2) 5 is above the "
          "end of the last support (4.5): every bump vanishes at the end of "
          "its support, so under Cut_Dummy the cutoff of a D2_Blip5 "
          "descriptor is 4.5, which the CGRID2B centres and SGRID2B widths "
          "set.");
  }
  {
    Context c = make_blip5_line(7.246, "Cut_Cos");
    CHECK_FALSE(derived_rcut(c, "2B").has_value());
    std::vector<KnotRcutNote> notes;
    CHECK_FALSE(normalize_knot_rcut(c, "test", notes));
    CHECK(c.get<double>("RCUT2B") == 7.246);
  }
  {
    Context c = make_blip5_line(7.246);
    c.remove("TYPE2B");
    c.add("TYPE2B", "D2_Blip 17 17 Ta Ta");
    CHECK_FALSE(derived_rcut(c, "2B").has_value());
  }
  {
    Context c = make_blip5_line(7.246);
    c.remove("SGRID2B");
    c.add("SGRID2B", "LIN 16 3.0 3.0");
    c.add("SGRID2B", 0.0);
    CHECK_FALSE(derived_support_rcut(c, "2B").has_value());
  }
}

/* Pins: a potential keeps the stated cutoff of a D2_Blip5 line under
 * Cut_Dummy (normalize_potential_knot_rcut, the form of tadah predict and
 * tadah upgrade): RCUT2B 7.246 stays 7.246, nothing is logged, false is
 * returned, so its energies and forces are those it gave before, in tadah
 * predict as in pair_style tadah, which reads the stated cutoff. */
TEST_CASE_METHOD(EditFixture,
                 "potedit: a potential keeps the stated cutoff of a D2_Blip5 "
                 "line under Cut_Dummy",
                 "[potedit][notes][support]") {
  Context c = make_blip5_line(7.246);
  std::ostringstream captured;
  std::streambuf *old_buf = std::cout.rdbuf(captured.rdbuf());
  const bool changed = normalize_potential_knot_rcut(c, "test");
  std::cout.rdbuf(old_buf);
  CHECK_FALSE(changed);
  CHECK(c.get<double>("RCUT2B") == 7.246);
  CHECK(captured.str().empty());
}
