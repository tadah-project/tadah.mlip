// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_NFP_TARGETS_H
#define TADAH_SOLVERS_NFP_TARGETS_H

#include "tadah/core/config_tree.h"
#include "tadah/core/context.h"
#include "tadah/core/number_format.h"
#include "tadah/core/utils.h"
#include <tadah/solvers/solvers_mpi.h>
#include <tadah/solvers/lammps_sim.h>
#include <tadah/solvers/observables/observable.h>
#include <tadah/solvers/optimizer_spec.h>
#include <tadah/solvers/validation_metric.h>
#include <tadah/models/descriptors/d_mjoin.h>
#include <tadah/models/descriptors/dm/rhoform.h>
#include <tadah/mlip/nfptarget_optim.h>
#include <tadah/mlip/training_record.h>

#include <memory>
#include <vector>
#include <string>
#include <unordered_map>
#include <limits>
#include <iostream>
#include <optional>
#include <sstream>
#include <filesystem>

namespace tadah {
namespace solvers {

/* RHOGATE <tol> [R_LO <r>] [NPTS <n>] [SEED ERROR|WARN] -- the rho(r) sign
 * gate of a bare DM_REAM many-body term (RHOFORM SIGNED only; rho_gates.h).
 * A candidate whose rho_raw(r) on [R_LO, RCUTMB] (default window
 * [0.15 RCUTMB, RCUTMB]) has rho_min < -tol * rho_max is rejected before
 * training as a graded band-D failure. SEED: what a failing CONFIG/WARM
 * seed does at startup (ERROR, the default, stops the run; WARN evaluates
 * it as a rejected start). */
struct RhoGateSpec {
    double                tol = 0.0;     // finite, >= 0
    std::optional<double> r_lo;          // R_LO: finite, >= 0
    std::size_t           npts = 20001;  // 2 <= NPTS <= 1e7
    bool                  seed_warn = false;
    /* The line of the target file and its text (0 and "" for a spec made
     * without a file): the startup refusals of the gate name it. */
    std::size_t           line = 0;
    std::string           line_text;
};

/* RHOBARGATE <lattice> <a0> <f_lo> <f_hi> [NPTS <n>] [SEED ERROR|WARN] --
 * the lattice rhobar(a) gate (any RHOFORM; rho_gates.h): the monatomic
 * lattice density rhobar(a) = sum_s m_s rho_raw(d_s a) must decrease
 * strictly on a in [f_lo a0, f_hi a0] (NPTS points, numpy.linspace order);
 * a candidate with a rise is rejected before training as a graded band-D
 * failure. hcp takes the ideal c/a; a0 is its in-plane constant. */
struct RhoBarGateSpec {
    std::string lattice;                 // "bcc" | "fcc" | "hcp" (lower case)
    double      a0 = 0.0;                // finite, > 0
    double      f_lo = 0.0, f_hi = 0.0;  // finite, 0 < f_lo < f_hi
    std::size_t npts = 1001;             // 3 <= NPTS <= 1e7
    bool        seed_warn = false;
    /* The line of the target file and its text (0 and "" for a spec made
     * without a file): the startup refusals of the gate name it. */
    std::size_t line = 0;
    std::string line_text;
};

/* What the targets are read for.
 *   Run    a run: a seed the run draws once, for an INIT block or an
 *          optimiser without SEED, is named on standard output and in the
 *          journal with the SEED line that draws the same numbers again.
 *   Check  the startup checks of `tadah hpo --check`, which no run follows:
 *          the seeds are drawn as for a run, so the chains resolve as a
 *          run's do, but the lines only say that a run draws a seed and
 *          names it, without a number, which the next run would not draw
 *          again. */
enum class TargetsPurpose { Run, Check };

/* The stage input: what the targets of a stage of a nested fit read
 * (NFPTargets), the node of the stage in a tree of nodes whose lines carry
 * their origin (core::ConfigNode). Its lines and the blocks in it are read
 * in the order of their first physical lines (LineOrigin::first), as the
 * reader of a tree holds them for the lines of one file; a block is read as
 * the lines it was read from: the line of its name alone, its lines and
 * blocks, and the line of END and its name, each at its origin
 * (ConfigNode::origin, ConfigNode::end).
 *
 * The lines may come from several files. The refusal of the line being
 * read names it by its own origin: its number in its file (the last
 * physical line of a continued one), the file and the CONFIG lines that
 * include it. A line named after it was read, by a check at the end of its
 * block, at the end of the lines or after the parse, is named by its number
 * and the file of the stage: the file of the node (origin.file, which the
 * CONFIG lines of origin.included_by include), which a block of one file
 * shares with its lines; a message that names another line names it by its
 * number in its file.
 *
 * tadah hpo gives its target file (target_file()): the targets read it
 * where they read their lines, so the checks of the configuration before
 * them refuse it first, into the stage of its lines. The stage of the
 * lines of a target file with their origin (mlip::TargetLines: the logical
 * lines of the lexer of the configuration) is a node of no line of its own
 * in their file (origin.first 0) that holds them. */
struct StageInput {
    /* The stage of the node `stage`. */
    StageInput(core::ConfigNode stage) : node(std::move(stage)) {}
    /* The stage of the lines `lines`: a node in their file, which the
     * CONFIG lines lines.included_by include, that holds them. */
    StageInput(const mlip::TargetLines& lines);
    /* The stage of the target file `path`, as --hpotarget gives it, which
     * the targets read into the stage of its lines (mlip::
     * read_target_lines); a file that cannot be opened is refused there. */
    static StageInput target_file(std::string path);

