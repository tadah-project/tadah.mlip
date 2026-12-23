// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/functions/function_base.h>

#include <tadah/core/key_notice.h>
#include <tadah/core/registry.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <stdexcept>
namespace tadah {
namespace models {


Function_Base::Function_Base(): verbose(0) {
}
Function_Base::Function_Base(const tadah::core::Context &c) {
  verbose = (c.contains("VERBOSE")) ? c.get<int>("VERBOSE") : 0;
}
void Function_Base::set_verbose(int v) { verbose=v; }
int Function_Base::get_verbose() { return verbose; }

Function_Base::~Function_Base() {}

double Function_Base::operator() (const tadah::core::aed_type& , const tadah::core::aed_type& ) const { return 0.0; }
tadah::core::aed_type Function_Base::derivative(const tadah::core::aed_type& , const tadah::core::aed_type& ) const { return tadah::core::aed_type(); }
double Function_Base::prime(const tadah::core::aed_type& , const tadah::core::aed_type& ,
                            const tadah::core::aed_type& ) const { return 0.0; }
void Function_Base::set_basis(const tadah::core::Matrix ) {}
std::size_t Function_Base::basis_vector_size() const { return 0; }

void Function_Base::egradient(const tadah::core::t_type &weights,
                              const tadah::core::aed_type &aed,
                              tadah::core::aed_type &grad) const
{
  // fpredict(w, fd, aed)(k) = -sum_c grad(c) fd(c, k): with fd(c0 + k, k) = 1
  // and every other entry 0, component k is -grad(c0 + k).
  const std::size_t n = aed.size();
  tadah::core::fd_type fd(n);
  for (std::size_t c0 = 0; c0 < n; c0 += 3) {
    fd.set_zero();
    const std::size_t m = std::min<std::size_t>(3, n - c0);
    for (std::size_t k = 0; k < m; ++k) fd(c0 + k, k) = 1.0;
    const tadah::core::force_type v = fpredict(weights, fd, aed);
    for (std::size_t k = 0; k < m; ++k) grad[c0 + k] = -v(k);
  }
}

namespace {
/* "sigma", "gamma, c", "d, gamma, c": the names of @p slots. */
std::string slot_names(const std::vector<MParamSlot> &slots) {
  std::string out;
  for (const MParamSlot &s : slots) out += (out.empty() ? "" : ", ") + s.name;
  return out;
}
/* "0.5 3 4": the values v[from, to), at most six, else the first three
 * and the number of the others ("1 2 3 and 7 more values"). */
std::string values_text(const std::vector<std::string> &v, std::size_t from,
                        std::size_t to) {
  constexpr std::size_t kWhole = 6, kShown = 3;
  const std::size_t n = to - from;
  std::string out;
  for (std::size_t i = 0; i < n && (n <= kWhole || i < kShown); ++i)
    out += (i == 0 ? "" : " ") + v[from + i];
  if (n > kWhole)
    out += " and " + std::to_string(n - kShown) + " more values";
  return out;
}
}  // namespace

std::optional<std::vector<MParamSlot>>
function_mparams(const std::string &label) {
  const auto &registry = tadah::core::Registry<Function_Base>::view();
  const auto it = registry.find(label);
  if (it == registry.end()) return std::nullopt;
  const std::unique_ptr<Function_Base> f((it->second)());
  return f->mparams();
}

void check_mparams_count(const tadah::core::Context &c) {
  if (!c.has_stored("MPARAMS")) return;
  const std::optional<std::string> label = c.stored_value("MODEL", 1);
  if (!label) return;
  // A function that is not registered is refused where the model builds it.
  const std::optional<std::vector<MParamSlot>> read_slots =
      function_mparams(*label);
  if (!read_slots) return;
  const std::vector<MParamSlot> &slots = *read_slots;
  std::vector<std::string> v;
  for (std::size_t n = 0;; ++n) {
    const std::optional<std::string> t = c.stored_value("MPARAMS", n);
    if (!t) break;
    v.push_back(*t);
  }
  const std::size_t read = slots.size();
  if (v.size() <= read) return;
  const std::string names = slot_names(slots);

  // The values are a potential's when no line outside a potential's own
  // lines gave one of them (core::KeyLine::potential); values the program
  // set have no lines.
  const std::vector<tadah::core::KeyLine> lines = c.key_lines("MPARAMS");
  bool potential = c.has_stored("WEIGHTS");
  for (const tadah::core::KeyLine &l : lines)
    if (!l.potential) potential = false;
  if (potential) {
    const std::size_t extra = v.size() - read;
    const std::string without =
        "; the potential works unchanged without " +
        std::string(extra == 1 || read == 0 ? "it" : "them");
    if (read == 0)
      tadah::core::report_ignored_key_once(
          "MPARAMS", "Key MPARAMS (" + values_text(v, 0, v.size()) + ")",
          *label + " reads no MPARAMS value" + without);
    else
      tadah::core::report_ignored_key_once(
          "MPARAMS", "Part of MPARAMS (" + values_text(v, read, v.size()) + ")",
          *label + " reads its first " +
              (read == 1 ? std::string("value")
                         : std::to_string(read) + " values") +
              " (" + names + ")" + without);
    return;
  }
  std::string where;
  for (std::size_t i = 0; i < lines.size(); ++i)
    where += (i == 0 ? " (" : i + 1 == lines.size() ? " and " : ", ") +
             lines[i].where;
  if (!where.empty()) where += ")";
  throw std::runtime_error(
      "MPARAMS " + values_text(v, 0, v.size()) + where + " has " +
      std::to_string(v.size()) + (v.size() == 1 ? " value" : " values") +
      ", but " + *label + " reads " +
      (read == 0 ? std::string("none")
                 : std::to_string(read) + " (" + names + ")") +
      ", and a configuration refuses a value that changes nothing: " +
      (read == 0 ? *label + " needs no MPARAMS line"
                 : "MPARAMS " + values_text(v, 0, read) + " is the line " +
                       *label + " reads"));
}

} // namespace models
} // namespace tadah

