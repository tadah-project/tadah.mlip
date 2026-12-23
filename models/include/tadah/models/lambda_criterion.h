// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_LAMBDA_CRITERION_H
#define TADAH_MODELS_LAMBDA_CRITERION_H

#include <tadah/core/context.h>

#include <cctype>
#include <stdexcept>
#include <string>

namespace tadah {
namespace models {

/** How FIT LAMBDA (LAMBDA -1, OALGO 3) chooses the ridge parameter: the
 *  evidence approximation (EA), the minimum of the generalised
 *  cross-validation error, or the minimum of the leave-one-out error. */
enum class LambdaCriterion { Evidence, GCV, LOO };

/** The criterion of a value of LAMBDA_CRITERION, @p given: EVIDENCE, GCV
 *  or LOO, in any letter case.
 *  @throws std::runtime_error for another value. */
inline LambdaCriterion lambda_criterion_of(const std::string &given) {
  std::string v = given;
  for (char &ch : v)
    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  if (v == "EVIDENCE") return LambdaCriterion::Evidence;
  if (v == "GCV") return LambdaCriterion::GCV;
  if (v == "LOO") return LambdaCriterion::LOO;
  throw std::runtime_error("LAMBDA_CRITERION " + given +
                           ": the value is EVIDENCE, GCV or LOO.");
}

/** The criterion of the Context @p c: LAMBDA_CRITERION
 *  (lambda_criterion_of()), the evidence approximation without the key.
 *  Read without inserting a default.
 *  @throws std::runtime_error for another value. */
inline LambdaCriterion lambda_criterion(const tadah::core::Context &c) {
  if (!c.has_stored("LAMBDA_CRITERION")) return LambdaCriterion::Evidence;
  return lambda_criterion_of(c.get<std::string>("LAMBDA_CRITERION", 0));
}

/** How FIT LAMBDA fits LAMBDA under criterion @p k, as a message says it
 *  after "fits LAMBDA", without the key: "by the evidence approximation",
 *  "by generalised cross-validation", "by leave-one-out cross-validation". */
inline std::string lambda_method_words(LambdaCriterion k) {
  switch (k) {
    case LambdaCriterion::GCV: return "by generalised cross-validation";
    case LambdaCriterion::LOO: return "by leave-one-out cross-validation";
    default: return "by the evidence approximation";
  }
}

/** lambda_method_words() with the line that selects a cross-validation:
 *  "by the evidence approximation", "by generalised cross-validation
 *  (LAMBDA_CRITERION GCV)", "by leave-one-out cross-validation
 *  (LAMBDA_CRITERION LOO)". */
inline std::string lambda_method_text(LambdaCriterion k) {
  return k == LambdaCriterion::Evidence
             ? lambda_method_words(k)
             : lambda_method_words(k) + " (LAMBDA_CRITERION " +
                   (k == LambdaCriterion::GCV ? "GCV" : "LOO") + ")";
}

/** The name of a criterion as LAMBDA_CRITERION writes it. */
inline const char *lambda_criterion_name(LambdaCriterion k) {
  switch (k) {
    case LambdaCriterion::GCV: return "GCV";
    case LambdaCriterion::LOO: return "LOO";
    default: return "EVIDENCE";
  }
}

}  // namespace models
}  // namespace tadah

#endif  // TADAH_MODELS_LAMBDA_CRITERION_H
