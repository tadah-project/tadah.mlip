// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_NFP_HOST_H_
#define TADAH_SOLVERS_NFP_HOST_H_

/*
 *  Thread-safe, "stateless" NFP_Host
 *  ---------------------------------
 *  -  All data produced during one evaluation live in EvalResult, not in the
 *     functor object; operator() is therefore const and thread-safe.
 *  -  Ordinary result logs are forwarded to a single writer through a
 *     blocking moodycamel queue. What follows from a result -- a new-best
 *     potential, committed synchronously and atomically, the rows, the
 *     journal's census and the RESTART window -- is committed before
 *     operator() returns, or, for an evaluation of a batch (eval_batch.h:
 *     the evaluations a parallel optimiser runs at once), once every
 *     lower-numbered evaluation of the batch has ended, in the order of the
 *     evaluation numbers.
 *  -  MPI code is protected by one global mutex so that threaded builds can
 *     still work.  Remove the mutex if you choose to forbid that mix.
 */

#include <atomic>
#include <cstdint>
#include <chrono>
#include <iomanip>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include <tadah/core/checkpoint.h>          // for ShutdownRequested
#include <tadah/core/context.h>
#include <tadah/core/signal_handler.h>
#include <tadah/solvers/append_log.h>
#include <tadah/solvers/bump_support_gate.h>
#include <tadah/solvers/collapse_report.h>
#include <tadah/solvers/dloss_dtheta.h>
#include <tadah/solvers/durable_best.h>
#include <tadah/solvers/eval_batch.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/pc_fail_grading.h>
#include <tadah/solvers/optimizer_spec.h>
#include <tadah/solvers/bound_audit.h>
#include <tadah/solvers/box_penalty.h>
#include <tadah/solvers/pot_header_writer.h>
#include <tadah/solvers/rho_gates.h>
#include <tadah/solvers/repeat_points.h>     // RunRecord, RecordedEval
#include <tadah/solvers/run_stop.h>          // StagnationStop, ExceptionStash
#include <tadah/solvers/stagnation_stop.h>    // BestPublications, throw_if_stagnated
#include <tadah/mlip/analytics/analytics.h>
#include <tadah/mlip/fit/data_loader.h>
#include <tadah/mlip/load_transforms.h>
#include <tadah/mlip/structure_db.h>
#include <tadah/mlip/nn_finder.h>
#include <tadah/mlip/trainer.h>
#include <tadah/mlip/memory/mlip_workspace_manager.h>

#if defined(TADAH_ENABLE_OPENMP)
#   include <omp.h>
#endif

#include <moodycamel/blockingconcurrentqueue.h>     // moodycamel
#include <tadah/solvers/nfp_log.h>

namespace tadah::solvers {

namespace detail {
/* The next NFP_Host generation of the process: 1, 2, ... (thread-safe; one
 * counter for every NFP_Host instantiation). It stamps the per-thread
 * trainer slot, so a host never reads a trainer another host built. */
inline std::uint64_t next_host_generation() {
    static std::atomic<std::uint64_t> last{0};
    return last.fetch_add(1, std::memory_order_relaxed) + 1;
}

/* What testing::ScopedAnalyticalHelperFailure makes the gradient helper
 * throw (nullptr: nothing). */
inline std::atomic<const std::string*> g_analytical_helper_failure{nullptr};
}  // namespace detail

namespace testing {
/* Test seam: while an object lives, NFP_Host::analytical_gradient fails its
 * gradient helper (compute_analytical_gradient_from_trainer) with
 * std::runtime_error(what) at every pass that reaches it, on every thread,
 * as the helper throws where it cannot form the gradient at a point whose
 * fit trained -- which no portable fixture makes it do (the trainer's and
 * the helper's factorisations of the normal equations differ at rounding
 * level). Without one, a pass costs one relaxed atomic load. Install and
 * remove it while no gradient is computed. */
class ScopedAnalyticalHelperFailure {
public:
    explicit ScopedAnalyticalHelperFailure(std::string what)
        : what_(std::move(what)),
          previous_(detail::g_analytical_helper_failure.exchange(&what_)) {}
    ~ScopedAnalyticalHelperFailure()
    {
        detail::g_analytical_helper_failure.store(previous_);
    }
    ScopedAnalyticalHelperFailure(const ScopedAnalyticalHelperFailure&) = delete;
    ScopedAnalyticalHelperFailure&
    operator=(const ScopedAnalyticalHelperFailure&) = delete;

private:
    std::string what_;
    const std::string* previous_;
};
}  // namespace testing

/* =========================================================================
 *  EvalResult - everything produced by *one* evaluation
 * ========================================================================= */
template<class ParamVec>
struct EvalResult
{
    std::size_t                            iter      = 0;
    std::size_t                            best_iter = 0;
    /* Global slot of the chain (PT replica / PA walker) that produced this
     * eval; set from warmstart::current_chain() at the top of operator().
     * Keys the per-chain warm-start cache so PT/PA results are independent
     * of fan-out execution order. 0 for serial / single-sequence optimisers. */
    std::size_t                            chain_id  = 0;
    /* Rank that evaluated this exact candidate. Persisted with chain_id and
     * iter for deterministic cross-process best-file tie breaking. */
    int                                    source_rank = 0;
    double                                 loss      = 0.0;
    double                                 loss_sum  = 0.0;
    std::size_t                            loss_count = 0;

    /* validation metrics */
    double emae=0, ermse=0, errmse=0, ersq=0, frmse=0, srmse=0;
    double emaeLoss=0, ermseLoss=0, errmseLoss=0, ersqLoss=0, frmseLoss=0, srmseLoss=0;
    /* per-dataset validation metrics (one entry per validation dataset) */
    std::vector<double> v_emae, v_ermse, v_errmse, v_ersq, v_frmse, v_srmse;
    std::vector<double> v_emaeLoss, v_ermseLoss, v_errmseLoss, v_ersqLoss, v_frmseLoss, v_srmseLoss;
    std::vector<std::vector<double>>       v_loss;    // [sim][loss_i]
    std::vector<std::vector<std::string>>  v_outvar;  // [sim][outvar_i]

    /* In-range (script, name, value) hot-var triples this eval produced.
     * Promoted into the warmstart seed map when this eval becomes the new
     * global best, so best_pot.tadah's `# HOT` lines reflect the best
     * trajectory (deterministic: the new-best point is serialized). */
    std::vector<std::tuple<std::string, std::string, double>> hot_produced;

    /* Graded-FAILSCORE classification of this eval (band == 0 => feasible).
     * Accumulated by run_lammps/sims_loss; when FAILSCORE_GRADING is ON and
     * band != 0, the final r.loss is graded_eval_loss(fail, FS, s0) instead
     * of the constant FAILSCORE. See pc_fail_grading.h. */
    PcFailInfo fail;

