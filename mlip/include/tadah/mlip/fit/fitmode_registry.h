// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_FITMODE_REGISTRY_H
#define TADAH_MLIP_FIT_FITMODE_REGISTRY_H

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

/**
 * @brief The kind of a setting of the FITMODE block: run, data, objective
 *        or solver; None for a key that is no setting (STRATEGY, and FIT,
 *        FIX, TRAINING and VALIDATION, the lines of a stage).
 */
enum class SettingKind { None, Run, Data, Objective, Solver };

/** @brief Whether a second line of a key, or a second block of a name, is
 *         refused (Once) or one more (Add). */
enum class Repeat { Once, Add };

/** @brief Who reads a key: every build (Mlip), or only the iterative
 *         solvers of the optional module (Solvers). */
enum class Module { Mlip, Solvers };

/**
 * @brief How stage_context() gives a fit the value of a key: under its own
 *        name (Copy), as a key of a fit derived from it (Derived: OALGO
 *        from ALGO and RANK_TOL, DBFILE from TRAINING, FIXINDEX and
 *        FIXWEIGHT from FIX), or not at all (None: the strategy or the
 *        loader of the data reads it).
 */
enum class Lowering { Copy, Derived, None };

/** @brief The type of one value of a line: its syntax and its range. */
enum class ValueType {
  /// A sign and decimal digits, from -2147483648 to 2147483647.
  Integer,
  /// 0, or decimal digits without a sign that start with 1 to 9.
  Unsigned,
  /// Decimal digits only, without a sign, at most 18446744073709551615.
  Digits,
  /// A sign, digits, a fraction of digits after a point and an exponent
  /// (1, -0.5, 2e-3; not .5 or 5.): a finite double.
  Number,
  /// A sign, digits with one point at most and an exponent (5, .5, 5.,
  /// +1e-3): a finite double that is 0 or not below the smallest normal
  /// double in magnitude.
  Decimal,
  /// One of ValueForm::words.
  Word,
  /// true or false.
  Bool,
  /// A word that holds a letter or a star: a file.
  String,
  /// Any word: an ID, a LIB, an ALGO, a directory.
  Name,
  /// The rest of the line, read by the grammar of its key (FIT, FIX).
  Tokens,
  /// The name of a strategy (StrategyEntry), as it is written.
  Strategy,
  /// The name of a form (FormEntry), as it is written.
  Form
};

/** @brief Whether a word value is matched in the letter case of its entry
 *         (Exact) or in any case (Any). */
enum class WordCase { Exact, Any };

/** @brief The form of one value of a key's line, in the order of the line. */
struct ValueForm {
  ValueType type = ValueType::Name;
  bool has_min = false;  ///< @c min holds (a whole number or a number)
  double min = 0.0;
  bool min_open = false;  ///< @c min itself is refused
  bool has_max = false;   ///< @c max holds (a whole number or a number)
  double max = 0.0;
  bool max_open = false;           ///< @c max itself is refused
  std::vector<double> excluded;    ///< values refused within the bounds
  std::vector<std::string> words;  ///< the words of a Word
  WordCase word_case = WordCase::Exact;
  bool optional = false;  ///< the line may end before this value
  bool repeat = false;    ///< one value or more of this form end the line
};

/** @brief An arrangement of stages: the value of STRATEGY. */
struct StrategyEntry {
  std::string name;
  int stages = 1;  ///< its stages are STAGE1 to STAGE<stages>
  /// The default FORM of the objective of each stage, in order.
  std::vector<std::string> forms;
};

/** @brief A block of the FITMODE grammar. */
struct BlockEntry {
  /// The name; for a numbered block the name without its number (STAGE).
  std::string name;
  bool numbered = false;  ///< the number is part of the name: STAGE1
  /// Where it opens directly: ROOT (the top level of a file, outside every
  /// block) or the names of blocks (STAGE: a stage of any number).
  std::vector<std::string> parents;
  Repeat repeat = Repeat::Once;
};