    /* The node of the stage; none for a target file the targets read. */
    std::optional<core::ConfigNode> node;
    /* The path of that target file. */
    std::string file;
    /* The stage of a FITMODE block (its FIT lines lowered to the keys of
     * the stage): the refusals of a FIT line name the lines of the block. */
    bool fitmode = false;

private:
    StageInput() = default;
};

class ParsedTarget;
namespace testing {
std::string describe_parse(const ParsedTarget& targets);
}
namespace nfptarget {
class Parser;
}
namespace nfptarget_registry {
struct Handlers;
}

/* What the parse of a target file sets: the settings of its lines, read
 * against the training configuration `context` (whose blueprint defaults
 * the keys the parse reads get, and whose values the OPTIM lines search).
 * NFPTargets is the targets of a run: it reads its target file into its
 * ParsedTarget with the registry-driven parser (src/nfptarget_parser.cpp
 * and its handlers) and derives the rest. */
class ParsedTarget {
    /* The canonical text of what the parse set, for the tests
     * (nfp_targets_testing.h): it reads the private settings too. */
    friend std::string testing::describe_parse(const ParsedTarget& targets);
    /* The registry-driven parser and its handlers set these settings. */
    friend class nfptarget::Parser;
    friend struct nfptarget_registry::Handlers;

public:
    /* A line of the target file: its number (0: none) and its text. */
    struct ArchiveLine { std::size_t number = 0; std::string text; };

protected:
    struct Opti {
        std::vector<bool> opt;
        /* The line of the OPTIM line that selected each token (0: none),
         * so a second line selecting it names the first, and its text, so
         * a startup refusal of the token shows it (config_line_error). */
        std::vector<std::size_t> line;
        std::vector<std::string> line_text;
        std::vector<std::string> config;
        std::vector<double> lowbound;
        std::vector<double> highbound;
        /* Per-token shape tag from the OPTIM line ([LIN | LOG | ASINH c]);
         * default LIN. Consumed when the SearchSpace is built. */
        std::vector<DimTransform> scale;
        /* Whether the OPTIM line wrote the shape tag (LIN too): LOG_HP
         * leaves a tagged box as written (DimSpec::tagged). */
        std::vector<bool> tagged;
        /* How each box was obtained (explicit bounds or an AUTO rule). */
        std::vector<BoxOrigin> origin;
        /* The label of each token that a FIT line of a FITMODE block names
         * by the path of a DATA block, as the line writes it: the priority
         * n of the block ID, ID.WDBFILE[n] (process_optim_config); empty:
         * the label of the key (build_search_space). */
        std::vector<std::string> fit_label;

