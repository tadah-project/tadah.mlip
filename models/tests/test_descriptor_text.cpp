// SPDX-License-Identifier: LGPL-2.1-or-later
// The parameter table of each registered descriptor (descriptor_text.h):
// its rows against the TYPE line the descriptor takes, its defaults against
// the descriptor's code, and its readers: the refusal of a line without its
// parameters and the roles of meta().

#include "catch2/catch.hpp"

#include <tadah/core/context.h>
#include <tadah/core/core_types.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/registry.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/basis_kind.h>
#include <tadah/models/descriptors/d2/d2_base.h>
#include <tadah/models/descriptors/d_base.h>
#include <tadah/models/descriptors/d_mjoin.h>
#include <tadah/models/descriptors/dm/ream_density.h>
#include <tadah/models/descriptors/descriptor_text.h>
#include <tadah/models/descriptors/param_meta.h>

#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using tadah::core::Context;
using tadah::models::D2_Base;
using tadah::models::D_mJoin;
using tadah::models::D_Base;
using tadah::models::DescriptorText;
using Catch::Matchers::Contains;

namespace {

std::vector<std::string> words_of(const std::string &line) {
  std::istringstream in(line);
  std::vector<std::string> out;
  for (std::string w; in >> w;) out.push_back(w);
  return out;
}

std::unique_ptr<D_Base> made(const std::string &name) {
  return std::unique_ptr<D_Base>(tadah::core::factory<D_Base>(name));
}

/* The number of family parameters @p t gives. */
std::size_t family(const DescriptorText &t) {
  std::size_t n = 0;
  for (const auto &p : t.params) n += p.names.size();
  return n;
}

bool joins(const D_Base &d) {
  return d.nparams == std::numeric_limits<std::size_t>::max();
}

/* What D_Base::element_tokens throws for @p line; empty when it throws
 * nothing. */
std::string refusal(const std::string &key, const std::string &line) {
  const std::vector<std::string> w = words_of(line);
  try {
    made(w.at(0))->element_tokens(key, w);
  } catch (const std::exception &e) {
    return e.what();
  }
  return "";
}

}  // namespace

/* Pins: every name of the descriptor registry has a text (descriptor_text)
 * with a description, an example and a page; a descriptor that is not a
 * D2_mJoin or DM_mJoin has as many family parameters in it as its TYPE line
 * takes before the numbers of its list keys (nparams less its keys and
 * data_keys), and the TYPE line of its example (the line that names it) has
 * them: the descriptor takes its parameters from it and finds an even,
 * nonzero number of element types after them. DM_Embed's example is a
 * DESCRIPTOR block of its name, and a descriptor has the text of how a
 * configuration makes it (made_by) exactly when its example is such a
 * block. No two names are one in another letter case, as tadah explain
 * finds them in any case.
 * Before the fix: no text exists. */
TEST_CASE("Every registered descriptor has a text that gives the "
          "parameters of its TYPE line",
          "[descriptor_text]") {
  tadah::core::PeriodicTable::initialize();
  const std::vector<std::string> names =
      tadah::core::Registry<D_Base>::names();
  REQUIRE(names.size() > 30);
  for (std::size_t i = 0; i < names.size(); ++i) {
    const std::string &name = names[i];
    INFO(name);
    for (std::size_t j = 0; j < i; ++j)
      CHECK_FALSE(Catch::toLower(names[j]) == Catch::toLower(name));
    const DescriptorText *t = tadah::models::descriptor_text(name);
    REQUIRE(t != nullptr);
    CHECK(t->name == name);
    CHECK_FALSE(t->description.empty());
    CHECK_FALSE(t->example.empty());
    CHECK_FALSE(t->page.empty());
    CHECK(t->made_by.empty() == (t->example.rfind("DESCRIPTOR ", 0) != 0));
    const std::unique_ptr<D_Base> d = made(name);
    if (joins(*d)) {
      CHECK(t->params.empty());
      CHECK(t->example.rfind(std::string(name.substr(0, 3) == "D2_"
                                             ? "TYPE2B "
                                             : "TYPEMB ") + name + "\n",
                             0) == 0);
      continue;
    }
    const std::size_t lists = d->keys.size() + d->data_keys.size();
    REQUIRE(d->nparams >= lists);
    CHECK(family(*t) == d->nparams - lists);
    if (name == "DM_Embed") {
      CHECK(t->example.rfind("DESCRIPTOR ta DM_Embed\n", 0) == 0);
      continue;
    }
    const std::string key = name.substr(0, 3) == "D2_" ? "TYPE2B" : "TYPEMB";
    const std::vector<std::string> line = words_of(t->example);
    REQUIRE(line.size() >= 2);
    CHECK(line[0] == key);
    CHECK(line[1] == name);
    std::vector<std::string> elements;
    CHECK_NOTHROW(elements = d->element_tokens(
                      key, std::vector<std::string>(line.begin() + 1,
                                                    line.end())));
    CHECK_FALSE(elements.empty());
    CHECK(elements.size() % 2 == 0);
  }
}

