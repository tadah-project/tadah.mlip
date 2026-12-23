// SPDX-License-Identifier: LGPL-2.1-or-later
#include <algorithm>
#include <tadah/models/below_c3.h>

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <tadah/core/number_format.h>
#include <tadah/core/utils.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/dc_selector.h>
#include <tadah/models/descriptors/d_base.h>

namespace tadah {
namespace models {

namespace {

/* The key lines of @p key, each with the values it gave, in order (the
 * stored values, as KeyLine::values counts them). */
std::vector<std::pair<core::KeyLine, std::vector<std::string>>>
lines_with_values(const core::Context &c, const std::string &key) {
  std::vector<std::pair<core::KeyLine, std::vector<std::string>>> out;
  std::size_t next = 0;
  for (const core::KeyLine &l : c.key_lines(key)) {
    std::vector<std::string> values;
    for (std::size_t k = 0; k < l.values; ++k) {
      const std::optional<std::string> v = c.stored_value(key, next++);
      if (v) values.push_back(*v);
    }
    out.emplace_back(l, std::move(values));
  }
  return out;
}

/* The line of @p key that holds the descriptor @p component of its line,
 * from 0: of a joined line (its first line names D2_mJoin or DM_mJoin) the
 * line after the first, of descriptors that blocks join the line itself.
 * None for a key without lines. */
std::optional<core::KeyLine> type_line(const core::Context &c,
                                       const std::string &key,
                                       std::size_t component) {
  const auto lines = lines_with_values(c, key);
  if (lines.empty()) return std::nullopt;
  const bool join = !lines[0].second.empty() &&
                    (lines[0].second[0] == "D2_mJoin" ||
                     lines[0].second[0] == "DM_mJoin");
  const std::size_t i = join ? component + 1 : component;
  return lines[i < lines.size() ? i : lines.size() - 1].first;
}

/* The line of @p key that holds its value @p index, from 0. */
std::optional<core::KeyLine> value_line(const core::Context &c,
                                        const std::string &key,
                                        std::size_t index) {
  const auto lines = lines_with_values(c, key);
  if (lines.empty()) return std::nullopt;
  std::size_t seen = 0;
  for (const auto &[line, values] : lines) {
    seen += values.size();
    if (index < seen) return line;
  }
  return lines.back().first;
}

/* The first line of @p key that holds a degree 3. */
std::optional<core::KeyLine> degree3_line(const core::Context &c,
                                          const std::string &key) {
  const auto lines = lines_with_values(c, key);
  if (lines.empty()) return std::nullopt;
  for (const auto &[line, values] : lines)
    for (const std::string &v : values) {
      double d = 0.0;
      if (core::parse_number(v, d) && d == 3.0) return line;
    }
  return lines.front().first;
}

/* The words of @p line, split at blanks. */
std::vector<std::string> words_of(const std::string &line) {
  std::vector<std::string> out;
  std::string w;
  for (const char ch : line) {
    if (ch == ' ' || ch == '\t' || ch == '\r') {
      if (!w.empty()) out.push_back(w);
      w.clear();
    } else {
      w += ch;
    }
  }
  if (!w.empty()) out.push_back(w);
  return out;
}

/* The number of the line of @p b at the place @p path ({"EMBEDDING",
 * "ENVELOPE", "TYPE"}: the line TYPE of the ENVELOPE block of the
 * EMBEDDING block), counted in the file of the block; that of the
 * DESCRIPTOR line itself for an empty path or a place the block does not
 * write (a part of a default, such as an envelope without its block). */
std::size_t place_line(const core::ConfigBlock &b,
                       const std::vector<std::string> &path) {
  std::vector<std::string> open;
  for (std::size_t i = 1; i < b.lines.size() && !path.empty(); ++i) {
    std::string text = b.lines[i];
    const std::size_t hash = text.find('#');
    if (hash != std::string::npos) text.erase(hash);
    const std::vector<std::string> words = words_of(text);
    if (words.empty()) continue;
    const std::string word = core::to_upper(words[0]);
    if (word.rfind("END", 0) == 0 && words.size() == 1) {
      if (!open.empty()) open.pop_back();
      continue;
    }
    if (open.size() + 1 == path.size() &&
        std::equal(open.begin(), open.end(), path.begin()) &&
        word == path.back())
      return b.first_line + i;
    if (words.size() == 1) open.push_back(word);
  }
  return b.first_line;
}

/* The line of the part at @p path of the DESCRIPTOR block @p id
 * (place_line()), a potential's when a key line of its file is. */
std::optional<core::KeyLine> block_line(const core::Context &c,
                                        const std::string &id,
                                        const std::vector<std::string> &path) {
  for (const core::ConfigBlock &b : c.blocks("DESCRIPTOR")) {
    if (b.lines.empty()) continue;
    const std::vector<std::string> words = words_of(b.lines[0]);
    if (words.size() < 2 || core::to_upper(words[1]) != core::to_upper(id))
      continue;
    core::KeyLine l;
    l.source = b.source;
    l.line = place_line(b, path);
    l.where = "line " + std::to_string(l.line) +
              (b.source.empty() ? "" : " of " + b.source);
    for (const char *key : {"TYPEMB", "INITMB", "INIT2B", "MODEL", "ATOM"})
      for (const core::KeyLine &k : c.key_lines(key))
        if (k.source == b.source && k.potential) l.potential = true;
    return l;
  }
  return std::nullopt;
}

/* The line of the part @p f: that of its key (of the value or the
 * descriptor of the part), or its line in its DESCRIPTOR block; none
 * in a context built without lines. */
std::optional<core::KeyLine> part_line(const core::Context &c,
                                       const SmoothnessFinding &f) {
  const std::string &key = f.line_key;
  if (key == "DESCRIPTOR") return block_line(c, f.block, f.block_path);
  if (key == "TYPE2B" || key == "TYPEMB")
    return type_line(c, key, f.component);
  if (key == "RCTYPE2B" || key == "RCTYPEMB")
    return value_line(c, key, f.component);
  return degree3_line(c, key);
}

/* "@c who (@p where): @c detail", the place inside the parentheses that
 * end @c who ("D2_Blip (TYPE2B, line 2 of config.train)"). */
std::string with_line(const SmoothnessFinding &f, const std::string &where) {
  std::string who = f.who;
  if (!who.empty() && who.back() == ')')
    who.insert(who.size() - 1, ", " + where);
  else
    who += " (" + where + ")";
  return who + ": " + f.detail;
}

}  // namespace

std::string below_c3_refusal(const core::Context &c) {
  std::vector<SmoothnessFinding> findings;
  {
    /* A copy: building a descriptor writes its defaults (EMBF0 of DM_REAM)
     * into the context it is given. */
    core::Context copy = c;
    SmoothnessCollector collect;
    DC_Selector dc(copy);
    findings = std::move(collect.findings);
  }
  std::vector<std::string> parts;
  for (const SmoothnessFinding &f : findings) {
    const auto l = part_line(c, f);
    if (!l || l->potential) continue;
    parts.push_back(with_line(f, l->where));
  }
  if (parts.empty()) return "";
  std::string msg =
      "the training configuration has " +
      std::string(parts.size() == 1 ? "a part" : "parts") +
      " below C^3: a fit takes only forms whose energy has continuous first, "
      "second and third derivatives at every distance and density (C^3). " +
      (parts.size() == 1 ? "The part" : "Each part") +
      ", with its line and the C^3 form that replaces it:";
  for (const std::string &p : parts) msg += "\n  - " + p;
  return msg;
}

}  // namespace models
}  // namespace tadah
