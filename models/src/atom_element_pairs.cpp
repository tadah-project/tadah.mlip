// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/descriptors/atom_element_pairs.h>

#include <tadah/core/periodic_table.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace tadah {
namespace models {

namespace {

/* `key` and its values, as the configuration line reads. */
std::string key_line(const tadah::core::Context &c, const std::string &key) {
  std::string line = key;
  for (std::size_t i = 0; i < c.size(key); ++i)
    line += " " + c.get<std::string>(key, i);
  return line;
}

/* "Fe", "Fe and Nb", "Fe, Nb and W". */
std::string listed(const std::vector<std::string> &items) {
  std::string out;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i > 0) out += i + 1 == items.size() ? " and " : ", ";
    out += items[i];
  }
  return out;
}

} // namespace

std::string undescribed_atom_elements(const tadah::core::Context &c,
                                      const D_Base &d2, const D_Base &dm) {
  if (!c.contains("ATOM") || c.size("ATOM") == 0) return {};
  std::vector<std::string> atom;
  std::vector<int> zs;
  for (std::size_t i = 0; i < c.size("ATOM"); ++i) {
    atom.push_back(c.get<std::string>("ATOM", i));
    zs.push_back(tadah::core::PeriodicTable::find_by_symbol(atom.back()).Z);
  }
  std::vector<std::string> missing;
  for (std::size_t i = 0; i < atom.size(); ++i)
    if (!d2.describes_element(zs[i], zs) && !dm.describes_element(zs[i], zs))
      missing.push_back(atom[i]);
  if (missing.empty()) return {};

  std::vector<std::string> lines;
  if (d2.size() > 0) lines.push_back(key_line(c, "TYPE2B"));
  if (dm.size() > 0)
    lines.push_back(c.blocks("DESCRIPTOR").empty()
                        ? key_line(c, "TYPEMB")
                        : "the PAIRS lines of the DESCRIPTOR blocks");
  std::string named;
  for (const auto &l : lines) named += (named.empty() ? "" : "; ") + l;
  if (named.empty()) named = "INIT2B and INITMB are false";

  // The example pair: the first such element with the first described
  // one, else with another of ATOM, else with itself.
  const std::string &first = missing.front();
  std::string other = first;
  for (const auto &a : atom)
    if (a != first) { other = a; break; }
  for (const auto &a : atom)
    if (std::find(missing.begin(), missing.end(), a) == missing.end()) {
      other = a;
      break;
    }
  // Where a pair is added: the line named, one of those named, or a
  // descriptor switched on.
  const bool one = missing.size() == 1;
  const bool pairs_lines = dm.size() > 0 && !c.blocks("DESCRIPTOR").empty();
  const std::string pair = one ? first : "each";
  const std::string where =
      lines.empty() ? "a descriptor with a pair of " + pair
      : lines.size() == 1 && !pairs_lines
          ? "a pair of " + pair + " on that line"
          : "a pair of " + pair + " on one of these lines";
  // With BIAS true an atom still has the intercept of its element: what
  // holds either way is that no energy depends on the positions.
  return key_line(c, "ATOM") + ", the elements of the run, has " +
         listed(missing) + ", which no descriptor pairs with an element of "
         "ATOM (" + named + "), so the potential would give " +
         (one ? "its" : "their") + " atoms zero force and an energy that "
         "does not depend on their positions; " + where + ", such as " +
         first + " " + other + ", * " + first + " or * *, is accepted";
}

} // namespace models
} // namespace tadah
