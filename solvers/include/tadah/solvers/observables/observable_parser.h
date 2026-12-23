// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_OBSERVABLE_PARSER_H
#define TADAH_SOLVERS_OBSERVABLE_PARSER_H

#include <tadah/solvers/loss_function.h>
#include <tadah/solvers/observables/observable.h>

#include <memory>
#include <string>

namespace tadah {
namespace solvers {

/** \brief Parse one PC_OBSERVABLE config line into an Observable.
 *
 *  Input is the substring AFTER the `PC_OBSERVABLE` keyword on the
 *  line of the stage. The first token is the observable kind; remaining
 *  tokens are kind-specific `--flag value` pairs.
 *
 *  Supported kinds in MVP:
 *    - `cohesive_energy` -- required: `--species`, `--target`, `--weight`,
 *      `--hotvar a0 <lo> <hi> [<init>]`. Optional: `--lattice bcc`
 *      (default), `--supercell nx ny nz` (default 4 4 4), `--loss
 *      L2|L1|HUBER|... [<parameter>]` (default `default_loss`, the LOSS
 *      read above the line), and the relaxation's settings.
 *
 *  Each option is given once. Throws `std::runtime_error` with a message
 *  on any parse failure (unknown kind, missing required flag, malformed
 *  value, an option given twice, a --species that is no element symbol, a
 *  --hotvar start outside its window, a target the loss function cannot
 *  measure).
 */
std::unique_ptr<Observable> parse_pc_observable_line(
    const std::string& cmd,
    const tadah::LossFunction& default_loss = tadah::LossFunction{});

}  // namespace solvers
}  // namespace tadah

#endif  // TADAH_SOLVERS_OBSERVABLE_PARSER_H
