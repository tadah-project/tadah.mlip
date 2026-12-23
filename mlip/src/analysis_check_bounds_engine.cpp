// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/engines/analysis_check_bounds_engine.h>

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <tadah/core/context.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/logger.h>
#include <tadah/mlip/check_bounds.h>
#include <tadah/mlip/fit/data_loader.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/fit/ranks.h>
#include <tadah/mlip/fit/without_block.h>
#include <tadah/mlip/fit/writer.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/key_provenance.h>
#include <tadah/mlip/retired_command.h>
#include <tadah/mlip/retired_options.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/task_factory.h>

namespace tadah {
namespace mlip {
namespace engines {

namespace {

/* The blueprint task of the command, and the key of the file of lines of
 * STAGE2 that its retired option --hpotarget and an HPOTARGET line name. */
const char *const kTask = "ANALYSIS.check_bounds";
const char *const kCommand = "tadah analysis check_bounds";
const char *const kTarget = "HPOTARGET";

/* The training data of @p blocks as the fit reads them (fit::load_data()):
 * each block filtered by its EFILTER and FFILTER, then LSCALE and ESHIFT of
 * @p run applied, the blocks joined in their order. */
StructureDB training_data(const std::vector<fit::DataBlock>& blocks,
                          const tadah::core::Context& run) {
  const fit::LoadedData data = fit::load_data(blocks, run);
  StructureDB stdb;
  for (const fit::LoadedSet& set : data.sets) stdb.add(set.structures);
  return stdb;
}

/* Audits the corners of the boxes @p bounds (sample_corners()) in the
 * context @p seed, with the statistics of @p stdb: the exit status, 1 when
 * a corner fails. */
int check_corners(StructureDB& stdb, tadah::core::Context& seed,
                  const std::vector<Bound>& bounds) {
  auto corners = sample_corners(bounds);
  tadah::core::Logger::instance().log(
      tadah::core::LogLevel::INFO,
      "analysis check_bounds: sampled " + std::to_string(corners.size()) +
      " corners (k=" + std::to_string(bounds.size()) + ")");

  auto res = check_bounds_at_corners(stdb, seed, bounds, corners);
  return (res.n_corners_failing > 0) ? EXIT_FAILURE : EXIT_SUCCESS;
}

/* What check_bounds reads of a configuration with a FITMODE block before
 * its data: the trees @p trees of its parse, its context @p context and
 * where its keys came from, @p provenance, read as the stage around stage
 * 1 reads them (fit::fitmode_reading(), which refuses a retired option of
 * the command line and a line that tadah train refuses), into @p reading;
 * the boxes of its FIT lines with bounds (parse_nfp_target_bounds()) into
 * @p bounds, none for a block without such a line. Of a block with such a
 * line, a run that reads no training data (TRAINING NONE) is refused: it
 * has no structures to check the bounds on. */
void read_block(const std::vector<core::ConfigNode>& trees,
                const core::Context& context, const KeyProvenance* provenance,
                fit::FitModeReading& reading, std::vector<Bound>& bounds) {
  reading = fit::fitmode_reading(trees, context, provenance, kTask,
                                 fit::program_registry());
  if (reading.bounds.lines.empty()) return;
  bounds = parse_nfp_target_bounds(reading.bounds, reading.context);
  // A run that reads no training data (TRAINING NONE) has no structures
  // to check the bounds on.
  const std::string none = fit::no_training_line(reading.fitmode);
  if (!none.empty())
    throw std::runtime_error(
        "analysis check_bounds: no structures loaded: the run reads no "
        "training data (" + none + "), and check_bounds checks the bounds on "
        "the training data of the stages");
}

/* check_bounds of a configuration with a FITMODE block (read_block()): the
 * FIT lines with bounds of its stages, read as the stage around stage 1
 * reads them, against the context of stage 1, on its training data as
 * tadah train reads them (training_data()). */
int check_fitmode(tadah::mlip::Task& task) {
  fit::FitModeReading reading;
  std::vector<Bound> bounds;
  read_block(task.getTrees(), task.getContext(), task.getKeyProvenance(),
             reading, bounds);
  const std::string& file = reading.bounds.file;
  if (reading.bounds.lines.empty()) {
    tadah::core::Logger::instance().log(
        tadah::core::LogLevel::WARNING,
        "analysis check_bounds: the FITMODE block of " + file +
            " has no FIT line with bounds");
    return EXIT_SUCCESS;
  }
  tadah::core::Logger::instance().log(
      tadah::core::LogLevel::INFO,
      "analysis check_bounds: parsed " + std::to_string(bounds.size()) +
      " bound entries from " + file);
  tadah::core::Context& seed = reading.context;
  // The DATA blocks of the training data, as tadah train reads them, in
  // the context of stage 1, which holds LSCALE and ESHIFT.
  StructureDB stdb =
      training_data(fit::training_blocks(reading.fitmode), seed);
  if (stdb.size() == 0) {
    throw std::runtime_error("analysis check_bounds: no structures loaded");
  }
  return check_corners(stdb, seed, bounds);
}

/* The command line tadah analysis check_bounds -c @p file. */
class FileCommand : public ITaskInput {
 public:
  explicit FileCommand(std::string file) : file_(std::move(file)) {}
  std::string getTaskName() const override { return kTask; }
  std::unordered_map<std::string, std::vector<std::string>>
  getKeyValueData() const override {
    return {{"CONFIG", {file_}}};
  }

