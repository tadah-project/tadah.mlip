// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MODELS_BELOW_C3_H
#define TADAH_MODELS_BELOW_C3_H

#include <string>

#include <tadah/core/context.h>

namespace tadah {
namespace models {

/** \brief The refusal of a training configuration whose model has a part
 *  below C^3 (cutoffs.h, D_Base::smoothness_findings), or "" when it has
 *  none.
 *
 *  A part is refused when the line that holds it comes from a
 *  configuration; one whose line is a potential's (core::KeyLine::potential)
 *  or that no line gave (a context a program built) is not, and DC_Selector
 *  warns of it once per process as it builds the model. The line of a part
 *  is that of its key (SmoothnessFinding::line_key), the line of the
 *  descriptor of a joined line among them, and of a part of a DESCRIPTOR
 *  block its own line in the block (SmoothnessFinding::block_path).
 *  The message names the rule, each part with its line, and the C^3 form
 *  that replaces it, one line per part.
 *
 *  Builds the descriptors of @p c once (DC_Selector), without the warnings
 *  of their parts below C^3. tadah train calls it before it builds the
 *  model of a plain fit, and a nested fit at its startup
 *  (solvers::validate_nfp_setup); nothing else refuses these forms, so that
 *  a model that a program builds, a potential's in tadah predict and in
 *  pair_style tadah among them, keeps its forms. */
std::string below_c3_refusal(const core::Context &c);

}  // namespace models
}  // namespace tadah

#endif
