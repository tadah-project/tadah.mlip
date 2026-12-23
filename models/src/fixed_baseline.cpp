// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/models/fixed_baseline.h>

#include <tadah/core/number_format.h>
#include <tadah/core/periodic_table.h>
#include <tadah/core/utils.h>
#include <tadah/models/cutoffs.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace tadah {
namespace models {

namespace {

// e^2 / (4 pi epsilon_0), eV A (the qqr2e of LAMMPS's metal units).
constexpr double kCoulomb = 14.399645;
// The universal screening function phi(x) = sum_k c_k exp(-d_k x) and its
// length 0.46850 / (Zi^0.23 + Zj^0.23) A, as LAMMPS's pair style zbl.
constexpr double kC[4] = {0.18175, 0.50986, 0.28022, 0.02817};
constexpr double kD[4] = {3.19980, 0.94229, 0.40290, 0.20162};
constexpr double kA0 = 0.46850;
constexpr double kPZ = 0.23;

// The values of the CORE lines of @p c, five per line.
std::vector<std::string> core_values(const core::Context &c) {
  std::vector<std::string> v;
  if (!c.has_stored("CORE")) return v;
  for (std::size_t i = 0; i < c.size("CORE"); ++i)
    v.push_back(*c.stored_value("CORE", i));
  return v;
}

std::string lines_text(const std::vector<std::string> &v) {
  std::string out;
  for (std::size_t i = 0; i < v.size(); ++i) {
    if (i % 5 == 0) out += (i == 0 ? "CORE" : "; CORE");
    out += " " + v[i];
  }
  return out;
}

}  // namespace

ZBLForm::ZBLForm(int Zi, int Zj)
    : zz_(kCoulomb * Zi * Zj),
      a_(kA0 / (std::pow(Zi, kPZ) + std::pow(Zj, kPZ))),
      a_inv_(1.0 / a_) {}

void ZBLForm::energy(double r, double &e, double &dedr) const {
  const double x = r * a_inv_;
  double phi = 0.0, dphi = 0.0;
  for (int k = 0; k < 4; ++k) {
    const double t = kC[k] * std::exp(-kD[k] * x);
    phi += t;
    dphi -= kD[k] * t;
  }
  const double r_inv = 1.0 / r;
  e = zz_ * r_inv * phi;
  dedr = zz_ * r_inv * (dphi * a_inv_ - phi * r_inv);
}

void BaselineTerm::eval(double r, double &v, double &dvdr) const {
  if (r >= r2) {
    v = 0.0;
    dvdr = 0.0;
    return;
  }
  double e = 0.0, de = 0.0;
  form->energy(r, e, de);
  if (r <= r1) {
    v = e;
    dvdr = de;
    return;
  }
  const double w = r2 - r1;
  double s = 0.0, ds = 0.0;
  FixedBaseline::step((r - r1) / w, s, ds);
  ds /= w;
  v = s * e;
  dvdr = s * de + ds * e;
}

void FixedBaseline::step(double t, double &s, double &dsdt) {
  if (t <= 0.0) {
    s = 1.0;
    dsdt = 0.0;
    return;
  }
  if (t >= 1.0) {
    s = 0.0;
    dsdt = 0.0;
    return;
  }
  // The septic polynomial of Cut_Poly7 on [0, 1]; its methods read nothing
  // they write, so one object serves every thread.
  static Cut_Poly7 septic(1.0);
  s = septic.calc(t);
  dsdt = septic.calc_prime(t);
}

FixedBaseline::FixedBaseline(const core::Context &c) {
  const std::vector<std::string> v = core_values(c);
  if (v.empty()) return;
  if (c.has_stored("DIMER") && c.get<bool>("DIMER", 0))
    throw std::runtime_error(
        lines_text(v) + ": a potential of pairs of molecules (DIMER true) "
        "evaluates every atom as Z=1 and takes no CORE line");
  if (v.size() % 5 != 0)
    throw std::runtime_error(
        lines_text(v) + ": a CORE line takes five values, the form, two "
        "elements and the radii r1 and r2 in A (CORE ZBL Ta Ta 1.2 1.6)");
  std::vector<std::string> atoms;
  if (c.has_stored("ATOM"))
    for (std::size_t i = 0; i < c.size("ATOM"); ++i)
      atoms.push_back(*c.stored_value("ATOM", i));
  const double rcut = c.contains("RCUTMAX") ? c.get<double>("RCUTMAX") : 0.0;
  for (std::size_t k = 0; k < v.size(); k += 5) {
    const std::string line = "CORE " + v[k] + " " + v[k + 1] + " " +
                             v[k + 2] + " " + v[k + 3] + " " + v[k + 4];
    const auto bad = [&line](const std::string &why) {
      return std::runtime_error(line + ": " + why);
    };
    if (core::to_upper(v[k]) != "ZBL")
      throw bad("unknown form " + v[k] + "; the form of a core is ZBL");
    int Z[2] = {0, 0};
    for (int e = 0; e < 2; ++e) {
      const std::string &el = v[k + 1 + e];
      try {
        Z[e] = core::PeriodicTable::find_by_symbol(el).Z;
      } catch (const std::runtime_error &) {
        throw bad(el + " is not an element");
      }
      if (!atoms.empty() &&
          std::find(atoms.begin(), atoms.end(), el) == atoms.end())
        throw bad("the ATOM line does not list " + el);
    }
    double r1 = 0.0, r2 = 0.0;
    if (!core::parse_decimal_finite(v[k + 3], r1) ||
        !core::parse_decimal_finite(v[k + 4], r2))
      throw bad("r1 and r2 are distances in A");
    if (!(r1 > 0.0)) throw bad("r1 must be larger than 0");
    if (!(r2 > r1)) throw bad("r2 must be larger than r1");
    if (rcut > 0.0 && r2 > rcut)
      throw bad("r2 must not exceed the largest cutoff of the potential, " +
                core::format_roundtrip(rcut) +
                " A (RCUT2B, RCUTMB), within which neighbours are found");
    BaselineTerm t;
    t.Zi = std::min(Z[0], Z[1]);
    t.Zj = std::max(Z[0], Z[1]);
    if (term(t.Zi, t.Zj))
      throw bad("the pair " + v[k + 1] + " " + v[k + 2] +
                " has a CORE line already (" + term(t.Zi, t.Zj)->line + ")");
    t.r1 = r1;
    t.r2 = r2;
    t.form = std::make_shared<ZBLForm>(t.Zi, t.Zj);
    t.line = line;
    rmax_ = std::max(rmax_, r2);
    terms_.push_back(std::move(t));
  }
}

const BaselineTerm *FixedBaseline::term(int Zi, int Zj) const {
  if (Zi > Zj) std::swap(Zi, Zj);
  for (const BaselineTerm &t : terms_)
    if (t.Zi == Zi && t.Zj == Zj) return &t;
  return nullptr;
}

std::string FixedBaseline::text() const {
  std::string out;
  for (const BaselineTerm &t : terms_) out += (out.empty() ? "" : "; ") + t.line;
  return out;
}

bool has_fixed_baseline(const core::Context &c) {
  return c.has_stored("CORE") && c.size("CORE") > 0;
}

}  // namespace models
}  // namespace tadah
