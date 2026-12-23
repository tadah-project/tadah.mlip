// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/solvers/check_summary.h>
#include <tadah/solvers/count_text.h>
#include <tadah/solvers/nfp_host.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/noise_calibration.h>
#include <tadah/solvers/runners.h>
#include <tadah/solvers/run_policy.h>
#include <tadah/solvers/run_driver.h>
#include <tadah/solvers/run_end.h>     // solver_end_line, bound_line
#include <tadah/mlip/key_provenance.h>
#include <tadah/mlip/row_weights.h>   // require_no_unused_keys
#include <tadah/mlip/training_record.h>  // ignore_configuration_potential_lines
#include <tadah/mlip/fit_balance.h>
#include <tadah/mlip/fit/fitmode_run.h>   // no_training_line
#include <tadah/mlip/fit/start_report.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>
#include <tadah/mlip/trainer.h>
#include <tadah/mlip/weight_provisioning.h>   // model_weight_count
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/phase_specs.h>   // with_block_line
#include <tadah/solvers/strategy_rules.h>   // strategy_type_name
#include <tadah/solvers/strict_parse.h>     // config_line_error
#include <tadah/core/number_format.h>
#include <tadah/solvers/collapse_report.h>
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/solvers_mpi.h>     // solvers_rank(), solvers_size(), solvers_rank_suffix()
#include <tadah/solvers/script_executor.h>
#include <tadah/solvers/pc_worker_pool.h>   // PC_ISOLATION worker-process pool
#include <tadah/solvers/retired_environment.h>
#include <tadah/solvers/iter_health.h>
#include <tadah/solvers/rho_gates.h>
#include <tadah/solvers/startup_validation.h>
#include <tadah/solvers/warmstart_cache.h>
#include <tadah/core/checkpoint.h>   // core::ShutdownRequested
#include <tadah/core/context.h>
#include <tadah/core/logger.h>
#include <tadah/core/blueprint_parser.h>
#include <tadah/core/signal_handler.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/preflight_audit.h>
#include <tadah/mlip/parallel.h>   // set_parallel_backend (Stage 2.3)
#include <tadah/models/descriptors/dm/embf0.h>
#include <tadah/models/functions/kernels/kern_base.h>   // KernelSettingsLineScope

#include <algorithm>  // std::max
#include <cstdlib>    // getenv()
#include <sstream>    // std::ostringstream (PC_SCRIPT_TIMEOUT diagnostic)
#include <functional> // std::function
#include <filesystem>
#include <fstream>
#include <iostream>   // std::cout, std::cerr
#include <map>
#include <set>
#include <unistd.h>   // getpid()
// #include <dlib/global_optimization/find_max_global.h>
#include <dlib/optimization.h>
#include <dlib/global_optimization.h>

#include <nlopt.hpp>

#include <optional>
#include <random>
#include <variant>

