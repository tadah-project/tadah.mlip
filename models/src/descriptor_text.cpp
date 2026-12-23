// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/descriptors/descriptor_text.h>

#include <tadah/core/registry.h>
#include <tadah/models/descriptors/d_base.h>

#include <algorithm>
#include <cctype>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace tadah {
namespace models {

namespace {

using Row = DescriptorParamText;

// The parameter of the angular momenta of a many-body descriptor.
Row angular() {
  return {{"L"}, "the largest angular momentum, 0 to 6", "", "", ""};
}

// The placeholder of D2_EAM and DM_EAM.
Row placeholder() {
  return {{"0"}, "a placeholder, which the descriptor does not read", "",
          "", "the placeholder 0"};
}

// A descriptor of the DM_Poly family; @p sizes, the numbers of its line;
// @p order, where it is below C^3 ("C^2 at its radial knots"), or "";
// @p counted, whether its line also gives the number of radial functions.
DescriptorText poly(const std::string &name, const std::string &radial,
                    const std::string &aggregation,
                    const std::string &embedding, const std::string &sizes,
                    const std::string &order, bool counted = false) {
  std::vector<Row> rows = {angular()};
  if (counted)
    rows.push_back({{"M"}, "the number of radial functions", "", "", ""});
  return {name,
          "densities of " + radial + " radial functions of angular momenta 0 "
          "to L, " + aggregation + ", embedded by " + embedding +
              (order.empty() ? "" : ", " + order),
          rows,
          {},
          "",
          "TYPEMB " + name + " " + sizes + " Ta Ta",
          "Descriptors",
          ""};
}

// A descriptor of the DM_mEAD family; @p order, where its embedding is
// below C^3 ("C^0 at a density of 0").
DescriptorText mead(const std::string &name, const std::string &embedding,
                    const std::string &example, const std::string &order) {
  return {name,
          "densities of Gaussian radial functions of angular momenta 0 to L, "
          "each embedded by " + embedding + ", " + order,
          {angular()},
          {},
          "",
          "TYPEMB " + name + " " + example + " Ta Ta",
          "Descriptors",
          ""};
}

// The texts of the registered descriptors.
const std::vector<DescriptorText> &texts() {
  static const std::vector<DescriptorText> all = [] {
    std::vector<DescriptorText> t = {
        {"D2_BP",
         "Behler-Parrinello Gaussian radial functions",
         {},
         {},
         "",
         "TYPE2B D2_BP 10 10 Kr Kr",
         "Descriptors",
         ""},
        {"D2_Bessel",
         "spherical Bessel functions sin(n pi r/RCUT2B)/r, n = 1 to M, times "
         "the envelope of DimeNet of exponent PENV2B, 6 without the key, "
         "continuous to the third derivative; with RIN2B, zero below "
         "RIN2B - 0.3 Å",
         {{{"M"}, "the number of functions", "", "", ""}},
         {},
         "",
         "TYPE2B D2_Bessel 16 Ta Ta",
         "Descriptors",
         ""},
        {"D2_Blip",
         "cubic B-spline (blip) radial functions, C^2 at their knots",
         {},
         {},
         "",
         "TYPE2B D2_Blip 6 6 Ti Ti Ti Nb",
         "Descriptors",
         ""},
        {"D2_Blip5",
         "quintic B-spline radial functions, C^4 at their knots",
         {},
         {},
         "",
         "TYPE2B D2_Blip5 6 6 Ta Ta",
         "Descriptors",
         ""},
        {"D2_Dummy",
         "no components: the two-body term adds nothing to the model",
         {},
         {},
         "",
         "TYPE2B D2_Dummy Ta Ta",
         "Descriptors",
         ""},
        {"D2_EAM",
         "the pair function of the setfl file of SETFL, C^1 at the points of "
         "its table",
         {placeholder()},
         {},
         "",
         "TYPE2B D2_EAM 0 Ta Ta",
         "Descriptors",
         ""},
        {"D2_Knot5",
         "one-sided knot functions, (t - r)^5 or (t - r)^3 below each knot "
         "t, C^4 or C^2 there",
         {},
         {},
         "",
         "TYPE2B D2_Knot5 6 0 Ta Ta",
         "Descriptors",
         ""},
        {"D2_LJ",
         "Lennard-Jones 12-6 pair terms",
         {},
         {},
         "",
         "TYPE2B D2_LJ Kr Kr",
         "Descriptors",
         ""},
        {"D2_MIE",
         "Mie pair terms of two different exponents n and m, in either "
         "order",
         {{{"n"}, "positive exponent of the first component, -r^-n", "", "",
           ""},
          {{"m"}, "positive exponent of the second component, r^-m", "", "",
           ""}},
         {},
         "",
         "TYPE2B D2_MIE 12 6 Ti Ti",
         "Descriptors",
         ""},
        {"D2_Poly4",
         "orthonormal polynomials times (1 - r/RCUT2B)^4, zero below "
         "RIN2B - 0.3 Å, continuous to the third derivative",
         {{{"M"}, "the number of functions", "", "", ""}},
         {},
         "",
         "TYPE2B D2_Poly4 12 Ta Ta",
         "Descriptors",
         ""},
        {"D2_ZBL",
         "Ziegler-Biersack-Littmark screened nuclear repulsion",
         {{{"a0"}, "screening length scale in Å", "-1", "0.52917721067", ""},
          {{"s0"}, "screening multiplier", "-1", "0.88534", ""},
          {{"p0"}, "exponent of the atomic number Zi of a pair", "-1", "0.23",
           ""},
          {{"p1"}, "exponent of the atomic number Zj of a pair", "-1", "0.23",
           ""}},
         {},
         "",
         "TYPE2B D2_ZBL -1 -1 -1 -1 Ta Ta",
         "Descriptors",
         ""},
        {"D2_mJoin",
         "the two-body descriptors of the TYPE2B lines that follow, joined "
         "into one",
         {},
         {"TYPE2B D2_mJoin",
          "TYPE2B D2_<Name> [<param> ...] <EL1> <EL2> ...",
          "..."},
         "",
         "TYPE2B D2_mJoin\nTYPE2B D2_MIE 12 6 Ti Ti\n"
         "TYPE2B D2_Blip 4 4 Ti Nb",
         "Composite Descriptors",
         ""},
        {"DM_Blip",
         "densities of cubic B-spline (blip) radial functions of angular "
         "momenta 0 to L, C^2 at their knots",
         {angular()},
         {},
         "",
         "TYPEMB DM_Blip 0 6 6 Ti Ti",
         "Descriptors",
         ""},
        {"DM_Dummy",
         "no components: the many-body term adds nothing to the model",
         {},
         {},
         "",
         "TYPEMB DM_Dummy Ta Ta",
         "Descriptors",
         ""},
        {"DM_EAD",
         "densities of Gaussian radial functions of angular momenta 0 to L",
         {angular()},
         {},
         "",
         "TYPEMB DM_EAD 1 7 7 Kr Kr",
         "Descriptors",
         ""},
        {"DM_EAM",
         "the density and the embedding function of the setfl file of SETFL, "
         "C^1 at the points of their tables",
         {placeholder()},
         {},
         "",
         "TYPEMB DM_EAM 0 Ta Ta",
         "Descriptors",
         ""},
        {"DM_Embed",
         "the embedded atom method form, its density and its embedding "
         "declared by a DESCRIPTOR block",
         {{{"<ID>"},
           "the ID of the block; a TYPEMB @<ID> line places the block among "
           "the other TYPEMB descriptors",
           "",
           "",
           ""}},
         {"DESCRIPTOR <ID> DM_Embed ... ENDDESCRIPTOR", "TYPEMB @<ID>"},
         "The element pairs of the PAIRS line of a block share its "
         "functions.",
         "DESCRIPTOR ta DM_Embed\n  PAIRS Ta Ta\n  DENSITY\n    BASIS Blip5\n"
         "    FORM NONNEG\n    CENTRES 1.0 2.5 4.0\n    ETA 1.5 1.5 1.5\n"
         "    AMPLITUDES 0.4 0.2 0.1\n    CUTOFF\n      TYPE Cut_Poly\n"
         "      RADIUS 6.0\n    ENDCUTOFF\n  ENDDENSITY\n  EMBEDDING\n"
         "    BASIS Gaussian\n    CENTRES 0.0 0.5 1.0 1.5\n"
         "    WIDTHS 0.5 0.5 0.5 0.5\n  ENDEMBEDDING\nENDDESCRIPTOR",
         "DM_Embed Descriptor",
         "a TYPEMB line names DM_Embed by the ID of its block, @<ID>, and a "
         "block DESCRIPTOR <ID> DM_Embed ... ENDDESCRIPTOR declares it"},
        {"DM_REAM",
         "the embedded atom method form of existing potentials: expansions "
         "of the density and of the embedding",
         {{{"basis"},
           "the basis of the density and of the embedding: 0 Blip, "
           "1 Gaussian, 2 Knot5, 3 Blip5",
           "",
           "",
           "the basis code"}},
         {},
         "",
         "TYPEMB DM_REAM 3 3 3 3 5 5 0 0 Ta Ta",
         "DM_REAM Descriptor",
         ""},
        {"DM_mJoin",
         "the many-body descriptors of the TYPEMB lines that follow, joined "
         "into one",
         {},
         {"TYPEMB DM_mJoin",
          "TYPEMB DM_<Name> [<param> ...] <EL1> <EL2> ...",
          "..."},
         "",
         "TYPEMB DM_mJoin\nTYPEMB DM_Blip 1 6 6 Ti Ti\n"
         "TYPEMB DM_Blip 0 6 6 Ti Nb Nb Nb",
         "Composite Descriptors",
         ""},
    };
    for (const auto &[agg, aggregation] :
         std::vector<std::pair<std::string, std::string>>{
             {"", "aggregated spherically"},
             {"O", "aggregated orbital-wise"}})
      for (const auto &[gauss, radial] :
           std::vector<std::pair<std::string, std::string>>{
               {"", "blip"},
               {"G", "Gaussian"},
               {"P4", "orthonormal polynomial (those of D2_Poly4, with "
                      "RCUTMB and RINMB)"},
               {"BS", "spherical Bessel (those of D2_Bessel, with RCUTMB, "
                      "PENVMB and RINMB)"}})
        for (const auto &[fn, embedding] :
             std::vector<std::pair<std::string, std::string>>{
                 {"SQ", "rho^2"},
                 {"SQRT", "s sqrt(rho)"},
                 {"RLR", "s rho log(c rho)"},
                 {"Blip", "blip functions of the density"}}) {
          // Where it is below C^3: the blips at their knots (C^2), the
          // square root and rho log(rho) at a density of 0 (C^0).
          std::vector<std::string> below;
          if (fn == "Blip")
            below.push_back(gauss.empty() ? "C^2 at its radial and embedding "
                                            "knots"
                                          : "C^2 at its embedding knots");
          else if (gauss.empty())
            below.push_back("C^2 at its radial knots");
          if (fn == "SQRT" || fn == "RLR")
            below.push_back("C^0 at a density of 0");
          t.push_back(poly("DM_" + gauss + (agg.empty() ? "PS" : "OW") +
                               "_" + fn,
                           radial, aggregation, embedding,
                           gauss == "P4" || gauss == "BS"
                               ? (fn == "Blip" ? "0 1" : "0 8")
                               : (fn == "Blip" ? "0 1 1" : "0 6 6"),
                           below.empty() ? ""
                           : below.size() == 1
                               ? below[0]
                               : below[0] + " and " + below[1],
                           gauss == "P4" || gauss == "BS"));
        }
    t.push_back(mead("DM_mBlip", "blip functions of the density",
                     "0 1 1 5 5", "C^2 at their knots"));
    t.push_back(mead("DM_mBlipEnv",
                     "blip functions of the density times an envelope that "
                     "reaches 1 at the density RCUTENV",
                     "0 1 1 5 5",
                     "C^2 at their knots and C^1 at RCUTENV where a blip "
                     "covers it"));
    t.push_back(mead("DM_mRLR", "s rho log(c rho)", "0 4 4 4 4",
                     "C^0 at a density of 0"));
    t.push_back(mead("DM_mSQRT", "s sqrt(rho)", "0 4 4 0 4",
                     "C^0 at a density of 0"));
    return t;
  }();
  return all;
}

// The symbol of the parameter that gives the number of values of list key
// @p key on a TYPE line.
std::string size_symbol(const std::string &key) {
  static const std::vector<std::pair<std::string, std::string>> symbols = {
      {"CGRID2B", "N_C"},   {"CGRIDMB", "N_C"},  {"SGRID2B", "N_S"},
      {"SGRIDMB", "N_S"},   {"CEMBFUNC", "N_CE"}, {"SEMBFUNC", "N_SE"},
      {"AMPGRIDMB", "N_A"}, {"KDEG2B", "N_KD"},  {"KDEGMB", "N_KD"},
      {"KDEGEMB", "N_KDE"}};
  for (const auto &[k, s] : symbols)
    if (k == key) return s;
  throw std::logic_error("descriptor text: no symbol for the list key " +
                         key);
}

std::string upper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char ch) { return std::toupper(ch); });
  return s;
}

