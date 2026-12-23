// SPDX-License-Identifier: LGPL-2.1-or-later
/* A descriptor is built from a context by its constructor, which refuses a
 * context it cannot evaluate: grids of different sizes, an Lmax above 6, a
 * KDEG2B list of another length than CGRID2B or with a degree other than 3
 * or 5, a negative Mie exponent. The library has no other way to give a
 * descriptor new parameters: a caller with a new context builds a new
 * descriptor (or a new DC_Selector), and the constructor's checks apply.
 *
 * The contexts below are those that D_Base::reinit (removed in Tadah! 2.0.0)
 * accepted although the constructors refused them; on the descriptor it
 * updated, the next evaluation read or wrote out of bounds
 * (AddressSanitizer: heap-buffer-overflow in D2_Blip, D2_Blip5, D2_BP,
 * DM_Blip, DM_EAD, DM_mRLR and DM_PS_SQ; a read past the factorial table at
 * Lmax 7 in DM_EAD, DM_Blip, DM_mBlip and DM_PS_SQ). Each is refused by the
 * constructor.
 */

#include "catch2/catch.hpp"
#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/descriptors/d_all.h>
#include <tadah/models/descriptors/descriptor_text.h>

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace tadah::core;
using namespace tadah::models;

namespace {

const double kRc = 5.0;

/* Many-body context: TYPEMB <label> <Lmax> 1 1 H H (the DM_Blip / DM_EAD
 * layout). */
Context mb_ctx(const std::string &label, int lmax, const std::string &cg,
               const std::string &sg) {
  Context c;
  c.add("RCTYPEMB", "Cut_Cos");
  c.add("RCUTMB", kRc);
  c.remove("INITMB");
  c.add("INITMB", "true");
  for (const std::string &t :
       {label, std::to_string(lmax), std::string("1"), std::string("1"),
        std::string("H"), std::string("H")})
    c.add("TYPEMB", t);
  c.add("CGRIDMB", cg);
  c.add("SGRIDMB", sg);
  return c;
}

/* DM_PS_SQ: TYPEMB DM_PS_SQ <Lmax> <Lmax> <Lmax>. */
Context ps_ctx(int lmax, const std::string &cg, const std::string &sg) {
  Context c;
  c.add("RCTYPEMB", "Cut_Cos");
  c.add("RCUTMB", kRc);
  c.remove("INITMB");
  c.add("INITMB", "true");
  c.add("TYPEMB", "DM_PS_SQ");
  for (int k = 0; k < 3; ++k) c.add("TYPEMB", lmax);
  c.add("CGRIDMB", cg);
  c.add("SGRIDMB", sg);
  return c;
}

/* The DM_mEAD layout: TYPEMB <label> <Lmax> 1 1 2 2 H H, with CEMBFUNC and
 * SEMBFUNC. */
Context mead_ctx(const std::string &label, int lmax, const std::string &cg,
                 const std::string &sg, const std::string &cemb) {
  Context c;
  c.add("RCTYPEMB", "Cut_Cos");
  c.add("RCUTMB", kRc);
  c.remove("INITMB");
  c.add("INITMB", "true");
  c.add("CGRIDMB", cg);
  c.add("SGRIDMB", sg);
  c.add("CEMBFUNC", cemb);
  c.add("SEMBFUNC", "1.0 1.0");
  for (const std::string &t :
       {label, std::to_string(lmax), std::string("1"), std::string("1"),
        std::string("2"), std::string("2"), std::string("H"),
        std::string("H")})
    c.add("TYPEMB", t);
  return c;
}

/* Two-body context: TYPE2B <label> 1 1 H H. */
Context d2_ctx(const std::string &label, const std::string &cg,
               const std::string &sg) {
  Context c;
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCUT2B", kRc);
  c.remove("INIT2B");
  c.add("INIT2B", "true");
  for (const std::string &t :
       {label, std::string("1"), std::string("1"), std::string("H"),
        std::string("H")})
    c.add("TYPE2B", t);
  c.add("CGRID2B", cg);
  c.add("SGRID2B", sg);
  return c;
}

/* D2_Knot5: TYPE2B D2_Knot5 3 <n> H H, three knots, KDEG2B @p kdeg. */
Context knot5_ctx(const std::string &kdeg, int n) {
  Context c;
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCUT2B", kRc);
  c.remove("INIT2B");
  c.add("INIT2B", "true");
  for (const std::string &t :
       {std::string("D2_Knot5"), std::string("3"), std::to_string(n),
        std::string("H"), std::string("H")})
    c.add("TYPE2B", t);
  c.add("CGRID2B", "2.5 3.5 4.5");
  c.add("KDEG2B", kdeg);
  return c;
}

/* D2_MIE: TYPE2B D2_MIE <n> <m> H H. */
Context mie_ctx(const std::string &n, const std::string &m) {
  Context c;
  c.add("RCTYPE2B", "Cut_Cos");
  c.add("RCUT2B", kRc);
  c.remove("INIT2B");
  c.add("INIT2B", "true");
  for (const std::string &t :
       {std::string("D2_MIE"), n, m, std::string("H"), std::string("H")})
    c.add("TYPE2B", t);
  return c;
}

struct Refused {
  std::string what;                // the descriptor and the context
  std::function<void()> build;     // builds the descriptor
  std::string named;               // a word the refusal has
};

}  // namespace

