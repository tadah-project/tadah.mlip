// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_FITMODE_H
#define TADAH_MLIP_FIT_FITMODE_H

#include <tadah/core/config_lines.h>
#include <tadah/core/context.h>

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

/** @brief Where a line of the completed tree comes from. */
enum class Source {
  Line,     ///< a line of the configuration, at its origin
  Default,  ///< the registry's default; no origin
  Implied,  ///< implied by the line at its origin (FIT LAMBDA, FORM KERNEL)
  Option,   ///< an option of the command line
  Fitted    ///< a value a stage fitted
};

/** @brief A line of the completed tree: a key, its values and its source. */
struct SettingLine {
  /// The registry's name of the key: upper case, or mixed case for some
  /// keys (PC_ErRMSE), whatever the letter case of the line.
  std::string key;
  std::vector<std::string> values;  ///< as written, or as the default
  /// Of a line of the configuration (Source::Line), the number of values it
  /// gave: the values after them are the defaults of optional values that
  /// it leaves out.
  std::size_t given = 0;
  Source source = Source::Line;
  /// The line (Source::Line), or the line that implies it
  /// (Source::Implied); empty for a default.
  core::LineOrigin origin;
};

/**
 * @brief A block of the completed tree: the block as written, or one that
 *        the resolver adds (Source::Default), with every key the run reads.
 */
struct CompletedBlock {
  std::string name;  ///< upper case, the number of a stage included
  Source source = Source::Line;
  core::LineOrigin origin;  ///< its opening line; empty for a default
  core::LineOrigin end;     ///< its END line; empty for a default
  std::vector<SettingLine> lines;
  std::vector<CompletedBlock> blocks;

  /** The first line of @p key, in any letter case; null for none. */
  const SettingLine *line(const std::string &key) const;
  /** The first block of the name @p name (upper case); null for none. */
  const CompletedBlock *block(const std::string &name) const;
};

/** @brief A DATA block of the completed tree, with the stages that read
 *         it. */
struct DataView {
  std::string id;         ///< its ID; empty for the one block, which has none
  std::size_t block = 0;  ///< its index in FitMode::completed.blocks
  std::vector<std::string> files;  ///< its DBFILE entries, in order
  std::vector<int> training_of;    ///< the stages that read it as training data
  std::vector<int> validation_of;  ///< those that read it as validation data
  core::LineOrigin origin;
};

/** @brief A stage of the completed tree, as mlip executes it. */
struct StageView {
  int number = 0;
  std::size_t block = 0;  ///< its index in FitMode::completed.blocks
  /// Its FIT lines, the default FIT LINEAR first, and its FIX lines: the
  /// values are the words after the key.
  std::vector<SettingLine> fit, fix;
  /// The DATA blocks it reads (indices in FitMode::data), in the order of
  /// its TRAINING and VALIDATION lines; by default the one DATA block, which
  /// the completed block names on a TRAINING line only when it has an ID.
  std::vector<std::size_t> training, validation;
  /// Its line TRAINING NONE, accepted: the stage reads no training data.
  bool no_training = false;
  std::string form, lib, algo;  ///< its FORM and its LIB:ALGO
  /// Of a stage whose objective reads validation data, the stage inside it
  /// whose fit it scores: the last stage before it whose objective reads
  /// training data (stage 1 of NFP); 0 for none. Such a stage takes the
  /// defaults of a stage around a fit (Registry::around).
  int inside = 0;
};

/**
 * @brief Something the resolver finds in a FITMODE block, as data: the
 *        caller words it. The tree is complete only without one.
 */