/* Pins: the defaults D2_ZBL's text gives for a0, s0, p0 and p1 are those
 * its code takes for -1: the line with -1 for each gives the descriptor
 * the value of the line with the defaults the text names, for a Ta-Ta pair
 * at 1.1 and 2.3 Å, and a line with another a0 a different one (the
 * comparison sees the parameters).
 * Before the fix: no text exists. */
TEST_CASE("The defaults of D2_ZBL's text are those of its code",
          "[descriptor_text][d2_zbl]") {
  tadah::core::PeriodicTable::initialize();
  const DescriptorText *t = tadah::models::descriptor_text("D2_ZBL");
  REQUIRE(t != nullptr);
  std::vector<std::string> defaults;
  for (const auto &row : t->params)
    for (std::size_t k = 0; k < row.names.size(); ++k) {
      CHECK(row.default_by == "-1");
      defaults.push_back(row.default_value);
    }
  REQUIRE(defaults.size() == 4);
  const auto value = [](const std::vector<std::string> &params, double r) {
    Context c;
    c.add("ATOM", "Ta");
    c.add("INIT2B", "true");
    c.add("VERBOSE", 0);
    c.add("RCUT2B", 5.0);
    c.add("TYPE2B", "D2_ZBL");
    for (const auto &p : params) c.add("TYPE2B", p);
    c.add("TYPE2B", "Ta");
    c.add("TYPE2B", "Ta");
    std::unique_ptr<D2_Base> d(
        tadah::core::factory<D2_Base, Context &>("D2_ZBL", c));
    tadah::models::Cut_Cos fc(5.0);
    d->set_fcut(&fc, false);
    tadah::core::aed_type aed(d->size());
    aed.set_zero();
    d->calc_aed(73, 73, r, r * r, aed);
    return aed(0);
  };
  for (const double r : {1.1, 2.3}) {
    INFO("r = " << r);
    const double by_minus_one = value({"-1", "-1", "-1", "-1"}, r);
    CHECK(by_minus_one == value(defaults, r));
    std::vector<std::string> other = defaults;
    other[0] = "0.6";
    CHECK(by_minus_one != value(other, r));
  }
}

/* Pins: the refusal of a TYPE line with fewer parameters than its
 * descriptor takes names them after their number: "a0 s0 p0 p1 (-1 for the
 * default of each)" for D2_ZBL, "the numbers of CGRID2B and SGRID2B
 * values" for D2_Blip, "n m" for D2_MIE, "L and the numbers of CGRIDMB and
 * SGRIDMB values" for DM_Blip and "the basis code and the numbers of ..."
 * for DM_REAM, and then the line ("the line has 2: TYPE2B D2_ZBL C C").
 * Before the fix: "TYPE2B D2_ZBL takes 4 parameters before its element
 * pairs; the line has 2: TYPE2B D2_ZBL C C", no parameter named. */
