// SPDX-License-Identifier: LGPL-2.1-or-later
/* nfptarget_case_runner -- runs target files through the parser of
 * `tadah hpo` (the registry-driven parser of src/nfptarget_parser.cpp,
 * which NFPTargets reads with) and reports what it did, for the generated
 * checks of the target-file registry (tests/check_nfptarget_generated.py)
 * and the corpus of target files (tests/nfptarget_corpus.py).
 *
 *   nfptarget_case_runner CASES RESULTS
 *
 * CASES is a TOML file of [[case]] tables (read by nfptarget_cases.h):
 *   id          a name for the case
 *   mode        "parse"    NFPTargets reads the file;
 *               "startup"  and validate_nfp_setup checks it;
 *               "check"    run_nfp with CHECK true (`tadah hpo --check`)
 *                          runs on it, which also reads the environment
 *                          overrides of the run;
 *               "defaults" NFPTargets reads the file, and the values of
 *                          the registry entries that have a default are
 *                          reported (`values`, below);
 *               "describe" NFPTargets reads the file, and what the parse
 *                          set is reported (`dump`, below)
 *   file        the target file, written as target.hpo
 *   target_file the target file read in place, a path relative to the
 *               working directory (instead of `file`)
 *   config      the training configuration (the --config file)
 *   config_file the training configuration read from a file, a path
 *               relative to the working directory (instead of `config`)
 *   config_drop optional array of keys removed from the training
 *               configuration, and config_add an optional table of keys
 *               added to it (KEY = [values]), after it is read
 *   validation  optional: the validation configuration ("check" only)
 *   has_train_db, has_validation   optional booleans for validate_nfp_setup
 *   env         optional table of environment variables set for the case
 *   tree        optional: a directory copied into the case's directory
 *               first
 *   cwd         optional: the working directory of the case, a directory
 *               of the case's directory (default: the case's directory)
 *   copies      optional array of { from, to }: files copied in the
 *               working directory once the tree is there
 *   fixtures    optional array of { path, text }: files written first
 *               (in the working directory)
 *
 * Each case runs in a fresh directory, its working directory while it
 * runs (or its `cwd`), as in test_nfptarget_registry_conformance.cpp.
 * RESULTS is a JSON array with one object per case: id, parse_error,
 * startup_error, check_error (an empty string when the step passed or did
 * not run), for "defaults" values: the registry id of each entry with a
 * default -> the values the code gives it, as text, and for "describe"
 * dump: tadah::solvers::testing::describe_parse() of the targets (empty when
 * the parse failed; nfp_targets_testing.h describes it), with stdout and
 * stderr: what the constructor of the targets printed on std::cout and on
 * std::cerr, each seed it drew for the run written <seed drawn for the
 * run> (nfptarget_cases.h, without_drawn_seeds; empty strings in the other
 * modes).
 *
 * The values of "defaults": the table `defaults_of` below maps each id to
 * the setting of the parsed NFPTargets or OptimizerSpec, or to the code's
 * own default where no parse sets it (AsaOptions, FdSettings, the
 * TADAH:GRID grid, the loss parameters). THREADS and
 * GRAD_STRATEGY have no single default in the code: the spec leaves them
 * unset and each use takes value_or(1) and value_or(NUMERICAL); the table
 * repeats those, and for their other names, WORKERS and GRADIENT. SCALE
 * and the TOPK of a SOLVER block are the settings of OPTIM_SCALE and the
 * TOPK of STRATEGY, and LOSS, FAILSCORE and PC_SCRIPT_TIMEOUT of an
 * OBJECTIVE block those of the same keys at the top level. The
 * cohesive_energy options are those of a
 * default-constructed CohesiveEnergyObservable::Config, which the parser
 * starts from. Exit status: 0, or 2 for a usage or input error, and in the
 * MPI build (TADAH_SOLVERS_MPI) for an MPI library without
 * MPI_THREAD_MULTIPLE. */

#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/asa_options.h>
#include <tadah/solvers/backend_rules.h>
#include <tadah/solvers/fd_stencil.h>
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/nfp_targets_testing.h>
#include <tadah/solvers/loss_function.h>
#include <tadah/solvers/observables/cohesive_energy.h>
#include <tadah/solvers/optimizer_spec.h>
#include <tadah/solvers/startup_validation.h>
#include <tadah/solvers/strategy_rules.h>
#include "nfptarget_cases.h"
#include "../search_run.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifdef TADAH_SOLVERS_MPI
#include <mpi.h>
#endif