namespace tadah::solvers {
using R = LammpsRunner;
using V = dlib::matrix<double,0,1>;

/* NOISE_CALIBRATION runs only for a non-trivial knob (>= 2 evals: one
 * evaluation has no spread to measure). Pulled out of run_nfp() into a
 * small free function so the gating is unit-testable without invoking the
 * full optimiser; see HPO/tests/test_noise_calibration.cpp. */
bool should_run_noise_calibration(std::size_t noise_n)
{
    return noise_n >= 2;
}

std::string nfp_mpi_dispatch_refusal(int world_size, const OptimizerSpec& spec)
{
    if (world_size <= 1) return {};
    const std::string ranks = std::to_string(world_size) + " MPI ranks";
    /* At the line the OPTIMIZER block closes at, as the startup refusals
     * of its settings (with_block_line); a spec built outside the parser
     * has none. */
    if (!(spec.strategy_type == StrategyType::PLAIN &&
          spec.lib == "TADAH" &&
          (spec.algo == "ANNEAL_PT" || spec.algo == "ANNEAL_PA")))
        return with_block_line(spec,
               "a run on " + ranks + " takes STRATEGY TYPE PLAIN with "
               "TADAH:ANNEAL_PT or TADAH:ANNEAL_PA only, and the block has "
               "STRATEGY TYPE " + strategy_type_name(spec.strategy_type) +
               " with " + spec.lib + ":" + spec.algo);
    /* Each rank tracks stagnation over its own evaluations: the rank that
     * stagnated would restart and block in the driver's next collective
     * while its peers fail with "worker failed on another MPI rank". */
    if (spec.restart.active())
        return with_block_line(spec,
               "a run on " + ranks + " takes no RESTART block "
               "(AFTER_STAGNATION " +
               std::to_string(spec.restart.after_stagnation) + ", MAX " +
               std::to_string(spec.restart.max) + "): each rank counts its "
               "own evaluations without a new best, so one rank would "
               "restart without the others; a run with a RESTART block runs "
               "on one rank");
    return {};
}

bool nfp_mpi_dispatch_supported(int world_size, const OptimizerSpec& spec)
{
    return nfp_mpi_dispatch_refusal(world_size, spec).empty();
}

namespace {

/* NOISE_CALIBRATION N: repeat the seed point N times before the optimiser
 * starts, surface the loss spread, and suggest a realistic FTOL_REL. Each
 * repeat is a real evaluation -- it counts toward the global eval counter,
 * the best-so-far tracker, and the per-eval log files (stage2_loss.tadah /
 * stage2_params.tadah / ...). The overhead is N - 1 extra wall-clock evals; the user
 * opted in by setting NOISE_CALIBRATION, so we do not also charge it against
 * MAXEVAL (the optimiser still gets its full budget). Runs under drive_run()
 * in run_nfp(), like the optimiser. */
void run_noise_calibration(const OptimizerSpec& sp, const NFP_Host<V,R>& host,
                           NFPLog& log)
{
    if (!should_run_noise_calibration(sp.noise.calibration_n)) return;
    const std::size_t N = sp.noise.calibration_n;
    if (sp.optim_init.empty()) {
        log.warning("NOISE CALIBRATION: no starting point is available, "
                    "so no calibration runs");
        return;
    }
    std::cout << "[stage 2] NOISE CALIBRATION: " << N
              << " evaluations at the starting point measure the noise of "
                 "the loss\n";
    log.info("NOISE CALIBRATION: " + std::to_string(N) +
             " evaluations at the starting point");

    const auto seed_real = sp.optim_init.front();
    V seed_vec;
    seed_vec.set_size(static_cast<long>(seed_real.size()));
    for (long i = 0; i < seed_vec.size(); ++i)
        seed_vec(i) = seed_real[static_cast<std::size_t>(i)];

    const std::vector<double> losses =
        noise_calibration_losses(host, seed_vec, N);

    /* Suggest FTOL_REL = 10 * relative_spread, floored at 1e-6 (no point
     * recommending tolerances below double precision times a sensible fudge
     * factor). NLopt's FTOL_REL test fires when |Deltaf| < ftol_rel * |f|,
     * so 10x the observed relative spread gives the local search room to
     * terminate once it crosses the noise floor instead of chasing it. */
    double mn = losses.front(), mx = losses.front(), sum = 0.0;
    for (double v : losses) {
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        sum += v;
    }
    const double mean = sum / static_cast<double>(losses.size());
    const double rel_spread =
        (mean != 0.0) ? (mx - mn) / std::fabs(mean) : 0.0;
    const double suggested_ftol = std::max(10.0 * rel_spread, 1.0e-6);

    log.write_noise_calibration_section(losses, suggested_ftol);

    std::ostringstream oss;
    oss << std::scientific << std::setprecision(3);
    oss << "NOISE CALIBRATION: relative spread " << rel_spread
        << ", suggested FTOL_REL " << suggested_ftol
        << " (mean " << mean << ", min " << mn << ", max " << mx << ")";
    std::cout << "[stage 2] " << oss.str() << "\n";
    log.info(oss.str());
}

}  // namespace

namespace {

/* Where FORCE and STRESS came from, in words for the journal. Read when
 * run_nfp() starts, before any code can insert a default into ctx. */
struct FitSwitchSources {
    std::string force;
    std::string stress;
};

FitSwitchSources fit_switch_sources(const core::Context& ctx,
                                    const mlip::KeyProvenance* provenance)
{
    auto source = [&](const char* key) -> std::string {
        if (!ctx.stored_value(key)) return "default";
        if (provenance) return provenance->origin(key).describe(key);
        return "source not recorded";
    };
    return {source("FORCE"), source("STRESS")};
}

/* Where FORCE and STRESS came from in a configuration with a FITMODE
 * block: the lines of the OBJECTIVE block of stage 1 of its completed
 * tree, or their defaults. */
FitSwitchSources fit_switch_sources(const mlip::fit::FitMode& fm)
{
    auto source = [&](const char* key) -> std::string {
        const mlip::fit::CompletedBlock* stage = fm.completed.block("STAGE1");
        const mlip::fit::CompletedBlock* objective =
            stage ? stage->block("OBJECTIVE") : nullptr;
        const mlip::fit::SettingLine* line =
            objective ? objective->line(key) : nullptr;
        if (!line || line->source != mlip::fit::Source::Line) return "default";
        return line->origin.text();
    };
    return {source("FORCE"), source("STRESS")};
}

/* The key of the potential at @p path of the run of @p trg, read from its
 * first lines without its lock (durable_best::parse_key()); none when the
 * file is absent or holds no potential of this run: one an earlier run
 * left, which a run that published none keeps (NFPTargets::runIdentity). */
std::optional<durable_best::Key> key_of_this_run(const std::string& path,
                                                 const NFPTargets& trg)
{
    std::ifstream in{path};
    if (!in) return std::nullopt;
    std::string head;
    std::string line;
    for (int n = 0; n < 16 && std::getline(in, line); ++n)
        head += line + "\n";
    std::optional<durable_best::Key> key = durable_best::parse_key(head);
    if (!key || key->run != trg.runIdentity) return std::nullopt;
    return key;
}

/* The balance table of the best potential, printed once at the end of a
 * run (on MPI rank 0, at VERBOSE 1 and above) from the training record of
 * the potential (NFPTargets::canonicalBestPotFile), where the evaluation
 * that published it stored the table of its fit: what the file holds is
 * what is printed, whichever evaluation or rank published it last. Nothing
 * for a run that wrote no best potential, also when the file holds a
 * potential of an earlier run (key_of_this_run()); a WARNING when the file
 * cannot be read or has no table. The legend of the columns follows a
 * table, not a none line (which a long reason wraps to several lines). */
void print_best_fit_balance(const NFPTargets& trg)
{
    if (solvers_rank() != 0) return;
    if (core::Logger::instance().getLogLevel() < core::LogLevel::WARNING)
        return;
    const std::string& path = trg.canonicalBestPotFile;
    if (!key_of_this_run(path, trg)) return;
    std::vector<std::string> lines;
    bool computed = false;  // a table, not none: the legend follows it
    try {
        const mlip::TrainingRecord record = mlip::read_training_record(path);
        lines = mlip::fit_balance_record_lines(record);
        const std::optional<mlip::FitBalance> table =
            mlip::read_fit_balance(record);
        computed = table && table->computed();
    } catch (const std::exception& e) {
        core::Logger::instance().log(
            core::LogLevel::WARNING,
            "the fit balance table of " + path +
                " cannot be read: " + e.what());
        return;
    }
    if (lines.empty()) {
        core::Logger::instance().log(
            core::LogLevel::WARNING,
            path + " has no fit balance table in its "
            "training record");
        return;
    }
    std::cout << "[stage 2] " << path << ":\n";
    mlip::print_fit_balance(std::cout, lines,
                            computed && mlip::first_fit_balance_legend());
    // The core is not fitted: that of the run's configuration.
    if (computed) {
        const std::string core = mlip::fit_balance_core_line(trg.run_context());
        if (!core.empty()) std::cout << core << std::endl;
    }
}

/* The value of each search dimension of @p trg, in the order of the search
 * space, as the FIT line of @p stage that fits it names it: the name the
 * line writes and the index of the value as the line writes it,
 * "RCUT2B (1)", "STAGE1.OBJECTIVE.FSIGMA (2)", "WEIGHTS (26)". The
 * dimensions of a FIT line are those whose OPTIM line is that line
 * (Opti::line, the last line of the FIT line). The index of each is its
 * index in the search space (DimSpec::user_index, which the labels of the
 * journal use), less the shift by which a line with a path moves the
 * indices of its list (STAGE1.SOLVER.RANK_TOL (1) to OALGO (2),
 * train.WDBFILE (1) to the entry of the joined DBFILE lines): the least
 * index of the dimensions less the least index of the list. The
 * dimensions of a line whose indices, so shifted, are not its list, and
 * those that no single FIT line names, have an empty name. */
std::vector<std::string> fit_line_names(const NFPTargets& trg,
                                        const mlip::fit::StageView& stage)
{
    const SearchSpacePtr space = trg.space();
    std::vector<std::string> names;
    std::map<std::size_t, std::vector<std::size_t>> of_line;  // its dimensions
    for (const auto& kv : trg.optimap) {
        const auto& o = kv.second;
        for (std::size_t i = 0; i < o.opt.size(); ++i) {
            if (!o.opt[i]) continue;
            const std::size_t d = names.size();
            names.emplace_back();
            if (i < o.line.size() && o.line[i] != 0)
                of_line[o.line[i]].push_back(d);
        }
    }
    if (!space) return names;
    for (const auto& [line, dims] : of_line) {
        const mlip::fit::SettingLine* fit = nullptr;
        std::size_t matches = 0;
        for (const mlip::fit::SettingLine& f : stage.fit)
            if (f.values.size() >= 3 && f.origin.last == line) {
                fit = &f;
                ++matches;
            }
        if (matches != 1) continue;
        const std::string& list = fit->values[1];
        std::vector<std::size_t> written;
        try {
            if (list.size() > 2)
                written = core::parse_indices_strict(
                    list.substr(1, list.size() - 2));
        } catch (const std::exception&) {
            continue;
        }
        std::sort(written.begin(), written.end());
        written.erase(std::unique(written.begin(), written.end()),
                      written.end());
        if (written.empty() || written.size() != dims.size()) continue;
        std::vector<std::size_t> index;
        for (const std::size_t d : dims)
            if (d < space->dim()) index.push_back(space->at(d).user_index);
        if (index.size() != dims.size()) continue;
        const std::size_t least =
            *std::min_element(index.begin(), index.end());
        if (least < written.front()) continue;
        const std::size_t shift = least - written.front();
        std::vector<std::size_t> shifted;
        for (const std::size_t n : index) shifted.push_back(n - shift);
        std::vector<std::size_t> sorted = shifted;
        std::sort(sorted.begin(), sorted.end());
        if (sorted != written) continue;
        for (std::size_t k = 0; k < dims.size(); ++k)
            names[dims[k]] =
                fit->values[0] + " (" + std::to_string(shifted[k]) + ")";
    }
    return names;
}

/* The names of fit_line_names(), a dimension without one by its label of
 * the search space. */
std::vector<std::string> fitted_value_names(const NFPTargets& trg,
                                            const mlip::fit::StageView& stage)
{
    const SearchSpacePtr space = trg.space();
    std::vector<std::string> names = fit_line_names(trg, stage);
    for (std::size_t d = 0; d < names.size(); ++d)
        if (names[d].empty())
            names[d] = space && d < space->dim() ? space->labels()[d]
                                                 : logidx::dim_label(d);
    return names;
}

/* The journal of MPI rank @p rank: train.log, with the suffix of the rank
 * (.r1) in a run on several ranks (solvers_rank_suffix()). */
std::string journal_of_rank(int rank)
{
    return "train.log" +
           (solvers_size() > 1 ? ".r" + std::to_string(rank) : std::string());
}

/* The end of a run of `tadah train` with a FITMODE block @p fm, before the
 * balance table, on MPI rank 0 at VERBOSE 1 and above: why the solver of
 * its last stage, the stage around the others, stopped (solver_end_line(),
 * the status of the journal's trailer), then the values of the potential
 * that the run wrote that the stage fitted and that lie at or near a bound
 * (bound_lines(): from the bound-occupancy audit of the latest best of this
 * rank when that best is the potential, else the journal of the rank that
 * found it). The potential says which evaluation of which rank it holds in
 * its first lines (key_of_this_run(): none for a potential of an earlier
 * run), which are read, as the balance table is read from its training
 * record, without its lock. */
void print_end_report(const NFPTargets& trg, const mlip::fit::FitMode& fm,
                      const NFPLog& log)
{
    if (solvers_rank() != 0 || fm.stages.empty()) return;
    if (core::Logger::instance().getLogLevel() < core::LogLevel::WARNING)
        return;
    const auto& [number, stage] = *fm.stages.rbegin();
    std::cout << solver_end_line(number, log.trailer_status()) << "\n";
    const std::string& path = trg.canonicalBestPotFile;
    const std::optional<durable_best::Key> published =
        key_of_this_run(path, trg);
    for (const std::string& l :
         bound_lines(number, fitted_value_names(trg, stage),
                     log.bound_marks(), solvers_rank(), path, published,
                     journal_of_rank))
        std::cout << l << "\n";
}

/* The run of the strategy NFP once its journal is open, or, for a dry run
 * (the startup checks of a run: `tadah hpo --check`), without a journal. */
int nfp_run_from_startup(core::Context& ctx, NFPLog& log,
                         const FitSwitchSources& fit_sources,
                         const mlip::KeyProvenance* provenance, bool dry_run,
                         const StageInput* stage,
                         const std::vector<std::string>& validation,
                         const mlip::fit::RunInput* fitmode);

/* The WARNING and HINT lines of a check without a journal
 * (NFPLog::notes_without_journal) as messages of the Logger at WARNING
 * level, a hint as "HINT: " and its text: the dry run of `tadah train`
 * holds them (core::LogNotes) and prints them at its end. */
void log_check_notes(const NFPLog& log)
{
    for (const JournalNote& n : log.notes_without_journal())
        core::Logger::instance().log(
            core::LogLevel::WARNING,
            (n.tag == "HINT" ? std::string("HINT: ") : std::string()) +
                n.text);
}

/* How the run executes its PC_LAMMPS simulations: PC_ISOLATION of the
 * target file, and the worker deadline PC_WORKER_TIMEOUT. */
struct PcIsolation {
    std::string mode;            // "THREAD" | "PROCESS"
    bool        explicit_mode;   // the target file named it
    double      worker_timeout;  // seconds; 0: derived from each script's limit
};

/* The run's PC_ISOLATION settings, with every check of them: in the MPI
 * build a PROCESS that was asked for (the default PROCESS is THREAD
 * there), and a worker deadline (PC_WORKER_TIMEOUT) under THREAD throw.
 * The lines of the file are checked when they are read. */
PcIsolation resolve_pc_isolation(const NFPTargets& trg, NFPLog& log)
{
    PcIsolation pc{trg.PC_ISOLATION, trg.PC_ISOLATION_set,
                   trg.PC_WORKER_TIMEOUT};
#ifdef TADAH_SOLVERS_MPI
    if (pc.mode == "PROCESS") {
        /* A fork+exec'd child of an MPI parent must never touch MPI
         * (LAMMPS instances need an initialized MPI in this build).
         * EXPLICIT requests hard-error; the serial-build DEFAULT of
         * PROCESS quietly falls back to THREAD here. */
        if (pc.explicit_mode)
            throw std::runtime_error(
                "PC_ISOLATION PROCESS: the MPI build of tadah "
                "(-DTADAH_SOLVERS_MPI=ON) runs the PC_LAMMPS and PC_FAILPROBE "
                "scripts inside the tadah process only (PC_ISOLATION "
                "THREAD), as a worker process cannot initialise MPI; "
                "PROCESS runs in the serial build");
        pc.mode = "THREAD";
        log.info("PC_ISOLATION THREAD: the MPI build of tadah runs the "
                 "scripts inside the tadah process");
    }
#else
    (void)log;
#endif
    /* A worker deadline is that of a script task in a worker process:
     * under THREAD the scripts run inside the tadah process, without one,
     * so PC_WORKER_TIMEOUT (at its line, for any value) would have no
     * effect. Refused once the mode is known: THREAD is the only mode of
     * the MPI build. */
    if (pc.mode == "THREAD" && trg.PC_WORKER_TIMEOUT_line != 0) {
        const std::string why =
            trg.PC_ISOLATION_set
                ? "set on line " + std::to_string(trg.PC_ISOLATION_line)
                : std::string("the only mode of the MPI build of tadah");
        const std::string what =
            " sets the deadline of a script task in a worker process "
            "(PC_ISOLATION PROCESS); under PC_ISOLATION THREAD, " + why +
            ", the scripts run inside the tadah process without a worker "
            "deadline, so it would have no effect";
        throw std::runtime_error(config_line_error(
            trg.target_file, trg.target_included_by, trg.PC_WORKER_TIMEOUT_line,
            "PC_WORKER_TIMEOUT" + what,
            trg.PC_WORKER_TIMEOUT_text));
    }
    return pc;
}

/* The worker pools of one run: the script executor -- THREADS workers that
 * run the PC_LAMMPS fan-out and, through MLIP's parallel backend, the
 * train/predict kernels -- and, under PC_ISOLATION PROCESS, the worker
 * processes (pc_worker_pool_init, which the run calls once it knows the
 * mode). Built when the run sizes them; on every way out of run_nfp() -- a
 * return, a signal stop, an error, also one at startup once they are built
 * -- the destructor removes MLIP's backend (a later caller in the process
 * runs its kernels on OpenMP again), stops the worker processes and joins
 * the executor's workers, so the next run in the process builds its own.
 * A run that threw used to leave its worker processes up (the next run's
 * pc_worker_pool_init refused: "pool already initialized"), and every run
 * ran on the executor of the first run's THREADS. */
class RunPools {
public:
    explicit RunPools(int width)
    {
        init_script_executor(width);
        try {
            /* Stage 2.3: route the MLIP train/predict kernels (design-matrix
             * build, descriptor calc, predict) onto the SAME pool. This drops
             * the nested per-replica OpenMP teams those kernels used to spawn
             * and lets one replica's train/predict overlap another's fan-out.
             * The kernels write disjoint output slots, so results are
             * unchanged (verified by the determinism gate). Installed for the
             * run, before any optimiser eval. */
            tadah::mlip::set_parallel_backend(
                [](std::size_t n,
                   const std::function<void(std::size_t)>& body) {
                    script_executor().run_batch(
                        n, [&](std::size_t i, int /*worker_id*/) { body(i); });
                });
        } catch (...) {
            shutdown_script_executor();
            throw;
        }
    }
    ~RunPools()
    {
        tadah::mlip::set_parallel_backend({});
        pc_worker_pool_shutdown();   /* no-op unless PROCESS built one */
        shutdown_script_executor();
    }
    RunPools(const RunPools&) = delete;
    RunPools& operator=(const RunPools&) = delete;
};
}  // namespace

namespace {

/* NFPTargets::create_archive_directories() on every rank of the run (each
 * creates them; one that exists is kept): an error on any rank is every
 * rank's (run_on_every_rank, one collective, as in
 * NFP_Host::prepare_best_publication), so no rank waits for a peer that
 * stopped. */
void create_archive_directories_on_every_rank(const NFPTargets& trg)
{
    run_on_every_rank("the creation of the DUMP and BDUMP directories",
                      [&] { trg.create_archive_directories(); });
}

/* NFPTargets::check_run_outputs() on every rank of the run, whose
 * potential is @p potential: each checks its own rank-suffixed files, and
 * an error on any rank is every rank's (run_on_every_rank). */
void check_run_outputs_on_every_rank(const std::string& journal,
                                     const std::string& potential)
{
    run_on_every_rank("the check of the output files", [&] {
        NFPTargets::check_run_outputs(journal, potential);
    });
}

/* The file of the potential of a run of `tadah train` (@p fitmode, the run
 * input of a configuration with a FITMODE block): the OUTFILE of the
 * context of stage 1, pot_nfp.tadah by default or the file of -o
 * (mlip::fit::fitmode_input()); none for `tadah hpo`, whose potential is
 * NFPTargets::kBestPotFile. */
std::optional<std::string> train_output(const core::Context& ctx,
                                        const mlip::fit::RunInput* fitmode)
{
    if (!fitmode) return std::nullopt;
    if (!ctx.has_stored("OUTFILE"))
        throw std::logic_error("internal error: the run input of a FITMODE "
                               "block has no OUTFILE");
    return ctx.get<std::string>("OUTFILE");
}

/* The run input of the strategy NFP that the context @p ctx of `tadah hpo`
 * gives, without the context (nfp_run_input() adds it): the target file of
 * HPOTARGET, the values of VALIDATION and the dry run of CHECK. CHECK
 * (`tadah hpo --check`, or CHECK true in a training configuration that is
 * not a potential) says what the run does; it is a setting of the run, no
 * key of the model. It is taken out of the context before anything copies
 * it (a task's context holds CHECK false by default): the run's training
 * record does not list it, and no potential has a CHECK key line
 * (training_record_keys) or sets it (run_setting_keys). HPOTARGET and
 * VALIDATION stay: the training record lists them. */
mlip::fit::RunInput run_keys(core::Context& ctx)
{
    mlip::fit::RunInput input;
    input.dry_run = ctx.has_stored("CHECK") && ctx.get<bool>("CHECK");
    if (ctx.has_stored("CHECK")) ctx.remove("CHECK");
    if (ctx.has_stored("HPOTARGET"))
        input.stage_file = ctx.get<std::string>("HPOTARGET");
    if (ctx.has_stored("VALIDATION"))
        for (std::size_t i = 0; i < ctx.size("VALIDATION"); ++i)
            input.validation.push_back(ctx.get<std::string>("VALIDATION", i));
    return input;
}

/* The run of the strategy NFP on the context @p ctx, which it changes as
 * it reads it: the stage @p stage (null: none, which the run refuses), the
 * validation configuration @p validation (validation_config_file()) and
 * the dry run @p dry_run, the startup checks of the run alone. For a
 * configuration with a FITMODE block, @p fitmode is the run input of
 * `tadah train`: its data blocks, its record and its start report; a dry
 * run then ends as that of `tadah train` (log_check_notes()). */
int nfp_run(core::Context& ctx, const mlip::KeyProvenance* provenance,
            const StageInput* stage,
            const std::vector<std::string>& validation, bool dry_run,
            const mlip::fit::RunInput* fitmode = nullptr)
{
    /* The run input says whether this is a dry run; a CHECK of the context
     * is not read, and is taken out of it before anything copies it, as
     * run_keys() takes it out. */
    const bool check = dry_run;
    if (ctx.has_stored("CHECK")) ctx.remove("CHECK");

    /* The run builds the model of every evaluation, and the potential each
     * PC_LAMMPS script runs, from one configuration: at VERBOSE > 0 a
     * kernel prints its settings line ("Kern_RBF | sigma: 1 | gamma: 1")
     * at the first build of the run only, the -c model's at startup
     * (validate_nfp_setup). A run that starts after this one has ended
     * prints its own. */
    models::KernelSettingsLineScope kernel_settings_line;
    const FitSwitchSources fit_sources =
        fitmode && fitmode->fitmode ? fit_switch_sources(*fitmode->fitmode)
                                    : fit_switch_sources(ctx, provenance);

    auto& log = NFPLog::instance();
    /* Rank-suffixed on MPI ranks > 0 (no-op otherwise) so multi-rank runs
     * sharing one working directory keep separate journals. */
    const std::string journal = journal_of_rank(solvers_rank());
    const std::string potential =
        train_output(ctx, fitmode).value_or(NFPTargets::kBestPotFile);
    if (check) {
        /* A check writes no file, so it keeps no journal: the journal
         * lines of the startup go nowhere but its WARNING and HINT lines,
         * which the check prints (in its summary, or before its error). A
         * journal an earlier run in this process left open (it stopped at
         * startup) is closed first, so that none of them goes into it. */
        log.begin_without_journal();
        try {
            /* The first check of the run, made before it opens its
             * journal. */
            check_run_outputs_on_every_rank(journal, potential);
            return nfp_run_from_startup(ctx, log, fit_sources, provenance,
                                        true, stage, validation, fitmode);
        } catch (...) {
            const std::vector<JournalNote> notes = log.notes_without_journal();
            if (fitmode) {
                log_check_notes(log);
            } else if (!notes.empty()) {
                std::cerr << "tadah hpo --check: the startup checks stopped "
                             "at the error below.\n";
                write_check_notes(std::cerr, notes);
                std::cerr.flush();
            }
            throw;
        }
    }

    /* The run writes its journal and result files into the working
     * directory, and its potential: a working directory, or one of those
     * files, it cannot write stops it here, before it opens (and
     * truncates) its journal, as it stops a check. */
    check_run_outputs_on_every_rank(journal, potential);

    /* -- Open run journal first -------------------------------------
     * This must precede NFPTargets construction so that diagnostics
     * emitted while parsing OPTIMIZER, OPTIM, and INIT_STRATEGY blocks
     * (NOISE_AUTO, "InitStrategy X produced N points", WARM-front
     * promotion, implicit-CONFIG suppression, ...) reach both stdout
     * and the journal. The OPTIMISER section is written later, after
     * trg.spec has been finalised. */
    {
        std::string version = "unknown";
        try { version = core::BlueprintParser::getBlueprintTadah().version; }
        catch (...) {}
        std::string cwd = std::filesystem::current_path().string();
        log.open(journal, version, cwd, static_cast<int>(getpid()));
        log.set_rank_scope(solvers_rank(), solvers_size());
    }

    /* A startup error -- the parser, validate_nfp_setup(), building the
     * host -- is recorded in the journal before it propagates; the journal
     * used to end without a word and the reason went to stderr only. An
     * error of the run itself arrives after drive_run() has written the
     * trailer and closed the journal, and then nothing more is written. */
    try {
        return nfp_run_from_startup(ctx, log, fit_sources, provenance,
                                    false, stage, validation, fitmode);
    } catch (const std::exception& e) {
        log.event("ERROR", std::string("startup: ") + e.what());
        throw;
    }
}

}  // namespace

int run_nfp(core::Context& ctx)
{
    return run_nfp(ctx, nullptr);
}

int run_nfp(core::Context& ctx, const mlip::KeyProvenance* provenance)
{
    const mlip::fit::RunInput input = run_keys(ctx);
    std::optional<StageInput> stage;
    if (input.stage_file)
        stage.emplace(StageInput::target_file(*input.stage_file));
    return nfp_run(ctx, provenance, stage ? &*stage : nullptr,
                   input.validation, input.dry_run);
}

int run_nfp(core::Context& ctx, const mlip::KeyProvenance* provenance,
            const StageInput& stage)
{
    const mlip::fit::RunInput input = run_keys(ctx);
    return nfp_run(ctx, provenance, &stage, input.validation, input.dry_run);
}

mlip::fit::RunInput nfp_run_input(core::Context ctx,
                                  const mlip::KeyProvenance* provenance)
{
    mlip::fit::RunInput input = run_keys(ctx);
    input.context = std::move(ctx);
    input.provenance = provenance;
    return input;
}

mlip::fit::RunOutcome NfpStrategy::run(const mlip::fit::RunInput& input)
{
    /* The run changes its context as it reads it: its own copy. The stage
     * is the node of the input, else its target file. A configuration
     * with a FITMODE block gives the context of stage 1, which holds no
     * key of the configuration's own lines: the provenance of those is not
     * the context's. */
    core::Context ctx = input.context;
    /* The elements of the run: those of the training data, which ATOM
     * must hold when it is given; without training data (every
     * coefficient held by FIXINDEX and FIXWEIGHT, which validate_nfp_setup
     * requires) those that ATOM declares, since validation data are
     * optional. Then WATOM, by default the atomic numbers. */
    {
        const bool has_train_db =
            ctx.contains("DBFILE") && ctx.size("DBFILE") > 0;
        std::set<core::Element> unique_elements;
        if (has_train_db) {
            unique_elements = mlip::StructureDB::find_unique_elements(ctx);
            mlip::StructureDB::check_atom_key(ctx, unique_elements);
        } else {
            /* A FITMODE block whose run reads no training data (TRAINING
             * NONE) names the elements on the ATOM line of its
             * architecture. */
            if (input.fitmode && !ctx.has_stored("ATOM"))
                throw std::runtime_error(
                    "tadah train: the run reads no training data (" +
                    mlip::fit::no_training_line(*input.fitmode) +
                    "), which would give its elements, and the "
                    "configuration has no ATOM line; the line ATOM with "
                    "the elements of the run, such as ATOM Ta, before "
                    "FITMODE or after ENDFITMODE, names them");
            unique_elements = declared_element_set(ctx);
        }
        mlip::StructureDB::check_watom_key(ctx, unique_elements);
    }
    std::optional<StageInput> stage;
    if (input.stage) {
        stage.emplace(*input.stage);
        /* The stage of a FITMODE block: its FIT lines lowered. */
        stage->fitmode = input.fitmode != nullptr;
    } else if (input.stage_file)
        stage.emplace(StageInput::target_file(*input.stage_file));
    const bool fitmode = input.fitmode != nullptr;
    mlip::fit::RunOutcome outcome;
    outcome.status = nfp_run(ctx, fitmode ? nullptr : input.provenance,
                             stage ? &*stage : nullptr, input.validation,
                             input.dry_run, fitmode ? &input : nullptr);
    return outcome;
}

std::string NfpStrategy::arrangement() const
{
    return "stage 1 inside every evaluation of stage 2";
}

namespace {

/* The run of the strategy NFP once the journal is open, or, for a dry run
 * (@p dry_run), without a journal. @p provenance: where the keys of ctx
 * came from (for the training record of the potential files); @p stage:
 * the stage of the run (null: none, refused); @p validation: the values of
 * its validation configuration (validation_config_file()).
 *
 * A check makes every startup check of the run, in the run's order, and
 * gives the WARNING and HINT lines the run writes to its journal at
 * startup; it skips what writes or starts something: the signal handlers,
 * the worker pools (no PC_ISOLATION PROCESS worker), the journal sections,
 * the search-space sidecars, the result files (NFP_Host's
 * HostPurpose::Check) and the DUMP and BDUMP directories, and everything
 * that evaluates. Once the STRATEGY TYPE and RESTART settings are built
 * into the run's policy it writes the summary (write_check_summary) to
 * standard output and returns 0. An error is thrown as the run throws
 * it. */
int nfp_run_from_startup(core::Context& ctx, NFPLog& log,
                         const FitSwitchSources& fit_sources,
                         const mlip::KeyProvenance* provenance, bool dry_run,
                         const StageInput* stage,
                         const std::vector<std::string>& validation,
                         const mlip::fit::RunInput* fitmode)
{
    const bool check = dry_run;
    const std::string command = fitmode ? "tadah train" : "tadah hpo";
#ifdef TADAH_ENABLE_OPENMP
    {
        /* Under the shared-pool model OpenMP no longer drives the
         * pc_lammps fan-out -- THREADS does (see the ScriptExecutor log below).
         * OMP_NUM_THREADS now controls only the residual OpenMP kernels
         * (neighbour-list build, data-stats); journal its width for the record. */
        const char* env_omp = std::getenv("OMP_NUM_THREADS");
        log.info("OpenMP: at most " +
                 count_text(static_cast<unsigned long long>(
                                omp_get_max_threads()),
                            "thread", "threads") +
                 " (OMP_NUM_THREADS=" +
                 (env_omp && env_omp[0] ? std::string(env_omp) : "unset") +
                 "), for the OpenMP parts (neighbour lists, data "
                 "statistics), not for the LAMMPS scripts");
        /* Journal the wait policy. The shared pool's idle workers block on a
         * futex (0 CPU), so OMP_WAIT_POLICY no longer governs fan-out idle time
         * -- it now only affects those residual OMP kernels, which are short
         * setup steps. 'passive' stays the safe default on a shared node (idle
         * OMP threads sleep between kernels); the pool is unaffected either way. */
        const char* env_wait = std::getenv("OMP_WAIT_POLICY");
        log.info(std::string("OpenMP: OMP_WAIT_POLICY=") +
                 (env_wait && env_wait[0] ? env_wait : "unset (runtime default)") +
                 "; it sets how the threads of the OpenMP parts wait between "
                 "them (the workers of the evaluations wait without "
                 "spinning); 'passive' suits a shared node");
    }
#endif

    /* Cooperative shutdown: install SIGINT/SIGTERM/SIGUSR2 handlers so
     * NFP_Host stops evaluating (it throws core::ShutdownRequested at the
     * start of the next evaluation) under ctrl+C or SLURM cancellation. The
     * exception unwinds every optimiser and strategy to drive_run() below,
     * which flushes the result files, writes the SHUTDOWN trailer and makes
     * run_nfp() return 128 + the signal number. A check evaluates nothing:
     * a signal ends it at once. */
    if (!check) core::SignalHandler::install();

    /* The hot-variable seeds of an earlier run in this process are not this
     * run's: cleared before NFPTargets, whose WARM init strategy primes
     * this run's own. */
    warmstart::begin_run();

    /* A potential's lines of the keys of its training record but DBFILE (a
     * -c seed with WEIGHTS, or a potential a configuration includes with
     * CONFIG; a potential of an earlier version has
     * them as key lines: a 1.5.x best_pot.tadah has HPOTARGET, VERBOSE and
     * NUMERIC, and VALIDATION when its run had a validation file) are not
     * read for this run: TaskFactory's parse skipped them and the WARNING names
     * those this run reads (no OUTFILE); a ctx without a provenance is
     * taken as one file and the dataset keys are removed here (no parse
     * stores a potential's run settings), before
     * the record is taken, which then lists the run's own settings. */
    /* The context of stage 1 of a FITMODE block holds no line of a
     * potential but the architecture's (mlip::fit::stage_context); the run
     * input names those lines, with the place of the run's own in the
     * block (mlip::fit::fitmode_input). The dry run of tadah train prints
     * the notes of the journal it keeps (log_check_notes). */
    {
        const std::string ignored =
            fitmode ? fitmode->ignored_lines_warning
                    : mlip::ignore_configuration_potential_lines(
                          ctx, provenance, "hpo");
        if (!ignored.empty()) {
            if (!(check && fitmode))
                core::Logger::instance().log(core::LogLevel::WARNING, ignored);
            log.warning(ignored);
        }
    }
    /* A configuration with a line of a retired key, or a line that changes
     * nothing a fit gives (its own, or of a file it includes with CONFIG:
     * the parse recorded them), is refused in one refusal, the conversion
     * of each retired key with it, before the target file is read: every
     * fit of the run would refuse it (mlip::require_no_unused_keys, which
     * validate_nfp_setup applies again through mlip::require_fit_settings
     * for a caller that skips this). */
    mlip::require_no_unused_keys(ctx, command);
    /* The stage is the run's own, from its run input: the target file of
     * --hpotarget (tadah hpo -c requires it), or, for a context a program
     * builds, of an HPOTARGET line of its configuration, or the lines a
     * program gives. A configuration whose only HPOTARGET line was that of
     * the potential it includes has none: the refusal names where the
     * run's own goes and the potential's line that was not read, in the
     * words of tadah analysis check_bounds. A FITMODE block always gives
     * the run its stage (NfpStrategy::run). */
    if (!stage) {
        if (fitmode)
            throw std::logic_error(
                "internal error: the FITMODE block gave the run no stage");
        throw std::runtime_error(mlip::missing_run_setting(
            "hpo", "HPOTARGET", "the target file", provenance));
    }

    /* Its training_record (the comment block of every potential file the
     * run writes) is taken from ctx before anything inserts a default; the
     * provenance leaves out the blueprint defaults no one wrote. */
    NFPTargets trg(ctx, *stage, provenance,
                   check ? TargetsPurpose::Check : TargetsPurpose::Run,
                   train_output(ctx, fitmode));
    /* An environment variable that set a key of the run is retired: one
     * that is set is refused, with the line of its key to write. */
    if (const std::string retired = retired_environment_refusal(
            command, trg,
            fitmode ? fitmode->fitmode.get() : nullptr);
        !retired.empty())
        throw std::runtime_error(retired);
    /* The record of a configuration with a FITMODE block is the block as
     * the run resolved it. */
    if (fitmode && fitmode->record) trg.training_record = *fitmode->record;
    /* The search-space files the run writes (they depend on the target
     * file): an existing one the run cannot write stops it here, before
     * any data is loaded, as it stops a check. */
    run_on_every_rank("the check of the files of the bounds",
                      [&] { trg.check_search_space_files(); });

    /* This is more than a dispatch convenience: NFP_Host's live best/HOT
     * state is intentionally rank-local while best_pot.tadah is the global
     * cross-rank artifact. The plain PT/PA drivers own the communicator, so a
     * rank can safely keep its local incumbent when another rank wins
     * canonical publication; any other driver, and the MULTISTART and
     * PRESTAGE strategies, would drive the ranks outside that protocol, and
     * so would RESTART, whose stagnation watchdog is per rank. Refused
     * here, before any evaluation. Keep size-one MPI launches identical to
     * serial builds. */
    if (const std::string refusal =
            nfp_mpi_dispatch_refusal(solvers_size(), trg.spec);
        !refusal.empty())
        throw std::runtime_error(refusal);

    /* ---- FAILSCORE_GRADING: graded ("smooth") failure losses --------
     * ON: every failed eval returns a banded, monotone value inside
     * [0.999*FAILSCORE, FAILSCORE) instead of the constant plateau.
     * Design: INVESTIGATIONS/SMOOTH_FAILSCORE_analysis.md */
    if (trg.FAILSCORE_GRADING) {
        /* validate_nfp_setup (below) refuses a FAILSCORE the bands do not
         * fit. The bands (pc_fail_grading.h) and what grades each. */
        std::string probe_note =
            "no PC_FAILPROBE line: band C scores the top of its range, and "
            "band D is graded only for a --skip-above or --skip-rel cap and "
            "for BUMPGATE, RHOGATE and RHOBARGATE";
        if (trg.failprobe_idx >= 0) {
            probe_note =
                "PC_FAILPROBE " +
                trg.LS[static_cast<std::size_t>(trg.failprobe_idx)].script +
                ": its --outvar " + trg.failprobe_svar + " grades band C and "
                "the band-D failures of --gate and of a potential LAMMPS "
                "cannot build (" +
                (std::isfinite(trg.failprobe_gate)
                     ? "--gate " + core::format_roundtrip(trg.failprobe_gate)
                     : std::string("no --gate")) +
                ")";
        }
        log.info("FAILSCORE_GRADING ON: a failed evaluation scores from 0.999 "
                 "FAILSCORE up to FAILSCORE, in four bands from the lowest: "
                 "A, a --hotvar value outside its range; B, a script or "
                 "PC_OBSERVABLE term that failed; C, a simulation that did "
                 "not finish; D, a potential rejected as unusable (by " +
                 unusable_potential_causes(trg) + "); " + probe_note);
    } else if (trg.failprobe_idx >= 0 && !std::isfinite(trg.failprobe_gate)) {
        /* Under OFF the probe is still one of the evaluation's
         * simulations: its failure -- the script's, or an S that cannot be
         * read or has no number (apply_task_result), or an S that is no
         * probe value, negative, not finite or at or above the line's
         * --failscore (run_lammps) -- fails the evaluation like any
         * other's, and an S above --gate fails it (run_lammps). Without
         * --gate, S grades nothing under OFF: only a failed probe fails
         * the evaluation. */
        const LammpsSim& probe =
            trg.LS[static_cast<std::size_t>(trg.failprobe_idx)];
        log.warning("PC_FAILPROBE on line " + std::to_string(probe.line) +
                    " has no --gate and FAILSCORE_GRADING is OFF, so its "
                    "--outvar " + trg.failprobe_svar + " grades no "
                    "evaluation; a probe that fails (its script fails, or " +
                    trg.failprobe_svar + " cannot be read, is no number, or "
                    "is negative, not finite or at or above the line's "
                    "--failscore) fails its evaluation, as any PC_LAMMPS "
                    "simulation does.");
    }

    /* ---- BUMPGATE: bump-support enforcement mode --------------------
     * CANDIDATE (default): full OPTIM boxes; infeasible (c, eta)
     * combinations are rejected per evaluation as graded band-D
     * failures. STRICT: legacy startup box-corner hard-error. */
    if (trg.BUMPGATE_STRICT)
        log.info("BUMPGATE STRICT: the bounds of the bump channels under a "
                 "hard cutoff are checked at startup at their worst corner, "
                 "and no candidate is refused by BUMPGATE.");

    /* --validation is optional: PC_OBSERVABLE / PC_LAMMPS can carry the
     * loss on their own; validate_nfp_setup below rejects setups where
     * validation-set metrics are requested without a validation file.
     * One file, from the run input: a second value is refused, not
     * dropped. */
    const std::string val =
        fitmode ? std::string() : validation_config_file(validation);
    /* The validation data of a FITMODE block: the DATA blocks that stage 2
     * reads as validation data, their datasets joined in the order of its
     * VALIDATION line. */
    std::vector<std::string> fitmode_val_files;
    if (fitmode)
        for (const mlip::fit::DataBlock& b : fitmode->data)
            if (b.validation)
                fitmode_val_files.insert(fitmode_val_files.end(),
                                         b.dbfile.begin(), b.dbfile.end());
    const bool has_val = fitmode ? !fitmode_val_files.empty() : !val.empty();
    std::string val_name = val;
    for (const std::string& f : fitmode_val_files)
        val_name += (val_name.empty() ? "" : " ") + f;

    /* Fail fast on inconsistent weight-pinning / loss-source / strategy
     * setups: before the worker pool is sized, any PC_ISOLATION PROCESS
     * worker is spawned, any data is loaded or the optimiser starts. It
     * depends on the configuration alone (BUMPGATE, with its environment
     * override, is resolved above). */
    const bool has_train_db =
        ctx.contains("DBFILE") && ctx.size("DBFILE") > 0;
    validate_nfp_setup(ctx, trg, has_train_db, has_val,
                       fitmode ? fitmode->fitmode.get() : nullptr);

    /* ---- PC_ISOLATION: pc_lammps execution mode --------------------
     * PROCESS = persistent worker-process pool (one child per fan-out
     * slot; LAMMPS globals unshared -- the free(): invalid pointer race
     * class is structurally gone). THREAD = in-process, deprecated in the
     * serial build (the journal says so).
     * Design: INVESTIGATIONS/PC_ISOLATION_process_pool.md. Resolved and checked
     * here, for the run and for a check alike; the run builds its pool
     * below. */
    const PcIsolation pc = resolve_pc_isolation(trg, log);

    /* Parallelisation model: THREADS is the TOTAL width of the shared
     * worker pool -- the number of threads that actually run pc_lammps scripts
     * AND MLIP train/predict, i.e. the per-rank CPU-core budget. ONE pool serves
     * serial ANNEAL (SA) and every ANNEAL_PT/PA replica; idle workers block on a
     * futex (0 CPU). THREADS no longer multiplies OMP_NUM_THREADS -- the pool IS
     * the parallelism, so `exec_width = THREADS`. OMP_NUM_THREADS independently
     * controls the residual OpenMP kernels (neighbour-list build, data-stats) via
     * the OpenMP runtime; it does NOT size this pool. (PT/PA additionally cap the
     * number of *concurrent* replicas at min(THREADS, REPLICAS) -- the ReplicaPool
     * in algorithms_p{t,a}.h -- which is enough to keep the THREADS-wide pool fed
     * since one replica's eval alone submits many more tasks than THREADS.) */
    /* THREADS is an integer from 1 to INT_MAX (checked at its line). The
     * run's pools live until run_nfp() returns or throws (RunPools). A
     * check builds none: it starts no worker, and gives the warnings of
     * these settings as the run does. */
    std::optional<RunPools> pools;
    int exec_width = 0;
    if (!check) {
        pools.emplace(static_cast<int>(trg.spec.num_threads.value_or(1)));
        /* The width of the pool that runs: the journal reports it, and the
         * PROCESS pool below has one worker process per executor worker
         * (a task runs on the channel of its executor worker's id). */
        exec_width = script_executor().width();
        /* Give the journal the true pool width -- the honest denominator
         * for the periodic pc_lammps pool-utilisation figure. */
        log.set_fanout_width(exec_width);
    }
    {
#ifdef TADAH_ENABLE_OPENMP
        const int omp_w = std::max(1, omp_get_max_threads());
#else
        int omp_w = 1;
        if (const char* e = std::getenv("OMP_NUM_THREADS")) {
            const int v = std::atoi(e); if (v > 0) omp_w = v;
        }
#endif
        /* OMP_NUM_THREADS as the environment gives it: unset (or empty),
         * the width OpenMP takes is its own choice, not the variable's. */
        const char* omp_env = std::getenv("OMP_NUM_THREADS");
        const std::string omp_text =
            omp_env && *omp_env
                ? "OMP_NUM_THREADS=" + std::string(omp_env)
                : "OMP_NUM_THREADS (unset: OpenMP takes " +
                      count_text(static_cast<unsigned long long>(omp_w),
                                 "thread", "threads") + ")";
        /* A file with a SOLVER block names the workers WORKERS, directly
         * in FITMODE, and refuses THREADS inside the block. */
        if (!check)
            log.info(std::string(trg.solver_block ? "WORKERS: "
                                                  : "THREADS: ") +
                     count_text(static_cast<unsigned long long>(exec_width),
                                "worker runs", "workers run") +
                     " the work of the evaluations (the LAMMPS scripts and the "
                     "training and prediction of the potential); " +
                     omp_text + " sets the "
                     "threads of the OpenMP parts only (neighbour lists, data "
                     "statistics)");
        /* The workers are THREADS alone: OMP_NUM_THREADS above 1 does not
         * add any (it widened the scripts' fan-out in Tadah! 1.5.0). */
        if (!trg.spec.num_threads && omp_w > 1)
            log.warning(
                std::string(trg.solver_block ? "WORKERS" : "THREADS") +
                " is not set: one worker runs the work of the "
                "evaluations (the LAMMPS scripts and the training and "
                "prediction of the potential); " + omp_text +
                " does not change that, and " +
                (trg.solver_block
                     ? "WORKERS <n> directly in FITMODE"
                     : "THREADS <n> for the STRATEGY-level optimiser (in "
                       "its OPTIMIZER or STRATEGY block)") +
                " gives n workers");

        const std::string& pc_mode = pc.mode;
        const bool pc_mode_explicit = pc.explicit_mode;
        const double pc_wtimeout = pc.worker_timeout;
        if (pc_mode == "PROCESS") {
#ifdef TADAH_SOLVERS_MPI
            /* unreachable: handled above */
#else
            if (check) {
                /* A check starts no worker process. */
            } else if (!trg.LS.empty()) {
                /* Per-slot ScriptSpec tables: slots differ only in the
                 * .t<slot> -log/-screen suffix (make_worker_invar -- the
                 * same helper the THREAD path applies per call). */
                std::vector<std::vector<PcScriptSpec>> per_slot(exec_width);
                for (int s = 0; s < exec_width; ++s) {
                    per_slot[s].reserve(trg.LS.size());
                    for (const auto& lsim : trg.LS) {
                        PcScriptSpec sp;
                        sp.script       = lsim.script;
                        sp.script_lines = lsim.script_lines;
                        sp.invar_final  = make_worker_invar(
                            lsim.invar, solvers_rank_suffix(), s);
                        sp.outvar_names = lsim.n_outvar;
                        for (const auto& hv : lsim.hotvars)
                            sp.hotvar_names.push_back(hv.name);
                        for (const auto& fv : lsim.failvars)
                            sp.failvar_names.push_back(fv.name);
                        per_slot[s].push_back(std::move(sp));
                    }
                }
                pc_worker_pool_init(exec_width, std::move(per_slot),
                                    pc_wtimeout);
                log.info("PC_ISOLATION PROCESS: the PC_LAMMPS and "
                         "PC_FAILPROBE scripts run in " +
                         std::to_string(exec_width) + " worker process" +
                         (exec_width == 1 ? "" : "es") + ", each with its "
                         "own LAMMPS library state; the training and "
                         "prediction of the potential run inside the tadah "
                         "process");
            } else {
                /* PROCESS is the serial build's default when nothing asked
                 * for it. */
                log.info(std::string("PC_ISOLATION PROCESS") +
                         (pc_mode_explicit ? "" : " (the default)") +
                         ": the objective has no PC_LAMMPS or "
                         "PC_FAILPROBE line, so no worker process starts");
            }
#endif
        } else {
#ifndef TADAH_SOLVERS_MPI
            /* Serial build running THREAD => it was explicitly requested
             * (the default is PROCESS): always flag the deprecated mode. */
            log.warning(std::string("PC_ISOLATION THREAD") +
                        " is deprecated in the serial build: the PC_LAMMPS "
                        "and PC_FAILPROBE scripts run inside the tadah "
                        "process, where concurrent LAMMPS instances share "
                        "the global state of the process and can crash it "
                        "(free(): invalid pointer). PROCESS, the default, "
                        "runs them in worker processes, each with its own "
                        "LAMMPS library state.");
#else
            /* MPI build: THREAD is its only mode. The default says so in
             * the PROCESS branch above; a request gets the same line, so
             * the journal records it whichever way it was chosen. */
            if (pc_mode_explicit)
                log.info("PC_ISOLATION THREAD: the MPI build of tadah runs "
                         "the scripts inside the tadah process");
#endif
        }

        /* ---- PC_SCRIPT_TIMEOUT: the script limit of each PC_LAMMPS and
         * PC_FAILPROBE line, in the order of the file, where it comes from
         * (its --maxtime, the PC_SCRIPT_TIMEOUT or MAXTIME line above it,
         * the default), how it is set in the script (prep_script_lines),
         * and the deadline of its tasks under PC_ISOLATION PROCESS
         * (pc_worker_deadline_ms: PC_WORKER_TIMEOUT, else max(3t, t +
         * 120 s) of the limit t). Distinct from the MAXTIME of an optimiser
         * block (the time limit of a search). */
        for (const LammpsSim& lsim : trg.LS) {
            std::string limit = lsim.maxtime;
            if (lsim.maxtime_seconds) {
                limit = core::format_roundtrip(*lsim.maxtime_seconds) + " s";
                if (limit != lsim.maxtime + " s")
                    limit += " (" + lsim.maxtime + ")";
            }
            const std::string set =
                !lsim.maxtime_seconds
                    ? ", no limit"
                : lsim.own_timer
                    ? ", not set: the script has a timer command of its own"
                    : ", set as LAMMPS `timer timeout` at the start of the "
                      "script and after each clear";
            std::string deadline;
            if (pc_mode == "PROCESS") {
                const long dl_ms =
                    pc_worker_deadline_ms(pc_wtimeout, lsim.maxtime_seconds);
                const std::string d =
                    core::format_roundtrip(static_cast<double>(dl_ms) / 1000.0);
                if (dl_ms < 0)
                    deadline = "no worker task deadline";
                else if (pc_wtimeout > 0.0)
                    deadline = "worker task deadline: " + d +
                               " s (PC_WORKER_TIMEOUT on line " +
                               std::to_string(trg.PC_WORKER_TIMEOUT_line) +
                               ")";
                else
                    deadline = "worker task deadline: " + d + " s, max(3t, t + "
                               "120 s) of the limit t";
            } else {
                deadline = "no worker task deadline under PC_ISOLATION "
                           "THREAD";
            }
            log.info("PC_SCRIPT_TIMEOUT of the " +
                     std::string(lsim.is_failprobe ? "PC_FAILPROBE"
                                                   : "PC_LAMMPS") +
                     " line on line " + std::to_string(lsim.line) + ": " +
                     limit + " (" + lsim.maxtime_source + ")" + set + "; " +
                     deadline);
        }
        /* MAXTIME at the top level is the key's other name. */
        if (trg.MAXTIME_line)
            log.info("MAXTIME on line " + std::to_string(trg.MAXTIME_line) +
                     " is PC_SCRIPT_TIMEOUT under another name: it sets the "
                     "script limit of each PC_LAMMPS and PC_FAILPROBE line "
                     "after it without --maxtime, up to the next line of the "
                     "key; inside an OPTIMIZER, STRATEGY, EXPLORE, REFINE or "
                     "INNER block, MAXTIME is the time limit of the block's "
                     "algorithm");
    }

    /* -- Param labels for the search space section: built by the
     * NFPTargets constructor (canonical flattened OPTIM order). ------- */
    const std::vector<std::string>& param_labels = trg.spec.parameter_labels;

    /* -- Write setup sections (a check writes neither them nor the
     * sidecars) ------------------------------------------------------ */
    if (!check) {
        log.write_files_section(trg.target_file, val_name, trg);

        log.write_optimizer_section(trg.spec, param_labels);

        /* Machine-readable search-space sidecars next to the journal:
         * stage2_bounds.tsv (one row per dim) always;
         * stage2_bounds.fit (the FIT lines of the stage with explicit
         * boxes, each value named as the FIT line of the stage that
         * selects it names it) when any box was derived by an AUTO rule,
         * so a later run can pin exactly what this one searched. */
        const bool staged = fitmode && fitmode->fitmode &&
                            !fitmode->fitmode->stages.empty();
        trg.write_search_space_files(
            ".", staged ? fit_line_names(
                              trg, fitmode->fitmode->stages.rbegin()->second)
                        : std::vector<std::string>());
    }

    /* The data of the run: the training block of the training
     * configuration and the block of the validation configuration, which
     * is read here (its keys other than DBFILE, EFILTER, FFILTER and CONFIG
     * are refused at their lines), loaded and transformed. Build NFP_Host
     * on them, and on the copy of the training configuration they were
     * loaded from (load_nfp_data). A check loads and checks the data as the
     * run does; its host creates no result file and no archive
     * directory. */
    core::Context host_ctx = ctx;
    mlip::fit::LoadedData data;
    if (fitmode) {
        /* The DATA blocks of a FITMODE block, by role: the loss lines of
         * the validation metrics take the validation datasets by their
         * index, refused before any dataset is read. */
        if (has_val) trg.resolve_validation_targets(fitmode_val_files);
        data = mlip::fit::load_data(fitmode->data, host_ctx,
                                    fitmode->derivation);
        /* Training data of stage 1 that hold no structure once loaded and
         * filtered: every evaluation would fit nothing. */
        const std::string empty =
            mlip::fit::empty_training_refusal(fitmode->data, data);
        if (!empty.empty()) throw std::runtime_error(empty);
        /* The start report, at VERBOSE 1 and above and at every VERBOSE in
         * a dry run, on rank 0: what the run reads and fits, with the
         * model of stage 1 once its defaults are set, and the design
         * matrix of the fit of each evaluation, which an evaluation whose
         * FIX lines hold every linear parameter does not build (NFP_Host:
         * fixindex_pins_every_weight). */
        if (fitmode->fitmode && solvers_rank() == 0 &&
            (check || core::Logger::instance().getLogLevel() >=
                          core::LogLevel::WARNING)) {
            tadah::mlip::memory::MLIPWorkspaceManager ws;
            core::Context model_ctx = host_ctx;
            tadah::mlip::Trainer model(model_ctx, ws);
            const std::size_t linear =
                mlip::model_weight_count(*model.fb, model.context);
            mlip::DesignMatrixSize matrix =
                model.model->design_matrix_size(linear);
            if (fixindex_pins_every_weight(host_ctx)) matrix.matrices = 0;
            mlip::fit::print_start_report(
                std::cout, *fitmode->fitmode, data, model.context, linear,
                matrix, NfpStrategy().arrangement());
            /* Its last line: the run removes no earlier potential, which
             * stays until the run's first potential replaces it. */
            std::error_code ec;
            if (std::filesystem::exists(
                    std::filesystem::symlink_status(trg.canonicalBestPotFile,
                                                    ec)))
                std::cout << trg.canonicalBestPotFile
                          << " exists; the first potential of this run "
                             "replaces it.\n";
        }
    } else {
        data = load_nfp_data(host_ctx, trg, val);
    }
    NFP_Host<V,R> host(std::move(host_ctx), trg, std::move(data),
                       check ? HostPurpose::Check : HostPurpose::Run);
    /* GRAD_STRATEGY ANALYTICAL: every search parameter has an analytical
     * derivative on the data the host has read, by the rule the analytical
     * gradient routes a parameter by; one without is refused here, before
     * any evaluation, not at the first gradient. */
    require_analytical_parameters(host.master_context(), trg,
                                  host.train_stdb(), host.val_stdb());
    /* This run's evaluations are numbered on from an earlier run's in the
     * process; the journal's milestones count this run's. */
    if (!check) log.set_eval_base(NFP_Host<V,R>::g_iter_value());
    /* EMBF0 (DM_REAM only): the -c potential's raw F(0) for POTENTIAL SETUP,
     * and the RESULT line's start/best values. Reads stored values only. */
    core::Context reference_context=ctx;
    models::DC_Selector reference_selector(reference_context);
    const auto reference_mode=reference_selector.dmb->embf0_mode();
    const bool has_ream=reference_mode.has_value();
    const bool embf0_zero=reference_mode==models::EmbF0Mode::Zero;
    std::optional<RawEmbeddingF0> embf0_seed;
    if (has_ream) embf0_seed = derive_raw_embedding_f0(ctx);
    /* The journal's setup sections: the run's alone (the hint below is the
     * check's too). */
    if (!check) {
        /* The elements of the training data, or, in a run without them,
         * those of the ATOM key, which such a run needs. */
        std::string elem_str;
        const auto add_element = [&elem_str](const std::string& symbol) {
            if (!elem_str.empty()) elem_str += ", ";
            elem_str += symbol;
        };
        if (has_train_db)
            for (const core::Element& e : host.train_elements())
                add_element(e.symbol);
        else if (ctx.contains("ATOM"))
            for (const std::string& s : ctx("ATOM")) add_element(s);
        if (elem_str.empty()) elem_str = "(could not determine)";
        log.write_potential_section(ctx, host.train_size(), host.val_size(), elem_str,
                                    embf0_seed ? &*embf0_seed : nullptr);
        {
            NFPLog::FitSwitchReport fit;
            fit.force          = ctx.get<bool>("FORCE");
            fit.force_source   = fit_sources.force;
            fit.stress         = ctx.get<bool>("STRESS");
            fit.stress_source  = fit_sources.stress;
            fit.has_validation = has_val;
            fit.val_forces     = trg.use_frmse;
            fit.val_stresses   = trg.use_srmse;
            log.write_fit_switches(fit);
        }
        if (has_ream) log.arm_embf0(embf0_zero, host.embf0_diagnostic());
        /* DM_REAM density report (a bare DM_REAM many-body term): the -c
         * potential's and each WARM seed's rho_raw(r) -- and rhobar(a) under
         * RHOBARGATE -- in POTENTIAL SETUP; RESULT repeats it for the best.
         * Stored values only; never throws. */
        if (detail::context_is_bare_ream(ctx))
            log.write_density_report(detail::startup_density_report(ctx, trg),
                                     trg.RHOBARGATE.has_value());
        /* The tables of pair_style tadah for the -c potential, for a
         * potential that it evaluates from tables, of the order the
         * PC_LAMMPS scripts select; arms the RESULT row of the best and the
         * WARNING of a best whose tables begin further out. Never
         * throws. */
        if (const auto tables = detail::summarise_collapse(
                ctx, detail::scripts_select_cubic_tables(trg.LS)))
            log.write_collapse_start(*tables);
    }
    {
        const auto& tr = host.load_transform_report();
        const auto& vr = host.val_load_transform_report();
        if (!check) {
            const std::size_t n_train_loaded =
                host.train_size() + tr.n_dropped_energy + tr.n_dropped_force;
            const std::size_t n_val_loaded =
                host.val_size() + vr.n_dropped_energy + vr.n_dropped_force;
            log.write_load_transforms_section(tr, n_train_loaded,
                                              vr, n_val_loaded);
        }

        /* EMBF0 ZERO fixes the DM_REAM isolated-atom energy at 0: fitting
         * absolute reference energies then needs another per-atom constant.
         * n_intercept_columns > 0, from stored values (no BIAS default
         * inserted). The toggles are named with their place in the
         * FITMODE block: a potential's own toggle line is not read
         * (mlip::potential_line_not_read). */
        const auto bias = ctx.stored_value("BIAS");
        const bool intercepts =
            bias && *bias == "true" && ctx.stored_value("ATOM").has_value();
        // The stored keys as well as the reports: on the MPI host the
        // training report is not filled.
        const bool eshift_keys =
            ctx.has_stored("ESHIFT") ||
            ctx.stored_value("ESHIFT_ATOM") == std::optional<std::string>("true") ||
            ctx.stored_value("ESHIFT_DBATOM") == std::optional<std::string>("true");
        if ((has_train_db || has_val) && has_ream && embf0_zero &&
            !intercepts && !eshift_keys && tr.eshift.empty() &&
            vr.eshift.empty())
            log.hint(std::string(ctx.blocks("DESCRIPTOR").empty()?"EMBF0 ZERO":"REFERENCE ZERO")+" fixes the "+reference_selector.dmb->label()+" isolated-atom energy at 0 "
                     "and the model has no other per-atom constant (BIAS "
                     "false, no ESHIFT). For absolute reference energies, "
                     "such as DFT totals, ESHIFT, or ESHIFT_ATOM true or "
                     "ESHIFT_DBATOM true directly in FITMODE (a potential's "
                     "own line of them is not read), gives that constant. "
                     "BIAS true also adds a per-atom constant, but its "
                     "intercept columns, one per ATOM species, precede the "
                     "descriptor weights (the numbers of a FIX WEIGHTS line "
                     "shift).");
    }
    if (!check) log.write_loss_section(trg);

    /* -- IterHealthMonitor mode --------------------------------------- */
    {
        const HealthLogMode hlm = health_log_mode_from_context(ctx);
        if (!check) {
            global_iter_health_monitor().set_mode(hlm);
            global_iter_health_monitor().clear_state();
        }
    }

    /* -- Pre-flight audit ---------------------------------------------
     * Walk every configured descriptor's meta() and run the per-param /
     * cross-param HealthChecks on the training StructureDB. A fixed
     * `CGRIDMB` outside the data's support is flagged here with a
     * rho-collapse explanation BEFORE the optimiser runs. The
     * critical-fixed-not-optimised audit additionally flags Critical
     * params that lack any OPTIM block. Honours the AUDIT context key:
     *   off    -> skipped
     *   warn   -> findings logged via Logger; HPO continues
     *   error  -> any FAIL throws and aborts before NOISE_CALIBRATION
     */
    if (!has_train_db) {
        core::Logger::instance().log(
            tadah::core::LogLevel::INFO,
            "No training DBFILE: pre-flight data audit skipped.");
    } else {
        mlip::AuditMode mode = mlip::audit_mode_from_context(ctx);
        if (mode != mlip::AuditMode::Off) {
            /* The entries each OPTIM key searches: on a joined line an
             * entry belongs to one descriptor (the audit judges each by
             * its own entries). */
            std::map<std::string, std::vector<bool>> searched;
            for (const auto& kv : trg.optimap)
                searched[kv.first] = std::vector<bool>(kv.second.opt.begin(),
                                                       kv.second.opt.end());
            auto rep_soft  = mlip::run_preflight_from_db(
                host.train_stdb_mut(), ctx, mode);
            auto rep_optim = mlip::run_critical_optim_audit(ctx, searched);
            rep_soft.log();
            rep_optim.log();
            mlip::enforce_audit_mode(rep_soft,  mode);
            mlip::enforce_audit_mode(rep_optim, mode);
        }
    }

    const OptimizerSpec& sp = trg.spec;

    /* -- Run optimiser via the configured RunPolicy ------------------- */

    /* Build the decorator stack from sp's MULTISTART / PRESTAGE block /
     * RESTART knobs. With no knobs set, this collapses to BasePolicy.
     * Targets pointer flows through to RestartPolicy for fresh-init
     * generation on stagnation. */
    auto policy = build_run_policy<V,R>(sp, &trg);

    /* A check ends here, every startup check passed: the summary, with
     * the warnings and hints of the startup, and no evaluation. */
    if (check) {
        /* That of `tadah train --dry-run` of a FITMODE block: its notes,
         * which tadah train prints after the start report. */
        if (fitmode) {
            log_check_notes(log);
            return EXIT_SUCCESS;
        }
        write_check_summary(std::cout, trg.target_file,
                            trg, host.train_size(), host.val_size(),
                            log.notes_without_journal());
        return EXIT_SUCCESS;
    }

    /* The stagnation threshold and top-K tracking are process-wide statics
     * that each policy arms inside run() (RESTART, PRESTAGE). A policy that
     * ended by an exception in an earlier run in this process can leave
     * them armed -- a stale window would stop a PLAIN run with a
     * StagnationStop. Every run starts disarmed. */
    NFP_Host<V,R>::set_stagnation_threshold(0);
    NFP_Host<V,R>::set_track_topk(0);

    /* Everything from here publishes the best potential or evaluates
     * candidates, so it runs under drive_run() (run_driver.h), which owns
     * every way the run can end: the result queue is flushed and the journal
     * trailer written whether the optimiser finishes, a signal stops it (the
     * return value is then 128 + the signal number), or an error escapes
     * (rethrown after the trailer). NOISE_CALIBRATION is inside for the same
     * reason: its evaluations are real, and a signal during them must end
     * the run the same way. Each optimiser run records its own termination
     * reason with NFPLog::set_status(); the trailer shows the one of the run
     * that ended the whole run (under MULTISTART the last start, under
     * PRESTAGE the refinement), or RestartPolicy's when its MAX restarts
     * were used up. */
    const int status = drive_run(
        [&]() {
            /* Bind best-potential publication to this run. HPO runs are not
             * resumable, so every run starts fresh: it draws its identity,
             * and a potential of an unrelated prior objective at its output
             * names stays until its first publication replaces it. MPI
             * ranks receive the identity before any evaluation; a draw that
             * failed makes every rank throw the same durable_best::Error, so
             * all of them reach drive_run's collective and end "FAILED --
             * best-potential persistence: <cause>" like any other
             * persistence failure. */
            host.prepare_best_publication();
            /* The publication prepared: the DUMP and BDUMP
             * directories, checked when the target file was read, are
             * created now, just before the first evaluation, so a run that
             * stops before creates none. */
            create_archive_directories_on_every_rank(trg);
            run_noise_calibration(sp, host, log);
            log.start_progress();
            std::cout << "[stage 2] " << sp.lib << ":" << sp.algo
                      << "   dim=" << sp.low.size() << "\n";
            policy->run(sp, host);
        },
        host, log,
        /* After the run's collective every rank has passed it, so no rank
         * publishes the best potential any more: its lock files go,
         * whatever the ending, before the trailer, so that a lock file that
         * stays is a WARNING in the journal. */
        [&]() { host.finish_best_publication(); });

    /* The end of a run of `tadah train`: why its solver stopped and each
     * value it fitted at a bound, before the table. */
    if (fitmode && fitmode->fitmode)
        print_end_report(trg, *fitmode->fitmode, log);

    /* The table of the best potential, once, after the trailer: never per
     * evaluation. A run that ends by an error throws above and prints
     * none. */
    print_best_fit_balance(trg);

    /* The run's pools stop when `pools` goes, here or on any exception
     * above (RunPools): the PROCESS worker processes get their SHUTDOWN
     * frames and are reaped, the executor's workers joined. */
    return status;
}

}  // namespace
} // namespace tadah::solvers