        void resize(size_t s);
    };
    /* Throws when the run cannot create the archive directory @p dir of
     * the line @p key (DUMP, BDUMP) or write into it, and creates nothing.
     * The path is taken where the operating system puts it (every symbolic
     * link followed, '..' taken from the directory reached; one the system
     * cannot resolve is refused): one that exists must be a directory the
     * run can write into; one that does not must not be a symbolic link
     * itself (mkdir does not follow it), and must be in a directory that
     * exists and the run can write into, or in @p created_first (resolved
     * likewise; empty: none), the other archive line's directory, which
     * the run creates first and which the path is resolved through as a
     * directory that exists ("archive/." is that directory, "archive/./
     * best" a directory in it); the run creates the last directory of the
     * path only. */
    static void check_archive_directory(const std::string& key,
                                        const std::string& dir,
                                        const std::filesystem::path& created_first);
    /* The DUMP and BDUMP directories, checked together once the target
     * file is read (check_archive_directory), in the order of their lines,
     * each error at its line: one inside the other's new directory is
     * accepted, whatever the order of the lines. */
    void check_archive_directories() const;
    /* The line of the last DUMP and BDUMP line (number 0: none), for the
     * errors of check_archive_directories(). */
    ArchiveLine dumpPotLine, dumpBestPotLine;
    /* One OPTIM line (on line @p nline of the file), or with @p fit a FIT
     * line, which reads as an OPTIM line (mlip::OptimReader::read). The
     * key is upper-cased: OPTIM keys are case-insensitive, as
     * configuration keys are. */
    void process_optim_config(std::istringstream& iss, std::size_t nline,
                              const std::string& line_text,
                              bool fit = false,
                              const std::string& written = std::string());
    /* The stage is that of a FITMODE block (StageInput::fitmode). */
    bool fitmode_stage = false;
    core::Context &context;
    /* What the OPTIM lines read besides `context` (mlip::prepare_optim_seed:
     * the values of a -c potential its descriptors do not read, left out of
     * `context` for the run, and the density form), and the reader of the
     * OPTIM lines of the file, which keeps the line that selects each value. */
    mlip::OptimSeed optim_seed_;
    std::optional<mlip::OptimReader> optim_reader_;
    /* OPTIM_SCALE (root key): AUTO by default -- every OPTIM dimension is
     * mapped to the unit box; NONE is the legacy escape hatch (raw units,
     * ln for LOG dims). LOG_HP lands on spec.log_threshold. */
    ScalePolicy    scale_policy_{std::nullopt, /*normalise=*/true};
    bool           scale_policy_set_ = false;

    /* A target of the configuration `c` (the reference it keeps), with
     * nothing read: the parse reads its file into it. */
    explicit ParsedTarget(core::Context& c);
    /* The reader of the OPTIM lines on `context`: the values of a -c
     * potential its descriptors do not read left out of it, and the density
     * form (mlip::prepare_optim_seed), which the OPTIM lines read. Before
     * the parse. */
    void prepare_optim_reader();

public:
    /* The file of the stage read (StageInput): the target file, as
     * --hpotarget gives it, or the file of the node of the stage, and the
     * CONFIG lines that include it, as core::included_by_text() names them
     * (empty for a file of its own): the refusals of its lines after they
     * were read name both (config_line_error, as the parse frames its
     * own). */
    std::string target_file;
    std::string target_included_by;
    /* The file names its optimiser in a SOLVER block, not an OPTIMIZER
     * block: the messages of startup name the lines it takes there. */
    bool solver_block = false;
    /* The file holds its objective settings in an OBJECTIVE block. */
    bool objective_block = false;
    std::map<std::string, Opti> optimap;  // used by NFP_Host
    std::vector<LammpsSim> LS;

    /* The OPTIM keys that arm the density gates (RHOGATE, RHOBARGATE):
     * AMPGRIDMB, CGRIDMB, SGRIDMB, RCUTMB, the dimensions that change
     * rho_raw or the window. A gate without an OPTIM dimension on one of
     * them cannot act, and the parse refuses it at the gate's line. */
    static const std::vector<std::string>& density_gate_keys();
    /* The DM_REAM density form of the -c configuration: RHOFORM, mandatory
     * on a configuration with a DM_REAM block and read at the top of the
     * constructor (the migration message when absent or invalid), before
     * the OPTIM boxes and the WARM seeds that depend on it. nullopt: no
     * DM_REAM block. Under NONNEG and MONOTONE the AMPGRIDMB boxes are
     * non-negative (process_optim_config). */
    std::optional<models::RhoForm> rho_form() const { return optim_seed_.rho_form; }
    /* The -c configuration these targets were read against (the reference
     * the constructor holds): the run context of every InitContext, so the
     * WARM seed rules (EMBF0, RHOFORM) apply to each resolution, a RESTART
     * refresh included. */
    const core::Context& run_context() const { return context; }

    /* Typed observables (Tier 1 / Tier 2 of the PC_OBSERVABLE redesign).
     * Each entry is a polymorphic Observable* -- concrete subclasses live in
     * tadah/solvers/observables/. The host iterates this vector alongside LS
     * when computing the loss + gradient.
     * Populated by PC_OBSERVABLE lines of the stage. */
    std::vector<std::unique_ptr<Observable>> observables;
    /* The line of each PC_OBSERVABLE line (observables[k] is on
     * observable_lines[k]), for the refusals of the startup checks. */
    std::vector<ArchiveLine> observable_lines;

