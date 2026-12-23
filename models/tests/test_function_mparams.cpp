// SPDX-License-Identifier: LGPL-2.1-or-later
// test_function_mparams.cpp
//
// Function_Base::mparams(): the MPARAMS values each kernel and basis
// function reads, in order, whether a value is an integer, and whether a
// searched value must be positive. tadah hpo checks OPTIM MPARAMS against
// it at startup, and check_mparams_count() holds MPARAMS to it: values
// past those the function reads are refused in a configuration and
// reported in a potential.

#include "catch2/catch.hpp"
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/periodic_table.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/functions/basis_functions/bf_expand.h>
#include <tadah/models/functions/basis_functions/bf_linear.h>
#include <tadah/models/functions/basis_functions/bf_polynomial2.h>
#include <tadah/models/functions/kernels/kern_linear.h>
#include <tadah/models/functions/kernels/kern_lq.h>
#include <tadah/models/functions/kernels/kern_polynomial.h>
#include <tadah/models/functions/kernels/kern_quadratic.h>
#include <tadah/models/functions/kernels/kern_rbf.h>
#include <tadah/models/functions/kernels/kern_sigmoid.h>

#include <stdexcept>
#include <string>
#include <vector>

using namespace tadah::models;

namespace {

std::string layout(const Function_Base &f) {
  std::string s;
  for (const MParamSlot &p : f.mparams()) {
    if (!s.empty()) s += " ";
    s += p.name;
    if (p.integer) s += ":int";
    if (p.positive) s += ":>0";
  }
  return s;
}

}  // namespace

/* Pins: mparams() of every function: Kern_RBF "sigma", real and positive;
 * Kern_Polynomial "d" (integer, positive), "gamma", "c"; Kern_Sigmoid
 * "gamma", "c"; BF_Expand "K" (integer, positive); none for Kern_Linear,
 * Kern_Quadratic, Kern_LQ, BF_Linear and BF_Polynomial2 (they read no
 * MPARAMS).
 * Before the fix: does not compile (mparams() and MParamSlot are new);
 * nothing stated which MPARAMS a function reads, and tadah hpo accepted
 * OPTIM MPARAMS on a function that reads none (the search changed
 * nothing) and on the integer degree (truncated). */
TEST_CASE("Function_Base::mparams lists the MPARAMS each function reads",
          "[functions][mparams]") {
  CHECK(layout(Kern_RBF()) == "sigma:>0");
  CHECK(layout(Kern_Polynomial()) == "d:int:>0 gamma c");
  CHECK(layout(Kern_Sigmoid()) == "gamma c");
  CHECK(layout(Kern_Linear()).empty());
  CHECK(layout(Kern_Quadratic()).empty());
  CHECK(layout(Kern_LQ()).empty());
  CHECK(layout(BF_Linear()).empty());
  CHECK(layout(BF_Polynomial2()).empty());
  CHECK(layout(BF_Expand()) == "K:int:>0");
}

namespace {

/* The Context of the configuration lines @p lines, as a configuration file
 * gives it (the lines that gave each key, "line N"). */
tadah::core::Context parsed(const std::vector<std::string> &lines) {
  return tadah::core::CoreUserConfigParser().parse(lines);
}

/* The message check_mparams_count() refuses @p c with; "" when it does
 * not. */
std::string refusal(const tadah::core::Context &c) {
  try {
    check_mparams_count(c);
  } catch (const std::runtime_error &e) {
    return e.what();
  }
  return "";
}

}  // namespace

/* Pins: a configuration whose MPARAMS gives more values than its function
 * reads is refused, naming the values, the line and the function: MPARAMS
 * 0.5 3 4 with Kern_RBF (one value, sigma), MPARAMS 7 with Kern_Linear
 * (none), over two lines with Kern_Sigmoid; the values a function reads
 * pass, and so does a configuration without MODEL or MPARAMS.
 * Before the fix: does not compile (check_mparams_count is new); the
 * values past those the function reads were dropped without a message,
 * and the model trained with other parameters than the file showed. */