/** @brief A value of FORM: the form of the objective of a stage. */
struct FormEntry {
  std::string name;
  /// The algorithm of a stage of this form whose SOLVER has no LIB and ALGO
  /// line; empty when the optional module gives it.
  std::string lib, algo;
  /// The third value of MODEL a stage of this form gives a fit; 0: none.
  int model = 0;
  bool oalgo = false;       ///< the algorithm gives a fit OALGO
  bool training = false;    ///< the objective reads the TRAINING data
  bool validation = false;  ///< the objective reads the VALIDATION data
};

/** @brief An algorithm, LIB:ALGO, with what a stage needs to know of it. */
struct AlgorithmEntry {
  std::string lib, name;
  /// The value of OALGO it gives a fit: a closed-form algorithm; 0 for an
  /// iterative one.
  int oalgo = 0;
  std::vector<std::string> forms;  ///< the forms it minimises
  /// The solver keys it takes among those that only some algorithms take.
  std::vector<std::string> keys;
  /// The word of the line FIT <word> that implies it; empty for none.
  std::string implied_by;
  /// The values of a key under this algorithm, where they are fewer than
  /// those of the key's own entry: by key.
  std::map<std::string, std::vector<ValueForm>> values;

  bool closed_form() const { return oalgo > 0; }
};

/** @brief A key of the FITMODE grammar in the blocks it stands in. */
struct KeyEntry {
  std::string name;
  /// Where its line stands: FITMODE, DATA, STAGE (a stage of any number),
  /// OBJECTIVE, SOLVER, or a block of a module.
  std::vector<std::string> blocks;
  SettingKind kind = SettingKind::None;
  std::vector<ValueForm> values;  ///< the values of its line, in order
  /// The values of the line the completed tree writes for a key not given,
  /// and for an optional value a line leaves out, as a file writes them;
  /// `{strategy}` stands for the name of the strategy in lower case.
  /// Empty: no default.
  std::vector<std::string> default_values;
  /// The key of the block whose values the default follows: one value of
  /// the default for each of them (WDBFILE, one priority for each DBFILE
  /// entry); empty for a default of its own.
  std::string default_per;
  Repeat repeat = Repeat::Once;
  /// A setting of the evaluations of a stage: a stage may restate the run
  /// setting, or give it the value NONE (the stage takes the default).
  bool restate = false;
  bool fit = false;      ///< a fit can determine the setting
  /// A data setting that acts on training data only: its default is
  /// written in a block that a stage reads as training data.
  bool training_only = false;
  /// An objective key: the forms whose objective reads it.
  std::vector<std::string> forms;
  /// The word of the line FIT <word> without which no fit reads the
  /// setting: stage_context() gives its default only to a stage of that
  /// line, and a line of it to every stage (ALPHA and BETA, the start of
  /// the evidence approximation: FIT LAMBDA); empty: every fit of its forms
  /// reads it.
  std::string read_with;
  Module module = Module::Mlip;
  Lowering context = Lowering::None;
  /// An objective key of the loss whose line gives a loss term: the
  /// default terms of a stage (AroundDefaults::terms) hold while its
  /// objective has no such line.
  bool loss_term = false;

  /// A run setting that only the evaluations of a stage read: a setting
  /// of the evaluations (@c restate, DUMP) or a run setting that only the
  /// iterative solvers read (WORKERS, HEALTH_LOG). Where no stage makes
  /// evaluations, no stage reads a line of it.
  bool evaluations_only() const {
    return restate || (kind == SettingKind::Run && module == Module::Solvers);
  }
};

/**
 * @brief The defaults of a stage whose objective is the loss and which
 *        scores the fit of a stage inside it, before it in the strategy,
 *        whose objective reads training data (stage 2 of NFP around stage
 *        1): what the optional module of the iterative solvers gives
 *        (Registry::around).
 */