// "A", "A and B", "A, B and C".
std::string and_list(const std::vector<std::string> &items) {
  std::string out;
  for (std::size_t i = 0; i < items.size(); ++i)
    out += (i == 0 ? "" : i + 1 == items.size() ? " and " : ", ") + items[i];
  return out;
}

std::string joined(const std::vector<std::string> &items,
                   const std::string &sep) {
  std::string out;
  for (std::size_t i = 0; i < items.size(); ++i)
    out += (i == 0 ? "" : sep) + items[i];
  return out;
}

const DescriptorText &text_of(const std::string &name) {
  const DescriptorText *t = descriptor_text(name);
  if (!t)
    throw std::logic_error("descriptor text: no text for the descriptor " +
                           name);
  return *t;
}

std::size_t family_count(const DescriptorText &t) {
  std::size_t n = 0;
  for (const auto &row : t.params) n += row.names.size();
  return n;
}

// The list keys of @p d, in the order of their parameters on its line.
std::vector<std::string> list_keys(const D_Base &d) {
  std::vector<std::string> keys = d.keys;
  keys.insert(keys.end(), d.data_keys.begin(), d.data_keys.end());
  return keys;
}

bool joins(const D_Base &d) {
  return d.nparams == std::numeric_limits<std::size_t>::max();
}