    // int THREADS = -1; // number of threads for parallel evaluation, -1 means all available threads
    double FAIL_SCORE = std::numeric_limits<double>::max();
    /* The FAILSCORE line that set FAIL_SCORE (number 0: none, the
     * default), for the startup refusals of its value. */
    ArchiveLine FAIL_SCORE_line;
    std::size_t QFLUSH_THRESHOLD = 10; // number of results to flush to disk at once
    /* Per-pc_script wall-clock limit, a LAMMPS `timer timeout` time spec
     * ("off", "unlimited" or a positive [[HH:]MM:]SS), injected into every
     * PC_LAMMPS script after each `clear`. "off" (the default) and
     * "unlimited" disable enforcement -- opt in via the root
     * PC_SCRIPT_TIMEOUT key, its legacy alias MAXTIME, or per-sim --maxtime.
     * A timed-out sim scores FAILSCORE. Distinct from the OPTIMIZER-block
     * MAXTIME (whole-run stop) and from PC_WORKER_TIMEOUT (the outer
     * per-worker-task hard deadline). */
    std::string MAX_TIME = "off";
    /* MAX_TIME in seconds (parse_script_timeout), > 0: nullopt for "off"
     * and "unlimited". Sizes the PROCESS worker deadline. */
    std::optional<double> MAX_TIME_seconds;
    /* The line of the first top-level MAXTIME line, PC_SCRIPT_TIMEOUT
     * under another name (0: none), for the journal's note on the name:
     * MAXTIME inside an optimiser block is the time limit of a search.
     * Each PC_LAMMPS and PC_FAILPROBE line keeps where its own limit comes
     * from (LammpsSim::maxtime_source). */
    std::size_t MAXTIME_line = 0;
    /* The PC_WORKER_TIMEOUT line (0: none) and its text, for the journal
     * and for its refusal under PC_ISOLATION THREAD (nfp.cpp). */
    std::size_t PC_WORKER_TIMEOUT_line = 0;
    std::string PC_WORKER_TIMEOUT_text;

    /* PC_ISOLATION: execution mode for the pc_lammps fan-out.
     *   PROCESS (default) -- persistent worker-process pool: each fan-out
     *                        slot runs its LAMMPS instances in its own child
     *                        process, eliminating races on LAMMPS process
     *                        globals (the `free(): invalid pointer` class;
     *                        INVESTIGATIONS/PC_ISOLATION_process_pool.md).
     *                        Verified: byte-identical results vs THREAD,
     *                        <=1.02x wall at 4/8/16-wide, TSan race-free,
     *                        145k-eval ASan-clean soak.
     *   THREAD            -- DEPRECATED fallback (pre-existing in-process
     *                        behaviour; concurrent LAMMPS instances share
     *                        the address space and race on its globals).
     *                        Kept one production cycle, then removed.
     * PROCESS is rejected (hard error) in MPI builds -- those default to
     * THREAD via the nfp.cpp guard. */
    std::string PC_ISOLATION = "PROCESS";
    /* true iff the config file carried an explicit PC_ISOLATION line --
     * lets MPI builds distinguish "defaulted to PROCESS" (silently fall back
     * to THREAD) from "explicitly requested PROCESS" (hard error). */
    bool PC_ISOLATION_set = false;
    /* The PC_ISOLATION line (0: none), which the refusal of a
     * PC_WORKER_TIMEOUT under THREAD names. */
    std::size_t PC_ISOLATION_line = 0;
    /* PC_WORKER_TIMEOUT <seconds>: PROCESS mode only -- global override of
     * the per-task deadline formula max(3*maxtime, maxtime+120s); 0 =
     * derive from each sim's maxtime ("off" => no deadline). Refused
     * under THREAD, which has no worker deadline (nfp.cpp). */
    double PC_WORKER_TIMEOUT = 0.0;
    /* Strict parser of the PC_WORKER_TIMEOUT key (a single value): a
     * finite number >= 0, else throws naming `origin`. */
    static double parse_pc_worker_timeout(const std::string& token,
                                          const std::string& origin);

    /* FAILSCORE_GRADING ON|OFF: graded ("smooth") failure losses inside the
     * band [0.999*FAILSCORE, FAILSCORE) -- severity bands A-D graded by
     * per-band violation measures so failed evals push the optimiser toward
     * feasibility instead of returning a gradient-free constant plateau.
     * OFF (default for now) = byte-identical legacy behaviour. Requires a
     * FINITE FAILSCORE when ON (startup-validated). Design:
     * INVESTIGATIONS/SMOOTH_FAILSCORE_analysis.md. Every optimiser spec
     * carries a copy
     * (OptimizerSpec::failscore_grading, which the finite differences
     * read): change it with set_failscore_grading(). */
    bool FAILSCORE_GRADING = false;

    /* BUMPGATE CANDIDATE|STRICT: how the bump-support invariant
     * (c + w/eta <= RCUT on hard Cut_Dummy channels) is enforced over the
     * OPTIM boxes.
     *   CANDIDATE (default): startup errors only when a bump's box contains
     *     NO feasible point; otherwise every sampled combination is tested
     *     per evaluation and violating candidates return a graded band-D
     *     failure before any training work.
     *   STRICT: legacy behaviour -- startup hard-errors when the worst box
     *     corner (CGRID high bound, SGRID low bound) violates, guaranteeing
     *     zero runtime rejects (strict MAXEVAL budgeting / old-run repro).
     * The seed pot's own bumps must fit in both modes. */
    bool BUMPGATE_STRICT = false;

