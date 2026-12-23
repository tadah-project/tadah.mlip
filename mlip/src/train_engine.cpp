// SPDX-License-Identifier: LGPL-2.1-or-later
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <tadah/core/context.h>
#include <tadah/core/key_notice.h>
#include <tadah/core/logger.h>
#include <tadah/core/number_format.h>
#include <tadah/core/periodic_table.h>
#include <tadah/mlip/data_weights.h>
#include <tadah/mlip/dimer_structure.h>
#include <tadah/mlip/engines/train_engine.h>
#include <tadah/mlip/fit/data_loader.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/fit/ranks.h>
#include <tadah/mlip/fit/resolve.h>
#include <tadah/mlip/fit/run_output.h>
#include <tadah/mlip/fit/single_strategy.h>
#include <tadah/mlip/fit/start_report.h>
#include <tadah/mlip/fit/strategy.h>
#include <tadah/mlip/fit/without_block.h>
#include <tadah/mlip/fit_balance.h>
#include <tadah/mlip/intercepts.h>
#include <tadah/mlip/key_provenance.h>
#include <tadah/mlip/load_transforms.h>
#include <tadah/models/below_c3.h>
#include <tadah/models/eam/pot_curve_edit.h>
#include <tadah/models/descriptors/atom_element_pairs.h>
#include <tadah/models/descriptors/dm/embed_spec.h>
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/descriptors/dm/rhoform.h>
#include <tadah/models/fit_terms.h>
#include <tadah/mlip/memory/imlip_workspace_manager.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/preflight_audit.h>
#include <tadah/mlip/registered_names.h>
#include <tadah/mlip/row_weights.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/trainer.h>
#include <tadah/mlip/training_datasets.h>
#include <tadah/mlip/training_record.h>
#include <tadah/mlip/weight_provisioning.h>

