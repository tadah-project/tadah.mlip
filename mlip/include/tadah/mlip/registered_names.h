// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_REGISTERED_NAMES_H
#define TADAH_MLIP_REGISTERED_NAMES_H

#include <tadah/core/context.h>

#include <string>
#include <vector>

namespace tadah {
namespace mlip {

/** The functions a model of MODEL takes, its second value. */
struct ModelFunctions {
  std::string kind;                // "basis function", "kernel"
  std::vector<std::string> names;  // registered names, in registry order
};

/** The functions that the model @p model of MODEL takes: the basis
 *  functions of M_BLR (M_BLR_Core refuses another), the kernels of M_KRR
 *  (M_KRR_Core refuses another).
 *  @throws std::logic_error for a model without functions here. */
ModelFunctions model_functions(const std::string &model);

/** Refuses a name of @p c that names nothing the model is built from: a
 *  descriptor of TYPE2B or TYPEMB (the first value, and each value that
 *  begins as a descriptor's name, D2_ or DM_, as the descriptors of a
 *  D2_mJoin or DM_mJoin line do; a DESCRIPTOR block's ID, \@id, is no
 *  name), a cutoff function of RCTYPE2B or RCTYPEMB, the model of MODEL
 *  and its basis function or kernel (model_functions()). Each refusal names
 *  the key and the line that holds the name ("TYPE2B on line 2 of
 *  config.train", the key alone for a value of no line), the name and the
 *  names the key takes: the registered descriptors, the cutoff functions
 *  but an inverse envelope (models::spatial_cutoff_names()), the models
 *  and the functions of the model. A key the configuration does not give
 *  is not read. tadah train calls it before any other check that reads
 *  these keys.
 *  @throws std::runtime_error with one line for each name refused. */
void require_registered_names(const core::Context &c);

}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_REGISTERED_NAMES_H