// @p text in lines of at most 79 characters, broken at blanks, the first
// after @p first, the others after @p rest.
std::string wrapped(const std::string &text, const std::string &first,
                    const std::string &rest) {
  std::istringstream words(text);
  std::string out, row = first;
  bool empty = true;
  for (std::string w; words >> w;) {
    if (!empty && row.size() + 1 + w.size() > 79) {
      out += row + "\n";
      row = rest;
      empty = true;
    }
    row += (empty ? "" : " ") + w;
    empty = false;
  }
  return out + row + "\n";
}

std::string help_of(const DescriptorText &t) {
  const bool two_body = t.name.rfind("D2_", 0) == 0;
  const std::string key = two_body ? "TYPE2B" : "TYPEMB";
  const std::unique_ptr<D_Base> d(core::factory<D_Base>(t.name));
  std::string out =
      wrapped(t.name + ": " + t.description + " (" + key + ").", "", "  ");
  // The rows: a label and its text.
  std::vector<std::pair<std::string, std::string>> rows;
  std::vector<std::string> synopsis = t.synopsis;
  if (!joins(*d)) {
    const std::vector<std::string> keys = list_keys(*d);
    if (family_count(t) + keys.size() != d->nparams)
      throw std::logic_error("descriptor text: " + t.name + " takes " +
                             std::to_string(d->nparams) +
                             " parameters, and its text gives " +
                             std::to_string(family_count(t)) +
                             " before the numbers of its list keys");
    std::string line = key + " " + t.name;
    for (const auto &row : t.params) {
      for (const auto &n : row.names) line += " " + n;
      std::string text = row.text;
      if (!row.default_by.empty())
        text += " (" + row.default_by + ": " + row.default_value + ")";
      rows.emplace_back(joined(row.names, ", "), text);
    }
    for (const auto &k : keys) {
      line += " " + size_symbol(k);
      rows.emplace_back(size_symbol(k), "the number of " + k + " values");
    }
    if (synopsis.empty())
      synopsis.push_back(line + " <EL1> <EL2> ...");
  }
  for (const auto &l : synopsis) out += "  " + l + "\n";
  std::size_t width = 0;
  for (const auto &r : rows) width = std::max(width, r.first.size());
  for (const auto &r : rows) {
    const std::string label = "  " + r.first +
                              std::string(width + 2 - r.first.size(), ' ');
    out += wrapped(r.second, label, std::string(label.size(), ' '));
  }
  out += wrapped(t.pairs.empty()
                     ? "The element pairs of one line share its functions."
                     : t.pairs,
                 "  ", "  ");
  if (t.example.find('\n') == std::string::npos) {
    out += "  Example: " + t.example + "\n";
  } else {
    out += "  Example:\n";
    std::istringstream lines(t.example);
    for (std::string l; std::getline(lines, l);) out += "    " + l + "\n";
  }
  return out + "  Page: " + t.page + ".\n";
}

}  // namespace

