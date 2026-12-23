// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/model_name_text.h>

#include <tadah/core/registry.h>
#include <tadah/mlip/design_matrix/functions/dm_function_base.h>
#include <tadah/mlip/memory/imlip_workspace_manager.h>
#include <tadah/mlip/models/m_tadah_base.h>
#include <tadah/mlip/registered_names.h>
#include <tadah/models/cutoffs.h>
#include <tadah/models/descriptors/descriptor_text.h>
#include <tadah/models/functions/function_base.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace tadah {
namespace mlip {

namespace {

using Models = core::Registry<M_Tadah_Base, DM_Function_Base &, core::Context &,
                              memory::IMLIPWorkspaceManager &>;
using Cutoffs = core::Registry<models::Cut_Base, double &>;
using Rows = std::vector<std::pair<std::string, std::string>>;

/* The text of a name of a MODEL, RCTYPE2B or RCTYPEMB line. */
struct NameText {
  std::string name;  // as the registry spells it
  /* A model: what it is, after "a model of the MODEL line, "; an inverse
   * envelope: what uses it, before ", which RCTYPE2B and RCTYPEMB refuse";
   * empty for the others. */
  std::string what;
  std::string text;  // sentences, with their full stops
  /* A model: the slot of its function on the MODEL line ("BasisF"). */
  std::string slot;
  /* A function: each MPARAMS value it reads, its name and what it is. */
  Rows params;
  /* A configuration that uses it: one line, or several separated by '\n';
   * empty for an inverse envelope, which gives its descriptor's. */
  std::string example;
  std::string page;  // the title of its page; empty as the example
  /* An inverse envelope: the descriptor that uses it, whose example and
   * page it gives. */
  std::string descriptor;
};

const char *const kCutoffs = "Cutoff Functions";
const char *const kRegressors = "Regressors";
const std::string kOfBasis =
    "of the descriptor x of an atom and each of SBASIS basis vectors b.";

/* The texts of the registered names. The text of a cutoff function of
 * RCTYPE2B and RCTYPEMB is its entry on the page Cutoff Functions. */
const std::vector<NameText> &texts() {
  static const std::vector<NameText> all = {
      {"M_BLR", "Bayesian linear regression",
       "The energy of an atom is the sum of the values of a basis function "
       "of its descriptor, each times a linear parameter.",
       "BasisF", {}, "MODEL M_BLR BF_Linear", kRegressors, ""},
      {"M_KRR", "kernel ridge regression",
       "The energy of an atom of descriptor x is the sum of w K(b, x) over "
       "SBASIS basis vectors b, one linear parameter w for each; under "
       "Kern_Linear it is linear in the descriptor, one linear parameter "
       "per component.",
       "Kernel", {}, "MODEL M_KRR Kern_RBF\nMPARAMS 1.0\nSBASIS 100",
       kRegressors, ""},
      {"BF_Expand", "",
       "Each descriptor component and its square, E = sum_p (c_p1 x_p + "
       "c_p2 x_p^2): 2D linear parameters for D components, less one for "
       "each intercept component of BIAS true, which gets no square.",
       "", {{"K", "the number of terms of each component, 2"}},
       "MODEL M_BLR BF_Expand\nMPARAMS 2", kRegressors, ""},
      {"BF_Linear", "",
       "The descriptor itself: one linear parameter per descriptor "
       "component.",
       "", {}, "MODEL M_BLR BF_Linear", kRegressors, ""},
      {"BF_Polynomial2", "",
       "The products of pairs of descriptor components, each component with "
       "itself included: D(D+1)/2 linear parameters for D components.",
       "", {}, "MODEL M_BLR BF_Polynomial2", kRegressors, ""},
      {"Kern_Linear", "",
       "K(b, x) = b.x. The model is linear in the descriptor, one linear "
       "parameter per descriptor component, and has no basis vectors.",
       "", {}, "MODEL M_KRR Kern_Linear", kRegressors, ""},
      {"Kern_LQ", "", "K(b, x) = b.x + (b.x)^2, " + kOfBasis, "", {},
       "MODEL M_KRR Kern_LQ\nSBASIS 100", kRegressors, ""},
      {"Kern_Polynomial", "", "K(b, x) = (gamma b.x + c)^d, " + kOfBasis,
       "",
       {{"d", "the degree, an integer"},
        {"gamma", "the factor of b.x"},
        {"c", "the constant term"}},
       "MODEL M_KRR Kern_Polynomial\nMPARAMS 3 0.5 1.0\nSBASIS 100",
       kRegressors, ""},
      {"Kern_Quadratic", "", "K(b, x) = (b.x)^2, " + kOfBasis, "", {},
       "MODEL M_KRR Kern_Quadratic\nSBASIS 100", kRegressors, ""},
      {"Kern_RBF", "",
       "K(b, x) = exp(-d^2 / (2 sigma^2)), d the distance between b and x, " +
           kOfBasis,
       "",
       {{"sigma", "the width, not 0; a negative sigma gives the kernel of "
                  "|sigma|"}},
       "MODEL M_KRR Kern_RBF\nMPARAMS 1.0\nSBASIS 100", kRegressors, ""},
      {"Kern_Sigmoid", "", "K(b, x) = tanh(gamma b.x + c), " + kOfBasis, "",
       {{"gamma", "the factor of b.x"}, {"c", "the constant term"}},
       "MODEL M_KRR Kern_Sigmoid\nMPARAMS 0.5 0.0\nSBASIS 100", kRegressors,
       ""},
      {"Cut_Cos", "",
       "f(0) = 1, f(rcut) = 0, C^1 at rcut. Cosine taper; "
       "Behler–Parrinello (2007) standard.",
       "", {}, "RCTYPE2B Cut_Cos", kCutoffs, ""},
      {"Cut_CosS", "",
       "f(0) = 1, f(rcut) = 0, C^1 at rcut. Cosine taper with a flat inner "
       "plateau up to rcut - 1 Å, where it is C^1.",
       "", {}, "RCTYPE2B Cut_CosS", kCutoffs, ""},
      {"Cut_Poly", "",
       "f(0) = 1, f(rcut) = 0, C^2 at rcut. 5th-order polynomial; first "
       "and second derivatives zero at rcut.",
       "", {}, "RCTYPE2B Cut_Poly", kCutoffs, ""},
      {"Cut_Poly7", "",
       "f(0) = 1, f(rcut) = 0, C^3 at rcut. 7th-order polynomial; first, "
       "second and third derivatives zero there. The recommended cutoff "
       "function.",
       "", {}, "RCTYPE2B Cut_Poly7", kCutoffs, ""},
      {"Cut_PolyS", "",
       "f(0) = 1, f(rcut) = 0, C^2 at rcut. Polynomial with a flat inner "
       "plateau up to rcut - 1 Å, where it is C^2.",
       "", {}, "RCTYPE2B Cut_PolyS", kCutoffs, ""},
      {"Cut_PT", "",
       "f(0) = 1, f(rcut) = 0, C^∞ at rcut. Normalised tanh switch with a "
       "flat tail.",
       "", {}, "RCTYPE2B Cut_PT", kCutoffs, ""},
      {"Cut_Tanh", "",
       "f(0) = tanh(1)^3, f(rcut) = 0, C^2 at rcut. tanh^3 taper; Behler "
       "(2011).",
       "", {}, "RCTYPE2B Cut_Tanh", kCutoffs, ""},
      {"Cut_Dummy", "",
       "f(0) = 1, f(rcut) = 0, discontinuous at rcut. Sharp step; suitable "
       "when each compact radial basis function ends within the radius.",
       "", {}, "RCTYPE2B Cut_Dummy", kCutoffs, ""},
      {"Cut_SinInv", "the envelope of the descriptor DM_mBlipEnv",
       "f(0) = 0, f(rcut) = 1, C^1 at rcut: sin(pi r / (2 rcut)) up to rcut "
       "and 1 beyond. DM_mBlipEnv applies it to the density, with RCUTENV "
       "in the place of rcut.",
       "", {}, "", "", "DM_mBlipEnv"},
  };
  return all;
}

std::string upper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char ch) { return std::toupper(ch); });
  return s;
}