    /* A PC_LAMMPS simulation of this eval failed: run_lammps sets it on both
     * of its exits when the eval was aborted (a failed task, a hot value
     * outside its window, the probe gate) or a task could not start
     * (CREATE_FAIL, which does not abort). sims_loss then scores the eval
     * FAIL_SCORE (the graded loss under FAILSCORE_GRADING), whatever the
     * mean of its terms. */
    bool sims_failed = false;

    /* A loss term of this eval could not be computed: a PC_OBSERVABLE
     * term (obs_loss: no trained model, an observable that threw, a value
     * or a loss that is not finite) or a --varloss term without a value
     * (sims_loss). Its term is FAIL_SCORE in v_obs_loss / v_loss, and the
     * eval scores FAIL_SCORE (under FAILSCORE_GRADING, which classifies
     * it, the graded loss) whatever the mean of its terms, as for
     * sims_failed: that mean, one FAIL_SCORE term among usable ones, was a
     * usable-looking loss below 0.999 * FAIL_SCORE. */
    bool terms_failed = false;

    /* The point lies outside the OPTIM box (box_penalty.h): it was not
     * evaluated, and its loss is out_of_box_score() of its distance to the
     * box. Its rows go to stage2_loss.tadah and stage2_params.tadah like any
     * evaluation's; the writer writes no DUMP archive for it, and it is
     * never a best. */
    bool out_of_box = false;

    /* PC_OBSERVABLE (Tier 1/2) results, one entry per
     * trg_.observables[k]. v_obs_value[k] is the computed observable
     * (e.g. cohesive energy in eV/atom); v_obs_loss[k] is the loss
     * contribution evaluated through the observable's LossFunction
     * against its target/weight. Both empty when trg_.observables is
     * empty. */
    std::vector<double>                    v_obs_value;
    std::vector<double>                    v_obs_loss;

    std::chrono::milliseconds              wall_ms{};

    /* pc_lammps fan-out busy-time stats for THIS eval (Stage 1a
     * diagnostics). Filled by run_lammps from per-script timings;
     * consumed once by NFPLog::record_fanout at the journal step (pool
     * utilisation is derived there from the shared executor width and
     * elapsed wall, not per-eval). All zero when the eval ran no
     * pc_lammps scripts. */
    double                                 fanout_busy_ms  = 0.0; // Σ (create+run) ms
    std::size_t                            fanout_nscripts = 0;
    double                                 fanout_min_ms   = 0.0;
    double                                 fanout_max_ms   = 0.0;
    std::string                            fanout_slowest;        // slowest script name

    /* EMBF0 journal (DM_REAM + linear model only): the raw embedding value
     * at zero density, sum_m w_m g_m(0), of this eval's weights. Filled only
     * for eval 1 and for an eval that becomes the new best; NaN otherwise.
     * Diagnostic only: never feeds a loss, row or potential. */
    double                                 embf0_raw = std::numeric_limits<double>::quiet_NaN();

    ParamVec                               params;

    /* The balance table of this evaluation's fit (mlip::fit_balance_lines:
     * the table, or "Fit balance: none (...)"), computed from the fit the
     * thread's trainer holds when the evaluation may become the new best,
     * before best_mtx_ is taken; empty otherwise. persist_durable_best
     * appends it to the training record of best_pot.tadah. */
    std::vector<std::string>               balance;

    bool                                   is_best         = false;
    bool                                   was_nan_clamped = false;
    /* A number without an evaluation: one a batch reserved for an
     * evaluation that did not run (eval_batch.h). The writer goes on past
     * it and writes nothing for it. */
    bool                                   not_run         = false;
    // bool                                   run_lammps = false;   // option for the future?
    core::Context                          pot_ctx;
};

/* What an NFP_Host is built for.
 *   Run    the evaluations of a run: the constructor checks the data it is
 *          given and writes the headers of the result files (stage2_loss.tadah,
 *          stage2_params.tadah, ...). The DUMP and BDUMP archive directories are
 *          the caller's to create before the first evaluation
 *          (NFPTargets::create_archive_directories; run_nfp() creates them
 *          after prepare_best_publication()).
 *   Check  the startup checks of `tadah hpo --check` (run_nfp with CHECK
 *          true): the constructor checks the data as for a run, and writes
 *          no file and creates no directory. Such a host evaluates
 *          nothing: operator() and prepare_best_publication() throw
 *          std::logic_error. */
enum class HostPurpose { Run, Check };

/* The validation configuration of `tadah hpo`, the --validation file
 * @p val_cfg, as a block of data read as validation data: its DBFILE lines,
 * the validation datasets, with its EFILTER and FFILTER; its ID is
 * @p val_cfg. The file holds these keys and CONFIG lines; every other key
 * is refused at its line, each with its reason (FORCE, STRESS, ENERGY,
 * ENORM, the error scales and WDBFILE, which set the fit; a retired key
 * with its conversion; any other key of the model, its fit or the run). A
 * dataset listed twice is refused (require_distinct_validation_datasets);
 * then the loss lines of the validation metrics of @p trg take the
 * datasets by their index (NFPTargets::resolve_validation_targets), and a
 * file without a DBFILE line is refused after them. No dataset is read.
 * Throws std::runtime_error. */
inline mlip::fit::DataBlock validation_block(const std::string& val_cfg,
                                             NFPTargets& trg);

/* The data of a run of `tadah hpo`, loaded (mlip::fit::load_data): the
 * training block of the training configuration @p train_ctx, its DBFILE
 * lines with its EFILTER, FFILTER and ZERO_COM_FORCE (mlip::fit::
 * training_block; none without DBFILE), and the validation block of the
 * --validation file @p val_cfg (validation_block(), with @p trg, which is
 * read first; none for ""). The training data are loaded first, with
 * LSCALE and ESHIFT, ESHIFT_ATOM or ESHIFT_DBATOM of @p train_ctx; then
 * the validation data, with LSCALE and the ESHIFT that the training data
 * resolved, given by element, and less the core of the CORE lines of
 * @p train_ctx; a run without training data takes LSCALE and
 * the given ESHIFT alone, an ESHIFT of values alone being one value for
 * each element of ATOM. Each set prints the lines of its own transforms,
 * the training set first. With neither block nothing is read. @p train_ctx
 * is the context the host is then built on: the models of its evaluations
 * read it, so a default that a read of it inserts (LSCALE 1) is a key line
 * of each potential the run writes, as in a potential of `tadah train`. */
inline mlip::fit::LoadedData load_nfp_data(core::Context& train_ctx,
                                           NFPTargets& trg,
                                           const std::string& val_cfg);

/* =========================================================================
 *  NFP_Host  -  stateless evaluation functor
 * ========================================================================= */
template<class ParamVec, class LammpsRunner>
class NFP_Host
{
    using Result = EvalResult<ParamVec>;
    using Queue  = moodycamel::BlockingConcurrentQueue<Result>;

public:
    /* A host of the training configuration @p master and the target file
     * @p trg, on the loaded data @p data (load_nfp_data() loads those of
     * `tadah hpo`): its sets read as training data, joined in their order,
     * are the training data, and its sets read as validation data, joined
     * in their order, the validation data; a dataset is numbered in that
     * order (PC_ERMSE (i)), one segment of StructureDB::dbidx each. Both
     * are held less the core of @p master (its CORE lines), subtracted from
     * each structure that does not hold the data less it already
     * (mlip::subtract_baseline), as the loaders subtract it. The
     * training data are the DBFILE datasets of @p master: their WDBFILE
     * values are its own. Without a training set the weights come from
     * FIXINDEX and FIXWEIGHT; without a validation set the loss has other
     * sources (validate_nfp_setup()). */
    NFP_Host(core::Context master,
        NFPTargets&   trg,
        mlip::fit::LoadedData data,
        HostPurpose purpose = HostPurpose::Run);

