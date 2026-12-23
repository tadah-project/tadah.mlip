// SPDX-License-Identifier: LGPL-2.1-or-later
// The entries of the page Cutoff Functions (docs/source/cutoffs.rst, the
// list of cutoff functions before its contents) against what `tadah
// explain` prints for each cutoff function: the page has an entry for each
// cutoff function that RCTYPE2B and RCTYPEMB take and for no other name,
// the text of `tadah explain <name>` is that entry's text, each entry
// states the order of its function at the cutoff radius, those of C^3
// first, and the page names each cutoff function that the keys refuse as
// refused.
// Before the fix: `tadah explain Cut_Poly` was refused, "no command or
// configuration key 'Cut_Poly'".
#include "catch2/catch.hpp"
#include <tadah/core/context.h>
#include <tadah/core/registry.h>
#include <tadah/mlip/engines/explain_engine.h>
#include <tadah/mlip/registered_names.h>
#include <tadah/mlip/task.h>
#include <tadah/models/cutoffs.h>

#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <regex>
#include <stdexcept>
#include <utility>
#include <sstream>
#include <string>
#include <vector>

namespace {

const std::string kDocsSourceDir = TADAH_DOCS_SOURCE_DIR;

// @p text with each run of blanks and line breaks as one blank.
std::string one_line(const std::string &text) {
  std::istringstream in(text);
  std::string out, word;
  while (in >> word) out += (out.empty() ? "" : " ") + word;
  return out;
}

// @p rst as plain text: r\ :sub:`cut` as rcut, tanh\ :sup:`3` as tanh^3,
// without ``, ** and the escape of a blank.
std::string plain(std::string rst) {
  rst = std::regex_replace(rst, std::regex(R"(\\ :sub:`([^`]*)`)"), "$1");
  rst = std::regex_replace(rst, std::regex(R"(\\ :sup:`([^`]*)`)"), "^$1");
  for (const std::string mark : {"``", "**"})
    for (std::size_t at; (at = rst.find(mark)) != std::string::npos;)
      rst.erase(at, mark.size());
  return one_line(rst);
}

// What `tadah explain <name>` writes to standard output.
std::string explain(const std::string &name) {
  tadah::core::Context c;
  c.add("OPTION", name);
  tadah::mlip::Task task("explain", c);
  std::ostringstream captured;
  std::streambuf *old = std::cout.rdbuf(captured.rdbuf());
  try {
    tadah::mlip::engines::ExplainEngine().run(task);
  } catch (...) {
    std::cout.rdbuf(old);
    throw;
  }
  std::cout.rdbuf(old);
  return captured.str();
}

// The entries of the page, in its order: a line ``Cut_X``, then its text,
// indented, to a blank line.
std::vector<std::pair<std::string, std::string>> page_entries() {
  std::ifstream in(kDocsSourceDir + "/cutoffs.rst");
  REQUIRE(in);
  std::vector<std::pair<std::string, std::string>> entries;
  bool open = false;
  for (std::string l; std::getline(in, l);) {
    std::smatch m;
    if (std::regex_match(l, m, std::regex(R"(``(Cut_\w+)``)"))) {
      entries.push_back({m[1], ""});
      open = true;
    } else if (open && l.rfind("   ", 0) == 0) {
      entries.back().second += l + "\n";
    } else {
      open = false;
    }
  }
  return entries;
}

// The text of `tadah explain <name>` between its head and its example.
std::string explain_body(const std::string &name) {
  std::istringstream lines(explain(name));
  std::string l, body;
  std::getline(lines, l);  // the head
  while (std::getline(lines, l) && l.rfind("  Example:", 0) != 0)
    body += l + "\n";
  return one_line(body);
}

// k of C^k at rcut of a cutoff function whose zero there has order @p m:
// m - 1, -1 for a step, smoothness::infinite for a zero of every order.
int order_at_rcut(int m) {
  return m >= tadah::models::smoothness::infinite
             ? tadah::models::smoothness::infinite
             : m - 1;
}

// The order @p k as an entry states it: "C^k", "C^∞" or "discontinuous".
std::string order_text(int k) {
  if (k >= tadah::models::smoothness::infinite) return "C^∞";
  return k < 0 ? "discontinuous" : "C^" + std::to_string(k);
}

}  // namespace