namespace {

using tadah::solvers::NFPTargets;
using tadah::solvers::OptimizerSpec;

/* ---- JSON output ------------------------------------------------------ */

std::string json_string(const std::string& s)
{
    std::string out = "\"";
    for (const unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out + "\"";
}

std::string num(double v)
{
    std::ostringstream os;
    os.precision(17);
    os << v;
    return os.str();
}

/* ---- the cases -------------------------------------------------------- */

using nfptarget_cases::Case;

struct Result {
    std::string parse_error, startup_error, check_error, dump, out, err;
    std::map<std::string, std::vector<std::string>> values;
};

/* ---- the defaults ----------------------------------------------------- */

/* The values the code gives each registry entry with a default, for the
 * targets `trg` read from a file that does not set it: id -> values (more
 * than one where the default depends on the case, as RATIO and FRAC of
 * OPTIM AUTO). */
using Values = std::map<std::string, std::vector<std::string>>;

Values defaults_of(const NFPTargets& trg)
{
    using namespace tadah::solvers;
    Values v;
    const auto add = [&v](const std::string& id, const std::string& value) {
        v[id].push_back(value);
    };
    const OptimizerSpec& sp = trg.spec;

    /* The top-level keys. */
    add("ROOT.FAILSCORE", num(trg.FAIL_SCORE));
    add("OBJECTIVE.FAILSCORE", num(trg.FAIL_SCORE));
    add("ROOT.PC_SCRIPT_TIMEOUT", trg.MAX_TIME);
    add("OBJECTIVE.PC_SCRIPT_TIMEOUT", trg.MAX_TIME);
    add("ROOT.MAXTIME", trg.MAX_TIME);
    add("ROOT.PC_WORKER_TIMEOUT", num(trg.PC_WORKER_TIMEOUT));
    add("ROOT.FAILSCORE_GRADING", trg.FAILSCORE_GRADING ? "ON" : "OFF");
    add("ROOT.BUMPGATE", trg.BUMPGATE_STRICT ? "STRICT" : "CANDIDATE");
    add("ROOT.QFLUSH", std::to_string(trg.QFLUSH_THRESHOLD));
    add("ROOT.OUTPUT", std::to_string(trg.outputEvery));
    add("ROOT.BOUTPUT", std::to_string(trg.bestOutputEvery));
    add("ROOT.DIGITS", std::to_string(trg.outputDigits));
    if (trg.space()) {
        add("ROOT.OPTIM_SCALE", trg.space()->normalised() ? "AUTO" : "NONE");
        add("SOLVER.SCALE", trg.space()->normalised() ? "AUTO" : "NONE");
    }
    add("ROOT.LOSS", tadah::LossFunction::to_string(trg.globalLoss.type()));
    add("OBJECTIVE.LOSS",
        tadah::LossFunction::to_string(trg.globalLoss.type()));

    /* The STRATEGY-level optimiser and its blocks. THREADS and
     * GRAD_STRATEGY: value_or at their uses (the file comment). */
    add("OPTIMIZER.THREADS", std::to_string(sp.num_threads.value_or(1)));
    add("ROOT.WORKERS", std::to_string(sp.num_threads.value_or(1)));
    add("OPTIMIZER.GRAD_STRATEGY",
        grad_strategy_name(sp.grad_strategy.value_or(GradStrategy::Numerical)));
    add("OPTIMIZER.GRADIENT",
        grad_strategy_name(sp.grad_strategy.value_or(GradStrategy::Numerical)));
    add("STRATEGY.TYPE", strategy_type_name(sp.strategy_type));
    add("STRATEGY.TOPK", std::to_string(sp.stage_topk));
    add("SOLVER.TOPK", std::to_string(sp.stage_topk));
    add("INIT.WARM_ON_MISMATCH", sp.init_strategy_spec.warm_on_mismatch);
    add("NOISE.AUTO", sp.noise.autodetect ? "true" : "false");
    add("NOISE.CALIBRATION", std::to_string(sp.noise.calibration_n));

    /* The AUTO boxes the file holds: the factor of a geometric box,
     * high/x0, and the fraction of a linear one, (high - x0)/|x0|. */
    if (trg.space())
        for (std::size_t i = 0; i < trg.space()->dim(); ++i) {
            const auto& d = trg.space()->at(i);
            if (!(d.x0 == d.x0) || d.x0 == 0.0) continue;
            std::string f;
            if (d.origin == BoxOrigin::AutoGeometric)
                f = num(d.hi / d.x0);
            else if (d.origin == BoxOrigin::AutoLinear)
                f = num((d.hi - d.x0) / std::abs(d.x0));
            else
                continue;
            add("OPTIM.AUTO.RATIO", f);
            add("OPTIM.AUTO.FRAC", f);
        }

    /* The options of the lines the file holds. */
    if (trg.RHOGATE) {
        add("RHOGATE.NPTS", std::to_string(trg.RHOGATE->npts));
        add("RHOGATE.SEED", trg.RHOGATE->seed_warn ? "WARN" : "ERROR");
    }
    if (trg.RHOBARGATE) {
        add("RHOBARGATE.NPTS", std::to_string(trg.RHOBARGATE->npts));
        add("RHOBARGATE.SEED", trg.RHOBARGATE->seed_warn ? "WARN" : "ERROR");
    }
    for (const auto& ls : trg.LS) {
        if (ls.is_failprobe) add("PC_FAILPROBE.--s0", num(trg.failprobe_s0));
        for (const auto& fv : ls.failvars)
            add("PC_LAMMPS.--failvar", num(fv.scale));
    }
    {
        const CohesiveEnergyObservable::Config c{};
        const std::string p = "PC_OBSERVABLE.cohesive_energy.";
        add(p + "--supercell", std::to_string(c.nx) + " " +
                                   std::to_string(c.ny) + " " +
                                   std::to_string(c.nz));
        add(p + "--loss", tadah::LossFunction::to_string(c.lossfn.type()));
        add(p + "--maxiter", std::to_string(c.relax_maxiter));
        add(p + "--maxeval", std::to_string(c.relax_maxeval));
        add(p + "--max-wall-time", num(c.relax_max_wall_time_s));
        add(p + "--etol", num(c.relax_etol));
        add(p + "--fmax-converged", num(c.eq_fmax_threshold));
        add(p + "--ptol", num(c.relax_ptol));
        add(p + "--unconverged",
            std::string(c.unconverged_strategy ==
                                CohesiveEnergyObservable::Config::
                                    UnconvergedStrategy::Const
                            ? "const "
                            : "force-scaled ") +
                num(c.unconverged_value));
    }

    /* The PARAM keys, from the code that applies them to a spec without
     * PARAM lines. */
    {
        OptimizerSpec grid;
        grid.lib = "TADAH";
        grid.algo = "GRID";
        add("PARAM.TADAH:GRID.GRID_POINTS",
            std::to_string(validate_grid_spec(grid)));
    }

    {
        const FdSettings fd = fd_settings_of(OptimizerSpec{});
        add("PARAM.FD.fd_step", num(fd.fd_step));
        add("PARAM.FD.diff_method",
            fd.scheme == FdScheme::Central ? "0" : "1");
    }
    {
        OptimizerSpec asa;
        asa.lib = "ASA";
        asa.algo = "ASA";
        const AsaOptions o = parse_asa_options(asa, 1);
        const std::string p = "PARAM.ASA:ASA.";
        add(p + "Limit_Acceptances", std::to_string(o.limit_acceptances));
        add(p + "Limit_Generated", std::to_string(o.limit_generated));
        add(p + "Limit_Invalid_Generated_States",
            std::to_string(o.limit_invalid_generated_states));
        add(p + "Accepted_To_Generated_Ratio",
            num(o.accepted_to_generated_ratio));
        add(p + "Cost_Precision", num(o.cost_precision));
        add(p + "Maximum_Cost_Repeat", std::to_string(o.maximum_cost_repeat));
        add(p + "Number_Cost_Samples", std::to_string(o.number_cost_samples));
        add(p + "Temperature_Ratio_Scale", num(o.temperature_ratio_scale));
        add(p + "Cost_Parameter_Scale_Ratio",
            num(o.cost_parameter_scale_ratio));
        add(p + "Temperature_Anneal_Scale", num(o.temperature_anneal_scale));
        add(p + "Sequential_Parameters",
            std::to_string(o.sequential_parameters));
        add(p + "Initial_Parameter_Temperature",
            num(o.initial_parameter_temperature));
        add(p + "Acceptance_Frequency_Modulus",
            std::to_string(o.acceptance_frequency_modulus));
        add(p + "Generated_Frequency_Modulus",
            std::to_string(o.generated_frequency_modulus));
        add(p + "Reanneal_Cost", std::to_string(o.reanneal_cost));
        add(p + "Reanneal_Parameters", std::to_string(o.reanneal_parameters));
        add(p + "Delta_X", num(o.delta_x));
        add(p + "User_Tangents", std::to_string(o.user_tangents));
        add(p + "Curvature_0", std::to_string(o.curvature_0));
        add(p + "User_Quench_Cost_Scale", num(o.user_quench_cost_scale));
        if (!o.user_quench_param_scale.empty())
            add(p + "User_Quench_Param_Scale",
                num(o.user_quench_param_scale.front()));
        if (!o.user_temperature_ratio.empty())
            add(p + "User_Temperature_Ratio",
                num(o.user_temperature_ratio.front()));
        add(p + "Multi_Number", std::to_string(o.multi_number));
        add(p + "Multi_Specify", std::to_string(o.multi_specify));
        if (!o.multi_grid.empty())
            add(p + "Multi_Grid", num(o.multi_grid.front()));
        add(p + "Queue_Size", std::to_string(o.queue_size));
        if (!o.queue_resolution.empty())
            add(p + "Queue_Resolution", num(o.queue_resolution.front()));
        add(p + "Gener_Block", std::to_string(o.gener_block));
        add(p + "Gener_Mov_Avr", std::to_string(o.gener_mov_avr));
    }

    /* The parameters of the loss functions. */
    add("LOSS.HUBER.delta",
        num(tadah::LossFunction::default_params(
                tadah::LossFunction::Type::HUBER).at(0)));
    add("LOSS.TUKEY.c",
        num(tadah::LossFunction::default_params(
                tadah::LossFunction::Type::TUKEY).at(0)));
    return v;
}

/* ---- running a case --------------------------------------------------- */

Result run(const Case& c)
{
    using nfptarget_cases::parse_config;
    using nfptarget_cases::write_file;
    Result r;
    tadah::core::PeriodicTable::initialize();
    const nfptarget_cases::CaseDir dir(c);
    const std::string& target = dir.target();
    if (c.mode == "check") {
        try {
            tadah::core::Context ctx = parse_config(c.config);
            solvers_test::set_target_file(ctx, "target.hpo");
            if (!c.validation.empty()) {
                write_file("config.val", c.validation);
                ctx.add("VALIDATION", "config.val");
            }
            ctx.add("CHECK", "true");
            std::ostringstream sink;
            std::streambuf* old = std::cout.rdbuf(sink.rdbuf());
            try {
                solvers_test::run_search(ctx);
            } catch (...) {
                std::cout.rdbuf(old);
                throw;
            }
            std::cout.rdbuf(old);
        } catch (const std::exception& e) {
            r.check_error = e.what();
            if (r.check_error.empty()) r.check_error = "(empty message)";
        }
        return r;
    }
    tadah::core::Context ctx;
    try {
        ctx = nfptarget_cases::case_config(c);
    } catch (const std::exception& e) {
        throw std::runtime_error("case " + c.id + ": the configuration does "
                                 "not parse: " + e.what());
    }
    std::unique_ptr<NFPTargets> trg;
    {
        /* "describe": what the constructor prints is a part of the
         * result. */
        std::optional<nfptarget_cases::Printed> printed;
        if (c.mode == "describe") printed.emplace();
        try {
            trg = std::make_unique<NFPTargets>(ctx, target);
        } catch (const std::exception& e) {
            r.parse_error = e.what();
            if (r.parse_error.empty()) r.parse_error = "(empty message)";
        }
        if (printed) {
            const std::vector<std::uint64_t> seeds =
                trg ? tadah::solvers::testing::drawn_seeds(*trg)
                    : std::vector<std::uint64_t>{};
            r.out = nfptarget_cases::without_drawn_seeds(printed->out(),
                                                         seeds);
            r.err = nfptarget_cases::without_drawn_seeds(printed->err(),
                                                         seeds);
        }
    }
    if (!trg) return r;
    if (c.mode == "defaults") {
        r.values = defaults_of(*trg);
        return r;
    }
    if (c.mode == "describe") {
        r.dump = tadah::solvers::testing::describe_parse(*trg);
        return r;
    }
    if (c.mode != "startup") return r;
    try {
        tadah::solvers::validate_nfp_setup(ctx, *trg, c.has_train_db,
                                       c.has_validation);
    } catch (const std::exception& e) {
        r.startup_error = e.what();
        if (r.startup_error.empty()) r.startup_error = "(empty message)";
    }
    return r;
}

}  // namespace

static int run_cases(int argc, char** argv)
{
    const char* const usage = "usage: nfptarget_case_runner CASES RESULTS\n";
    std::vector<std::string> files;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a.rfind("--", 0) == 0) {
            std::cerr << "nfptarget_case_runner: unknown option '" << a
                      << "'\n" << usage;
            return 2;
        }
        files.push_back(a);
    }
    if (files.size() != 2) {
        std::cerr << usage;
        return 2;
    }
    std::vector<nfptarget_cases::Case> cases;
    try {
        cases = nfptarget_cases::read_cases(files[0]);
    } catch (const std::exception& e) {
        std::cerr << "nfptarget_case_runner: " << files[0] << ": " << e.what()
                  << "\n";
        return 2;
    }
    std::ostringstream out;
    out << "[\n";
    for (std::size_t i = 0; i < cases.size(); ++i) {
        Result r;
        try {
            r = run(cases[i]);
        } catch (const std::exception& e) {
            std::cerr << "nfptarget_case_runner: " << e.what() << "\n";
            return 2;
        }
        out << "{\"id\": " << json_string(cases[i].id)
            << ", \"parse_error\": " << json_string(r.parse_error)
            << ", \"startup_error\": " << json_string(r.startup_error)
            << ", \"check_error\": " << json_string(r.check_error)
            << ", \"dump\": " << json_string(r.dump)
            << ", \"stdout\": " << json_string(r.out)
            << ", \"stderr\": " << json_string(r.err)
            << ", \"values\": {";
        bool first = true;
        for (const auto& [k, vs] : r.values) {
            out << (first ? "" : ", ") << json_string(k) << ": [";
            for (std::size_t j = 0; j < vs.size(); ++j)
                out << (j ? ", " : "") << json_string(vs[j]);
            out << "]";
            first = false;
        }
        out << "}}" << (i + 1 < cases.size() ? ",\n" : "\n");
    }
    out << "]\n";
    std::ofstream os(files[1]);
    os << out.str();
    return os ? 0 : 2;
}