TEST_CASE("The refusal of a TYPE line without its parameters names them",
          "[descriptor_text][list_keys]") {
  tadah::core::PeriodicTable::initialize();
  CHECK(refusal("TYPE2B", "D2_ZBL C C") ==
        "TYPE2B D2_ZBL takes 4 parameters before its element pairs, a0 s0 "
        "p0 p1 (-1 for the default of each); the line has 2: TYPE2B D2_ZBL "
        "C C");
  CHECK(refusal("TYPE2B", "D2_Blip") ==
        "TYPE2B D2_Blip takes 2 parameters before its element pairs, the "
        "numbers of CGRID2B and SGRID2B values; the line has 0: TYPE2B "
        "D2_Blip");
  CHECK(refusal("TYPE2B", "D2_MIE 12") ==
        "TYPE2B D2_MIE takes 2 parameters before its element pairs, n m; "
        "the line has 1: TYPE2B D2_MIE 12");
  CHECK(refusal("TYPEMB", "DM_Blip 1 6") ==
        "TYPEMB DM_Blip takes 3 parameters before its element pairs, L and "
        "the numbers of CGRIDMB and SGRIDMB values; the line has 2: TYPEMB "
        "DM_Blip 1 6");
  CHECK(refusal("TYPEMB", "DM_REAM 0 2 2") ==
        "TYPEMB DM_REAM takes 8 parameters before its element pairs, the "
        "basis code and the numbers of CGRIDMB, SGRIDMB, AMPGRIDMB, "
        "CEMBFUNC, SEMBFUNC, KDEGMB and KDEGEMB values; the line has 3: "
        "TYPEMB DM_REAM 0 2 2");
  // A list-key parameter that is no number keeps its refusal.
  CHECK(refusal("TYPE2B", "D2_Blip 2 Ta Ta") ==
        "TYPE2B D2_Blip takes 2 parameters before its element pairs; "
        "parameter 2, the number of SGRID2B values, must be a non-negative "
        "integer, not \"Ta\": TYPE2B D2_Blip 2 Ta Ta");
}

/* Pins: meta() of D2_ZBL and D2_MIE gives each value of their TYPE2B line
 * the role of its row of the text (descriptor_param_role): the value at
 * arg_pos k (the name is 1) is family parameter k - 2, whose role names
 * it ("a0, screening length scale in Å (-1: 0.52917721067).", "n, ...");
 * p0 and p1 each have their own ("p0, exponent of the atomic number Zi of
 * a pair (-1: 0.23).").
 * Before the fix: the roles were written in meta() alone ("ZBL screening
 * length scale (default: Bohr radius 0.5292 Å)."; "Mie repulsive exponent
 * n (LJ-like default 12).", a default the code does not have). */
TEST_CASE("meta() of D2_ZBL and D2_MIE takes the roles of the TYPE2B "
          "values from the text",
          "[descriptor_text][meta]") {
  for (const std::string name : {"D2_ZBL", "D2_MIE"}) {
    INFO(name);
    const auto meta = made(name)->meta();
    REQUIRE(meta.has_value());
    const DescriptorText *t = tadah::models::descriptor_text(name);
    REQUIRE(t != nullptr);
    std::vector<std::string> names;
    for (const auto &row : t->params)
      for (const auto &n : row.names) names.push_back(n);
    std::size_t seen = 0;
    for (const auto &p : meta->params) {
      if (p.key != "TYPE2B") continue;
      REQUIRE(p.arg_pos >= 2);
      const std::size_t pos = static_cast<std::size_t>(p.arg_pos - 2);
      REQUIRE(pos < names.size());
      CHECK(p.role == tadah::models::descriptor_param_role(name, pos));
      CHECK(p.role.rfind(names[pos] + ", ", 0) == 0);
      ++seen;
    }
    CHECK(seen == names.size());
  }
  CHECK(tadah::models::descriptor_param_role("D2_ZBL", 0) ==
        "a0, screening length scale in Å (-1: 0.52917721067).");
  CHECK(tadah::models::descriptor_param_role("D2_ZBL", 2) ==
        "p0, exponent of the atomic number Zi of a pair (-1: 0.23).");
  CHECK(tadah::models::descriptor_param_role("D2_ZBL", 3) ==
        "p1, exponent of the atomic number Zj of a pair (-1: 0.23).");
  CHECK_THROWS_AS(tadah::models::descriptor_param_role("D2_ZBL", 4),
                  std::logic_error);
}