    double operator()(const ParamVec& p) const;      // thread-safe

    /** Analytical-gradient callback for GRAD_STRATEGY=ANALYTICAL/HYBRID.
     *
     *  Signature matches `AnalyticalGradFn<ParamVec>`:
     *    bool(const ParamVec& x, ParamVec& g, std::vector<int>& needs_fd)
     *
     *  Does not run a forward eval itself; it builds a
     *  param-ref table and consults the orchestrator
     *  (compute_dloss_dtheta). Until the per-theta analytical evaluation
     *  is wired, every index is reported in needs_fd, which
     *  HYBRID then handles via masked central differences.
     *
     *  ANALYTICAL strict mode is therefore a no-op for production
     *  configs (the GradientProvider raises a tailored diagnostic on
     *  the first call), and callers should prefer HYBRID until the
     *  registered descriptors widen.
     *
     *  Thread-safety: same guarantees as operator(); the returned
     *  std::function captures `this` by pointer. Lifetime is bounded
     *  by the surrounding adapter call. */
    bool analytical_gradient(const ParamVec& x, ParamVec& g,
                             std::vector<int>& needs_fd) const;

    /** Why the analytical gradient cannot be formed at the point this
     *  thread evaluated last: its trainer slot holds no fit of it -- "the
     *  candidate was rejected before training (<the gate's reject note>):
     *  it has no fit to differentiate", "its training did not complete
     *  ...", or no model of this host's evaluation at all -- or this
     *  thread's last analytical_gradient() could not form it there: "its
     *  analytical gradient could not be formed: <why>" (the normal
     *  equations of the fit not positive definite in the implicit-function
     *  solve, ...); "" otherwise. analytical_gradient() hands every
     *  parameter to finite differences at such a point; under
     *  GRAD_STRATEGY ANALYTICAL the GradientProvider reads this after the
     *  analytical pass, and the point has no usable gradient
     *  (gradient_provider.h). */
    std::string analytical_gradient_gap() const;

    /** One-shot log on the first analytical_gradient call: prints
     *  GRAD_STRATEGY, total theta count, analytical count, and
     *  FD-fallback count. Idempotent across calls (atomic_flag gate).
     *  Surfaces hints for the three different "all-FD" routes:
     *    - cache_miss:  no trainer of this host's evaluation at x in
     *                   the thread's slot (before its first evaluation,
     *                   after a rejected candidate; transient)
     *    - ift_failed:  the analytical helper could not form the
     *                   gradient at this point (journalled with why:
     *                   e.g. the IFT normal equations not positive
     *                   definite)
     *    - default:     orchestrator gate (STRESS/NORM/OALGO/LAMBDA/
     *                   MODEL[1]/use_srmse/PC_LAMMPS) rejected the run */
    void emit_grad_diagnostic(const std::vector<ParamRef>& prefs,
                              const std::vector<int>&      needs_fd,
                              bool                         cache_miss,
                              bool                         ift_failed = false) const;

    /* Test-only: reset the static comparator atomics, the evaluation
     * counter, the result writer and the stagnation watchdog to their
     * freshly-constructed values. Used by regression tests to simulate
     * process restart without spawning a new process. The per-eval writer
     * starts over too: rows an earlier host left queued or buffered are
     * dropped and the row cursor rewinds to eval 1, so the next host's rows
     * are written whatever ran before it in this process. */
    static void reset_globals_for_test();
    /** Reset only run-scoped best-comparator state while preserving the
     * monotonic evaluation counter/writer cursor. Used by fresh-run startup
     * and exposed for the embedded two-runs-in-one-process regression. */
    static void reset_best_state_for_fresh_run();
    /* Accessors of the best comparator and the process-wide evaluation
     * counter (test_nfp_host_e2e pins the fresh-run reset; run_nfp() hands
     * the counter to the journal, NFPLog::set_eval_base). */
    static double      current_best()       { return g_best_.load(); }
    static std::size_t current_best_iter()  { return g_best_iter_.load(); }
    static std::size_t current_last_best()  { return iter_at_last_best_.load(); }
    static std::size_t g_iter_value();
    /* Test-only: `hook`, unless nullptr (the default), is called on the
     * thread of every evaluation once operator() has given the evaluation
     * its number, and before the evaluation runs, with that number. A test
     * holds a search there until it has raised a signal, so the search
     * cannot end before the signal. reset_globals_for_test() removes it. */
    static void set_evaluation_hook_for_test(void (*hook)(std::size_t));
    /* Test-only: moves the clock by which the writer of the result files
     * times a missing evaluation `ms` ahead, so that a test need not wait
     * for its limit. reset_globals_for_test() sets it back. */
    static void advance_writer_clock_for_test(std::int64_t ms);

    /** Establish this run's output generation before the first evaluation.
     * HPO runs are not resumable: every run draws its identity
     * (NFPTargets::runIdentity, rank 0 draws it for every rank), which
     * every potential it publishes carries, and starts its comparator from
     * scratch, and its PC_LAMMPS --hotvar values from their declared
     * initial values or WARM's seeds (warmstart::reset_for_fresh_run), and
     * its record of evaluations (recorded()) starts empty. The evaluation
     * counter continues (reset_best_state_for_fresh_run). Nothing is
     * removed: a potential of an earlier run at the run's output names
     * stays until the run's first publication replaces it. MPI ranks
     * coordinate before any evaluation can publish. */
    void prepare_best_publication() const;
    /* The end of best-potential publication: removes the lock files of
     * the potential (rank 0) and of the rank-local mirror
     * (durable_best::remove_lock_file). drive_run() calls it after its
     * collective, which every rank has passed by then, so no rank publishes
     * any more, and before the trailer, whatever the run's ending. A lock
     * file that cannot be removed is a WARNING in the journal (on standard
     * error when the journal is not open): the run's result does not
     * depend on it. */
    void finish_best_publication() const noexcept;