    /* RHOGATE / RHOBARGATE: the density gates of a bare DM_REAM many-body
     * term (RhoGateSpec, RhoBarGateSpec above; rho_gates.h). Absent -- the
     * default -- means no density gate: every evaluation is as without
     * the keys. The semantic checks (a bare DM_REAM, RHOGATE under RHOFORM
     * SIGNED only, R_LO and the first RHOBARGATE shell inside the smallest
     * reachable RCUTMB) and the seed checks run in validate_nfp_setup. No
     * environment override. */
    std::optional<RhoGateSpec>    RHOGATE;
    std::optional<RhoBarGateSpec> RHOBARGATE;

    /* PC_FAILPROBE --script <f> --outvar <S> [--gate <T>] [--s0 <v0>]
     * A minimiser-free potential-sanity probe (single-point run-0 script;
     * designed to be un-failable) dispatched at the front of wave 1 every
     * eval. Its first --outvar is the shittiness scalar S(theta) >= 0:
     *   - grades bands C/D of the failure loss (measure for hangs/kills and
     *     sick-potential failures);
     *   - optional GATE: S > <T> short-circuits the eval (band D), cancels
     *     queued sims and (PROCESS mode) kills this eval's in-flight sims.
     *     The threshold changes the objective if it can fire on feasible
     *     potentials -- calibrate conservatively; fire rate is journaled.
     * <v0> is the half-saturation scale of sigma for S (default 1.0). */
    int    failprobe_idx  = -1;          /* index into LS, -1 = not defined */
    std::string failprobe_svar;          /* name of the S outvar            */
    double failprobe_gate = std::numeric_limits<double>::infinity(); /* off */
    double failprobe_s0   = 1.0;
    /* --s0 is written on the PC_FAILPROBE line: it grades failures, which
     * FAILSCORE_GRADING ON does; under OFF it is refused
     * (validate_nfp_setup). */
    bool   failprobe_s0_given = false;

    OptimizerSpec spec;

    int    outputDigits = 6;      // decimal digits in scientific notation columns (DIGITS key)
    size_t outputEvery = 1;
    /* Cadence over NEW BESTS (not over evaluations): stage2_best_*.tadah rows are
     * written every Nth improvement, keyed by best_iter. Was parsed as a
     * number but consumed as a boolean (`> 0`), so BOUTPUT 100 wrote exactly
     * as much as BOUTPUT 1 and the key looked broken to anyone trying to
     * shrink the artifacts -- run22 produced 1.55 GB of best_*.tadah.
     * Must be >= 1; validated at the parse site. */
    size_t bestOutputEvery = 1;
    size_t dumpPotEvery = std::numeric_limits<size_t>::max(); //  archiving potentials
    size_t dumpBestPotEvery = std::numeric_limits<size_t>::max(); // archiving best potentials
    std::string dumpPotDir = "pots";
    std::string dumpBestPotDir = "best_pots";

    LossFunction globalLoss;

    bool use_emae = false; bool use_ermse = false; bool use_errmse = false; bool use_ersq = false;
    double emae = 0, errmse = 0, ersq = 0;
    double w_emae = 0, w_errmse = 0, w_ersq = 0;
    ValidationMetricTargets ermse_targets{"PC_ERMSE"};
    ValidationMetricTargets frmse_targets{"PC_FRMSE"};
    /* PC_SRMSE_GPA: the stress RMSE of the nine entries of each tensor, in
     * GPa (mlip::Analytics::calc_s_rmse_gpa). */
    ValidationMetricTargets srmse_targets{"PC_SRMSE_GPA"};
    bool use_srmse = false;
    bool use_frmse = false;