/* Pins: the constructor of each descriptor refuses the contexts that
 * D_Base::reinit accepted: CGRID 2.0 3.0 4.0 4.5 with SGRID 1.0 1.0 for
 * D2_Blip, D2_Blip5, D2_BP, DM_Blip, DM_EAD, DM_mRLR (CEMBFUNC of four
 * values) and DM_PS_SQ (CGRIDMB 2.5 3.0 with SGRIDMB 1.0 for DM_mBlip);
 * Lmax 7 for DM_EAD, DM_Blip, DM_mBlip and DM_PS_SQ; KDEG2B 4 3 (two
 * degrees for three knots) and 4 4 4 (a degree other than 3 or 5) for
 * D2_Knot5; a negative Mie exponent (-6 12) for D2_MIE. Each throws, and
 * the message names the key, the limit or the descriptor (CGRID, "of at
 * most 6", KDEG2B, D2_MIE); each descriptor builds from the same context
 * with consistent values.
 * Before the fix: passes as well (a pin: the constructors already refused
 * these contexts; D_Base::reinit, which skipped their checks, accepted
 * each of them, and the descriptor it updated then read or wrote out of
 * bounds). */
TEST_CASE("A descriptor's constructor refuses the contexts D_Base::reinit "
          "accepted",
          "[descriptor][constructor][refusal]") {
  PeriodicTable::initialize();
  const std::string grid4 = "2.0 3.0 4.0 4.5", sgrid2 = "1.0 1.0";
  const std::vector<Refused> refused = {
      {"D2_Blip, 4 CGRID2B and 2 SGRID2B",
       [&] { D2_Blip d(d2_ctx("D2_Blip", grid4, sgrid2)); }, "CGRID2B"},
      {"D2_Blip5, 4 CGRID2B and 2 SGRID2B",
       [&] { D2_Blip5 d(d2_ctx("D2_Blip5", grid4, sgrid2)); }, "CGRID2B"},
      {"D2_BP, 4 CGRID2B and 2 SGRID2B",
       [&] { D2_BP d(d2_ctx("D2_BP", grid4, sgrid2)); }, "CGRID2B"},
      {"D2_Knot5, KDEG2B 4 3 for 3 knots",
       [&] { D2_Knot5 d(knot5_ctx("4 3", 3)); }, "KDEG2B"},
      {"D2_Knot5, KDEG2B 4 4 4",
       [&] { D2_Knot5 d(knot5_ctx("4 4 4", 3)); }, "KDEG2B"},
      {"D2_MIE, exponents -6 12", [&] { D2_MIE d(mie_ctx("-6", "12")); },
       "D2_MIE"},
      {"DM_Blip, 4 CGRIDMB and 2 SGRIDMB",
       [&] { DM_Blip d(mb_ctx("DM_Blip", 1, grid4, sgrid2)); }, "CGRIDMB"},
      {"DM_Blip, Lmax 7",
       [&] { DM_Blip d(mb_ctx("DM_Blip", 7, "2.0 3.0", sgrid2)); }, "of at most 6"},
      {"DM_EAD, 4 CGRIDMB and 2 SGRIDMB",
       [&] { DM_EAD d(mb_ctx("DM_EAD", 1, grid4, sgrid2)); }, "CGRIDMB"},
      {"DM_EAD, Lmax 7",
       [&] { DM_EAD d(mb_ctx("DM_EAD", 7, "2.0 3.0", sgrid2)); }, "of at most 6"},
      {"DM_mBlip, 2 CGRIDMB and 1 SGRIDMB",
       [&] {
         DM_mEAD<F_Blip> d(mead_ctx("DM_mBlip", 1, "2.5 3.0", "1.0", "0.5 1.0"));
       },
       "CGRIDMB"},
      {"DM_mBlip, Lmax 7",
       [&] {
         DM_mEAD<F_Blip> d(mead_ctx("DM_mBlip", 7, "2.5", "1.0", "0.5 1.0"));
       },
       "of at most 6"},
      {"DM_mRLR, 4 CGRIDMB, 2 SGRIDMB and 4 CEMBFUNC",
       [&] {
         DM_mEAD<F_RLR> d(
             mead_ctx("DM_mRLR", 1, grid4, sgrid2, "0.5 1.0 1.5 2.0"));
       },
       "CGRIDMB"},
      {"DM_PS_SQ, 4 CGRIDMB and 2 SGRIDMB",
       [&] { DM_Poly<F_SQ> d(ps_ctx(1, grid4, sgrid2)); }, "CGRIDMB"},
      {"DM_PS_SQ, Lmax 7",
       [&] { DM_Poly<F_SQ> d(ps_ctx(7, "2.0 3.0", sgrid2)); }, "of at most 6"}};
  for (const Refused &r : refused) {
    INFO(r.what);
    CHECK_THROWS_WITH(r.build(), Catch::Contains(r.named));
  }

  // The same descriptors from consistent contexts build.
  CHECK_NOTHROW(D2_Blip(d2_ctx("D2_Blip", "2.0 3.0", sgrid2)));
  CHECK_NOTHROW(D2_Blip5(d2_ctx("D2_Blip5", "2.0 3.0", sgrid2)));
  CHECK_NOTHROW(D2_BP(d2_ctx("D2_BP", "2.0 3.0", sgrid2)));
  CHECK_NOTHROW(D2_Knot5(knot5_ctx("5 3 5", 3)));
  CHECK_NOTHROW(D2_MIE(mie_ctx("6", "12")));
  CHECK_NOTHROW(DM_Blip(mb_ctx("DM_Blip", 6, "2.0 3.0", sgrid2)));
  CHECK_NOTHROW(DM_EAD(mb_ctx("DM_EAD", 6, "2.0 3.0", sgrid2)));
  CHECK_NOTHROW(
      DM_mEAD<F_Blip>(mead_ctx("DM_mBlip", 1, "2.5", "1.0", "0.5 1.0")));
  CHECK_NOTHROW(
      DM_mEAD<F_RLR>(mead_ctx("DM_mRLR", 1, "2.0 3.0", sgrid2, "0.5 1.0")));
  CHECK_NOTHROW(DM_Poly<F_SQ>(ps_ctx(1, "2.0 3.0", sgrid2)));
}