const DescriptorText *descriptor_text(const std::string &name) {
  for (const DescriptorText &t : texts())
    if (t.name == name) return &t;
  return nullptr;
}

std::string descriptor_help(const std::string &name) {
  const std::string up = upper(name);
  if (up == "DESCRIPTOR")
    return wrapped("DESCRIPTOR <ID> DM_Embed ... ENDDESCRIPTOR: a block of "
                   "a training configuration that declares a DM_Embed "
                   "descriptor, its density and its embedding.",
                   "", "  ") +
           "  Page: " + text_of("DM_Embed").page + ".\n\n" +
           help_of(text_of("DM_Embed"));
  for (const std::string &n : core::Registry<D_Base>::names())
    if (upper(n) == up) return help_of(text_of(n));
  return "";
}

std::string descriptor_param_words(const std::string &name,
                                   const D_Base &d) {
  const DescriptorText &t = text_of(name);
  if (!t.made_by.empty())
    throw std::logic_error("descriptor text: no TYPE line names " + name +
                           ", which a DESCRIPTOR block makes");
  const std::vector<std::string> keys = list_keys(d);
  if (family_count(t) + keys.size() != d.nparams)
    throw std::logic_error("descriptor text: " + name +
                           " does not give the parameters of its line");
  std::vector<std::string> names, by_default;
  std::string by;
  bool one_value = true;
  for (const auto &row : t.params) {
    if (!row.in_error.empty())
      names.push_back(row.in_error);
    else
      names.push_back(joined(row.names, " "));
    if (row.default_by.empty()) continue;
    one_value = one_value && (by.empty() || by == row.default_by);
    by = row.default_by;
    for (const auto &n : row.names) by_default.push_back(n);
  }
  std::string family = joined(names, " ");
  if (!by.empty()) {
    if (!one_value)
      throw std::logic_error("descriptor text: " + name +
                             " selects its defaults by different values");
    family += " (" + by + " for the default of " +
              (by_default.size() == family_count(t) ? std::string("each")
                                                    : and_list(by_default)) +
              ")";
  }
  std::string sizes;
  if (!keys.empty())
    sizes = std::string(keys.size() == 1 ? "the number of "
                                         : "the numbers of ") +
            and_list(keys) + " values";
  if (family.empty()) return sizes;
  if (sizes.empty()) return family;
  return family + " and " + sizes;
}

std::string descriptor_param_role(const std::string &name, std::size_t pos) {
  const DescriptorText &t = text_of(name);
  std::size_t at = 0;
  for (const auto &row : t.params)
    for (const auto &n : row.names) {
      if (at++ != pos) continue;
      std::string role = n + ", " + row.text;
      if (!row.default_by.empty())
        role += " (" + row.default_by + ": " + row.default_value + ")";
      return role + ".";
    }
  throw std::logic_error("descriptor text: " + name + " has no parameter " +
                         std::to_string(pos + 1) + " before its list keys");
}

}  // namespace models
}  // namespace tadah