TEST_CASE("check_mparams_count refuses MPARAMS values the function does "
          "not read",
          "[functions][mparams]") {
  CHECK(refusal(parsed({"MODEL M_KRR Kern_RBF", "MPARAMS 0.5 3 4"})) ==
        "MPARAMS 0.5 3 4 (line 2) has 3 values, but Kern_RBF reads 1 "
        "(sigma), and a configuration refuses a value that changes "
        "nothing: MPARAMS 0.5 is the line Kern_RBF reads");
  CHECK(refusal(parsed({"MODEL M_KRR Kern_Linear", "MPARAMS 7"})) ==
        "MPARAMS 7 (line 2) has 1 value, but Kern_Linear reads none, and a "
        "configuration refuses a value that changes nothing: Kern_Linear "
        "needs no MPARAMS line");
  CHECK(refusal(parsed({"MPARAMS 2", "MODEL M_KRR Kern_Sigmoid",
                        "MPARAMS 0.5 1"})) ==
        "MPARAMS 2 0.5 1 (line 1 and line 3) has 3 values, but Kern_Sigmoid "
        "reads 2 (gamma, c), and a configuration refuses a value that "
        "changes nothing: MPARAMS 2 0.5 is the line Kern_Sigmoid reads");
  CHECK(refusal(parsed({"MODEL M_KRR Kern_RBF", "MPARAMS 0.5"})).empty());
  CHECK(refusal(parsed({"MODEL M_KRR Kern_Polynomial", "MPARAMS 2 1 0"}))
            .empty());
  CHECK(refusal(parsed({"MODEL M_BLR BF_Linear"})).empty());
  CHECK(refusal(parsed({"MPARAMS 0.5 3 4"})).empty());
}

/* Pins: a potential (WEIGHTS) whose MPARAMS gives more values than its
 * function reads loads, with one notice that names the values it does not
 * read ("Part of MPARAMS (3 4) is ignored: Kern_RBF reads its first value
 * (sigma); ..."; with Kern_Linear, "Key MPARAMS (7)"); an MPARAMS line
 * outside the potential's own lines is a configuration's, refused.
 * Before the fix: does not compile (check_mparams_count is new). */
TEST_CASE("check_mparams_count reports the MPARAMS values a potential's "
          "function does not read",
          "[functions][mparams]") {
  {
    tadah::core::IgnoredKeyNoticeCapture cap;
    CHECK(refusal(parsed({"POTENTIAL_FORMAT 1", "MODEL M_KRR Kern_RBF",
                          "MPARAMS 0.5 3 4", "WEIGHTS 1 2"})).empty());
    REQUIRE(cap.notices().size() == 1u);
    CHECK(cap.notices()[0] ==
          "Part of MPARAMS (3 4) is ignored: Kern_RBF reads its first value "
          "(sigma); the potential works unchanged without them");
  }
  {
    tadah::core::IgnoredKeyNoticeCapture cap;
    CHECK(refusal(parsed({"POTENTIAL_FORMAT 1", "MODEL M_KRR Kern_Linear",
                          "MPARAMS 7", "WEIGHTS 1 2"})).empty());
    REQUIRE(cap.notices().size() == 1u);
    CHECK(cap.notices()[0] ==
          "Key MPARAMS (7) is ignored: Kern_Linear reads no MPARAMS value; "
          "the potential works unchanged without it");
  }
}

/* Pins: a model built from a configuration (DC_Selector, which every
 * command that builds a model uses) refuses MPARAMS values its function
 * does not read, naming the line; with the values it reads it builds.
 * Before the fix: both built, and MPARAMS 3 4 were dropped without a
 * message. */
TEST_CASE("A model of a configuration refuses MPARAMS values its function "
          "does not read",
          "[functions][mparams]") {
  tadah::core::PeriodicTable::initialize();
  const std::vector<std::string> lines = {
      "ATOM Ta", "INIT2B true", "TYPE2B D2_LJ Ta Ta", "RCTYPE2B Cut_Cos",
      "RCUT2B 5.0", "MODEL M_KRR Kern_RBF"};
  std::vector<std::string> three = lines, one = lines;
  three.push_back("MPARAMS 0.5 3 4");
  one.push_back("MPARAMS 0.5");
  {
    tadah::core::Context c = parsed(one);
    CHECK_NOTHROW(DC_Selector(c));
  }
  tadah::core::Context c = parsed(three);
  CHECK_THROWS_WITH(DC_Selector(c),
                    Catch::StartsWith("MPARAMS 0.5 3 4 (line 7) has 3 values, "
                                      "but Kern_RBF reads 1 (sigma)"));
}