    /** Why two evaluations of one point can give different losses in
     *  this run (NFPTargets::repeat_reuse_blocker), or "" when every
     *  evaluation is a function of its point: the NLopt and DLIB:BFGS
     *  adapters then answer a point a search asks for again from its
     *  earlier evaluation (repeat_points.h). */
    std::string repeat_reuse_blocker() const { return trg_.repeat_reuse_blocker(); }

    /** The run's evaluation of the point an evaluation of the REAL point
     *  @p asked would make -- @p asked after the snap onto the box that
     *  operator() applies -- when it gave a usable loss, or none (a point
     *  outside the OPTIM box is scored, not evaluated: box_penalty.h). operator() records every evaluation of the run with a
     *  usable loss, whichever backend asked for it; the record starts empty
     *  at every run (prepare_best_publication). NLopt and DLIB:BFGS answer a
     *  repeat from it when repeat_reuse_blocker() is "", and count one
     *  evaluated again otherwise (repeat_points.h). */
    std::optional<RecordedEval<ParamVec>> recorded(const ParamVec& asked) const;

    std::size_t train_size() const;   // number of training structures
    std::size_t val_size()   const;   // number of validation structures

    /** Read-only view of the training StructureDB. The pre-flight audit
     *  passes this to `run_preflight_from_db` for cheap dataset stats. */
    const mlip::StructureDB& train_stdb() const { return train_stdb_; }
    /** The elements of the training datasets as their files hold them, those
     *  of a structure that a filter dropped included (LoadedSet::elements);
     *  empty without training data. */
    const std::set<core::Element>& train_elements() const {
        return train_elements_;
    }
    /** Mutable view of the training StructureDB. compute_data_stats()
     *  may run NN-finder on it; the host has already done so but the
     *  call is idempotent. */
    mlip::StructureDB&       train_stdb_mut()   { return train_stdb_; }
    /** Read-only view of the validation StructureDB (empty without
     *  validation data), with its neighbour lists. */
    const mlip::StructureDB& val_stdb() const { return val_stdb_; }
    /** The training configuration the evaluations build their models
     *  from (each adds its candidate's values). */
    const core::Context&     master_context() const { return master_ctx_; }

    /** Report of the load-time transforms applied to the training data
     *  (the reports of its sets taken together: the counts of the filters
     *  added); empty without training data. */
    const mlip::LoadTransformReport& load_transform_report() const { return report_; }

    /** Report of the load-time transforms applied to the validation data,
     *  taken together as load_transform_report(): LSCALE and the resolved
     *  ESHIFT of the run, and the filters of the validation blocks
     *  themselves (EFILTER, FFILTER of the --validation file); the filters
     *  and ZERO_COM_FORCE of the training data do not act on them. */
    const mlip::LoadTransformReport& val_load_transform_report() const { return val_report_; }

    /** True when the EMBF0 journal records per-evaluation values: the model
     *  has a DM_REAM block and is linear in the raw descriptor. */
    bool embf0_diagnostic() const { return embf0_diag_; }

    /** Write every result still queued, in iteration order -- including
     *  results stranded behind an iteration that never arrived, with a
     *  journal warning (result_drain.h). Call once the optimiser has
     *  stopped; drive_run() does, however the run ends.
     *  retry_io=false: no backoff, only a permanent errno's one immediate
     *  re-attempt (after a best-potential persistence failure the storage is
     *  known to be failing). After a shutdown request the drain's retry
     *  budget is the 2 s stop grace either way. */
    void flush_remaining(bool retry_io = true) const;

    /** Whether an evaluation of this run on this rank produced a usable
     *  (feasible) loss. The first one always becomes the incumbent, so this
     *  is whether this rank published a best potential since
     *  prepare_best_publication(). drive_run() ends a run without one with
     *  status 1. */
    bool has_usable_loss() const
    {
        return g_best_iter_.load(std::memory_order_acquire) > 0;
    }

    /* ---------- top-K tracking (used by StagedPolicy) ------------------ */
    /** Enable a buffer that records the top-K (lowest loss) (loss, params)
     *  pairs across operator() calls, of the evaluations with a usable loss
     *  (loss_is_feasible: a failed evaluation is never a candidate, so the
     *  buffer holds fewer than k pairs while fewer usable ones exist).
     *  Capacity = k; older worse-loss
     *  entries are evicted, near-clones are deduped (see topk.h -- a
     *  clone agrees in loss AND normalised parameter distance). `widths` are the
     *  real-space OPTIM box widths used to normalise the parameter test;
     *  empty means loss-only dedup. Disabled by default (zero overhead). */
    static void set_track_topk(std::size_t k,
                               std::vector<double> widths = {});
    /** Snapshot the current top-K, sorted ascending by loss. */
    static std::vector<std::pair<double, ParamVec>> get_topk();
    /** Reset the top-K buffer (called at start of each staged-global run). */
    static void clear_topk();

    /* ---------- stagnation tracking (used by RestartPolicy) ------------ */
    /** Throw StagnationStop from operator() when (g_iter_ - iter_at_last_best)
     *  exceeds n, where iter_at_last_best resets on every new best.
     *  n = 0 disables (default). */
    static void set_stagnation_threshold(std::size_t n);
    static std::size_t get_stagnation_threshold();
    /** Reset the stagnation counter without changing the threshold. */
    static void reset_stagnation();
    /** Current stagnation count: g_iter_ - iter_at_last_best_, plus the
     *  reused repeats since (count_reused_repeat). */
    static std::size_t stagnation_count();
    /** A call a search answered from the run's record of an earlier
     *  evaluation @p e (repeat_points.h: its point, loss and run number):
     *  no evaluation and no new best. It stands for the evaluation it
     *  replaces twice: while a PRESTAGE exploration collects its top-K
     *  (set_track_topk), the point is a candidate, as an evaluated one is
     *  -- a RESTART round's exploration that asks for points of an earlier
     *  round would otherwise have fewer candidates, none when every call is
     *  answered -- and while a RESTART window is armed (and no probe phase
     *  runs) the call counts in the window as one evaluation without a new
     *  best, and throws StagnationStop when the window is spent, as the
     *  evaluation would have: a search that only asks for points the run
     *  has (LD_MMA held at a bound) makes no evaluation, and nothing else
     *  would end it or relaunch it. */
    static void count_reused_repeat(const RecordedEval<ParamVec>& e);