/* "A, B or C". */
std::string or_list(const std::vector<std::string> &names) {
  std::string out;
  for (std::size_t i = 0; i < names.size(); ++i)
    out += (i == 0 ? "" : i + 1 == names.size() ? " or " : ", ") + names[i];
  return out;
}

/* @p text in lines of at most 79 characters, broken at blanks, the first
 * after @p first, the others after @p rest. */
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

const NameText &text_of(const std::string &name) {
  for (const NameText &t : texts())
    if (t.name == name) return t;
  throw std::logic_error("model name text: no text of " + name);
}

/* The rows of a synopsis: each label, then its text. */
std::string rows(const Rows &r) {
  std::size_t width = 0;
  for (const auto &x : r) width = std::max(width, x.first.size());
  std::string out;
  for (const auto &x : r) {
    const std::string label =
        "  " + x.first + std::string(width + 2 - x.first.size(), ' ');
    out += wrapped(x.second, label, std::string(label.size(), ' '));
  }
  return out;
}

std::string example_and_page(const std::string &example,
                             const std::string &page) {
  std::string out;
  if (example.find('\n') == std::string::npos) {
    out += "  Example: " + example + "\n";
  } else {
    out += "  Example:\n";
    std::istringstream lines(example);
    for (std::string l; std::getline(lines, l);) out += "    " + l + "\n";
  }
  return out + "  Page: " + page + ".\n";
}