int main(int argc, char** argv)
{
#ifdef TADAH_SOLVERS_MPI
    /* The MPI build creates every LAMMPS instance on MPI_COMM_SELF, which
     * needs an initialised MPI: a target file with a PC_LAMMPS line creates
     * one when it is read. This runner initialises it as tadah does, a
     * one-rank job with MPI_THREAD_MULTIPLE and the topology framework
     * touched once. Without it such a case aborts ("MPI_Comm_rank()
     * function was called before MPI_INIT"). */
    int provided = 0;
    MPI_Init_thread(&argc, &argv, MPI_THREAD_MULTIPLE, &provided);
    if (provided < MPI_THREAD_MULTIPLE) {
        std::fprintf(stderr, "nfptarget_case_runner: the MPI library "
                             "provides thread level %d < "
                             "MPI_THREAD_MULTIPLE\n", provided);
        MPI_Finalize();
        return 2;
    }
    {
        int dims[1] = {1}, periods[1] = {0};
        MPI_Comm cart = MPI_COMM_NULL;
        MPI_Cart_create(MPI_COMM_SELF, 1, dims, periods, 0, &cart);
        if (cart != MPI_COMM_NULL) MPI_Comm_free(&cart);
    }
    const int status = run_cases(argc, argv);
    MPI_Finalize();
    return status;
#else
    return run_cases(argc, argv);
#endif
}