    /** Exception thrown by operator() to signal a stagnation-driven
     *  abort. The RestartPolicy catches and re-enters with a fresh init;
     *  every optimiser adapter lets it through, and MULTISTART / the
     *  PRESTAGE refinement end the start that stagnated. One type for every
     *  host (run_stop.h), so the evaluation pools can rank it against the
     *  other run-level stops. */
    using StagnationStop = ::tadah::solvers::StagnationStop;


private:

    /* ---------- immutable after construction --------------------------- */
    core::Context                master_ctx_;
    NFPTargets&                  trg_;
    HostPurpose                  purpose_;
    /* Stage 1b.1: per-script fan-out cost estimate (EWMA of create+run ms),
     * indexed by script index into trg_.LS. Drives longest-processing-time-
     * first (LPT) fan-out ordering so the slowest scripts dispatch first and
     * short ones backfill the freed threads. Steers dispatch ORDER only, never
     * a result value, so lock-free relaxed atomics with benign torn reads are
     * fine (same rationale as dloss_dtheta.h's theta_cost_cache). mutable: it
     * is updated from the const run_lammps. */
    mutable std::vector<std::atomic<double>> script_ewma_ms_;
    std::size_t                  n_val_datasets_ = 0;
    const OptimizerSpec &spec_;
    mlip::StructureDB            val_stdb_;
    mlip::StructureDB            train_stdb_;
    std::set<core::Element>      train_elements_;   // see train_elements()
    mlip::LoadTransformReport    report_;
    mlip::LoadTransformReport    val_report_;
    bool                         use_lammps_;
    /* No-training-DBFILE mode (no set of the data is read as training
     * data): weights are provisioned from FIXINDEX/FIXWEIGHT instead of the
     * per-eval LS fit. */
    bool                         has_train_data_ = true;
    /* FIXINDEX covers every model weight (a coefficient-search
     * workload): the LS solve is vacuous, so the per-eval train stage
     * provisions the weights directly and skips the design-matrix
     * build -- except for a non-linear M_KRR kernel, whose basis the fit
     * draws. Computed once in the ctor. */
    bool                         all_weights_fixed_ = false;
    /* EMBF0 journal: a DM_REAM model linear in the raw descriptor
     * (BF_Linear / Kern_Linear; NORM irrelevant), so sum_m w_m g_m(0) of the
     * trained weights is the raw F(0). Computed once in the ctor; false ->
     * no per-evaluation work at all. */
    bool                         embf0_diag_ = false;
    /* A set of the data is read as validation data. --validation is
     * optional when the loss has other sources (PC_OBSERVABLE / PC_LAMMPS);
     * validated in validate_nfp_setup(). */
    bool                         has_validation_ = true;
    /* The validation datasets the energy metrics (PC_EMAE, PC_ERMSE,
     * PC_ErRMSE, PC_ERSQ) measure: a dataset without an energy (every
     * structure with eweight 0) is not; PC_ERMSE keeps the same in
     * trg_.ermse_targets. Empty: every dataset. */
    std::vector<bool>            val_measured_energy_;
    /* The notes of the fits of the run said in the journal, each kind
     * once per run (first_fit_note): an evidence approximation stopped at
     * its iteration limit, and one refused (EvidenceApproximationError). */
    mutable std::mutex               fit_notes_mtx_;
    mutable std::vector<std::string> fit_notes_said_;
    /* True the first time @p kind is noted in this run. */
    bool first_fit_note(const std::string& kind) const;
    std::shared_ptr<MetricSkipTracker> metric_skip_tracker_ = std::make_shared<MetricSkipTracker>();
    /* Knot-family channels (D2_Knot5 / DM_REAM knot bcode) and support
     * channels (D2_Blip5 under Cut_Dummy): RCUT2B/RCUTMB are DERIVED from
     * the largest knot or support end — re-derived on every evaluation in
     * update_context (which is const, hence flags precomputed here) and
     * folded into the one-time NN cutoff via detail::nn_safe_rcutmax. */
    bool                         knot2b_ = false;
    bool                         knotmb_ = false;
    /* Per-candidate bump-support gate (BUMPGATE CANDIDATE): the bumps
     * whose OPTIM box can violate c + w/eta <= RCUT on a hard Cut_Dummy
     * channel. Empty -- the common case, and always under BUMPGATE
     * STRICT -- means no per-eval check. Built once in the ctor. */
    std::vector<detail::BumpGateChannel> bump_gate_;
    /* DM_REAM density (a bare DM_REAM many-body term; rho_gates.h): the
     * RHOGATE / RHOBARGATE tables, checked right after update_context and
     * before training, and the settings of the density summary recorded at
     * each new best. nullopt -- no bare DM_REAM -- means no per-eval work.
     * Built once in the ctor; operator() only reads it. */
    std::optional<detail::DensityGates> density_;
    mlip::NNFinder               nnf_;
    /* Cutoff of the one-time neighbour lists of train_stdb_ / val_stdb_
     * (detail::nn_safe_rcutmax: the stated RCUTMAX, the OPTIM RCUT2B /
     * RCUTMB box tops and, for knot channels, the CGRID box tops): every
     * candidate inside the OPTIM box reads pairs within it, and a point
     * outside the box is not evaluated (box_penalty.h). A model cutoff
     * beyond it is an internal error (operator()). */
    double                       nn_list_cutoff_ = 0.0;

    /* ---------- data for pot header writer ----------------------------- */
    /* The DBFILE lines of the validation datasets, in their order. */
    core::Context                val_ctx_;
    std::vector<std::string>     param_labels_;

    /* The run's usable evaluations by the point evaluated (recorded();
     * filled by operator(), cleared by prepare_best_publication). */
    mutable RunRecord<ParamVec>  run_record_;