std::string model_help(const std::string &model) {
  const NameText &t = text_of(model);
  const ModelFunctions f = model_functions(model);
  std::vector<std::string> with_params;
  for (const std::string &n : f.names) {
    const auto slots = models::function_mparams(n);
    if (slots && !slots->empty()) with_params.push_back(n);
  }
  std::string row = or_list(f.names);
  if (!with_params.empty())
    row += "; MPARAMS gives the parameters of " + or_list(with_params);
  return wrapped(model + ": a model of the MODEL line, " + t.what + ".", "",
                 "  ") +
         wrapped(t.text, "  ", "  ") + "  MODEL " + model + " <" + t.slot +
         ">\n" + rows({{t.slot, row}}) + example_and_page(t.example, t.page);
}

std::string function_help(const std::string &model, const std::string &kind,
                          const std::string &name) {
  const NameText &t = text_of(name);
  const std::vector<models::MParamSlot> slots =
      models::function_mparams(name).value_or(
          std::vector<models::MParamSlot>{});
  bool same = slots.size() == t.params.size();
  for (std::size_t i = 0; same && i < slots.size(); ++i)
    same = slots[i].name == t.params[i].first;
  if (!same)
    throw std::logic_error("model name text: " + name +
                           " reads other MPARAMS values than its text gives");
  std::string out =
      wrapped(name + ": a " + kind + " of " + model + " on the MODEL line.",
              "", "  ") +
      wrapped(t.text, "  ", "  ");
  if (!slots.empty()) {
    out += "  MODEL " + model + " " + name + "\n  MPARAMS";
    for (const auto &p : t.params) out += " " + p.first;
    out += "\n" + rows(t.params);
  }
  return out + example_and_page(t.example, t.page);
}

std::string cutoff_help(const std::string &name) {
  const NameText &t = text_of(name);
  const std::vector<std::string> spatial = models::spatial_cutoff_names();
  if (std::find(spatial.begin(), spatial.end(), name) != spatial.end())
    return wrapped(name + ": a cutoff function of RCTYPE2B and RCTYPEMB.",
                   "", "  ") +
           wrapped(t.text, "  ", "  ") + example_and_page(t.example, t.page);
  const models::DescriptorText *d = models::descriptor_text(t.descriptor);
  if (t.what.empty() || !d)
    throw std::logic_error("model name text: " + name +
                           ", which RCTYPE2B and RCTYPEMB refuse, names no "
                           "descriptor that uses it");
  return wrapped(name + ": " + t.what +
                     ", which RCTYPE2B and RCTYPEMB refuse.",
                 "", "  ") +
         wrapped(t.text, "  ", "  ") + example_and_page(d->example, d->page);
}

}  // namespace

std::string model_name_help(const std::string &name) {
  const std::string up = upper(name);
  for (const std::string &m : Models::names()) {
    if (upper(m) == up) return model_help(m);
    const ModelFunctions f = model_functions(m);
    for (const std::string &n : f.names)
      if (upper(n) == up) return function_help(m, f.kind, n);
  }
  for (const std::string &c : Cutoffs::names())
    if (upper(c) == up) return cutoff_help(c);
  return "";
}

std::vector<std::string> model_name_help_names() {
  std::vector<std::string> out;
  for (const std::string &m : Models::names()) {
    out.push_back(m);
    for (const std::string &n : model_functions(m).names) out.push_back(n);
  }
  for (const std::string &c : Cutoffs::names()) out.push_back(c);
  return out;
}

}  // namespace mlip
}  // namespace tadah