    /* Bad-pot pre-LAMMPS skip thresholds, parsed from PC_* flags
     *   PC_ERMSE  <target> <weight> [--skip-above <cap_meV>] [--skip-rel <ratio>]
     * (and analogous for EMAE / FRMSE / SRMSE_GPA / ErRMSE / ERSQ).
     *
     * abs_above: skip the LAMMPS phase when the metric exceeds <cap>
     *            (cap is in meV/atom for energy metrics, eV/A for forces
     *            and GPa for stresses; the units the metric reports).
     * rel_above: skip when the metric exceeds rel_above * best_seen_so_far.
     *            Only fires when a finite best has been observed.
     *
     * Replaces the legacy env vars TADAH_HPO_BAD_POT_ERMSE_MEV /
     * TADAH_HPO_BAD_POT_ERMSE_REL. Defaults are nullopt = no skip. */
    using SkipCaps = MetricSkipCaps;
    /* skip_ersq stays empty: PC_ERSQ takes no cap (the parse refuses one). */
    SkipCaps skip_emae, skip_errmse, skip_ersq;
};

/* The targets of a run: the target file read (ParsedTarget) and what the
 * run derives from it, the search space, the starting points and the
 * seeds, with the names of the files the run writes. */
class NFPTargets : public ParsedTarget {
private:
    /* Creates the archive directory @p dir of the line @p key, which
     * check_archive_directory() accepted (one that exists is kept). Each is
     * named on standard output with its key: "[stage 2] DUMP directory
     * '<dir>' created", or "... already exists". */
    static void create_archive_directory(const std::string& key,
                                         const std::string& dir);
    SearchSpace build_search_space() const;
    void bind_space_recursive();
    SearchSpacePtr space_;

public:
    /** The targets of the run whose configuration is @p c and whose
     * stage is @p stage (StageInput: the refusal of a line names it where
     * it is, its file with the CONFIG lines that include it;
     * config_line_error).
     * @p provenance: where the keys of @p c came
     * from (the task's KeyProvenance, run_nfp passes it), for
     * training_record; none: every stored key is the configuration's.
     * @p purpose: a run, or the check of one (TargetsPurpose).
     * @p output: the file of the potential of a run of `tadah train`, its
     * OUTFILE, which no METHOD WARM line of the stage may read
     * (warn_warm_of_best_pot); none: kBestPotFile, the potential of
     * `tadah hpo`, of which such a line is warned about. */
    NFPTargets(core::Context &c, StageInput stage,
               const mlip::KeyProvenance *provenance = nullptr,
               TargetsPurpose purpose = TargetsPurpose::Run,
               const std::optional<std::string> &output = std::nullopt);
    /** The targets of the stage of the target file @p file
     * (StageInput::target_file). */
    NFPTargets(core::Context &c, const std::string &file,
               const mlip::KeyProvenance *provenance = nullptr,
               TargetsPurpose purpose = TargetsPurpose::Run,
               const std::optional<std::string> &output = std::nullopt)
        : NFPTargets(c, StageInput::target_file(file), provenance, purpose,
                     output) {}
    /* The search space built from the OPTIM lines + OPTIM_SCALE + LOG_HP
     * (shared with spec and every sub-spec via bind_space). */
    SearchSpacePtr space() const { return space_; }
    /* The rules of the OPTIM lines, which MLIP's OPTIM reader applies
     * (tadah/mlip/nfptarget_optim.h, which documents each): tadah hpo and
     * tadah analysis check_bounds read the OPTIM lines with it. */
    static bool optim_key_positive_only(const std::string& key) {
        return mlip::optim_key_positive_only(key);
    }
    using FitValueRule = mlip::OptimFitValueRule;
    static std::optional<FitValueRule> optim_fit_value_rule(
        const std::string& key, std::size_t index) {
        return mlip::optim_fit_value_rule(key, index);
    }
    static std::string optim_switch_key_error(const std::string& key) {
        return mlip::optim_switch_key_error(key);
    }
    static std::string optim_retired_key_error(const std::string& key) {
        return mlip::optim_retired_key_error(key);
    }
    static std::string optim_fitted_key_error(const std::string& key) {
        return mlip::optim_fitted_key_error(key);
    }
    static std::string optim_structure_key_error(const std::string& key) {
        return mlip::optim_structure_key_error(key);
    }
    static std::string optim_discrete_index_error(const std::string& key,
                                                  std::size_t index) {
        return mlip::optim_discrete_index_error(key, index);
    }
    static std::string optim_internal_key_error(const std::string& key) {
        return mlip::optim_internal_key_error(key);
    }
    static std::string optim_startup_only_key_error(const std::string& key) {
        return mlip::optim_startup_only_key_error(key);
    }
    static std::string optim_component_key_error(const core::Context& ctx,
                                                 const std::string& key) {
        return mlip::optim_component_key_error(ctx, key);
    }
    static std::string optim_integer_index_error(
        const std::string& key, const std::vector<std::string>& config,
        std::size_t pos, std::size_t index) {
        return mlip::optim_integer_index_error(key, config, pos, index);
    }
    /* stage2_bounds.tsv (always) + stage2_bounds.fit (when any
     * box was derived by an AUTO rule) into `dir`. stage2_bounds.fit
     * holds one FIT line per dimension, with its exact box and shape: the
     * value named by @p names, one name per dimension in the order of the
     * search space, as the FIT line of the stage that selects it names it
     * ("SGRID2B (1)", "STAGE1.OBJECTIVE.ESIGMA (1)", "train.WDBFILE (1)");
     * a dimension without a name (past the end of @p names, or empty) is
     * named as the parser of the stage reads a FIT line: its key, WEIGHTS
     * for FIXWEIGHT, and its index. */
    void write_search_space_files(
        const std::string& dir,
        const std::vector<std::string>& names = {}) const;
    /* Creates the archive directories of the DUMP and BDUMP lines (one
     * that exists is kept; each is named on standard output), the one
     * inside the other's after it. The parse checks them and creates
     * nothing; run_nfp() calls this once it has prepared the publication
     * of its potential, just before its first evaluation, so a run that
     * stops before creates none, and `tadah hpo --check` leaves the
     * working directory as it is. */
    void create_archive_directories() const;

