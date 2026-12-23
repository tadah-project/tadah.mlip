// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_MLIP_FIT_DATA_LOADER_H
#define TADAH_MLIP_FIT_DATA_LOADER_H

#include <tadah/core/context.h>
#include <tadah/core/element.h>
#include <tadah/mlip/load_transforms.h>
#include <tadah/mlip/structure_db.h>

#include <cstddef>
#include <set>
#include <string>
#include <vector>

namespace tadah {
namespace mlip {
namespace fit {

struct FitMode;

/** The role in which a run reads a block of data. */
enum class DataRole { Training, Validation };

/**
 * @brief A block of data: datasets that a run reads together, with the
 *        preparation of their own.
 *
 * Its filters (EFILTER, FFILTER) select its structures in every role it is
 * read in; its ZERO_COM_FORCE acts only where it is read as training data.
 * LSCALE and ESHIFT are the run's, not a block's (load_data()).
 */
struct DataBlock {
  /** Its ID; empty for the one block of a run that has one. */
  std::string id;
  /** Its datasets (DBFILE), in order: each is one segment of a loaded set
   *  (StructureDB::dbidx). */
  std::vector<std::string> dbfile;
  /** Its filters and its ZERO_COM_FORCE. */
  SetPreparation preparation;
  /** The lines of its filters, as a refusal names them: the key and its
   *  values, and the place of the line in the configuration ("EFILTER 0 1
   *  on line 11 of ef.train"; the key and its values alone for a block of
   *  a context of no file); empty for a filter it does not have. */
  std::string efilter_line, ffilter_line;
  /** Whether the run reads it as training data. */
  bool training = false;
  /** Whether the run reads it as validation data. */
  bool validation = false;
};

/**
 * @brief The one block of `tadah train`: the datasets of the DBFILE lines of
 *        @p context, with its EFILTER, FFILTER and ZERO_COM_FORCE
 *        (set_preparation()), read as training data.
 */
DataBlock training_block(const core::Context &context);

/**
 * @brief The DATA block @p d of the resolved FITMODE block @p fitmode (an
 *        index of FitMode::data) as a run reads it, as training data
 *        (@p training) or as validation data: its ID, its datasets, its
 *        EFILTER and FFILTER (set_preparation()) with their lines, and as
 *        training data its ZERO_COM_FORCE.
 */
DataBlock data_block(const FitMode &fitmode, std::size_t d, bool training);

/**
 * @brief The DATA blocks of the resolved FITMODE block @p fitmode that a
 *        stage reads as training data, each once: those of stage 1 in the
 *        order of its TRAINING line, then those of each later stage (the
 *        datasets of FitModeReading::training, fitmode_run.h). Each is
 *        read as training data, as `tadah train` reads a block of training
 *        data (data_block()).
 */
std::vector<DataBlock> training_blocks(const FitMode &fitmode);

/** @brief One block as the run reads it in one role, prepared. */
struct LoadedSet {
  /** The ID of its block. */
  std::string block;
  DataRole role = DataRole::Training;
  /** The datasets of its block (DataBlock::dbfile), in order: the file of
   *  each segment of `structures`. */
  std::vector<std::string> dbfile;
  /** The elements of its datasets as their files hold them: those of every
   *  structure read, one that a filter of the block drops included. */
  std::set<core::Element> elements;
  /** Its structures, one segment of StructureDB::dbidx for each dataset of
   *  the block. */
  StructureDB structures;
  /** What was applied to them (apply_outlier_window(),
   *  apply_run_transforms()). */
  LoadTransformReport report;
};

/** @brief The data of a run, loaded and prepared (load_data()). */
struct LoadedData {
  /** One set for each block and role, in the order of the blocks; a block
   *  read in both roles gives its training set first. */
  std::vector<LoadedSet> sets;
  /** The transform report of the run: its LSCALE and resolved ESHIFT,
   *  which the potential records (stamp_into_param_file()); what else was
   *  applied is in the report of each set. */
  LoadTransformReport report;