/* Pins: a many-body descriptor refuses its TYPEMB line naming the label,
 * the L or the keys and their sizes, and no C++ name:
 * - L 7 for DM_PS_SQ, DM_mBlip, DM_EAD and DM_Blip: "TYPEMB <label> takes
 *   an L (the maximum angular momentum number) of at most 6, not 7";
 * - DM_PS_SQ with CGRIDMB of 2 values and SGRIDMB of 1: "TYPEMB DM_PS_SQ
 *   takes as many SGRIDMB values as CGRIDMB values, but CGRIDMB has 2
 *   values and SGRIDMB 1";
 * - DM_mRLR with CEMBFUNC of 3 values for 2 CGRIDMB values, and DM_mSQRT
 *   with SEMBFUNC of 2 values for 1 SGRIDMB value: "TYPEMB <label> takes
 *   one <key> value per <grid> value, but ...";
 * - DM_mBlip and DM_mBlipEnv with grids of 2 values: "TYPEMB <label> takes
 *   one CGRIDMB value and one SGRIDMB value, but ...";
 * - DM_mBlip with SEMBFUNC of 2 values and CEMBFUNC of 3: "TYPEMB DM_mBlip
 *   takes as many SEMBFUNC values as CEMBFUNC values, but ...".
 * Before the fix: "DM_Poly: Lmax > 6 is not supported (requested 7).",
 * "DM_mEAD: Lmax > 6 ...", "DM_EAD: Lmax>6 not supported (requested 7).",
 * "DM_Blip: Lmax>6 not supported.", "DM_Poly: CGRIDMB and SGRIDMB sizes
 * differ.", "F_RLR: size of CEMBFUNC does not match declared size.",
 * "F_SQRT: size of SEMBFUNC ...", "F_Blip: requires CGRIDMB and SGRIDMB of
 * size 1, got 2 and 2.", "F_mEnv: requires ..." and "F_Blip: SEMBFUNC and
 * CEMBFUNC must have the same size, got 2 and 3.". */