struct Issue {
  enum class Code {
    /// No FITMODE block.
    NoFitMode,
    /// A second block of a name given once (@c other: the first).
    RepeatedBlock,
    /// A STAGE<n> block the strategy does not have.
    StageNotInStrategy,
    /// A line of a key that its block does not take.
    UnknownKey,
    /// A second line of a key given once (@c other: the first).
    RepeatedKey,
    /// Fewer or more values than the key takes.
    ValueCount,
    /// Value @c value of the line is not of its form.
    InvalidValue,
    /// The block, or the line, needs a line of @c key.
    MissingKey,
    /// FITMODE has no DATA block, and a stage reads training data.
    NoData,
    /// A DATA block without ID among several.
    MissingId,
    /// A second DATA block of an ID (@c other: the first).
    RepeatedId,
    /// Value @c value names no DATA block.
    UnknownId,
    /// A stage that reads training data, of several DATA blocks, has no
    /// TRAINING line.
    TrainingNotNamed,
    /// A TRAINING or VALIDATION line that the objective of its stage does
    /// not read.
    NotRead,
    /// A key or an algorithm of another form than the stage's.
    WrongForm,
    /// No registry holds the LIB:ALGO of the line.
    UnknownAlgorithm,
    /// No LIB and ALGO, and the form has no default algorithm.
    NoAlgorithm,
    /// A solver key that the algorithm of the stage does not take.
    KeyOfAlgorithm,
    /// The line and the line @c other cannot both hold.
    Conflict,
    /// A FIT line that the solver of its stage does not serve.
    NotServed,
    /// A FIX line without values, and no WEIGHTS to hold.
    NoValuesToHold,
    /// An ID that names a stage (STAGE<n>) or a DESCRIPTOR block of the
    /// architecture, the other heads of a path (@c other: the first line of
    /// that block; empty for a stage), or that is the word NONE of a
    /// TRAINING line.
    ReservedId,
    /// A FIX line of a nonlinear parameter or a setting (a key of the
    /// architecture or of FITMODE), which is fixed unless a FIT line names
    /// it.
    FixNotLinear,
    /// A FIX line under NORM true: the fit holds the linear parameters of
    /// the normalised descriptors.
    FixUnderNorm,
    /// A FIX line in a stage of the kernel system, which holds none.
    FixUnderKernel,
    /// A FIX line without values for a model whose fit draws its basis
    /// anew from the data: the basis of the potential, to which its linear
    /// parameters belong, cannot be kept.
    BasisNotKept,
    /// A FORM line of a form that the MODEL of the architecture has no fit
    /// of: FORM KERNEL needs M_KRR.
    FormOfModel,
    /// A FIT line with bounds of a path (STAGE1.OBJECTIVE.FSIGMA,
    /// train.WDBFILE) that names no setting a stage inside its stage has.
    UnknownPath,
    /// A FIT line with bounds of a path, or a key, of a setting that no fit
    /// can determine (STAGE1.SOLVER.SEED, WORKERS).
    NotFittable,
    /// A FIT line with bounds of a key of a setting that another stage or a
    /// DATA block holds, without its path (FSIGMA, WDBFILE), or of a key of
    /// today's lines (OALGO, FIXWEIGHT).
    PathNeeded,
    /// A FIT line with bounds of the priority of a DATA block that no stage
    /// inside its stage reads as training data.
    NotTrainingData,
    /// A run setting that only the evaluations read
    /// (KeyEntry::evaluations_only()) where no stage makes evaluations:
    /// directly in FITMODE (@c block FITMODE) in a run whose stages all
    /// have a closed-form algorithm, or, a setting of the evaluations of a
    /// stage (KeyEntry::restate), in a stage (@c block its name) of a
    /// closed-form algorithm.
    NoEvaluations,
    /// A TRAINING line that gives NONE beside an ID (@c value: the ID).
    NoneBesideId,
    /// TRAINING NONE in the last stage of its strategy, which has no stage
    /// after it to fit what it does not.
    NoneInLastStage,
    /// TRAINING NONE in a stage that fits linear parameters: no FIX line
    /// holds them, or the fit draws its basis from the training data.
    NoneFitsLinear,
    /// A run setting that acts on the training data (a derived ESHIFT,
    /// AUDIT) in a run that reads none (@c other: the line TRAINING NONE).
    NeedsTrainingData,
    /// A data setting that acts on training data (WDBFILE, ZERO_COM_FORCE)
    /// in a block read as validation data alone.
    ValidationDataOnly,
    /// A DATA block that no stage reads (at its opening line).
    DataNotRead,
    /// A VALIDATION line that names a block that a stage reads as training
    /// data (@c value: the ID on the line; @c other: the TRAINING line of
    /// that stage, empty for the one DATA block, which it reads without
    /// one).
    TrainingAsValidation,
    /// A stage of the default loss terms (Registry::around), which score
    /// validation data, without a VALIDATION line.
    NoValidationData,
    /// The default loss terms of a stage, under the line of the stage
    /// inside (@c origin) that puts the error scale of a term in another
    /// unit than its loss line (ENORM SQRT for PC_ERMSE).
    ScaleOfAnotherUnit,
    /// A stage of the default algorithm of a stage around a fit without a
    /// FIT line with bounds: the default knows nothing to fit.
    NothingFitted,
    /// A FORM line of an objective of validation data (the loss) in a stage
    /// that no stage of an objective of training data is inside (STAGE1 of
    /// every strategy): the loss has no fit to score.
    NoStageInside
  };
  Code code = Code::NoFitMode;
  core::LineOrigin origin;  ///< the line or the block; empty for a default
  std::string key;          ///< the key of the line, or the key it needs
  std::string
      block;  ///< the block it stands in, the number of a stage included
  std::size_t value = 0;  ///< the value, from 0
  core::LineOrigin other;
};

/**
 * @brief The resolved FITMODE block: the completed tree, the strategy and
 *        typed views of the data blocks and the stages, with the context of
 *        the architecture that stage_context() starts from.
 */
struct FitMode {
  CompletedBlock completed;  ///< the completed FITMODE block
  std::string strategy;      ///< upper case
  std::vector<DataView> data;
  std::map<int, StageView> stages;
  /// The context of the parse: the architecture, and what an included
  /// potential holds.
  core::Context architecture;
  std::vector<Issue> issues;
};

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_FITMODE_H