    /* ---------- helpers (pure) ----------------------------------------- */
    void update_context(core::Context&, const ParamVec&) const;
    /** @p p snapped onto the box, as snap_onto_box, without its count:
     *  @p p itself when nothing is snapped, else @p buf. */
    const ParamVec& snapped_onto_box(const ParamVec& p, ParamVec& buf) const;
    /** @p p with each coordinate proposed outside its OPTIM box within
     *  rounding (SearchSpace::snapped_onto_box) moved onto the bound: @p p
     *  itself when there is none, else @p buf. Counts such an evaluation
     *  in NFPLog (record_snap), with no warning: NLopt's own arithmetic
     *  rounds a point on a bound past it under OPTIM_SCALE NONE. Before the
     *  out-of-box rule (box_penalty.h).
     *  Never throws. */
    const ParamVec& snap_onto_box(const ParamVec& p, ParamVec& buf) const;
    /** Journals point @p iter, the REAL point @p p outside its OPTIM box
     *  as @p o describes, scored @p score, the @p k-th such point of the
     *  run (NFPLog::record_out_of_box_point): a WARNING at the first (on
     *  stderr too), INFO lines for the next ones rate-limited as the gate
     *  rejects' (the first 5, then powers of two). Finite differences keep
     *  to the box (fd_stencil.h), ASA's probes too (asa_probe_box_error,
     *  TADAH-PATCH 8), and a point within rounding of a bound was snapped
     *  onto it, so an optimiser that ignores the bounds
     *  (OptimizerCaps::ignores_bounds) proposed it.
     *  Never throws. */
    void note_out_of_box(const ParamVec& p, const OutOfBox& o, double score,
                         std::size_t iter, std::size_t k) const;
    void fill_validation(Result&, const mlip::Analytics&)  const;
    void run_lammps     (Result&) const;

    /** Format the current parameter vector as "KEY=val KEY=val ..."
     *  Used in NaN-clamping log messages. */
    std::string format_params_str(const ParamVec& p) const;

    /** Legacy one-line bound hint for the NaN-clamp log path (compares in
     *  INTERNAL space). The generic audit is bound_occ_ / bound_audit.h. */
    std::string bound_hints(const ParamVec& p) const;
    void fit_loss(Result&) const;
    void sims_loss(Result&) const;
    /* The eval's loss from its terms so far; fit_loss, obs_loss and
     * sims_loss each end with it, so one that averages again after
     * another cannot turn the other's failure into a usable loss: the mean
     * of r.loss_sum over r.loss_count, a non-finite mean (a NaN clamp,
     * r.was_nan_clamped) or one above FAIL_SCORE clipped to FAIL_SCORE; an
     * eval with a failed simulation (r.sims_failed) or a failed term
     * (r.terms_failed) scores FAIL_SCORE whatever that mean, and is no NaN
     * clamp (r.was_nan_clamped cleared: the mean of its failure substitutes
     * can overflow); under FAILSCORE_GRADING a classified failure
     * (r.fail.band != 0) scores the graded loss. */
    void assemble_loss(Result&) const;
    /** Render and synchronously publish this completed candidate to the
     * canonical cross-rank best file and this rank's local best file. On
     * failure it trips durable_latch_, records the candidate as unsaved,
     * journals the failure, sets `journalled` and throws
     * durable_best::Error. */
    void persist_durable_best(const Result&, bool& journalled) const;
    /* The lines of the balance table of the fit the thread's trainer @p host
     * holds (mlip::fit_balance_lines of host.model->fit_balance(), one
     * O(n p^2) pass), or of none: a run without training data, or whose
     * FIXINDEX pins every coefficient, fits none. */
    std::vector<std::string> balance_of_fit(const mlip::Trainer& host) const;
    static void note_failed_publication(const Result&, const durable_best::Error&,
                                        std::optional<std::size_t> failed_before);
    /* Retry policy of every durable_best call: durable_best::default_backoff()
     * (30 s, abandoned on a shutdown request), each retried failure logged
     * as a WARNING and counted (record_io_retry_*). Built in the ctor. */
    durable_best::Options        dbopts_;
    /* The canonical publication once durable_latch_ is tripped: dbopts_
     * with no_backoff (a single attempt; only a rename reporting ENOENT
     * gets one immediate re-attempt). */
    durable_best::Options        dbopts_latched_;
    /* The non-fatal rank-local mirror (MPI multi-rank runs): a 1 s budget,
     * and none at all (single attempt) once a mirror publication has failed
     * until one succeeds again (mirror_degraded_, guarded by best_mtx_), so a
     * failing mirror cannot stall every new best by the full 30 s. */
    durable_best::Options        dbopts_mirror_;
    durable_best::Options        dbopts_mirror_single_;
    mutable bool                 mirror_degraded_ = false;
    /* An evaluation, ready for its commit (commit_evaluation): its result
     * and what the commit records besides, taken while it ran on its own
     * thread. */
    struct Completed {
        Result      r;
        /* The census of its loss (NFPLog::record_eval) and its time. */
        EvalLoss    kind    = EvalLoss::Failed;
        double      wall_ms = 0.0;
        /* A loss the evaluation computed: it may become the new best and
         * the run's record of its point, and is a PRESTAGE candidate. A
         * point outside the box, a candidate a gate or its fit refused, and
         * an evaluation that threw are none. */
        bool        computed = false;
        /* It counts in the RESTART window when that window can close at
         * it (an evaluation that threw does not close it). */
        bool        check_stagnation = true;
        /* probe::active() while it ran: a probe evaluation does not count
         * in the RESTART window. */
        bool        probe = false;
        /* The journal's counts: its failure band, the gate that refused
         * it, the fan-out of its PC_LAMMPS scripts. */
        bool        record_band = false;
        std::optional<GateKind> gate;
        bool        record_fanout = false;
        /* What a new best records that only the evaluation's thread has
         * (its trainer, its candidate context), taken when its loss may
         * make it the new best: the raw F(0) of the EMBF0 journal, the
         * density summary and the tables of pair_style tadah. */
        double      embf0_best = std::numeric_limits<double>::quiet_NaN();
        std::optional<detail::DensitySummary> density;
        std::optional<detail::CollapseSummary> collapse;
        /* The --skip-rel lowest values an evaluation of a batch found,
         * which the batch records after its last evaluation has ended
         * (finish_evaluation, MetricSkipTracker::note_best). */
        std::vector<std::pair<std::string, double>> skip_best;
        /* The slot its journal lines name (NFPLog::set_eval_slot). */
        NFPLog::EvalContext tag;
        /* Outside a batch: its new-best decision, counted while it ran,
         * before the balance table of its fit (detail::BestDecision). */
        std::unique_ptr<detail::BestDecision> decision;
    };
    /* Commits @p c: the new-best decision (best_pot.tadah, the stage2_best_*
     * rows, the HOT snapshot, the incumbent), the run's record of its
     * point, the PRESTAGE candidates, its rows (submit_result), its
     * journal lines (census, BEST) and the
     * RESTART window, whose StagnationStop it throws last; a failure to
     * save best_pot.tadah (durable_best::Error) is thrown once the rest is
     * committed. */
    void commit_evaluation(Completed&& c) const;
    /* Commits @p c now, outside a batch, or parks its commit with
     * @p batch, which commits it once every lower-numbered evaluation of
     * the batch has ended, and records its --skip-rel lowest values after
     * the batch (eval_batch.h). Returns its loss. */
    double finish_evaluation(Completed&& c, EvalBatch* batch) const;
    /* The evaluation numbers a batch reserves (g_iter_). */
    struct BatchNumbers;
    static BatchNumbers batch_numbers_;