TEST_CASE("A many-body descriptor refuses its TYPEMB line naming the label, "
          "L and the keys, without a C++ name",
          "[descriptor][constructor][refusal]") {
  PeriodicTable::initialize();
  const auto refusal = [](const std::function<void()> &build) {
    try {
      build();
    } catch (const std::exception &e) {
      return std::string(e.what());
    }
    return std::string("(nothing thrown)");
  };
  const std::string sgrid2 = "1.0 1.0";
  const auto l7 = [](const std::string &label) {
    return "TYPEMB " + label +
           " takes an L (the maximum angular momentum number) of at most 6, "
           "not 7";
  };
  CHECK(refusal([&] { DM_Poly<F_SQ> d(ps_ctx(7, "2.0 3.0", sgrid2)); }) ==
        l7("DM_PS_SQ"));
  CHECK(refusal([&] {
          DM_mEAD<F_Blip> d(mead_ctx("DM_mBlip", 7, "2.5", "1.0", "0.5 1.0"));
        }) == l7("DM_mBlip"));
  CHECK(refusal([&] { DM_EAD d(mb_ctx("DM_EAD", 7, "2.0 3.0", sgrid2)); }) ==
        l7("DM_EAD"));
  CHECK(refusal([&] { DM_Blip d(mb_ctx("DM_Blip", 7, "2.0 3.0", sgrid2)); }) ==
        l7("DM_Blip"));

  CHECK(refusal([&] { DM_Poly<F_SQ> d(ps_ctx(1, "2.0 3.0", "1.0")); }) ==
        "TYPEMB DM_PS_SQ takes as many SGRIDMB values as CGRIDMB values, but "
        "CGRIDMB has 2 values and SGRIDMB 1");
  CHECK(refusal([&] {
          DM_mEAD<F_RLR> d(
              mead_ctx("DM_mRLR", 1, "2.0 3.0", sgrid2, "0.5 1.0 1.5"));
        }) ==
        "TYPEMB DM_mRLR takes one CEMBFUNC value per CGRIDMB value, but "
        "CEMBFUNC has 3 values and CGRIDMB 2");
  CHECK(refusal([&] {
          DM_mEAD<F_SQRT> d(mead_ctx("DM_mSQRT", 1, "2.0", "1.0", "0.5"));
        }) ==
        "TYPEMB DM_mSQRT takes one SEMBFUNC value per SGRIDMB value, but "
        "SEMBFUNC has 2 values and SGRIDMB 1");
  CHECK(refusal([&] {
          DM_mEAD<F_Blip> d(
              mead_ctx("DM_mBlip", 1, "2.5 3.0", sgrid2, "0.5 1.0"));
        }) ==
        "TYPEMB DM_mBlip takes one CGRIDMB value and one SGRIDMB value, but "
        "CGRIDMB has 2 values and SGRIDMB 2");
  CHECK(refusal([&] {
          Context c = mead_ctx("DM_mBlipEnv", 1, "2.5 3.0", sgrid2, "0.5 1.0");
          c.add("RCUTENV", 0.6);
          DM_mEAD<F_mEnv<Cut_SinInv>> d(c);
        }) ==
        "TYPEMB DM_mBlipEnv takes one CGRIDMB value and one SGRIDMB value, "
        "but CGRIDMB has 2 values and SGRIDMB 2");
  CHECK(refusal([&] {
          DM_mEAD<F_Blip> d(
              mead_ctx("DM_mBlip", 1, "2.5", "1.0", "0.5 1.0 1.5"));
        }) ==
        "TYPEMB DM_mBlip takes as many SEMBFUNC values as CEMBFUNC values, "
        "but SEMBFUNC has 2 values and CEMBFUNC 3");
}