struct AroundDefaults {
  /// The algorithm of such a stage whose SOLVER has no LIB and ALGO line;
  /// empty: none.
  std::string lib, algo;

  /** A solver setting that the stage takes with that algorithm alone, when
   *  no line of the SOLVER gives it. */
  struct SolverLine {
    std::string key;
    std::string value;
    /// The value is for each value that the FIT lines of the stage fit:
    /// the line gives it times their number (MAXEVAL 25 for each).
    bool per_fitted_value = false;
  };
  std::vector<SolverLine> solver;

  /** A default loss term: the RMSE of one quantity of the objective of the
   *  stage inside on the validation data, target 0, of the weight one over
   *  the square of the first value of its error scale there. */
  struct Term {
    std::string quantity;  ///< ENERGY, FORCE, STRESS: true there
    std::string scale;     ///< ESIGMA, FSIGMA, SSIGMA
    std::string key;       ///< the loss line: PC_ERMSE, PC_FRMSE, ...
  };
  /// The terms of a stage whose objective has no line of a loss term
  /// (KeyEntry::loss_term), in order.
  std::vector<Term> terms;
  /// The setting of the objective inside, @c word_key at @c word, under
  /// which the error scale of the quantity of the term of @c term_key is not
  /// in the unit of its loss line: the default terms are then refused
  /// (ENORM SQRT for PC_ERMSE); empty: none.
  std::string word_key, word, term_key;
};

/**
 * @brief A line or a block of a retired name inside FITMODE, as the text of
 *        its refusal reads it (RetiredEntry::text).
 */
struct RetiredLine {
  /// The words of the line, the name first; of a block, those of the line
  /// that opens it.
  std::vector<std::string> words;
  /// The blocks under FITMODE that hold it, outermost first: {"STAGE2",
  /// "SOLVER"}; none directly in FITMODE.
  std::vector<std::string> path;
  /// The stage that holds it, and for a line directly in FITMODE the last
  /// stage of the strategy: "STAGE2".
  std::string stage;
  /// The values of the LIB and ALGO lines of the block that holds the
  /// line, or of the block itself; empty where the block has none.
  std::string lib, algo;
  /// The ID that the TRAINING line of STAGE1 names first; empty for none
  /// and for TRAINING NONE.
  std::string training;
  /// Whether a stage of the run may make evaluations: false when every
  /// stage has a closed-form algorithm, where no stage reads a line of a
  /// run setting that only the evaluations read (WORKERS).
  bool evaluations = true;
  /// Whether it is a block, and then where its END line is, "line 26 of
  /// config.train".
  bool block = false;
  std::string end;
  /// The words of the lines of the block, or of the block that holds the
  /// line, those of the blocks inside it excepted.
  std::vector<std::vector<std::string>> lines;
  /// Where the lines of the second argument are written in the blocks of
  /// the first under FITMODE: "the line WORKERS 2 directly in FITMODE,
  /// which opens on line 2 of config.train", with the blocks that the file
  /// lacks among the lines.
  std::function<std::string(const std::vector<std::string> &,
                            const std::vector<std::string> &)>
      place;
};

/**
 * @brief A name that the grammar of a target file takes and FITMODE does
 *        not: a line or a block of it is refused at its line, with what
 *        replaces it, instead of as an unknown key.
 */
struct RetiredEntry {
  std::string name;
  /// The blocks where a line or a block of it is refused so (FITMODE,
  /// STAGE for a stage of any number, SOLVER, EXPLORE, ...); empty: every
  /// block.
  std::vector<std::string> blocks;
  /// The blocks in which a line of the name alone opens a block, closed by
  /// END and the name, as in a target file, so that its lines are not read
  /// as lines of the block around it; empty: no block.
  std::vector<std::string> opens_in;
  /// A block of @c opens_in that may stand without its END line: the END
  /// line of the block around it ends it, and its refusal says what it is.
  bool end_optional = false;
  /// A block that holds the lines of a SOLVER block (OPTIMIZER): in a
  /// stage without a SOLVER block they are read as its lines; the lines of
  /// another retired block are not read.
  bool as_solver = false;
  /// What follows "is not accepted here: " in its refusal.
  std::function<std::string(const RetiredLine &)> text;
};

