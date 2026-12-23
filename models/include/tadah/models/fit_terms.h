// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_FIT_TERMS_H
#define TADAH_MODELS_FIT_TERMS_H

#include <atomic>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

namespace tadah {
namespace models {

/** The names by which the texts of a linear fit (LinearRegressor, and the
 *  checks and the balance table of MLIP's fit) name its closed-form
 *  algorithm, its rank threshold, its fixed weights and the evidence
 *  approximation, when its caller has names of its own for them: a
 *  configuration with a FITMODE block names an algorithm as its SOLVER
 *  block writes it ("TADAH:QR"), not by the value of OALGO it gives the
 *  fit. Without them the texts name OALGO, FIXINDEX and LAMBDA -1. */
struct LinearFitTerms {
  /** The name of the algorithm that each value of OALGO selects. */
  std::map<int, std::string> algorithms;
  /** The setting whose value is the rank threshold, OALGO's second value
   *  ("RANK_TOL"). */
  std::string rank_threshold;
  /** What holds the weights that FIXINDEX pins, the subject of "hold" ("the
   *  FIX lines of STAGE1"). */
  std::string held_by;
  /** The block in which a FIX line holds weights of the fit ("STAGE1"): a
   *  text that names a FIX line to write places it there. */
  std::string fix_block;
  /** The FIX lines that hold the weights FIXINDEX pins, as written, each
   *  with its place ("FIX WEIGHTS (3) on line 14 of t.train"); empty for
   *  none, and when the caller does not name them (held_by then). */
  std::string fix_lines;
  /** The line that asks for the evidence approximation, which the fit
   *  receives as LAMBDA -1 ("FIT LAMBDA"). */
  std::string evidence;

  /** The name of the algorithm of OALGO @p oalgo.
   *  @throws std::logic_error when the terms name none (an internal error
   *  of the caller that gave them). */
  const std::string &algorithm(int oalgo) const {
    const auto found = algorithms.find(oalgo);
    if (found == algorithms.end())
      throw std::logic_error(
          "internal error: the terms of a linear fit name no algorithm for "
          "OALGO " + std::to_string(oalgo));
    return found->second;
  }
};

class LinearFitTermsScope;

namespace detail {
/** The innermost LinearFitTermsScope of the process, or nullptr. */
inline std::atomic<const LinearFitTermsScope *> linear_fit_terms_scope{
    nullptr};
}  // namespace detail

/** While it lives, the texts of the linear fits made on every thread of the
 *  process name their algorithm, rank threshold and fixed weights by its
 *  terms (linear_fit_terms()): the fits of the worker threads of a solver
 *  too, such as those of the replicas of TADAH:ANNEAL_PT, which the threads
 *  of its pool make. A run of a configuration with a FITMODE block makes
 *  one around its strategy, whose terms are fixed for the run and read
 *  only. The scopes are made and ended by one thread, the run's: a scope
 *  made while another lives applies until it goes, and the other again
 *  after. */
class LinearFitTermsScope {
public:
  explicit LinearFitTermsScope(LinearFitTerms terms)
      : terms_(std::move(terms)),
        previous_(detail::linear_fit_terms_scope.exchange(this)) {}
  ~LinearFitTermsScope() { detail::linear_fit_terms_scope.store(previous_); }
  LinearFitTermsScope(const LinearFitTermsScope &) = delete;
  LinearFitTermsScope &operator=(const LinearFitTermsScope &) = delete;

  const LinearFitTerms &terms() const { return terms_; }

private:
  LinearFitTerms terms_;
  const LinearFitTermsScope *previous_;
};

/** The terms of the innermost LinearFitTermsScope of the process, or
 *  nullptr: the texts then name OALGO, FIXINDEX and LAMBDA -1. */
inline const LinearFitTerms *linear_fit_terms() {
  const LinearFitTermsScope *scope = detail::linear_fit_terms_scope.load();
  return scope ? &scope->terms() : nullptr;
}

}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_FIT_TERMS_H