    /* The names of the search-space files a run writes into the working
     * directory (write_search_space_files). */
    static constexpr const char* kSearchSpaceFile = "stage2_bounds.tsv";
    static constexpr const char* kResolvedOptimFile = "stage2_bounds.fit";

    /* The potential of `tadah hpo`, and of a run whose output names none
     * (the constructor's output). */
    static constexpr const char* kBestPotFile = "best_pot.tadah";

    /* The names of the files a run whose potential is @p potential writes:
     * the result files, into the working directory, and the local best
     * potential carry the rank suffix (solvers_rank_suffix()), @p potential,
     * the canonical best potential, none. The members below (lossFile,
     * ...) hold them; check_run_outputs() checks them before the run has
     * read its target file. */
    struct OutputNames {
        std::string loss, outvar, params, stats;
        std::string bestLoss, bestOutvar, bestParams, bestStats;
        std::string canonicalBestPot, localBestPot;
    };
    static OutputNames output_names(
        const std::string& potential = kBestPotFile);

    /* For each METHOD WARM line of an INIT block (the OPTIMIZER-level one,
     * the EXPLORE block's) or of the RESTART block whose file is the run's
     * potential, by whatever path or symbolic link (canonicalBestPotFile,
     * localBestPotFile), which the first potential of the run replaces: a
     * run of `tadah train` (the constructor's output) is refused, as a run
     * whose output is a file that it reads (mlip::fit::
     * require_output_not_read), and a run of `tadah hpo` gets a WARNING
     * (stderr and the journal). A RESTART block's path that names that
     * directory entry counts whatever the entry links to: each round opens
     * the path again, after the run has replaced the entry, link and all.
     * Called by the constructor, once the chains are resolved. */
    void warn_warm_of_best_pot() const;

    /* Whether the run writes the search-space files: stage2_bounds.tsv
     * when the target file has a search space, stage2_bounds.fit when
     * a box of it comes from an AUTO rule (write_search_space_files). */
    bool writes_search_space_file() const;
    bool writes_resolved_optim_file() const;

    /* Throw when the run cannot write its output files into the working
     * directory, and create nothing (`tadah hpo --check` and the run
     * alike, before any data is loaded):
     *   - check_run_outputs(journal, potential), before the run opens its
     *     journal: the working directory must be a directory the run can
     *     write into ("the working directory '<dir>' is not writable: tadah
     *     hpo writes its journal (train.log), its result files and
     *     best_pot.tadah there", the potential named when it is a file of
     *     the working directory); the journal @p journal and the result
     *     files, when they exist, files the run can open to write, and the
     *     lock of each best potential (@p potential, output_names()) one it
     *     can open to read and write,
     *     opened as the run opens them without creating or truncating
     *     them, the refusal being the open's own error ("'stage2_loss.tadah' in
     *     the working directory '<dir>' cannot be opened: Permission
     *     denied (tadah hpo rewrites it)", "... (tadah hpo opens it to
     *     lock best_pot.tadah)", the lock's own potential); a socket is
     *     refused (the run's open fails with ENXIO), a named pipe is
     *     checked for permission and not opened, except as a result file,
     *     which the run reopens for each row and which a pipe would block
     *     (refused), and a device is opened without waiting; a best
     *     potential, which the run replaces, no directory ("... is a
     *     directory: tadah hpo writes a file of that name");
     *   - check_search_space_files(), once the target file is read: the
     *     search-space files the run writes (writes_search_space_file(),
     *     writes_resolved_optim_file()), as the result files.
     * A file the run writes through that does not exist is checked where
     * the operating system would create it, every symbolic link followed:
     * a name that ends in '/' or '/.' cannot be a file, and the file must
     * be in a directory that exists and the run can write into
     * ("'stage2_loss.tadah' ... is a symbolic link to '<dir>/x/loss', which cannot
     * be created: the directory '<dir>/x' does not exist"); a path the
     * system cannot resolve is refused. A best potential, which the run
     * replaces, is checked by its own name: a link there is replaced by
     * the file, not followed. */
    static void check_run_outputs(const std::string& journal,
                                  const std::string& potential = kBestPotFile);
    void check_search_space_files() const;

