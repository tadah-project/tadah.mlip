// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_FIXED_BASELINE_H
#define TADAH_MODELS_FIXED_BASELINE_H

/* The fixed baseline of a potential: energy terms of a fixed form, which a
 * fit does not change, added to the fitted model by every consumer of the
 * potential. Its one form today is the core of the key CORE:
 *
 *   CORE  ZBL  C H  0.60 0.85      # form, element pair, r1 r2 in A
 *
 * For each declared pair of elements, V(r) = S(r) E(r), with E the form's
 * pair energy (ZBL: the screened nuclear repulsion) and S the septic step of
 * Cut_Poly7 on t = (r - r1) / (r2 - r1): 1 below r1, 0 from r2 on, its
 * first three derivatives 0 at both radii, so V is C^3 there.
 *
 * One class serves every layer: the fit subtracts the baseline from the
 * data (mlip, fixed_baseline_terms.h), tadah predict adds it to the
 * model's prediction, and pair_style tadah adds it in a pass of its own or
 * in the pair tables of the EAM path. A pair without a term has no
 * baseline. A context without CORE lines gives an empty baseline, which
 * no consumer evaluates. */

#include <tadah/core/context.h>

#include <memory>
#include <string>
#include <vector>

namespace tadah {
namespace models {

/** The pair energy of a form of the baseline, without the switch. */
class BaselineForm {
 public:
  virtual ~BaselineForm() = default;
  /** E(r) and dE/dr of a pair at r > 0. */
  virtual void energy(double r, double &e, double &dedr) const = 0;
  /** The name of the form on a CORE line ("ZBL"). */
  virtual std::string name() const = 0;
};

/** The universal screened nuclear repulsion of Ziegler, Biersack and
 *  Littmark: E(r) = k Zi Zj / r phi(r / a), k = 14.399645 eV A,
 *  a = 0.46850 / (Zi^0.23 + Zj^0.23) A, with the constants of the pair
 *  style zbl of LAMMPS. */
class ZBLForm final : public BaselineForm {
 public:
  ZBLForm(int Zi, int Zj);
  void energy(double r, double &e, double &dedr) const override;
  std::string name() const override { return "ZBL"; }
  /** The screening length a, A. */
  double screening_length() const { return a_; }

 private:
  double zz_ = 0.0;  // k Zi Zj, eV A
  double a_ = 0.0;
  double a_inv_ = 0.0;
};

/** One term of the baseline: the form of one pair of elements, switched
 *  off between r1 and r2. */
struct BaselineTerm {
  int Zi = 0, Zj = 0;  // Zi <= Zj
  double r1 = 0.0, r2 = 0.0;
  std::shared_ptr<const BaselineForm> form;
  /** The CORE line of the term, its values as written. */
  std::string line;

  /** V(r) and dV/dr of a pair at r > 0: 0 from r2 on. */
  void eval(double r, double &v, double &dvdr) const;
};

class FixedBaseline {
 public:
  /** An empty baseline. */
  FixedBaseline() = default;

  /** The baseline of the CORE lines of @p c; empty without one.
   *  @throws std::runtime_error naming the line for: a line of other than
   *          five values, a form other than ZBL, an unknown element or one
   *          that the ATOM line of @p c does not list, a pair of elements
   *          declared twice, r1 <= 0, r2 <= r1, r2 above the largest
   *          cutoff of @p c (RCUTMAX), and any CORE line of a potential of
   *          pairs of molecules (DIMER true), whose atoms are all evaluated
   *          as Z=1. */
  explicit FixedBaseline(const core::Context &c);

  bool empty() const { return terms_.empty(); }
  const std::vector<BaselineTerm> &terms() const { return terms_; }
  /** The largest r2 of the terms; 0 for an empty baseline. */
  double rmax() const { return rmax_; }
  /** The term of the elements Zi and Zj, in either order; nullptr if none. */
  const BaselineTerm *term(int Zi, int Zj) const;
  /** "CORE ZBL C H 0.60 0.85; CORE ZBL C C 1.20 1.60". */
  std::string text() const;

  /** The septic step S(t) of Cut_Poly7 and dS/dt: 1 for t <= 0, 0 for
   *  t >= 1. */
  static void step(double t, double &s, double &dsdt);

 private:
  std::vector<BaselineTerm> terms_;
  double rmax_ = 0.0;
};

/** Whether the context @p c declares a baseline (a CORE line). */
bool has_fixed_baseline(const core::Context &c);

}  // namespace models
}  // namespace tadah

#endif