    /* PC_OBSERVABLE loss aggregation: evaluates every entry of
     * trg_.observables at the current trained model, populates
     * r.v_obs_value / r.v_obs_loss, and folds the per-observable loss
     * into r.loss_sum / r.loss_count. A term that cannot be computed (a
     * diverging relax, a value or loss that is not finite) is FAIL_SCORE
     * and fails the eval (r.terms_failed; under FAILSCORE_GRADING band B,
     * measured by the failed fraction of the observables), so it does not
     * crash the eval nor average into a usable loss. Ends with
     * assemble_loss. No-op when trg_.observables is empty. */
    void obs_loss(Result&) const;

    /* ---------- global mutable state ----------------------------------- */
    static std::atomic_size_t   g_iter_;
    /* See set_evaluation_hook_for_test(). */
    static std::atomic<void (*)(std::size_t)> evaluation_hook_for_test_;
    /* See advance_writer_clock_for_test(). */
    static std::atomic<std::int64_t> writer_clock_offset_ms_for_test_;
    static std::atomic_size_t   g_best_iter_;
    static std::atomic<double>  g_best_;
    /* Serializes the complete loss/rank/slot/eval comparison and synchronous
     * publication. The atomics remain for cheap observers; this mutex makes
     * exact-loss ties deterministic within one process. */
    static std::mutex                       best_mtx_;
    /* New-best decisions started / done (the would-fire stagnation check
     * waits for those in progress; stagnation_stop.h). */
    static detail::BestPublications         best_pubs_;
    /* Tripped by the first canonical best-potential publication that fails
     * for good; every later candidate of the run then gets a single attempt
     * without backoff (dbopts_latched_, durable_best::FailLatch). The
     * non-fatal rank-local mirror never trips it. Guarded by best_mtx_;
     * reset by prepare_best_publication() (every run) and
     * reset_globals_for_test(). */
    static durable_best::FailLatch          durable_latch_;
public:
    /** The lock-free pre-check of the new-best decision: false when `loss`
     *  cannot become the best against a best-so-far snapshot `cur_best`
     *  (loss above it, or NaN), so the evaluation skips best_mtx_. Exact
     *  because g_best_ only decreases while evaluations run. */
    static constexpr bool may_become_best(double loss, double cur_best) noexcept
    {
        return loss <= cur_best;
    }
private:
    /* Bound-occupancy audit of the running best (bound_audit.h); armed
     * from trg.space() at construction, updated on the new-best path
     * under its own mutex, reported by NFPLog. */
    static BoundOccupancy                   bound_occ_;
    static std::mutex                       bound_occ_mtx_;
    static std::optional<durable_best::Key> g_best_key_;

    /* Top-K tracking -- gated. Pays mutex cost only when track_topk_capacity_ > 0. */
    static std::mutex                                            topk_mtx_;
    static std::size_t                                           topk_capacity_;
    static std::vector<std::pair<double, ParamVec>>              topk_buf_;
    static std::vector<double>                                   topk_widths_;

    /* Stagnation tracking -- gated. iter at which the most recent best was
     * recorded; stagnation = g_iter_ - iter_at_last_best_. */
    static std::atomic_size_t   iter_at_last_best_;
    static std::atomic_size_t   stagnation_threshold_;
    /* Reused repeats since the last new best (count_reused_repeat), which
     * the window counts with the evaluations; reset with
     * iter_at_last_best_. */
    static std::atomic_size_t   reused_since_best_;

    /* Once-per-event gate for the StagnationStop diagnostic. Every
     * evaluation committed after the threshold is crossed but before the
     * policy resets iter_at_last_best_ throws StagnationStop in turn (the
     * later evaluations of a batch, eval_batch.h; DLIB:GFS's concurrent
     * evaluations). Set on the first
     * throw within an event window, cleared by reset_stagnation() (which
     * the surrounding policy calls when starting a new stage). */
    static std::atomic_bool     stagnation_warned_;

    /* opportunistic single-writer --------------------------------------- */
    static Queue                                   g_q_;          // MPMC queue
    static std::atomic_flag                        writer_token_; // cleared = free
    static std::mutex                              io_mtx_;       // protects FILEs
    static std::map<std::size_t,Result>            io_buf_;       // re-order
    static std::atomic<std::size_t>                next_flush_;   // next iter
    /* The time (steady_clock, ms) at which a drain first found that the
     * result `next_flush_` is missing while later ones wait in io_buf_; 0:
     * none is missing. After a limit (result_wait_limit_ms) the writer
     * passes over the missing evaluation (drain_ready_results,
     * result_drain.h). */
    static std::atomic<std::int64_t>               next_flush_stuck_since_ms_;
    /* The eight per-eval logs, opened lazily by the first drain after the
     * ctor wrote their headers (reset there and in reset_globals_for_test so
     * the offsets follow the current run's files). Both drains stage rows
     * and commit once per drain with io::BackoffPolicy::writer(), one budget
     * shared by the whole drain; a batch that still fails is dropped whole
     * and reported. Guarded by io_mtx_. */
    struct WriterFiles;
    static std::unique_ptr<WriterFiles>            writer_files_;
    static WriterFiles& writer_files(const NFPTargets& trg);     // io_mtx_ held
    static void reset_writer_files();                            // takes io_mtx_
    static void commit_writer_files(WriterFiles& wf);            // io_mtx_ held
    /* Archive (DUMP/BDUMP) writer: whole file or nothing, retried. */
    static void write_archive(WriterFiles& wf, const std::string& path,
                              const std::string& bytes);             // io_mtx_ held
    /* One result's rows of the per-eval and best logs (OUTPUT, BOUTPUT),
     * staged in `wf`, and its BDUMP and DUMP archives: the writer of every
     * drain -- a full queue, the drain after a passed-over gap and that at
     * the end of the run -- so they write the same files. A point outside
     * the OPTIM box gets no DUMP archive: it is not trained, and no
     * potential outside the box is written (box_penalty.h). */
    static void write_result(WriterFiles& wf, const Result& e,
                             const NFPTargets& trg, std::size_t n_val,
                             std::size_t cw, int prec);              // io_mtx_ held
    static void submit_result(Result&&, const NFPTargets& trg_,
                              const core::Context& master_ctx,
                              const core::Context& val_ctx,
                              const mlip::StructureDB& train_stdb,
                              const mlip::StructureDB& val_stdb,
                              const std::vector<std::string>& param_labels,
                              const mlip::LoadTransformReport& report,
                              std::size_t n_val, std::size_t cw, int prec);