namespace tadah {
namespace mlip {

namespace {
// Whether @p task is of a configuration file without a FITMODE block, which
// tadah train refuses; a context of no file (a program's) is none.
bool without_block(const Task &task) {
  const KeyProvenance *provenance = task.getKeyProvenance();
  return task.getTrees().empty() && provenance &&
         !provenance->file_path().empty();
}

// The refusal of the configuration of @p task, a file without a FITMODE
// block (fit::without_block_refusal()): the configuration with the block
// on std::cout, then the message thrown. The writer of the refusal parses
// the configuration again; the notices of that parse (its retired keys)
// are those that the parse of the command gave, and go to a capture that
// is dropped, so that each is on standard error once.
[[noreturn]] void refuse_without_block(const Task &task) {
  const fit::WithoutBlock refusal = [&task] {
    const core::IgnoredKeyNoticeCapture given_by_the_command;
    return fit::without_block_refusal(task.getContext(),
                                      *task.getKeyProvenance(), "TRAIN");
  }();
  std::cout << refusal.text << std::flush;
  throw std::runtime_error(refusal.message);
}

// EMBF0 ZERO pins the DM_REAM isolated-atom energy at 0. Without BIAS or an
// ESHIFT the model then has no free per-atom constant, which matters when the
// reference energies are absolute (e.g. DFT totals). The toggles are named
// with their place in the FITMODE block: a retrain includes a potential,
// whose own toggle line is not read (potential_line_not_read).
void hint_embf0_reference(const Trainer &tr,
                          const LoadTransformReport &report) {
  if (!tr.DCS.dmb) return;
  const auto mode = tr.DCS.dmb->embf0_mode();
  if (!mode || *mode != tadah::models::EmbF0Mode::Zero) return;
  if (tr.DCS.bias > 0 || !report.eshift.empty()) return;
  tadah::core::Logger::instance().log(
      tadah::core::LogLevel::WARNING,
      std::string("HINT: ")+(tr.context.blocks("DESCRIPTOR").empty()?"EMBF0 ZERO":"REFERENCE ZERO")+" fixes the "+tr.DCS.dmb->label()+" isolated-atom energy at 0 and the "
      "model has no other per-atom constant (BIAS false, no ESHIFT). For "
      "absolute reference energies, such as DFT totals, ESHIFT, or "
      "ESHIFT_ATOM true or ESHIFT_DBATOM true directly in FITMODE (a "
      "potential's own line of them is not read), gives that constant. BIAS "
      "true also adds a per-atom constant, but its intercept columns, one "
      "per ATOM species, precede the descriptor weights (the numbers of a "
      "FIX WEIGHTS line shift).");
}
}  // namespace

namespace fit {

namespace {

// The training data of a fit: the one training set of @p data, or its
// training sets joined into @p joined in their order, one segment of
// StructureDB::dbidx for each dataset of each, as the DBFILE of its
// context lists their files.
StructureDB &training_structures(LoadedData &data, StructureDB &joined) {
  std::vector<LoadedSet *> training;
  for (LoadedSet &set : data.sets)
    if (set.role == DataRole::Training) training.push_back(&set);
  if (training.size() == 1) return training.front()->structures;
  for (LoadedSet *set : training) {
    const std::vector<std::size_t> &idx = set->structures.dbidx;
    for (std::size_t i = 0; i + 1 < idx.size(); ++i)
      joined.dbidx.push_back(joined.size() + idx[i]);
    joined.add(set->structures);
  }
  joined.dbidx.push_back(joined.size());
  return joined;
}

// The settings that the solver of the fit of @p tr refuses as it starts,
// which read the configuration and the model alone: checked before the
// data are read, with the functions and messages of the fit, so that a dry
// run refuses them too. The implementation of M_KRR (M_KRR::train); for a
// fit that solves for a coefficient (FIXINDEX leaves one free; one that
// pins every weight runs no solver), the OALGO and LAMBDA rules of its
// solve (LinearRegressor::train, M_KRR implementation 2's train2) and the
// intercept rule of OALGO 3 (LinearRegressor::train).
void require_solver_settings(const Trainer &tr) {
  require_krr_implementation(tr.context);
  if (classify_weight_source(tr.context,
                             model_weight_count(*tr.fb, tr.context)) ==
      WeightSource::AllFixedData)
    return;
  require_fit_lambda(tr.context);
  require_oalgo3_intercepts(tr.context, *tr.fb);
}

}  // namespace

// The strategy SINGLE (fit/single_strategy.h): the plain fit of tadah train.
RunOutcome SingleStrategy::run(const RunInput &input) {
  core::Context context = input.context;
  // A model, function, descriptor or cutoff function that MODEL, TYPE2B,
  // TYPEMB, RCTYPE2B or RCTYPEMB names and that is not registered, before
  // any check reads it (tadah train refuses it in TrainEngine::validate; a
  // context that a program builds, here).
  require_registered_names(context);
  // A potential's lines of the keys of its training record but DBFILE --
  // those that prepared the data of its own fit and the settings of the
  // run that wrote it (VERBOSE, NUMERIC, OUTFILE, AUDIT, ...) -- are not
  // read for this run (a potential of an earlier version has them as key
  // lines): TaskFactory's
  // parse skipped them wherever the configuration file has the potential
  // (tadah train -c pot.tadah plus a DBFILE line, CONFIG pot.tadah in a
  // file), and the WARNING names
  // those tadah train reads; a context without a KeyProvenance is taken as
  // one file, and the dataset keys are removed here (no parse stores a
  // potential's run settings, so a program's own are kept). The run's own
  // lines of them apply.
  // A configuration with a FITMODE block gives its stage a context that
  // holds no line of a potential but the architecture's
  // (fit::stage_context()), and its record; its input names those lines,
  // with the place of the run's own in the block (fitmode_input()).
  if (!input.ignored_lines_warning.empty())
    core::Logger::instance().log(core::LogLevel::WARNING,
                                 input.ignored_lines_warning);
  if (!input.record) {
    const std::string ignored = ignore_configuration_potential_lines(
        context, input.provenance, "train");
    if (!ignored.empty())
      core::Logger::instance().log(core::LogLevel::WARNING, ignored);
    // The output is no file that the run reads: the configuration, the
    // files of its CONFIG, SETFL and DBFILE lines, and a new output can be
    // created (fitmode_input() checks a configuration with a FITMODE
    // block).
    if (context.has_stored("OUTFILE")) {
      require_output_not_read(
          context.get<std::string>("OUTFILE"),
          configuration_reads(context, input.provenance, true),
          outfile_line(input.provenance, false));
      require_output_creatable(context.get<std::string>("OUTFILE"));
    }
  }
  // The training record of this run (the potential's comment block): the
  // keys a potential does not use, as the configuration and the command
  // line gave them, taken before anything inserts a default. A retrain's
  // configuration is a potential, whose own record is a comment the
  // retrain does not read: the record is the retrain's.
  const TrainingRecord record =
      input.record ? *input.record
                   : training_record(context, input.provenance);
  // A retired key (a potential of an earlier version given as the
  // configuration has them as key lines), an error scale a fit cannot take
  // and one of a quantity the fit does not observe are refused before any
  // dataset is read; the fit checks the same (M_BLR, M_KRR train).
  require_fit_settings(context, "tadah train");
  // The datasets to fit: a configuration without DBFILE (a potential, which
  // has no DBFILE line, given as it is) is refused, saying how to retrain,
  // before anything is read; one dataset listed twice would be fitted twice.
  require_training_datasets(context);
  require_distinct_training_datasets(context);
  // The SBASIS of a fit that draws basis vectors (M_KRR with a non-linear
  // kernel, implementation 2 with any kernel), refused naming the model
  // before any dataset is read; with BIAS true and no ATOM its bound counts
  // the species, which the datasets give, so it is checked once ATOM is set
  // from them.
  const bool draws_basis = fit_draws_basis(context);
  const bool sbasis_needs_atoms =
      draws_basis && context.get<bool>("BIAS") &&
      (!context.contains("ATOM") || context.size("ATOM") == 0);
  if (draws_basis && !sbasis_needs_atoms) checked_sbasis(context);
  models::D_mJoin::expand_grids(context);
  // Knot-family configs: RCUT2B/RCUTMB are derived from the largest
  // knot — a hand-tweaked/stale stated value is warned about and corrected
  // here, BEFORE the neighbour list is sized from RCUTMAX.
  models::potedit::normalize_knot_rcut(context, "tadah train");
  std::set<core::Element> unique_elements = StructureDB::find_unique_elements(context);
  StructureDB::check_atom_key(context, unique_elements);
  StructureDB::check_watom_key(context, unique_elements);
  check_bias_constraints(context);
  if (sbasis_needs_atoms) checked_sbasis(context);

  // A part of the model below C^3 from a line of the configuration, before
  // the model is built and any dataset is read (a potential's parts warn
  // as the model is built).
  {
    const std::string below = models::below_c3_refusal(context);
    if (!below.empty())
      throw std::runtime_error(below);
  }

  tadah::mlip::memory::MLIPWorkspaceManager workspaceManager;
  Trainer tr(context, workspaceManager);
  // An element of ATOM (the datasets' when no ATOM line is given) that no
  // descriptor describes would get zero force and an energy that does not
  // depend on the positions: refused before any dataset is read.
  {
    const std::string undescribed = models::undescribed_atom_elements(
        context, *tr.DCS.d2b, *tr.DCS.dmb);
    if (!undescribed.empty())
      throw std::runtime_error(undescribed);
  }
  // FIX LINEAR holds one value of WEIGHTS for each linear parameter of the
  // model, which the model gives, and a FIX WEIGHTS line names them. The
  // evidence approximation, which takes the intercepts of BIAS true
  // into its penalty, refused at the line of the stage that asks for it.
  if (input.fitmode) {
    const std::string held = fix_linear_refusal(
        *input.fitmode, model_weight_count(*tr.fb, tr.context));
    if (!held.empty())
      throw std::runtime_error(held);
    std::vector<std::size_t> intercepts;
    if (tr.context.get<int>("OALGO", 0) == 3 &&
        tr.context.get<double>("LAMBDA", 0) != 0.0)
      for (std::size_t c : fitted_intercept_columns(tr.context, *tr.fb))
        intercepts.push_back(c + 1);
    const std::string evidence =
        evidence_intercepts_refusal(*input.fitmode, intercepts);
    if (!evidence.empty())
      throw std::runtime_error(evidence);
  }
  {
    // which weights are intercepts is the model function's (and needs
    // DSIZE); a non-linear kernel's, those of the basis its fit draws
    const std::string w = fixindex_intercept_warning(tr.context, *tr.fb);
    if (!w.empty())
      tadah::core::Logger::instance().log(tadah::core::LogLevel::WARNING, w);
  }
  {
    // FIXINDEX pinning every weight leaves the fit nothing to change (a
    // potential that pins them retrained as it is): said before any dataset
    // is read, of a configuration with a FITMODE block by its FIX lines.
    std::string w = all_weights_pinned_warning(tr.context, *tr.fb);
    if (!w.empty() && !input.held_warning.empty())
      w = input.held_warning;
    if (!w.empty())
      tadah::core::Logger::instance().log(tadah::core::LogLevel::WARNING, w);
  }

  require_solver_settings(tr);

  // Load structures and provide feedback if verbose
  tadah::core::Logger::instance().log(tadah::core::LogLevel::INFO, "Loading structures...");
  // The plain fit reads the blocks of its input, or one block of data,
  // its DBFILE lines with the EFILTER, FFILTER and ZERO_COM_FORCE of its
  // context, as training data. The loader prepares each (its filters, its
  // ZERO_COM_FORCE; the run's LSCALE and ESHIFT)
  // before any neighbour-finding or descriptor calculation, so downstream
  // code sees the already-transformed positions, energies and forces
  // (WDBFILE, the priority of each dataset, applies in the fit). The keys
  // of the run are read from tr.context, which the model reads too: a
  // default the loader inserts (LSCALE 1) is a key line of the potential.
  const std::vector<DataBlock> blocks =
      input.data.empty() ? std::vector<DataBlock>{training_block(tr.context)}
                         : input.data;
  LoadedData data = load_data(blocks, tr.context, input.derivation);
  // Training data that hold no structure once loaded and filtered (filters
  // that drop every structure, empty datasets): the fit would observe
  // nothing. Refused before anything else reads them, naming the datasets
  // and the filter lines.
  {
    const std::string empty = empty_training_refusal(blocks, data);
    if (!empty.empty())
      throw std::runtime_error(empty);
  }
  StructureDB joined;
  StructureDB &stdb = training_structures(data, joined);
  const LoadTransformReport &report = data.report;
  // The start report of a configuration with a FITMODE block, at VERBOSE 1
  // and above, and at every VERBOSE in a dry run: what the fit reads and
  // fits, with the source of every setting, and the design matrix that it
  // builds, before the fit.
  if (input.fitmode &&
      (input.dry_run ||
       core::Logger::instance().getLogLevel() >= core::LogLevel::WARNING)) {
    const std::size_t linear = model_weight_count(*tr.fb, tr.context);
    print_start_report(std::cout, *input.fitmode, data, tr.context, linear,
                       tr.model->design_matrix_size(linear), arrangement());
  }
  hint_embf0_reference(tr, report);
  // BIAS true: the energy-weighted compositions must determine the
  // intercepts the fit has (a non-linear kernel's: those of the intercept
  // vectors its basis draw starts with), refused before the neighbour lists
  // are built.
  require_intercepts_determined(stdb, tr.context, *tr.fb);

  // Calculate nearest neighbors and provide feedback
  tadah::core::Logger::instance().log(tadah::core::LogLevel::INFO,
      "Finding nearest neighbours within: " +
      core::to_string(tr.context.get<double>("RCUTMAX"),5) +
      " cutoff distance...");
  tr.nnf.calc(stdb, tr.context);

  // Pre-flight audit. Default mode is `off` (AUDIT unset); users opt into `warn`, or `error`
  // for hard refusal-to-launch via the AUDIT context key. Reads
  // dataset stats (cheap — same NN list) and walks every configured
  // descriptor's meta() to flag ρ-collapse and out-of-range parameter
  // combinations (part of the bound-validation pipeline).
  {
    AuditMode mode = audit_mode_from_context(tr.context);
    if (mode != AuditMode::Off) {
      auto report = run_preflight_from_db(stdb, tr.context, mode);
      report.log();
      try {
        enforce_audit_mode(report, mode);
      } catch (const std::exception& e) {
        // AUDIT=error and there are FAIL findings: the run is refused
        // before the fit, with the findings, and the engine's status 1
        // (EXIT_FAILURE) is the status of the run (Scheduler::execute
        // returns the first status that is not 0, and stops). The status
        // is returned, not exited with: the program that runs tadah goes
        // on.
        tadah::core::Logger::instance().log(
            tadah::core::LogLevel::ERROR, e.what());
        return RunOutcome{EXIT_FAILURE};
      }
    }
  }
  // The checks of the fit on the structures that need no descriptor, with
  // the fit's functions and messages, in the fit's order, so that a dry run
  // makes them too: what M_KRR implementation 2 ignores (its eweights among
  // them), checked as its fit starts; a structure that a DIMER potential
  // does not describe, checked by every fit as it computes the descriptors
  // of the data (also one that pins every weight).
  if (is_krr_implementation_2(tr.context))
    refuse_what_krr_implementation2_ignores(tr.context, stdb);
  require_dimer_structures(tr.context, stdb);
  // A dry run ends here, with every check before the fit made: it fits
  // nothing and writes no file.
  if (input.dry_run)
    return RunOutcome{EXIT_SUCCESS};

  // Begin the training process and inform if verbose
  tadah::core::Logger::instance().log(tadah::core::LogLevel::INFO, "Training start...");
  // At VERBOSE 1 and above, as the balance table below, the progress of
  // the part of the fit that takes most of its time, where the model has
  // one (the design matrix of a non-linear kernel). The fits of a nested
  // fit's evaluations, which do not run here, print none.
  if (core::Logger::instance().getLogLevel() >= core::LogLevel::WARNING)
    tr.model->report_progress(&std::cout);
  // The data less the core (load_data subtracted it; Trainer::train
  // subtracts what a structure does not hold less it already).
  tr.train(static_cast<const StructureDB &>(stdb));

  tadah::core::Context param_file = tr.model->get_param_file();
  stamp_into_param_file(param_file, report);
  // The balance table of the fit (one O(n p^2) pass over its rows, from the
  // design matrix the fit keeps): the last lines of the potential's
  // training record, and printed once the potential is written.
  const FitBalance balance = tr.model->fit_balance();
  TrainingRecord written = record;
  add_fit_balance(written, balance);
  engines::TrainEngine::dumpPotFile(context.get<std::string>("OUTFILE"),
                                    param_file, written);

  // At VERBOSE 1 and above; the legend of the columns after the first
  // table of the run.
  if (core::Logger::instance().getLogLevel() >= core::LogLevel::WARNING)
  {
    print_fit_balance(std::cout, fit_balance_lines(balance),
                      balance.computed() && first_fit_balance_legend());
    const std::string core = fit_balance_core_line(tr.context);
    if (!core.empty()) std::cout << core << std::endl;
  }
  // After the table, a fit whose training RMSE of a quantity exceeds the
  // spread of its reference values, with the kernel's parameters and the
  // scale of its descriptors (the model's sentence).
  const std::string worse =
      fit_balance_warning(balance, tr.model->descriptor_scale_note());
  if (!worse.empty())
    core::Logger::instance().log(core::LogLevel::WARNING, worse);
  return RunOutcome{EXIT_SUCCESS};
}

}  // namespace fit

namespace engines {

namespace {

// "1 warning", "2 hints".
std::string count_of(std::size_t n, const std::string &word) {
  return std::to_string(n) + " " + word + (n == 1 ? "" : "s");
}

// The end of a dry run whose checks passed, at every VERBOSE: the warnings
// and hints of the checks (the messages at WARNING level that a
// core::LogNotes held; a hint is one that begins "HINT: "), one to a row
// under the heading "Warnings and hints", its tag in a column of its own and
// each further line of its text under the first, then the line that counts
// them and the line that says what the dry run did not do. @p file: the
// configuration file of -c.
void print_dry_run_end(std::ostream &out, const std::string &file,
                       const std::vector<std::string> &notes) {
  const std::string hint = "HINT: ";
  std::size_t warnings = 0, hints = 0;
  if (!notes.empty())
    out << "Warnings and hints\n";
  for (const std::string &note : notes) {
    const bool is_hint = note.compare(0, hint.size(), hint) == 0;
    (is_hint ? hints : warnings) += 1;
    const std::string text = is_hint ? note.substr(hint.size()) : note;
    out << (is_hint ? "  HINT     " : "  WARNING  ");
    for (std::size_t start = 0;;) {
      const std::size_t end = text.find('\n', start);
      out << text.substr(start, end == std::string::npos ? end : end - start)
          << '\n';
      if (end == std::string::npos)
        break;
      start = end + 1;
      out << std::string(11, ' ');
    }
  }
  std::vector<std::string> counts;
  if (warnings)
    counts.push_back(count_of(warnings, "warning"));
  if (hints)
    counts.push_back(count_of(hints, "hint"));
  out << "tadah train --dry-run: " << file << " passed the checks before a run";
  if (!counts.empty())
    out << ", with " << counts[0]
        << (counts.size() > 1 ? " and " + counts[1] : std::string());
  out << ".\nNo stage was executed and no file was written.\n";
  out.flush();
}

}  // namespace

int TrainEngine::run(tadah::mlip::Task &task) {
  // --dry-run, the key DRY_RUN: a setting of the run, not of the model,
  // taken out of the context before anything copies it (no record and no
  // potential lists it). A dry run holds the warnings and hints of its
  // checks (core::LogNotes) and prints them after what its strategy
  // prints, before its two last lines.
  core::Context &context = task.getContext();
  const bool dry_run =
      context.has_stored("DRY_RUN") && context.get<bool>("DRY_RUN");
  if (context.has_stored("DRY_RUN"))
    context.remove("DRY_RUN");
  std::optional<core::LogNotes> notes;
  if (dry_run)
    notes.emplace();
  int status = EXIT_SUCCESS;
  // A configuration with a FITMODE block is resolved, refused or lowered
  // to its strategy and the input of it (fit::fitmode_input()). A
  // configuration file without it is refused (refuse_without_block(), which
  // validate() calls first): rank 0 prints the configuration with the block
  // on standard output and the message on standard error, and the other
  // ranks stop. A context of no file, which a program builds, is the plain
  // fit of its context, the strategy SINGLE, which every build registers.
  if (without_block(task)) {
    if (fit::program_ranks().rank != 0)
      return EXIT_FAILURE;
    refuse_without_block(task);
  }
  if (!task.getTrees().empty()) {
    // A line CHECK beside the block asks for a check of the setup, which
    // the configuration of tadah train does not read: the run would fit.
    // The check of the setup is the option --dry-run.
    const std::vector<core::KeyLine> check =
        task.getContext().key_lines("CHECK");
    if (!check.empty()) {
      if (fit::program_ranks().rank != 0)
        return EXIT_FAILURE;
      std::string given = "CHECK";
      const std::vector<std::string> values = task.getContext()("CHECK");
      for (std::size_t i = 0; i < check.front().values && i < values.size();
           ++i)
        given += " " + values[i];
      throw std::runtime_error(
          "tadah train: " + given + " on " + check.front().where +
          " is refused: a configuration with a FITMODE block does not read "
          "CHECK, and its run would fit; tadah train --dry-run checks the "
          "setup without a run");
    }
    fit::FitModeRun run =
        fit::fitmode_input(task.getTrees(), task.getContext(),
                           task.getKeyProvenance(), fit::program_registry());
    // On several MPI ranks the solver of the outermost stage uses them:
    // every rank stops a run whose solver uses one, and rank 0 alone prints
    // the refusal.
    const fit::Ranks ranks = fit::program_ranks();
    const std::string refusal = fit::ranks_refusal(
        *run.input.fitmode, ranks.size, fit::program_registry());
    if (!refusal.empty()) {
      if (ranks.rank == 0)
        throw std::runtime_error(refusal);
      return EXIT_FAILURE;
    }
    run.input.dry_run = dry_run;
    // The texts of its linear fits, those of stage 1, name the algorithm,
    // the rank threshold, the fixed weights and the evidence approximation
    // as the block writes them (TADAH:QR, RANK_TOL, the FIX lines of
    // STAGE1 as written, FIT LAMBDA), not by OALGO, FIXINDEX and LAMBDA -1,
    // which the block lowers them into: on every thread of the run, the
    // workers of the pool of a solver of stage 2 too.
    tadah::models::LinearFitTerms stage1 =
        fit::linear_fit_terms(1, fit::program_registry());
    stage1.fix_lines = fit::fix_lines_text(*run.input.fitmode, 1);
    const tadah::models::LinearFitTermsScope terms(std::move(stage1));
    status = fit::StrategyRegistry::create(run.strategy)->run(run.input).status;
  } else {
    fit::RunInput input;
    input.context = task.getContext();
    input.provenance = task.getKeyProvenance();
    input.dry_run = dry_run;
    status = fit::StrategyRegistry::create("SINGLE")->run(input).status;
  }
  // Rank 0 alone ends a dry run on several MPI ranks.
  if (dry_run && status == EXIT_SUCCESS && fit::program_ranks().rank == 0) {
    const KeyProvenance *provenance = task.getKeyProvenance();
    print_dry_run_end(std::cout,
                      provenance ? provenance->file_path() : std::string(),
                      notes->take());
  }
  return status;
}

void TrainEngine::validate(const tadah::mlip::Task &task) {
  // A configuration file without a FITMODE block, refused on rank 0 before
  // anything of the run is printed: its standard output is the
  // configuration with the block alone (the other ranks stop in run()).
  if (without_block(task) && fit::program_ranks().rank == 0)
    refuse_without_block(task);
  const auto &context = task.getContext();
  // A name that names no model, function, descriptor or cutoff function,
  // at its line, before the block is resolved or any check reads it.
  require_registered_names(context);
  if (context.get<bool>("INIT2B"))
    return;
  // DESCRIPTOR blocks switch the many-body term on without an INITMB line,
  // and refuse an INITMB false line, naming the blocks: resolved on a copy
  // as the model resolves them. INITMB is not read from the context of the
  // run: get() would store its default, false, which the blocks refuse as
  // such a line.
  if (!context.blocks("DESCRIPTOR").empty()) {
    core::Context resolved = context;
    tadah::models::resolve_embed_blocks(resolved);
    if (resolved.get<bool>("INITMB"))
      return;
  } else if (context.get<bool>("INITMB")) {
    return;
  }
  throw std::runtime_error(
      "tadah train: INIT2B and INITMB are both false, so the potential has "
      "no term; tadah train needs INIT2B true or INITMB true");
}


// helper function to dump the potential file
void TrainEngine::dumpPotFile(const std::string &outfile,
                              const core::Context &context,
                              const TrainingRecord &record) {
  core::Logger::instance().log(tadah::core::LogLevel::INFO,
      "Saving parameters to file: " + outfile);
  // NUMERIC = significant digits of the numbers written below; absent ->
  // 18 (exact round trip). Looked up without default insertion, and never a
  // key line of the potential (write_potential skips it; the training
  // record lists the run's NUMERIC).
  const core::PotDigits pd = core::resolve_pot_digits(context);
  const std::string digits_warning = core::pot_digits_warning(pd);
  if (!digits_warning.empty())
    core::Logger::instance().log(core::LogLevel::WARNING,
        outfile + ": " + digits_warning);
  core::Context modContext = context;
  // The key lines are the keys of the architecture alone, the model's
  // settings and its fitted parameters: neither the inputs of the run
  // (VERBOSE, NUMERIC, OUTFILE, ...) nor its training data and the keys
  // that prepared or weighted it (EFILTER, the ESHIFT toggles, WDBFILE,
  // ...: the resolved ESHIFT and LSCALE are key lines) nor the settings of
  // the fit (the error scales, LAMBDA, OALGO, FIXINDEX, ...):
  // write_potential_with_record keeps the keys of the architecture alone
  // and writes the record of the run above the key lines.
  tadah::models::normalise_embf0_key(modContext);
  // A DM_REAM potential must declare its density form (absent -> throws
  // before the file is opened, so nothing is written); the key is
  // canonicalised, or stripped from a potential without a DM_REAM block.
  tadah::models::normalise_rhoform_key(modContext);
  // A potential that cannot be written is an error: logging it and
  // returning let `tadah train -o <unwritable>` exit 0 without a potential.
  std::ofstream outstream(outfile);
  if (!outstream.is_open())
    throw std::runtime_error("Cannot open the potential file " + outfile +
                             " for writing.");
  write_potential_with_record(outstream, modContext, record, pd.digits);
  outstream << std::endl;
  outstream.close();
  if (!outstream)
    throw std::runtime_error("Cannot write the potential file " + outfile +
                             ".");
}

} // namespace engines
} // namespace mlip
} // namespace tadah