  /** The set of the block @p block in the role @p role; null when the run
   *  does not read it so. */
  LoadedSet *find(const std::string &block, DataRole role);
  const LoadedSet *find(const std::string &block, DataRole role) const;
};

/**
 * @brief How a run of a configuration with a FITMODE block derives its
 *        ESHIFT (fitmode_input()): the line that asks for the derivation,
 *        and the ESHIFT of an included potential that it replaces.
 */
struct Derivation {
  /** The line of ESHIFT_ATOM or ESHIFT_DBATOM true, as a refusal names it:
   *  "ESHIFT_DBATOM true on line 4 of config.train". Empty: the run derives
   *  no ESHIFT, or derives it as a configuration without the block does,
   *  an element that the data do not determine at 0, with a WARNING. */
  std::string line;
  /** The potential that the configuration includes whose ESHIFT the
   *  derivation replaces, as its CONFIG line names it; empty for none. */
  std::string potential;
  /** The values of that ESHIFT, as the potential gives them. */
  std::vector<std::string> replaced;
};

/**
 * @brief Loads the blocks of a run and prepares them, one by one.
 *
 * Each block that the run reads in a role is read from its datasets and
 * filtered once, by its own filters (apply_outlier_window()), and gives one
 * set for each role it is read in. Then the transforms of the run apply to
 * every set (apply_run_transforms()): LSCALE of @p run; its ESHIFT, given
 * or derived once over the training blocks together; ZERO_COM_FORCE to the
 * training set of a block that asks for it. A block read in no role is not
 * read. @p run is read for LSCALE, ESHIFT, ESHIFT_ATOM and ESHIFT_DBATOM.
 * A run that reads no block loads no set, and no transform applies. A run
 * without training data takes a given ESHIFT for the elements of the sets
 * it reads (apply_run_transforms()).
 *
 * With one block, read as training data, its set holds the structures and
 * the report that StructureDB(context) and apply_load_transforms() give for
 * a context with that block's keys and the run's.
 *
 * With the line of @p derivation, a derivation that the training data do
 * not determine is refused, before anything is derived, naming the line:
 * under ESHIFT_ATOM, an element of the training data without a one-atom
 * structure with an energy ("ESHIFT_ATOM true on line 4 of config.train:
 * the training data hold no one-atom structure of Nb; ESHIFT with values,
 * or ESHIFT_DBATOM true, gives its reference energy"); under ESHIFT_DBATOM,
 * an element that stands only in structures of eweight 0 ("... the
 * training data hold W only in structures of eweight 0, so its reference
 * energy is not determined; ...") and compositions of the structures with
 * an energy whose rank is below the number of their elements
 * ("ESHIFT_DBATOM true on line 4 of config.train: every structure with an
 * energy of the training data has the composition Nb1 Ta1, so one
 * reference energy for each element is not determined; ESHIFT with values,
 * or ESHIFT_ATOM true with one-atom structures in the data, gives them"),
 * each on a line of its own.
 * When it replaces the ESHIFT of a potential, a WARNING names both sets of
 * values once they are derived.
 */
LoadedData load_data(const std::vector<DataBlock> &blocks,
                     const core::Context &run,
                     const Derivation &derivation = Derivation());

/**
 * @brief The refusal of a fit whose training data hold no structure once
 *        loaded and filtered; "" when they hold one, or when @p blocks has
 *        no block read as training data.
 *
 * @p data is what load_data() loaded from @p blocks. A fit of no structure
 * observes nothing. The message names each block read as training data by
 * its datasets, with the filter lines that dropped its structures and how
 * many each dropped, or says that they hold none; the blocks are separated
 * by "; ": "tadah train: the training data hold no structure after loading
 * and filtering: of the 2 structures of d.db, EFILTER 0 1 on line 11 of
 * ef.train drops 2; c.db holds no structure".
 */
std::string empty_training_refusal(const std::vector<DataBlock> &blocks,
                                   const LoadedData &data);

}  // namespace fit
}  // namespace mlip
}  // namespace tadah

#endif  // TADAH_MLIP_FIT_DATA_LOADER_H