 private:
  std::string file_;
};

/* What check_bounds reads of the configuration file @p file before its
 * data: its parse and, with a FITMODE block, read_block(). */
void read_saved(const std::string& file) {
  const std::vector<Task> tasks =
      TaskFactory().createTasksFromInput(FileCommand(file));
  const Task& saved = tasks.front();
  if (saved.getTrees().empty()) return;
  fit::FitModeReading reading;
  std::vector<Bound> bounds;
  read_block(saved.getTrees(), saved.getContext(), saved.getKeyProvenance(),
             reading, bounds);
}

/* The refusal of the configuration file of @p task, without a FITMODE
 * block, whose target file the retired option --hpotarget or an HPOTARGET
 * line of the configuration's own files names: the configuration that the
 * writer writes of the two files (fit::write_bounds_configuration()) on
 * std::cout, then the message thrown, "--hpotarget of tadah analysis
 * check_bounds is retired: <reason> Replaced by: the configuration printed
 * on standard output, ...", for a line "Key HPOTARGET on line 2 of
 * config.train is not accepted here: HPOTARGET is retired. Replaced by:
 * ...", which ends as printed_configuration_end() ends it for the run of
 * check_bounds -c of that configuration (read_saved()). The OPTIM and FIT
 * lines of the target file are read first, as check_bounds read them: a
 * line that it refused is refused with its message, and nothing is
 * printed. */
[[noreturn]] void refuse_target_file(const Task& task) {
  const core::Context& context = task.getContext();
  const KeyProvenance& provenance = *task.getKeyProvenance();
  const std::string& file = provenance.file_path();
  const std::string target = context.get<std::string>(kTarget);
  const bool option =
      provenance.origin(kTarget).kind == KeyOrigin::Kind::CommandLine;
  std::string message;
  if (option) {
    const core::BlueprintKey* retired = retired_task_option(kTask, kTarget);
    if (!retired)
      throw std::logic_error("internal error: " + std::string(kTask) +
                             " has no retired option of the key " + kTarget);
    message = retired_task_option_text(kTask, *retired, "");
  } else {
    std::string where;
    for (const core::KeyLine& l : provenance.file_key_lines(kTarget))
      if (!l.potential && where.empty()) where = " on " + l.where;
    message = std::string("Key ") + kTarget + where +
              " is not accepted here: " + fit::retired_target_text("");
  }
  // The lines as check_bounds read them, against the configuration: a
  // line that it refused is refused so.
  std::vector<Bound> bounds;
  {
    core::Context seed = context;
    bounds = parse_nfp_target_bounds(target, seed);
  }
  fit::WriterInput input;
  input.configuration = file;
  input.target = target;
  // The writer, and the check of what it writes, parse the configuration
  // again; the notices of the first parse are those that the parse of the
  // command gave, and those of the text are not this run's.
  const core::IgnoredKeyNoticeCapture not_again;
  const fit::WrittenConfiguration written =
      fit::write_bounds_configuration(input);
  message += "the configuration printed on standard output, which is " +
             file + " in the current format" +
             (bounds.empty() ? "; " + target + " has no OPTIM or FIT line"
                             : " with the OPTIM and FIT lines of " + target +
                                   " in STAGE2") +
             ". " +
             printed_configuration_end(
                 written, kCommand,
                 option ? "it is given with -c, without the option: "
                        : "it is given with -c: ",
                 std::string(kCommand) + " -c nested.train", read_saved);
  std::cout << written.text() << std::flush;
  throw std::runtime_error(message);
}

/* Whether @p task is of a configuration file without a FITMODE block,
 * which tadah analysis check_bounds refuses; a context of no file (a
 * program's) is none. */
bool without_block(const Task& task) {
  const KeyProvenance* provenance = task.getKeyProvenance();
  return task.getTrees().empty() && provenance &&
         !provenance->file_path().empty();
}

/* The refusal of a configuration file without a FITMODE block
 * (without_block()), which has no FIT line to check: of one that names a
 * target file, refuse_target_file(); of another, as tadah train refuses it
 * (fit::without_block_refusal()), the configuration with the block on
 * std::cout, then the message thrown. */
[[noreturn]] void refuse_without_block(const Task& task) {
  if (task.getContext().has_stored(kTarget)) refuse_target_file(task);
  const fit::WithoutBlock refusal = [&task] {
    const core::IgnoredKeyNoticeCapture given_by_the_command;
    return fit::without_block_refusal(task.getContext(),
                                      *task.getKeyProvenance(), kTask);
  }();
  std::cout << refusal.text << std::flush;
  throw std::runtime_error(refusal.message);
}

/* check_bounds of a context of no file, which a program builds: the OPTIM
 * and FIT lines of the target file that its HPOTARGET names, as tadah hpo
 * read them (parse_nfp_target_bounds()), against the context as tadah hpo
 * prepared it (the radial grids as the descriptors read them, a grid
 * generator expanded into its values, so that an index addresses the
 * value the stage fits and the checks read the values as numbers; a line
 * that is refused names its reason, the line and the file), on its
 * datasets as a fit reads its one block of training data. A context
 * without HPOTARGET has nothing to check. */
int check_target(tadah::mlip::Task& task) {
  auto& taskCtx = task.getContext();
  if (!taskCtx.has_stored(kTarget))
    throw std::runtime_error(
        "analysis check_bounds: the configuration has no FITMODE block, "
        "whose stages hold the FIT lines that check_bounds reads");
  if (!taskCtx.contains("DBFILE")) {
    throw std::runtime_error(
        "analysis check_bounds: at least one DBFILE must be configured.");
  }
  const std::string nfp_path = taskCtx.get<std::string>(kTarget);
  auto bounds = parse_nfp_target_bounds(nfp_path, taskCtx);
  if (bounds.empty()) {
    tadah::core::Logger::instance().log(
        tadah::core::LogLevel::WARNING,
        "analysis check_bounds: no OPTIM or FIT lines found in " + nfp_path);
    return EXIT_SUCCESS;
  }
  tadah::core::Logger::instance().log(
      tadah::core::LogLevel::INFO,
      "analysis check_bounds: parsed " + std::to_string(bounds.size()) +
      " bound entries from " + nfp_path);
  StructureDB stdb = training_data({fit::training_block(taskCtx)}, taskCtx);
  if (stdb.size() == 0) {
    throw std::runtime_error("analysis check_bounds: no structures loaded");
  }
  return check_corners(stdb, taskCtx, bounds);
}

}  // namespace

void AnalysisCheckBoundsEngine::validate(const tadah::mlip::Task& task) {
  // A configuration file without a FITMODE block, refused on rank 0
  // before anything of the run is printed: its standard output is the
  // configuration with the block alone (the other ranks stop in run()).
  if (without_block(task) && fit::program_ranks().rank == 0)
    refuse_without_block(task);
}

int AnalysisCheckBoundsEngine::run(tadah::mlip::Task& task) {
  if (!task.getTrees().empty()) return check_fitmode(task);
  if (without_block(task)) {
    if (fit::program_ranks().rank != 0) return EXIT_FAILURE;
    refuse_without_block(task);
  }
  // The C++ library reads the target file of a program's context.
  return check_target(task);
}

}  // namespace engines
}  // namespace mlip
}  // namespace tadah
