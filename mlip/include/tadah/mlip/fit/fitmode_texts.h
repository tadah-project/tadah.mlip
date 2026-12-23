// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_FITMODE_TEXTS_H
#define TADAH_MLIP_FIT_FITMODE_TEXTS_H

#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

/** @brief Where the text of a strategy, block or key of FITMODE is
 *         (mlip/blueprint/fitmode.toml: its doc or text field). */
enum class TextHome {
  Own,        ///< its doc (EveryBuildText::doc)
  Blueprint,  ///< the configuration key of its name in the blueprint
  Module      ///< the top-level key of its name in the module's registry
};

/** @brief The text of a strategy, block or key of fitmode.toml (those of
 *         every_build_registry()). */
struct EveryBuildText {
  enum class Of { Strategy, Block, Key };
  Of of;
  std::string name;
  TextHome home;
  std::string doc;  ///< TextHome::Own: what it is; empty otherwise
};

/**
 * @brief A key or a block that only the optional module of the iterative
 *        solvers reads, from the module's registry, as every build knows
 *        it: the blocks of FITMODE it stands in (a key) or opens in (a
 *        block), and its text.
 *
 * An entry without places is the text of a top-level key of the module's
 * registry that a key of fitmode.toml takes (TextHome::Module).
 */
struct ModuleText {
  std::string name;
  bool block = false;
  std::vector<std::string> places;
  std::string synopsis;  ///< the form of its line; empty for a block
  std::string doc;       ///< what it is, a sentence or two
  std::string long_doc;  ///< the detail; empty: none
  std::string default_text;  ///< the default, a value or words; empty: none
};

/**
 * @brief An option of a line of the module (PC_LAMMPS --hotvar, RHOGATE
 *        R_LO), or a form of a line with its word (PC_OBSERVABLE
 *        cohesive_energy), from the module's registry, as every build knows
 *        it: the lines that take it and its text. The lines include FIT,
 *        whose line with bounds reads the grammar of the module (FIT AUTO,
 *        RATIO).
 */
struct ModuleOption {
  std::string name;  ///< as a line writes it: --hotvar, R_LO, AUTO
  /// The lines that take it, keys of module_texts() or FIT; an option of a
  /// form names the line and the form ("PC_OBSERVABLE cohesive_energy").
  std::vector<std::string> lines;
  bool form = false;     ///< a form of the line, not an option
  bool refused = false;  ///< the line refuses it
  std::string synopsis;  ///< its form on the line
  std::string doc;       ///< what it is, a sentence or two
  std::string long_doc;  ///< the detail; empty: none
  std::string default_text;  ///< the default, a value or words; empty: none
};

/** The texts of fitmode.toml: its strategies, its blocks and its keys, in
 *  its order (src/fitmode_texts_gen.cpp, written by gen_fitmode.py). */
const std::vector<EveryBuildText> &every_build_texts();

/** The module's blocks, its keys of a stage, in the order of its registry,
 *  and the texts of its top-level keys that fitmode.toml takes
 *  (src/fitmode_texts_gen.cpp, written by gen_fitmode.py). In every build:
 *  `tadah explain` explains them in a build without the module too. */
const std::vector<ModuleText> &module_texts();

/** The forms and the options of the module's lines of a stage, those of
 *  module_texts(), and of the FIT line: the forms first, then the options,
 *  each in the order of the module's registry (src/fitmode_texts_gen.cpp,
 *  written by gen_fitmode.py). In every build, as module_texts(). */
const std::vector<ModuleOption> &module_options();

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_FITMODE_TEXTS_H
