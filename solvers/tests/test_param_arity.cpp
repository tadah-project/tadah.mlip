// SPDX-License-Identifier: LGPL-2.1-or-later
// test_param_arity.cpp
//
// PARAM value arity (1.5.0).
//
// `PARAM <name> <value>` used to be parsed with `iss >> p >> raw`, so every
// token past the first was silently discarded: `PARAM INIT_MODE JITTER AUTO
// 0.05` ran at the STEP_FRAC default with no diagnostic. Two rules now apply:
//
//   * a key may declare a value arity > 1 (param_max_values); the full token
//     vector lands in OptimizerSpec::param_tokens, while param/param_raw keep
//     carrying token 0 so pre-existing consumers are untouched;
//   * on the LINE-framed surface (the parser of the target file,
//     src/nfptarget_parser.cpp) anything left on the line after a key has
//     taken its values is a hard error.

#include "catch2/catch.hpp"

#include <tadah/solvers/optimizer_block.h>
#include <tadah/solvers/optimizer_spec.h>

#include <cstddef>
#include <sstream>
#include <string>
#include <vector>

using tadah::solvers::OptimizerSpec;
using tadah::solvers::dispatch_opt_attr;
using tadah::solvers::param_takes_another_value;

namespace {

/* Parse one line the way the parser of the target file
 * (src/nfptarget_parser.cpp) frames it, and report whatever the handler left
 * behind (that residue is what the line-framed caller rejects). */
OptimizerSpec parse_line(const std::string& line, std::string& leftover) {
    OptimizerSpec sp;
    std::istringstream iss(line);
    std::string key;
    iss >> key;
    REQUIRE(dispatch_opt_attr(key, iss, sp));
    leftover.clear();
    std::string t;
    if (iss >> t) leftover = t;
    return sp;
}

std::vector<std::string> tokens(std::initializer_list<const char*> ts) {
    return std::vector<std::string>(ts.begin(), ts.end());
}

}  // namespace

TEST_CASE("param_takes_another_value: the INIT_MODE grammar",
          "[solvers][param][arity]")
{
    const std::vector<std::string> none;

    /* Every PARAM takes at least one value, whatever the key. */
    CHECK(param_takes_another_value("STEP_FRAC", none, "0.15"));
    CHECK(param_takes_another_value("INIT_MODE", none, "JITTER"));
    CHECK(param_takes_another_value("NOT_A_KEY", none, "anything"));

    /* ...and no ordinary key takes a second. */
    CHECK_FALSE(param_takes_another_value("STEP_FRAC", {"0.15"}, "0.3"));
    CHECK_FALSE(param_takes_another_value("NOT_A_KEY", {"x"}, "y"));

    /* UNIFORM is complete on its own. */
    CHECK_FALSE(param_takes_another_value("INIT_MODE", {"UNIFORM"}, "AUTO"));

    /* JITTER optionally takes AUTO <p>, or a bare fraction. */
    CHECK(param_takes_another_value("INIT_MODE", {"JITTER"}, "AUTO"));
    CHECK(param_takes_another_value("INIT_MODE", {"JITTER"}, "0.01"));
    CHECK(param_takes_another_value("INIT_MODE", {"JITTER", "AUTO"}, "0.05"));

    /* The decisive case: a following KEY is not a value. */
    CHECK_FALSE(param_takes_another_value("INIT_MODE", {"JITTER"}, "SEED"));
    CHECK_FALSE(param_takes_another_value("INIT_MODE", {"JITTER"}, "rubbish"));
    /* A token shaped like a number is the fraction (is_number_shaped), read
     * with the number grammar at its line: `5x` and `0x1p-3` are errors
     * that name the fraction. `5x` used to be left behind as a stray token,
     * and `0x1p-3` was read as 0.125. */
    CHECK(param_takes_another_value("INIT_MODE", {"JITTER"}, "5x"));
    CHECK(param_takes_another_value("INIT_MODE", {"JITTER"}, "0x1p-3"));

    /* Nothing follows a completed form. */
    CHECK_FALSE(param_takes_another_value("INIT_MODE", {"JITTER", "0.01"}, "9"));
    CHECK_FALSE(
        param_takes_another_value("INIT_MODE", {"JITTER", "AUTO", "0.05"}, "9"));
}