TEST_CASE("Cutoff Functions page: each entry states the order of its cutoff "
          "function at rcut, those of C^3 first, and is the text of tadah "
          "explain; the list of a refusal stays alphabetical",
          "[explain][docs][smoothness]") {
  /* Pins: each entry gives, after f(0) and f(rcut), the order of the
   * function at rcut that the order of its zero there gives
   * (Cut_Base::zero_order, which the numerical test of the smoothness
   * orders checks): Cut_Poly7 C^3, Cut_PT C^∞, Cut_Poly, Cut_PolyS and
   * Cut_Tanh C^2, Cut_Cos and Cut_CosS C^1, Cut_Dummy discontinuous; the
   * entries of the functions C^3 at rcut come before the others, which
   * follow in falling order; no entry calls a function "smooth"; the text
   * that `tadah explain <name>` gives between its head and its example is
   * the entry. The functions that a refusal of an unknown RCTYPE2B value
   * lists stay in alphabetical order.
   * Before the fix: Cut_Cos, Cut_CosS, Cut_Poly, Cut_PolyS, Cut_Tanh and
   * Cut_PT were all "smooth", Cut_Poly7 followed Cut_Poly, and the text of
   * Cut_Poly7 had a sentence that its entry had not. */
  const std::vector<std::pair<std::string, std::string>> entries =
      page_entries();
  REQUIRE(entries.size() >= 8);
  bool below = false;  // an entry below C^3 seen
  int last = tadah::models::smoothness::infinite;
  for (const auto &[name, raw] : entries) {
    INFO(name);
    const std::string entry = plain(raw);
    INFO(entry);
    double r = 5.0;
    std::unique_ptr<tadah::models::Cut_Base> cut(
        tadah::core::factory<tadah::models::Cut_Base, double &>(name, r));
    const int k = order_at_rcut(cut->zero_order());
    CHECK(entry.find("f(rcut) = 0, " + order_text(k) + " at rcut.") !=
          std::string::npos);
    CHECK(entry.find("smooth") == std::string::npos);
    if (k < tadah::models::smoothness::required) {
      below = true;
      CHECK(k <= last);
      last = k;
    } else {
      CHECK_FALSE(below);
    }
    CHECK(explain_body(name) == entry);
  }
  const std::vector<std::string> spatial =
      tadah::models::spatial_cutoff_names();
  CHECK(std::is_sorted(spatial.begin(), spatial.end()));
  tadah::core::Context c;
  c.add("RCTYPE2B", "Cut_Unknown");
  std::string refusal;
  try {
    tadah::mlip::require_registered_names(c);
  } catch (const std::runtime_error &e) {
    refusal = e.what();
  }
  std::string listed;
  for (std::size_t i = 0; i < spatial.size(); ++i)
    listed += (i == 0 ? "" : i + 1 == spatial.size() ? " or " : ", ") +
              spatial[i];
  CHECK(refusal == "RCTYPE2B: Cut_Unknown is no cutoff function; RCTYPE2B "
                   "takes " + listed + ".");
}

TEST_CASE("Cutoff Functions page: each entry is the text tadah explain "
          "gives its cutoff function",
          "[explain][docs]") {
  std::ifstream in(kDocsSourceDir + "/cutoffs.rst");
  REQUIRE(in);
  std::stringstream all;
  all << in.rdbuf();
  const std::string page = all.str();
  // The entries: a line ``Cut_X``, then its text, indented, to a blank line.
  std::map<std::string, std::string> entries;
  std::istringstream lines(page);
  std::string name;
  for (std::string l; std::getline(lines, l);) {
    std::smatch m;
    if (std::regex_match(l, m, std::regex(R"(``(Cut_\w+)``)"))) {
      name = m[1];
      entries[name];
    } else if (!name.empty() && l.rfind("   ", 0) == 0) {
      entries[name] += l + "\n";
    } else {
      name.clear();
    }
  }
  const std::vector<std::string> spatial =
      tadah::models::spatial_cutoff_names();
  REQUIRE(spatial.size() >= 7);
  for (const auto &e : entries) {
    INFO(e.first);
    CHECK(std::find(spatial.begin(), spatial.end(), e.first) !=
          spatial.end());
  }
  for (const std::string &cut : spatial) {
    INFO(cut);
    REQUIRE(entries.count(cut));
    const std::string entry = plain(entries[cut]);
    REQUIRE_FALSE(entry.empty());
    std::string text;
    REQUIRE_NOTHROW(text = explain(cut));
    INFO(text);
    CHECK(one_line(text).find(entry) != std::string::npos);
  }
  for (const std::string &cut :
       tadah::core::Registry<tadah::models::Cut_Base, double &>::names()) {
    if (std::find(spatial.begin(), spatial.end(), cut) != spatial.end())
      continue;
    INFO(cut);
    CHECK(one_line(page).find("``RCTYPEMB`` refuse ``" + cut + "``") !=
          std::string::npos);
    std::string text;
    REQUIRE_NOTHROW(text = explain(cut));
    CHECK(one_line(text).find("which RCTYPE2B and RCTYPEMB refuse.") !=
          std::string::npos);
  }
}