/* Pins: D2_MIE refuses a TYPE2B line whose exponents n and m are not two
 * different positive numbers: an exponent of 0 (a component that is the
 * cutoff function alone), a negative one, or two equal ones, written alike
 * or not (two components that no fit tells apart). The message says what
 * D2_MIE takes and gives both values as the line writes them. Two
 * different positive exponents, the larger first or not, whole or not,
 * build a descriptor of two components as before. D2_MIE's text says what
 * it takes: its description two different exponents in either order, the
 * rows of n and m (descriptor_param_role) positive ones, of its first and
 * its second component; its message names them as the text does.
 * Before the fix: 0 6, 6 0, 0 0, 6 6, 6 6.0 and 2.5 2.5 build a
 * descriptor; -12 6 and 12 -6 are refused with "Both Mie exponents must by
 * positive", which gives neither value; the text says "Mie pair terms of
 * exponents n and m", "exponent of the repulsive term, r^-n" and "exponent
 * of the attractive term, r^-m". Before the rows name the components: the
 * description has no order, and the rows name the repulsive and the
 * attractive term, which the order of the exponents does not fix. */
TEST_CASE("D2_MIE refuses an exponent of 0 or less and two equal "
          "exponents, giving both values",
          "[descriptor][constructor][refusal][d2_mie]") {
  PeriodicTable::initialize();
  using Exponents = std::vector<std::pair<std::string, std::string>>;
  for (const auto &[n, m] :
       Exponents{{"0", "6"}, {"6", "0"}, {"0", "0"}, {"-12", "6"},
                 {"12", "-6"}, {"6", "6"}, {"6", "6.0"}, {"2.5", "2.5"}}) {
    INFO("TYPE2B D2_MIE " << n << " " << m);
    CHECK_THROWS_WITH(D2_MIE(mie_ctx(n, m)),
                      "D2_MIE takes two different positive exponents n and "
                      "m; the TYPE2B line gives n = " + n + ", m = " + m);
  }
  for (const auto &[n, m] : Exponents{{"12", "6"}, {"6", "12"}, {"7", "13"},
                                      {"1", "2"}, {"0.5", "9.5"}}) {
    INFO("TYPE2B D2_MIE " << n << " " << m);
    std::unique_ptr<D2_MIE> d;
    REQUIRE_NOTHROW(d = std::make_unique<D2_MIE>(mie_ctx(n, m)));
    CHECK(d->size() == 2);
  }
  const DescriptorText *text = descriptor_text("D2_MIE");
  REQUIRE(text != nullptr);
  CHECK(text->description ==
        "Mie pair terms of two different exponents n and m, in either order");
  CHECK(descriptor_param_role("D2_MIE", 0) ==
        "n, positive exponent of the first component, -r^-n.");
  CHECK(descriptor_param_role("D2_MIE", 1) ==
        "m, positive exponent of the second component, r^-m.");
}