TEST_CASE("PARAM: a single value leaves param_tokens empty",
          "[solvers][param][arity]")
{
    std::string leftover;
    const auto sp = parse_line("PARAM STEP_FRAC 0.15", leftover);

    CHECK(leftover.empty());
    CHECK(sp.param.at("STEP_FRAC") == Approx(0.15));
    CHECK(sp.param_tokens.empty());     // no extras -> nothing recorded
    CHECK(sp.param_raw.empty());        // numeric -> param, not param_raw
}

TEST_CASE("PARAM: a token value still lands in param_raw",
          "[solvers][param][arity]")
{
    std::string leftover;
    const auto sp = parse_line("PARAM INIT_MODE UNIFORM", leftover);

    CHECK(leftover.empty());
    CHECK(sp.param_raw.at("INIT_MODE") == "UNIFORM");
    CHECK(sp.param_tokens.empty());
}

TEST_CASE("PARAM INIT_MODE JITTER AUTO 0.05: extras reach param_tokens",
          "[solvers][param][arity]")
{
    std::string leftover;
    const auto sp = parse_line("PARAM INIT_MODE JITTER AUTO 0.05", leftover);

    CHECK(leftover.empty());
    /* token 0 still drives the existing enum parse (penum reads param_raw) */
    CHECK(sp.param_raw.at("INIT_MODE") == "JITTER");
    REQUIRE(sp.param_tokens.count("INIT_MODE") == 1u);
    CHECK(sp.param_tokens.at("INIT_MODE")
          == tokens({"JITTER", "AUTO", "0.05"}));
}

TEST_CASE("PARAM INIT_MODE JITTER 0.01: the two-token form parses",
          "[solvers][param][arity]")
{
    std::string leftover;
    const auto sp = parse_line("PARAM INIT_MODE JITTER 0.01", leftover);

    CHECK(leftover.empty());
    CHECK(sp.param_raw.at("INIT_MODE") == "JITTER");
    CHECK(sp.param_tokens.at("INIT_MODE") == tokens({"JITTER", "0.01"}));
}

TEST_CASE("PARAM: a stray token on a single-value key is left on the line",
          "[solvers][param][arity]")
{
    /* dispatch_opt_attr consumes only what the key defines; the parser of
     * the target file (src/nfptarget_parser.cpp) turns this residue into "line N of <file>: PARAM takes no further
     * value here (unexpected '0.3')". */
    std::string leftover;
    const auto sp = parse_line("PARAM STEP_FRAC 0.15 0.3", leftover);

    CHECK(sp.param.at("STEP_FRAC") == Approx(0.15));
    CHECK(leftover == "0.3");           // <- detected, not discarded
}

TEST_CASE("PARAM: a fourth INIT_MODE token is left on the line",
          "[solvers][param][arity]")
{
    std::string leftover;
    parse_line("PARAM INIT_MODE JITTER AUTO 0.05 rubbish", leftover);
    CHECK(leftover == "rubbish");
}

TEST_CASE("PARAM INIT_MODE JITTER <garbage>: garbage is left on the line",
          "[solvers][param][arity]")
{
    /* `rubbish` is neither AUTO nor a number, so the grammar declines it and
     * the line-framed caller reports it instead of silently ignoring it. */
    std::string leftover;
    const auto sp = parse_line("PARAM INIT_MODE JITTER rubbish", leftover);
    CHECK(sp.param_raw.at("INIT_MODE") == "JITTER");
    CHECK(sp.param_tokens.empty());
    CHECK(leftover == "rubbish");
}

TEST_CASE("OptimizerSpec copy carries param_tokens", "[solvers][param][arity]")
{
    std::string leftover;
    const auto sp = parse_line("PARAM INIT_MODE JITTER AUTO 0.05", leftover);
    const OptimizerSpec copy(sp);
    CHECK(copy.param_tokens.at("INIT_MODE")
          == tokens({"JITTER", "AUTO", "0.05"}));
}