    /* per thread MLIP workspace ----------------------------------------- */
    static thread_local tadah::mlip::memory::MLIPWorkspaceManager tls_ws_;

    /* The bump-gate reject path returns BEFORE training, breaking the
     * "operator()(x) ran immediately before us at the same x" contract
     * analytical_gradient() reads the trainer slot under. Set on reject,
     * cleared after every successful train; while set, gradients fall
     * back to all-FD instead of reading a stale cache. */
    static thread_local bool tls_trainer_theta_stale_;
    /* Why the trainer slot holds no fit of this thread's latest evaluation
     * while tls_trainer_theta_stale_ is set: the reject note of a candidate
     * the bump-support or a density gate rejected before training, or that
     * its training did not complete (analytical_gradient_gap). */
    static thread_local std::string tls_untrained_why_;
    /* Why this thread's latest analytical_gradient() could not form the
     * gradient at the point its trainer slot holds ("" when it did, or when
     * it did not run there): cleared at every pass and when an evaluation
     * starts (analytical_gradient_gap). */
    static thread_local std::string tls_analytical_failure_why_;

    /* per-thread trainer slot -------------------------------------------
     * The Trainer of this thread's latest evaluation: every evaluation
     * builds a Trainer from its own candidate context (master_ctx_ plus the
     * candidate) and trains it, replacing the slot's. The slot is kept for
     * what reads the evaluation afterwards on the same thread
     * (analytical_gradient, obs_loss, tls_trainer_for_test). `host` is the
     * generation_ of the NFP_Host whose evaluation built it: a slot of
     * another host (an earlier run on this thread, e.g. an earlier
     * run_nfp() of a program) is never read as this host's. */
    struct TrainerDeleter {
        void operator()(mlip::Trainer* p) const noexcept { if (p) p->~Trainer(); }
    };
    struct TrainerCache {
        alignas(mlip::Trainer) unsigned char             buf[sizeof(mlip::Trainer)];
        std::unique_ptr<mlip::Trainer, TrainerDeleter>   trainer;
        std::uint64_t                                    host = 0;
    };
    static thread_local TrainerCache tls_trainer_cache_;
    /* A number no other NFP_Host of the process has (from 1, increasing):
     * it stamps the trainer slot of this host's evaluations. */
    const std::uint64_t generation_ = detail::next_host_generation();
    /* True when this thread's trainer slot holds a trainer of this host. */
    bool slot_is_mine() const {
        return tls_trainer_cache_.trainer && tls_trainer_cache_.host == generation_;
    }
    /* See last_validation_switches_for_test(). */
    static thread_local std::optional<detail::FitSwitches>
        tls_last_validation_switches_;

public:
    /** Test hook: expose the Trainer of this thread's latest evaluation (of
     *  any host) so e2e tests can inspect the trained/provisioned model
     *  after an operator() call. nullptr before the first evaluation on
     *  this thread. */
    static const mlip::Trainer* tls_trainer_for_test() {
        return tls_trainer_cache_.trainer.get();
    }
    /* The FORCE/STRESS the most recent validation prediction on this thread
     * used (detail::validation_switches()), or nullopt before any. For
     * tests: no output shows what validation predicted when no metric
     * reads it. */
    static std::optional<detail::FitSwitches> last_validation_switches_for_test() {
        return tls_last_validation_switches_;
    }
private:

    /* formatting -- fixed geometry */
    static constexpr std::size_t iter_cw_   = 12;  // #ITERATION(10) + 2; holds up to 10^6
    /* The first column of a stage2_best_* file, #IMPROVEMENT(12) + 2: the best's
     * number among the run's bests, before EVAL (its evaluation, iter_cw_
     * wide), which the other files head #ITERATION. */
    static constexpr std::size_t improve_cw_ = 14;
    static constexpr std::size_t ittime_cw_ = 12;  // IT-TIME/ms(10)  + 2
    // Replica/slot column (Result::chain_id). "SLOT"(4) + 2, wide
    // enough for any REPLICAS a shared-memory pool can drive.
    static constexpr std::size_t slot_cw_   = 6;

    /* formatting -- derived from outputDigits (set in constructor) */
    int          prec_;           // digits after decimal in scientific notation
    std::size_t  cw_;             // column_width(prec_) (column_titles.h), widened to metric_column_width()
    std::size_t  max_title_len_;  // column_title_budget(prec_): L(VAR) always >=1 space gap; same truncation as VAR

    /* The width of a value column that holds every title of the run's
     * metrics (L(SRMSE_GPA)[avg], ERMSE[12], TOTAL_LOSS/N, ...) with a
     * blank before it, never below column_width(prec_). Known once the
     * validation datasets are (n_val_datasets_). */
    std::size_t metric_column_width() const;

    /* line printers ------------------------------------ */
    /* `best`: the header of a stage2_best_* file, whose first columns are
     * #IMPROVEMENT and EVAL (write_row_head). */
    void init_loss   (const std::string& fn, bool best = false) const;
    void init_outvar (const std::string& fn, bool best = false) const;
    void init_params (const std::string& fn, bool best = false) const;
    void init_stats  (const std::string& fn, bool best = false) const;
    /* The first column(s) of a row: the evaluation number `it`, or for a
     * stage2_best_* file (`best`) the improvement number `it` and the evaluation
     * of that best (e.iter); and of a header (`header`), their titles. */
    static void write_row_head(std::ostream& f, std::size_t it,
                               const Result& e, bool best);
    static void write_header_head(std::ostream& f, bool best);
    /* False when no per-structure metric is active (a run with no
     * training/validation DB), in which case stage2_stats.tadah has no columns
     * beyond #ITERATION and its rows are suppressed. */
    bool stats_have_columns() const;

    /* Rows with their header's columns (n_val: validation datasets, the
     * per-dataset columns of each metric); a cell the evaluation did not
     * compute is NaN (see the definitions). */
    static void print_loss_line  (std::ostream&, size_t it, const Result&,
                                  const NFPTargets&, std::size_t n_val,
                                  std::size_t cw, int prec, bool best = false);
    static void print_outvar_line(std::ostream&, size_t it, const Result&,
                                  const NFPTargets&, std::size_t cw, int prec,
                                  bool best = false);
    static void print_params_line(std::ostream&, size_t it, const Result&,
                                  std::size_t cw, int prec, bool best = false);
    static void print_stats_line (std::ostream&, size_t it, const Result&,
                                  const NFPTargets&, std::size_t n_val,
                                  std::size_t cw, int prec, bool best = false);

};

/* =======================================================================*/
}   // namespace tadah::solvers

#include "nfp_host_impl.hpp"
#endif