/* Pins: a TYPEMB line of a configuration that names DM_Embed, which a
 * DESCRIPTOR block makes and a TYPEMB @<ID> line places, is refused saying
 * so, with or without parameters and element pairs after the name, alone
 * and in a DM_mJoin (D_mJoin::expand_grids). The line the program writes
 * for the descriptor of a block, "DM_Embed @ta Ta Ta", gives its element
 * pairs, and no refusal names the ID as a parameter of such a line: the
 * words of DM_Embed's parameters are a program error.
 * Before the fix: "TYPEMB DM_Embed takes 1 parameter before its element
 * pairs, @<ID>; the line has 0: TYPEMB DM_Embed", the line the program
 * writes, which a configuration cannot hold; a line with a parameter
 * passed, to be refused later, "DM_Embed: exactly one owned descriptor
 * block is required". */
TEST_CASE("A TYPEMB line that names DM_Embed is refused, saying how a "
          "configuration makes it",
          "[descriptor_text][embed][list_keys]") {
  tadah::core::PeriodicTable::initialize();
  const std::string how =
      "TYPEMB DM_Embed: a TYPEMB line names DM_Embed by the ID of its block, "
      "@<ID>, and a block DESCRIPTOR <ID> DM_Embed ... ENDDESCRIPTOR "
      "declares it: ";
  for (const bool joined : {false, true})
    for (const std::string line : {"DM_Embed", "DM_Embed 1 Ta Ta"}) {
      INFO("DM_mJoin: " << joined << ", " << line);
      Context c;
      c.add("VERBOSE", 0);
      c.add("ATOM", "Ta");
      c.add("INIT2B", "false");
      c.add("INITMB", "true");
      if (joined) {
        c.add("TYPEMB", "DM_mJoin");
        for (const auto &w : words_of("DM_EAD 0 1 1 Ta Ta"))
          c.add("TYPEMB", w);
      }
      for (const auto &w : words_of(line)) c.add("TYPEMB", w);
      c.add("RCTYPEMB", "Cut_Cos");
      c.add("RCUTMB", 5.0);
      if (joined) {
        c.add("RCTYPEMB", "Cut_Cos");
        c.add("RCUTMB", 5.0);
      }
      c.add("CGRIDMB", 0.0);
      c.add("SGRIDMB", 1.0);
      REQUIRE_THROWS_WITH(D_mJoin::expand_grids(c),
                          how + "TYPEMB " + line);
    }
  const std::unique_ptr<D_Base> d = made("DM_Embed");
  CHECK(d->element_tokens("TYPEMB", words_of("DM_Embed @ta Ta Ta")) ==
        std::vector<std::string>{"Ta", "Ta"});
  CHECK_THROWS_AS(d->element_tokens("TYPEMB", words_of("DM_Embed")),
                  std::logic_error);
}

/* Pins: the basis codes of DM_REAM's text ("0 Blip, 1 Gaussian, 2 Knot5,
 * 3 Blip5") are those that DM_REAM reads: each code gives the basis of
 * that name (ReamDensity::basis_from_context, basis_name), and the code
 * after the last is refused. */
TEST_CASE("The basis codes of DM_REAM's text are those of its code",
          "[descriptor_text][ream]") {
  const DescriptorText *t = tadah::models::descriptor_text("DM_REAM");
  REQUIRE(t != nullptr);
  REQUIRE(t->params.size() == 1);
  const std::string &text = t->params[0].text;
  const std::size_t colon = text.find(": ");
  REQUIRE(colon != std::string::npos);
  std::istringstream codes(text.substr(colon + 2));
  int expected = 0;
  for (std::string item; std::getline(codes, item, ',');) {
    const std::vector<std::string> w = words_of(item);
    REQUIRE(w.size() == 2);
    INFO(item);
    CHECK(w[0] == std::to_string(expected));
    Context c;
    c.add("TYPEMB", "DM_REAM");
    c.add("TYPEMB", w[0]);
    CHECK(tadah::models::basis_name(
              tadah::models::ReamDensity::basis_from_context(c)) == w[1]);
    ++expected;
  }
  CHECK(expected == 4);
  Context c;
  c.add("TYPEMB", "DM_REAM");
  c.add("TYPEMB", std::to_string(expected));
  CHECK_THROWS_AS(tadah::models::ReamDensity::basis_from_context(c),
                  std::runtime_error);
}
