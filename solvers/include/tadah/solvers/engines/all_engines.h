// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_ENGINES_ALL_ENGINES_H
#define TADAH_SOLVERS_ENGINES_ALL_ENGINES_H

namespace tadah {
namespace solvers {
namespace engines {

/**
 * @brief Registers what this module gives the program: NFP, the strategy of
 *        nested fitting (NfpStrategy), with mlip::fit::StrategyRegistry;
 *        its entries of the registry of FITMODE; and the reader of the
 *        files of a nested fit of today's form, nested_lines(), with the
 *        writer of a configuration (mlip::fit::set_nested_reader()), which
 *        the refusal of the retired command tadah hpo prints.
 */
void registerAllSolversEngines();

} // namespace engines
} // namespace solvers
} // namespace tadah

#endif // TADAH_SOLVERS_ENGINES_ALL_ENGINES_H
