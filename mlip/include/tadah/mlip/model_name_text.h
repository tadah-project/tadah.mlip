// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_MODEL_NAME_TEXT_H
#define TADAH_MLIP_MODEL_NAME_TEXT_H

#include <string>
#include <vector>

namespace tadah {
namespace mlip {

/** \brief What `tadah explain` prints for @p name, in any letter case: a
 *  model of MODEL (M_BLR), a basis function or kernel of a model
 *  (model_functions(): BF_Polynomial2, Kern_RBF) or a registered cutoff
 *  function (Cut_Poly); empty for any other name.
 *
 *  A head says what it is and the line that takes it: "M_BLR: a model of
 *  the MODEL line, Bayesian linear regression.", "Kern_RBF: a kernel of
 *  M_KRR on the MODEL line.", "Cut_Poly: a cutoff function of RCTYPE2B and
 *  RCTYPEMB."; an inverse envelope, which RCTYPE2B and RCTYPEMB refuse
 *  (models::spatial_cutoff_names()), names the descriptor that uses it and
 *  that refusal. Then, each indented by two spaces: its text; for a model
 *  its MODEL line and a row of the functions it takes; for a function that
 *  reads MPARAMS (models::function_mparams()) its MODEL and MPARAMS lines
 *  and a row for each value; "Example: " and the example (an example of
 *  several lines on lines of its own below "Example:", indented by four);
 *  "Page: " and its page with a full stop. A line longer than 79
 *  characters is broken at blanks, a row's text continuing under its
 *  start.
 *
 *  @throws std::logic_error for a registered name without a text, or a
 *          function whose text gives other MPARAMS values than it reads. */
std::string model_name_help(const std::string &name);

/** \brief The names model_name_help() explains, as the registries spell
 *  them: the models of MODEL, the functions of each and the cutoff
 *  functions. */
std::vector<std::string> model_name_help_names();

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_MODEL_NAME_TEXT_H