/**
 * @brief The entries of a registry of FITMODE: those of every build
 *        (every_build_registry()), with those of a module added (add()).
 *
 * The finders match a name in any letter case.
 */
struct Registry {
  std::vector<StrategyEntry> strategies;
  std::vector<BlockEntry> blocks;
  std::vector<FormEntry> forms;
  std::vector<AlgorithmEntry> algorithms;
  std::vector<KeyEntry> keys;
  /// The keys of the architecture, which stage_context() copies from the
  /// context of the parse.
  std::vector<std::string> architecture;
  /// The algorithms that use several MPI ranks, LIB:ALGO, in the order in
  /// which a message names them; none in every build (a module gives
  /// them). On more than one rank the solver of the outermost stage of a
  /// run is one of them, in a SOLVER block without a key or a block of
  /// @c one_rank (ranks_refusal()).
  std::vector<std::string> rank_algorithms;
  /// The keys and the blocks of a SOLVER block with which its solver runs
  /// on one rank, whatever its algorithm (a module's: several starts, an
  /// exploration first, restarts).
  std::vector<std::string> one_rank;
  /// The defaults of a stage of the loss around a fit; none in a registry
  /// without the optional module.
  AroundDefaults around;
  /// The names of a target file that FITMODE retires (a module's).
  std::vector<RetiredEntry> retired;

  /** The strategy @p name; null for none. */
  const StrategyEntry *strategy(const std::string &name) const;
  /** The block @p name: a numbered block by its name with a number
   *  (STAGE1) or without (STAGE); null for none. */
  const BlockEntry *block(const std::string &name) const;
  /** The form @p name; null for none. */
  const FormEntry *form(const std::string &name) const;
  /** The algorithm @p lib : @p name; null for none. */
  const AlgorithmEntry *algorithm(const std::string &lib,
                                  const std::string &name) const;
  /** The key @p name in the block @p block (STAGE for a stage of any
   *  number); null for none. */
  const KeyEntry *key(const std::string &name, const std::string &block) const;
  /** Whether an algorithm lists @p name among its keys: a key that only
   *  some algorithms take. */
  bool algorithm_key(const std::string &name) const;
  /** The retired name @p name where a line of it in the block @p block
   *  (FITMODE, a stage of any number, SOLVER, ...) is refused as such;
   *  null for none. */
  const RetiredEntry *retired_name(const std::string &name,
                                   const std::string &block) const;
  /** The largest number of stages of a strategy: the numbered blocks
   *  STAGE1 to STAGE<n> that a parse opens. */
  int max_stages() const;
  /** Appends the entries of @p other (a module's) after these; a key
   *  entry of @p other of the name and the blocks of an entry here takes
   *  its place (a run setting whose default the module knows), and so do
   *  the defaults of a stage around a fit that @p other gives (an
   *  algorithm or a term). */
  void add(const Registry &other);
};

/** The entries of every build: mlip/blueprint/fitmode.toml, as
 *  fitmode_registry_gen.h holds them. */
const Registry &every_build_registry();

/**
 * @brief Adds the entries of an optional module that the program links
 *        (its iterative solvers: their algorithms, keys and blocks) to
 *        those of program_registry(), as Registry::add() adds them.
 *
 * An application calls it once for each module, as it registers the
 * module's strategies (StrategyRegistry); a later call adds to what an
 * earlier one added.
 */
void add_module_entries(const Registry &module);

/** The entries of this program: those of every build with those of each
 *  module the program added (add_module_entries()); those of every build
 *  alone when it added none. */
const Registry &program_registry();

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_FITMODE_REGISTRY_H