    /* Sets FAILSCORE_GRADING and its copy in the outer spec, its INNER
     * block, the PRESTAGE exploration and that one's INNER block; the
     * specs copied from them later (MULTISTART starts, the PRESTAGE
     * refinement, RESTART rounds) keep it. */
    void set_failscore_grading(bool on);

    /* Significant digits of the numbers in every potential file HPO writes
     * (best_pot.tadah, BDUMP best_pot_N / DUMP pot_N archives): NUMERIC,
     * resolved once in the constructor WITHOUT default insertion
     * (core::resolve_pot_digits). Absent -> 18, an exact round trip;
     * pot_digits_explicit is true iff the configuration carried NUMERIC. */
    int    pot_digits = core::kPotDigitsDefault;
    bool   pot_digits_explicit = false;
    /* The training record of the run (the potential files HPO writes take
     * theirs from it, record_of()): the keys a potential does not use
     * (DBFILE, WDBFILE, VALIDATION, HPOTARGET, VERBOSE, ...:
     * mlip::training_record_keys) as the run's configuration and command
     * line gave them, taken first thing in the constructor, before
     * anything inserts a default; with the constructor's provenance, the
     * blueprint defaults no one wrote are left out. A comment block above
     * the key lines, which no loader of a potential reads. */
    mlip::TrainingRecord training_record;
    /** The training record of the potential an evaluation wrote, whose
     * context is @p pot (the model's potential, built from the candidate's
     * context): training_record with the line of each searched key of the
     * record (OPTIM WDBFILE) holding the values @p pot stores -- the
     * candidate's, with which the evaluation fitted. */
    mlip::TrainingRecord record_of(const core::Context& pot) const;

    /* Fixed output names gain a ".r<rank>" suffix on every MPI rank so
     * multi-rank runs sharing one working directory never clobber each
     * other. The unsuffixed namespace is reserved for canonical shared
     * artifacts; the suffix is empty in non-MPI builds and 1-rank runs. */
    const std::string lossFile       = output_names().loss;
    const std::string outvarFile     = output_names().outvar;
    const std::string paramsFile     = output_names().params;
    const std::string statsFile      = output_names().stats;
    const std::string bestLossFile    = output_names().bestLoss;
    const std::string bestOutvarFile  = output_names().bestOutvar;
    const std::string bestParamsFile  = output_names().bestParams;
    const std::string bestStatsFile   = output_names().bestStats;
    /* The potential of the run (the constructor's output, or kBestPotFile)
     * is canonical across ranks. Multi-rank runs also keep an explicit local
     * file for every rank, including <potential>.r0. */
    const std::string canonicalBestPotFile;
    const std::string localBestPotFile;
    /* The identity of the run, the same on every rank: eight hexadecimal
     * digits that NFP_Host::prepare_best_publication draws at the start of
     * each run (empty before). Every potential the run publishes carries it
     * in its line HPO_SOURCE_RUN, and a publication compares losses only
     * with a file of this identity (durable_best::publish_if_better). */
    std::string runIdentity;
private:
    /* The constructor's output was given: the run is one of `tadah train`,
     * which refuses a METHOD WARM line of its potential
     * (warn_warm_of_best_pot). */
    bool output_given_ = false;
public:
    /* Whether the run is one of `tadah train`: the constructor's output
     * was given. */
    bool of_tadah_train() const { return output_given_; }
    /* Prevent rank-local archive ordinals from truncating one shared file. */
    const std::string potArchiveSuffix = solvers_rank_suffix();

    void resolve_validation_targets(const std::vector<std::string>& files) {
        ermse_targets.resolve(files);
        frmse_targets.resolve(files);
        srmse_targets.resolve(files);
    }

    /** Why two evaluations of one point can give different losses in this
     *  run, or "" when every evaluation is a function of its point -- the
     *  training (a fresh fit of the candidate) and the validation metrics
     *  are -- so that a search may answer a point it asks for again with
     *  the loss it gave (repeat_points.h). The first that applies of:
     *  a PC_LAMMPS line (its scripts run on LAMMPS instances kept from one
     *  evaluation to the next, and a --hotvar starts from the best
     *  evaluation's value), a PC_OBSERVABLE whose observable carries state
     *  (Observable::carried_state), a --skip-rel filter (it compares with
     *  the best value so far). */
    std::string repeat_reuse_blocker() const;
};
} // namespace solvers
} // namespace tadah

#endif // TADAH_SOLVERS_NFP_TARGETS_H
