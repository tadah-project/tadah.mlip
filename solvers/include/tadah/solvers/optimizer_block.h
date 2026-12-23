// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_OPTIMIZER_BLOCK_H
#define TADAH_SOLVERS_OPTIMIZER_BLOCK_H

/** \file optimizer_block.h
 *  \brief Leaf utilities for parsing an `OPTIMIZER` block of the target file
 *  into an OptimizerSpec: the optimiser-attribute vocabulary
 *  (LIB/ALGO/MAXEVAL/stop-criteria/... -> OptimizerSpec). The parser of the
 *  target file (src/nfptarget_parser.cpp) keeps its own (line-oriented)
 *  state machine and calls dispatch_opt_attr() for each line.
 */

#include <tadah/solvers/optimizer_spec.h>

#include <cstddef>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace tadah {
namespace solvers {

/** Parse a boolean token (true/false/1/0/yes/no/on/off, any case). Throws on
 *  unknown spellings; `ctx` is used in the error message. */
bool parse_bool(const std::string &v, const std::string &ctx);

/** The optimiser-attribute vocabulary consumed by dispatch_opt_attr(), in
 *  the order documented. Single source of truth for "unknown key" messages
 *  (previously hand-listed in the INNER block error) and the docs table. */
const std::vector<std::string> &opt_attr_keys();
std::string opt_attr_keys_joined(const char *sep = "/");

/** Value grammar for `PARAM <key> ...`: given the value tokens already read
 *  (`sofar`) and the next token on the line, should that token be taken as a
 *  further value of this key? Almost every key answers false after one value;
 *  `INIT_MODE` accepts `UNIFORM` | `JITTER [AUTO <p> | <frac>]`. A token the
 *  grammar does not take is left on the line, which the parser of the target
 *  file refuses. `key` is expected uppercase. */
bool param_takes_another_value(const std::string &key,
                               const std::vector<std::string> &sofar,
                               const std::string &next);

/** Parse one optimiser-attribute key/value into an OptimizerSpec. Returns true
 *  if `key` was consumed (its value(s) read from `iss`), false otherwise so the
 *  caller can try other dispatches. Valid wherever an OptimizerSpec is the
 *  active receiver (HPO STRATEGY/EXPLORE/REFINE/INNER).
 *  `key` is expected uppercase. */
bool dispatch_opt_attr(const std::string &key, std::istringstream &iss,
                       OptimizerSpec &a);

}  // namespace solvers
}  // namespace tadah

#endif  // TADAH_SOLVERS_OPTIMIZER_BLOCK_H
