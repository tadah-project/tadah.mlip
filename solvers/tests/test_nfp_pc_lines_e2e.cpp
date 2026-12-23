// SPDX-License-Identifier: LGPL-2.1-or-later
// test_nfp_pc_lines_e2e.cpp
//
// The PC lines of a target file in evaluations, end to end: an NFP_Host
// in-process (PC_ISOLATION THREAD) on a small Ta training set, its
// candidates evaluated one by one. Hidden ([pc_lines_e2e][.]; CTest entry
// solvers_pc_lines_e2e, label e2e, one process): the NFP_Host statics, the
// journal and the warm-start cache are shared by the cases of a process.
//
//   - a failure signal fails its evaluation under FAILSCORE_GRADING OFF:
//     a --failvar above 0, a PC_FAILPROBE S above --gate, and a probe
//     value that is negative, not finite or at or above its --failscore
//     (under ON as well); a --failvar above 0 is journalled in both modes;
//   - a script without --hotvar that reads $a is injected the hot value a;
//   - the a0 a PC_OBSERVABLE cohesive_energy relaxation starts from is
//     that of the chain's own previous evaluation;
//   - a point evaluated again that gives another loss is journalled and
//     counted in DIAGNOSTICS;
//   - an evaluation that runs for more than 60 s while others end keeps its
//     place in the result files when its scripts have a time limit; without
//     one it is passed over, and its rows are written when it returns;
//   - PC_ERSQ is refused for a validation dataset whose energies per atom
//     are all equal (its R^2 has no value).

#include "tadah_test_skip.hpp"  // before catch2/catch.hpp
#include "search_run.h"

#include <tadah/core/context.h>
#include <tadah/core/periodic_table.h>
#include <tadah/solvers/nfp_host.h>
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/pc_fail_grading.h>
#include <tadah/solvers/runners.h>
#include <tadah/solvers/warmstart_cache.h>

#include <dlib/matrix.h>

#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <mutex>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace {

namespace fs = std::filesystem;
using ParamVec = dlib::matrix<double, 0, 1>;
using Host     = tadah::solvers::NFP_Host<ParamVec, ::LammpsRunner>;
using tadah::core::Context;
using tadah::solvers::NFPLog;
using tadah::solvers::NFPTargets;

std::string unique_name(const std::string& stem) {
    return stem + std::to_string(::getpid()) + "_" +
           std::to_string(
               std::chrono::steady_clock::now().time_since_epoch().count());
}

/* A temporary working directory, the cwd while the object lives (NFP_Host
 * writes its row files to the cwd). */
struct ScratchDir {
    fs::path dir, original_cwd;
    explicit ScratchDir(const std::string& stem) {
        dir = fs::temp_directory_path() / unique_name(stem);
        fs::create_directories(dir);
        original_cwd = fs::current_path();
        fs::current_path(dir);
    }
    ~ScratchDir() {
        std::error_code ec;
        fs::current_path(original_cwd);
        fs::remove_all(dir, ec);
    }
};

/* train.log in a temporary file, read back after finish(). */
struct Journal {
    fs::path path;
    Journal() : path(fs::temp_directory_path() /
                     (unique_name("tadah_pc_lines_log_") + ".log")) {
        if (NFPLog::instance().is_open()) NFPLog::instance().finish("closed");
        NFPLog::instance().reset_for_test();
        NFPLog::instance().open(path.string(), "test", "test_cwd", 0);
    }
    ~Journal() {
        if (NFPLog::instance().is_open()) NFPLog::instance().finish("closed");
        NFPLog::instance().reset_for_test();
        std::error_code ec;
        fs::remove(path, ec);
    }
    std::string finish() {
        NFPLog::instance().finish("TEST");
        std::ifstream is(path);
        std::ostringstream oss;
        oss << is.rdbuf();
        return oss.str();
    }
};

/* One bcc Ta cell (2 atoms) of lattice constant @p a0 and energy @p energy
 * (eV), in the format of a dataset file. */
std::string bcc_entry(double a0, double energy) {
    std::ostringstream os;
    os.precision(17);
    os << "bcc_ta_" << a0 << "\n1.0 1.0 1.0\n" << energy << " 0.0\n"
       << a0 << " 0.0 0.0\n0.0 " << a0 << " 0.0\n0.0 0.0 " << a0 << "\n"
       << "0.0 0.0 0.0\n0.0 0.0 0.0\n0.0 0.0 0.0\n"
       << "Ta 0.0 0.0 0.0  0.0 0.0 0.0\n"
       << "Ta " << 0.5 * a0 << " " << 0.5 * a0 << " " << 0.5 * a0
       << "  0.0 0.0 0.0\n\n";
    return os.str();
}

/* The training set: bcc cells around a0 = 3.3, energies on a parabola,
 * so that the fitted potential has a minimum near 3.3. */
void write_train(const fs::path& path) {
    std::ofstream os(path);
    for (const double a : {3.0, 3.1, 3.2, 3.3, 3.4, 3.5, 3.6})
        os << bcc_entry(a, 2.0 * (4.0 * (a - 3.3) * (a - 3.3) - 8.0));
}

/* Ta D2_BP (2 functions) + BF_Linear, the model of the target file's OPTIM
 * CGRID2B (1). */
Context make_ta_context(const fs::path& dbfile, const fs::path& nfp_cfg,
                        const fs::path& val_cfg) {
    Context c;
    c.add("DBFILE", dbfile.string());
    c.add("ATOM", "Ta");
    c.add("WATOM", 1);
    c.add("INIT2B", "true");
    c.add("INITMB", "false");
    c.add("TYPE2B", "D2_BP");
    c.add("TYPE2B", 2);
    c.add("TYPE2B", 2);
    c.add("TYPE2B", "Ta");
    c.add("TYPE2B", "Ta");
    c.add("CGRID2B", "2.5 3.5");
    c.add("SGRID2B", "2.0 3.0");
    c.add("RCTYPE2B", "Cut_Cos");
    c.add("RCUT2B", 4.5);
    c.add("TYPEMB", "DM_Dummy");
    c.add("TYPEMB", "Ta");
    c.add("TYPEMB", "Ta");
    c.add("RCTYPEMB", "Cut_Cos");
    c.add("RCUTMB", 4.5);
    c.add("DIMER", "false");
    c.add("DIMER", 0);
    c.add("DIMER", "false");
    c.add("FORCE", "true");
    c.add("STRESS", "false");
    c.add("ESIGMA", 1.0);
    c.add("FSIGMA", 0.1);
    c.add("FSIGMA", 0.0);
    c.add("SSIGMA", 0.5);
    c.add("SSIGMA", 0.0);
    c.add("BIAS", "false");
    c.add("NORM", "false");
    c.add("VERBOSE", 0);
    c.add("MODEL", "M_BLR");
    c.add("MODEL", "BF_Linear");
    c.add("LAMBDA", 1e-3);
    c.add("OALGO", 4);
    solvers_test::set_target_file(c, nfp_cfg.string());
    c.add("VALIDATION", val_cfg.string());
    return c;
}

/* A bcc Ta cell run once with the candidate potential, then @p tail. */
std::string ta_script(const std::string& tail) {
    return "clear\nunits metal\nboundary p p p\natom_style atomic\n"
           "lattice bcc 3.3\nregion box block 0 2 0 2 0 2 units lattice\n"
           "create_box 1 box\ncreate_atoms 1 region box\nmass 1 180.95\n"
           "pair_style tadah\npair_coeff * * EXTERN Ta\n"
           "thermo_style custom step pe\nrun 0 post no\n" + tail;
}

const std::string kHead =
    "OPTIMIZER\nLIB NLOPT\nALGO LN_SBPLX\nMAXEVAL 1\nENDOPTIMIZER\n"
    "QFLUSH 1\nFAILSCORE 1e16\nOPTIM CGRID2B (1) 2.0 3.0\n";

/* The entries of the validation set of a case that gives none. */
std::string default_val_entries() {
    return bcc_entry(3.25, -15.9) + bcc_entry(3.35, -15.95);
}

/* One NFP_Host in the cwd with the target file kHead + @p tail (the
 * validation set: @p val_entries, one dataset); calls @p run with it and
 * flushes its result files. */
void with_host(const fs::path& dir, const std::string& tail,
               const std::string& val_entries,
               const std::function<void(Host&)>& run) {
    const fs::path train = dir / "train.db", val = dir / "config.val",
                   valdb = dir / "val.db", nfp = dir / "config.hpo";
    write_train(train);
    std::ofstream(valdb) << val_entries;
    std::ofstream(val) << "DBFILE " << valdb.string() << "\n";
    std::ofstream(nfp) << kHead << tail;
    Context ctx = make_ta_context(train, nfp, val);
    NFPTargets trg(ctx, nfp.string());
    auto host_data = tadah::solvers::load_nfp_data(ctx, trg, val.string());
    Host host(ctx, trg, std::move(host_data));
    host.prepare_best_publication();
    run(host);
    host.flush_remaining();
}

/* Evaluates each candidate CGRID2B[1] of @p xs with the host of with_host()
 * on the chain @p chains[i] (0 when not given) and returns the losses. */
std::vector<double> evaluate(const fs::path& dir, const std::string& tail,
                             const std::vector<double>& xs,
                             const std::vector<std::size_t>& chains = {},
                             const std::string& val_entries =
                                 default_val_entries()) {
    std::vector<double> losses;
    with_host(dir, tail, val_entries, [&](Host& host) {
        for (std::size_t i = 0; i < xs.size(); ++i) {
            tadah::solvers::warmstart::current_chain() =
                i < chains.size() ? chains[i] : 0;
            ParamVec p(1);
            p(0) = xs[i];
            double loss = 0.0;
            REQUIRE_NOTHROW(loss = host(p));
            losses.push_back(loss);
        }
        tadah::solvers::warmstart::current_chain() = 0;
    });
    return losses;
}

/* Holds evaluation 2 on its thread, as a slow script would, until release()
 * (the evaluation hook of NFP_Host, a plain function). */
struct SlowEvaluation {
    std::mutex m;
    std::condition_variable cv;
    bool held = false, released = false;

    bool wait_until_held() {
        std::unique_lock<std::mutex> lk(m);
        return cv.wait_for(lk, std::chrono::minutes(2), [&] { return held; });
    }
    void release() {
        { std::lock_guard<std::mutex> lk(m); released = true; }
        cv.notify_all();
    }
};
SlowEvaluation* g_slow = nullptr;
void hold_evaluation_2(std::size_t iter) {
    if (iter != 2) return;
    std::unique_lock<std::mutex> lk(g_slow->m);
    g_slow->held = true;
    g_slow->cv.notify_all();
    g_slow->cv.wait(lk, [] { return g_slow->released; });
}

/* The evaluation numbers of stage2_loss.tadah in the cwd, in file order. */
std::vector<std::size_t> loss_rows() {
    std::vector<std::size_t> rows;
    std::ifstream in("stage2_loss.tadah");
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream is(line);
        std::size_t iter = 0;
        if (is >> iter) rows.push_back(iter);
    }
    return rows;
}

/* The rows of a run whose evaluation 2 is still running 61 s after
 * evaluation 3 has ended, and its journal. */
struct SlowRun {
    std::vector<std::size_t> while_running;   // 2 runs, 1, 3 and 4 ended
    std::vector<std::size_t> once_returned;   // 2 has returned
    std::vector<std::size_t> at_the_end;      // after 5 and the final flush
    std::string journal;
};
SlowRun run_with_slow_evaluation(const std::string& options) {
    Host::reset_globals_for_test();
    ScratchDir sd("tadah_pc_lines_slow_");
    std::ofstream(sd.dir / "e.in") << ta_script("variable E equal pe\n");
    Journal j;
    SlowRun out;
    with_host(sd.dir, "PC_ERMSE 0 1\nPC_LAMMPS --script " +
                          (sd.dir / "e.in").string() + " --varloss E 0 1" +
                          options + "\n",
              default_val_entries(), [&](Host& host) {
        const auto evaluate_at = [&host](double x) {
            ParamVec p(1);
            p(0) = x;
            host(p);
        };
        SlowEvaluation slow;
        g_slow = &slow;
        Host::set_evaluation_hook_for_test(hold_evaluation_2);
        evaluate_at(2.4);
        std::string error;
        std::thread second([&] {
            try { evaluate_at(2.5); }
            catch (const std::exception& e) { error = e.what(); }
        });
        const bool held = slow.wait_until_held();
        if (held) {
            evaluate_at(2.6);                         // 3: 2 is missing
            Host::advance_writer_clock_for_test(61'000);
            evaluate_at(2.7);                         // 4
            out.while_running = loss_rows();
        }
        slow.release();
        second.join();
        Host::set_evaluation_hook_for_test(nullptr);
        REQUIRE(held);
        REQUIRE(error.empty());
        out.once_returned = loss_rows();
        evaluate_at(2.8);                             // 5
    });
    out.at_the_end = loss_rows();
    out.journal = j.finish();
    Host::reset_globals_for_test();
    return out;
}

/* The journal line that contains @p needle ("" when none does). */
std::string line_with(const std::string& text, const std::string& needle) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
        if (line.find(needle) != std::string::npos) return line;
    return {};
}

/* The bits of @p x, to compare two losses exactly (-ffast-math). */
std::uint64_t bits(double x) {
    std::uint64_t b = 0;
    std::memcpy(&b, &x, sizeof b);
    return b;
}

}  // namespace

/* Pins: under FAILSCORE_GRADING OFF (the default) a --failvar variable
 * above 0 after the script fails the evaluation: it scores FAILSCORE
 * (1e16), and the journal says "PC_LAMMPS --failvar above 0 (<dir>/fail.in,
 * occurrence 1): bad = 1"; with bad = 0 the evaluation is usable. A
 * PC_FAILPROBE S above --gate fails it too (S = 1, --gate 0.5), journalled
 * as a FAILPROBE gate; S below --gate (--gate 2) does not.
 * Before the fix: under OFF neither signal was read, and every evaluation
 * kept its usable loss. */
TEST_CASE("a failure signal fails its evaluation under FAILSCORE_GRADING OFF",
          "[pc_lines_e2e][.]") {
    tadah::core::PeriodicTable::initialize();
    for (const char* bad : {"1", "0"}) {
        INFO("bad = " << bad);
        Host::reset_globals_for_test();
        ScratchDir sd("tadah_pc_lines_failvar_");
        std::ofstream(sd.dir / "fail.in")
            << ta_script(std::string("variable E equal pe\n"
                                     "variable bad equal ") + bad + "\n");
        Journal j;
        const auto losses = evaluate(
            sd.dir, "PC_ERMSE 0 1\nPC_LAMMPS --script " +
                        (sd.dir / "fail.in").string() +
                        " --varloss E 0 1 --failvar bad\n",
                    {2.5, 2.6});
        const std::string journal = j.finish();
        INFO(journal);
        for (const double l : losses) {
            if (std::string(bad) == "1") CHECK(l == 1e16);
            else CHECK(tadah::solvers::loss_is_feasible(l, 1e16));
        }
        const std::string line =
            line_with(journal, "fail.in, occurrence 1): bad = 1");
        if (std::string(bad) == "1")
            CHECK_THAT(line, Catch::Contains("PC_LAMMPS --failvar above 0 ("));
        else CHECK(journal.find("--failvar above 0") == std::string::npos);
        Host::reset_globals_for_test();
    }
    for (const char* gate : {"0.5", "2"}) {
        INFO("--gate " << gate);
        Host::reset_globals_for_test();
        ScratchDir sd("tadah_pc_lines_gate_");
        std::ofstream(sd.dir / "probe.in")
            << ta_script("variable S equal 1.0\n");
        std::ofstream(sd.dir / "e.in") << ta_script("variable E equal pe\n");
        Journal j;
        const auto losses = evaluate(
            sd.dir, "PC_ERMSE 0 1\nPC_LAMMPS --script " +
                        (sd.dir / "e.in").string() +
                        " --varloss E 0 1\nPC_FAILPROBE --script " +
                        (sd.dir / "probe.in").string() +
                        " --outvar S --gate " + gate + "\n",
                    {2.5, 2.6});
        const std::string journal = j.finish();
        INFO(journal);
        for (const double l : losses) {
            if (std::string(gate) == "0.5") CHECK(l == 1e16);
            else CHECK(tadah::solvers::loss_is_feasible(l, 1e16));
        }
        /* the values as written (it said "FAILPROBE gate: S=1.000000 >
         * 0.500000 -- eval short-circuited") */
        CHECK((journal.find("the PC_FAILPROBE value 1 is above its --gate "
                            "0.5: the evaluation fails") !=
               std::string::npos) == (std::string(gate) == "0.5"));
        Host::reset_globals_for_test();
    }
}

/* Pins: a PC_FAILPROBE value S that is no probe value -- negative, not
 * finite, or at or above the line's --failscore (the FAILSCORE above it,
 * 1e16, without the option) -- fails the evaluation, with --gate or
 * without, as a probe whose script fails does: under FAILSCORE_GRADING
 * OFF it scores FAILSCORE (1e16), under ON the top of band D, and the
 * journal says "eval 1: the PC_FAILPROBE value S=<S> is not a probe value (one is at
 * least 0 and below the line's --failscore, <fs>): the evaluation
 * fails". A probe value below --gate does not (the case of S = 1 above).
 * Before the fix: under OFF such a value neither failed the evaluation
 * nor was journalled: every evaluation kept its usable loss (9 here);
 * under ON it scored the top of band D, unjournalled. */
TEST_CASE("a PC_FAILPROBE value that is no probe value fails its "
          "evaluation", "[pc_lines_e2e][.]") {
    tadah::core::PeriodicTable::initialize();
    struct Case { std::string s, options, text; bool on; };
    for (const Case& c : std::vector<Case>{
             {"1e300*1e300", "", "S=inf is not a probe value (one is at least "
              "0 and below the line's --failscore, 1e+16)", false},
             {"1e300*1e300", " --gate 0.5", "S=inf", false},
             {"-1", " --gate 2", "S=-1 is not a probe value", false},
             {"1e20", " --gate 2", "S=1e+20 is not a probe value", false},
             {"200", " --failscore 100 --gate 1000",
              "S=200 is not a probe value (one is at least 0 and below the "
              "line's --failscore, 100)", false},
             {"1e300*1e300", "", "S=inf is not a probe value", true}}) {
        INFO("S = " << c.s << c.options << (c.on ? ", grading ON" : ""));
        Host::reset_globals_for_test();
        ScratchDir sd("tadah_pc_lines_probe_");
        std::ofstream(sd.dir / "probe.in")
            << "variable S equal " << c.s << "\n";
        std::ofstream(sd.dir / "e.in") << "variable E equal 3\n";
        Journal j;
        const auto losses = evaluate(
            sd.dir, std::string(c.on ? "FAILSCORE_GRADING ON\n" : "") +
                        "PC_LAMMPS --script " + (sd.dir / "e.in").string() +
                        " --varloss E 0 1\nPC_FAILPROBE --script " +
                        (sd.dir / "probe.in").string() + " --outvar S" +
                        c.options + "\n",
                    {2.5, 2.6});
        const std::string journal = j.finish();
        INFO(journal);
        REQUIRE(losses.size() == 2u);
        const double band_d_top = tadah::solvers::graded_failscore(
            1e16, tadah::solvers::FailBand::D,
            std::numeric_limits<double>::infinity(), 1.0);
        for (const double l : losses) {
            if (c.on) CHECK(bits(l) == bits(band_d_top));
            else CHECK(l == 1e16);
        }
        /* The lines said "eval 1 FAILPROBE: S=<S> is not a probe value
         * (...) -- the evaluation fails". */
        CHECK_THAT(line_with(journal, "eval 1: the PC_FAILPROBE value "),
                   Catch::Contains(c.text) &&
                   Catch::Contains("): the evaluation fails ("));
        CHECK_THAT(line_with(journal, "eval 2: the PC_FAILPROBE value "),
                   Catch::Contains(c.text));
        Host::reset_globals_for_test();
    }
}

/* Pins: under FAILSCORE_GRADING ON a --failvar above 0 fails the
 * evaluation with a graded loss (band B, measured by scale * value = 1)
 * and is journalled as under OFF: "PC_LAMMPS --failvar above 0
 * (<dir>/fail.in, occurrence 1): bad = 1: the simulation reports a
 * failure, and its evaluation fails".
 * Before the fix: passes as well (a pin: the line is written in both
 * modes). */
TEST_CASE("a --failvar above 0 is journalled under FAILSCORE_GRADING ON",
          "[pc_lines_e2e][.]") {
    tadah::core::PeriodicTable::initialize();
    Host::reset_globals_for_test();
    ScratchDir sd("tadah_pc_lines_failvar_on_");
    std::ofstream(sd.dir / "fail.in")
        << "variable E equal 3\nvariable bad equal 1\n";
    Journal j;
    const auto losses = evaluate(
        sd.dir, "FAILSCORE_GRADING ON\nPC_LAMMPS --script " +
                    (sd.dir / "fail.in").string() +
                    " --varloss E 0 1 --failvar bad\n",
                {2.5, 2.6});
    const std::string journal = j.finish();
    INFO(journal);
    REQUIRE(losses.size() == 2u);
    const double band_b =
        tadah::solvers::graded_failscore(1e16, tadah::solvers::FailBand::B, 1.0, 1.0);
    for (const double l : losses) CHECK(bits(l) == bits(band_b));
    CHECK_THAT(line_with(journal, "fail.in, occurrence 1): bad = 1"),
               Catch::Contains("WARNING") &&
               Catch::Contains("PC_LAMMPS --failvar above 0 (") &&
               Catch::EndsWith(": the simulation reports a failure, and its "
                               "evaluation fails"));
    Host::reset_globals_for_test();
}

/* Pins: a script without --hotvar that reads the hot value a as $a (a
 * one-character name, which LAMMPS reads without braces) runs after the
 * script whose --hotvar a it is and is injected its value: a = 3.5, so
 * its E3 = $a+1 is 4.5, its target, and every term is 0.
 * Before the fix: passes as well (a pin of the rule the run uses; the
 * substring test the run used before did not count $a: the script ran
 * with the hot script, without a, and failed every evaluation). */
TEST_CASE("a script without --hotvar that reads $a is injected the hot "
          "value", "[pc_lines_e2e][.]") {
    tadah::core::PeriodicTable::initialize();
    Host::reset_globals_for_test();
    ScratchDir sd("tadah_pc_lines_dollar_");
    std::ofstream(sd.dir / "hot.in")
        << "variable a equal 3.5\nvariable E equal 0\n";
    std::ofstream(sd.dir / "cold.in") << "variable E3 equal $a+1\n";
    Journal j;
    const auto losses = evaluate(
        sd.dir, "PC_LAMMPS --script " + (sd.dir / "hot.in").string() +
                    " --varloss E 0 1 --hotvar a 1 5 3\nPC_LAMMPS --script " +
                    (sd.dir / "cold.in").string() + " --varloss E3 4.5 1\n",
                {2.5, 2.6});
    const std::string journal = j.finish();
    INFO(journal);
    REQUIRE(losses.size() == 2u);
    for (const double l : losses) CHECK(l == 0.0);
    Host::reset_globals_for_test();
}

/* Pins: the relaxation of a PC_OBSERVABLE cohesive_energy term starts from
 * the a0 that the previous evaluation of its own chain relaxed to, and the
 * first evaluation of a chain from the declared --hotvar start. The
 * evaluations (chain 0, x1), (chain 0, x2), (chain 1, x1), (chain 0, x1)
 * give, bit for bit, the losses of a run with one chain: the third that
 * of the first evaluation of x1 (from the declared start), the fourth
 * that of x1 after x2 (from the a0 of x2), which differs from it (the
 * start matters: each relaxation stops after --maxiter 2 iterations, at a
 * cell that depends on its start, and reports the cohesive energy of that
 * cell moved away from the target by the magnitude of its pressure in
 * eV/A^3, --unconverged force-scaled 1; a relaxation to --ptol, 1e-4
 * GPa, gives the same loss from either start. The line had --maxiter 500
 * --maxeval 500 while the relaxation stopped at 0.1 eV/A^3, 16 GPa, at a
 * cell that depended on its start).
 * Before the fix: one a0 was shared by every chain, each evaluation
 * starting where the last one of any chain ended: the third evaluation
 * started from the a0 of x2, and its loss was that of x1 after x2. */
TEST_CASE("a PC_OBSERVABLE relaxation starts from the a0 of its own chain",
          "[pc_lines_e2e][.]") {
    tadah::core::PeriodicTable::initialize();
    const std::string obs =
        "PC_ERMSE 0 1\nPC_OBSERVABLE cohesive_energy --species Ta --target "
        "8.1 --weight 1 --supercell 2 2 2 --hotvar a0 2.8 3.8 3.1 "
        "--maxiter 2 --unconverged force-scaled 1\n";
    const double x1 = 2.4, x2 = 2.8;
    std::vector<double> one;
    {
        Host::reset_globals_for_test();
        ScratchDir sd("tadah_pc_lines_chain_one_");
        Journal j;
        one = evaluate(sd.dir, obs, {x1, x2, x1});
        (void)j.finish();
        Host::reset_globals_for_test();
    }
    Host::reset_globals_for_test();
    ScratchDir sd("tadah_pc_lines_chain_");
    Journal j;
    const auto l = evaluate(sd.dir, obs, {x1, x2, x1, x1}, {0, 0, 1, 0});
    const std::string journal = j.finish();
    INFO(journal);
    REQUIRE(l.size() == 4u);
    REQUIRE(one.size() == 3u);
    INFO(std::hexfloat << "losses " << l[0] << " " << l[1] << " " << l[2]
                       << " " << l[3] << "; one chain " << one[0] << " "
                       << one[1] << " " << one[2]);
    for (const double v : l) REQUIRE(tadah::solvers::loss_is_feasible(v, 1e16));
    /* Precondition: the start of x1's relaxation changes its loss. */
    REQUIRE(bits(one[0]) != bits(one[2]));
    CHECK(bits(l[0]) == bits(one[0]));
    CHECK(bits(l[1]) == bits(one[1]));
    CHECK(bits(l[2]) == bits(one[0]));
    CHECK(bits(l[3]) == bits(one[2]));
    Host::reset_globals_for_test();
}

/* Pins: a point evaluated again whose loss differs from its earlier
 * evaluation's (relative difference above 1e-9) is journalled -- "eval 2
 * evaluated the point of eval 1 again and its loss differs: " both losses,
 * and why two evaluations of one point can differ (the PC_LAMMPS reason)
 * -- and counted in DIAGNOSTICS ("Repeats with another loss : 1"); a
 * point evaluated again with the same loss is neither. The script counts
 * its runs in its LAMMPS instance, which keeps its variables from one
 * evaluation to the next.
 * Before the fix: nothing said so; the run's record kept the later loss
 * without a word. */
TEST_CASE("a point evaluated again with another loss is journalled and "
          "counted", "[pc_lines_e2e][.]") {
    tadah::core::PeriodicTable::initialize();
    for (const bool counts : {true, false}) {
        INFO("the script counts its runs: " << counts);
        Host::reset_globals_for_test();
        ScratchDir sd("tadah_pc_lines_repeat_");
        std::ofstream(sd.dir / "count.in")
            << (counts ? "variable n loop 1000\nnext n\n"
                         "variable E equal v_n\n"
                       : "variable E equal 3\n");
        Journal j;
        const auto losses = evaluate(
            sd.dir, "PC_ERMSE 0 1\nPC_LAMMPS --script " +
                        (sd.dir / "count.in").string() + " --varloss E 0 1\n",
            {2.5, 2.5});
        const std::string journal = j.finish();
        INFO(journal);
        REQUIRE(losses.size() == 2u);
        for (const double v : losses)
            REQUIRE(tadah::solvers::loss_is_feasible(v, 1e16));
        REQUIRE((losses[0] != losses[1]) == counts);
        const std::string line = line_with(
            journal, "eval 2 evaluated the point of eval 1 again and its loss "
                     "differs: ");
        const std::string diag =
            line_with(journal, "Repeats with another loss");
        if (counts) {
            CHECK_THAT(line, Catch::Contains("WARNING") &&
                             Catch::Contains("PC_LAMMPS: its scripts run on "
                                             "LAMMPS instances kept"));
            CHECK_THAT(diag, Catch::Contains(": 1 "));
        } else {
            CHECK(line.empty());
            CHECK(diag.empty());
        }
        Host::reset_globals_for_test();
    }
}

/* Pins: PC_ERSQ, the R^2 of the energies per atom of each validation
 * dataset, is refused when the host loads a validation dataset whose
 * energies per atom are all equal (one structure here): its R^2 has no
 * value. The message names the dataset. Two structures of different
 * energies per atom are accepted.
 * Before the fix: the host was built, and every evaluation produced a
 * non-finite R^2 (-inf) and failed. */
TEST_CASE("PC_ERSQ is refused for a validation dataset of equal energies",
          "[pc_lines_e2e][.]") {
    tadah::core::PeriodicTable::initialize();
    Host::reset_globals_for_test();
    ScratchDir sd("tadah_pc_lines_ersq_");
    const fs::path train = sd.dir / "train.db", val = sd.dir / "config.val",
                   valdb = sd.dir / "one.db", nfp = sd.dir / "config.hpo";
    write_train(train);
    std::ofstream(valdb) << bcc_entry(3.3, -16.0);
    std::ofstream(val) << "DBFILE " << valdb.string() << "\n";
    std::ofstream(nfp) << kHead << "PC_ERSQ 1 1\n";
    Context ctx = make_ta_context(train, nfp, val);
    NFPTargets trg(ctx, nfp.string());
    CHECK_THROWS_WITH(
        Host(ctx, trg, tadah::solvers::load_nfp_data(ctx, trg, val.string())),
        Catch::StartsWith(
            "tadah train: PC_ERSQ on the validation data: the energies per atom "
            "of validation dataset 1 (" + valdb.string() + ") are all equal, "
            "so its R^2 has no value; PC_ERSQ needs two different energies "
            "per atom in every validation dataset it measures"));
    std::ofstream(valdb) << bcc_entry(3.3, -16.0) << bcc_entry(3.4, -15.9);
    NFPTargets trg2(ctx, nfp.string());
    CHECK_NOTHROW(Host(ctx, trg2, tadah::solvers::load_nfp_data(ctx, trg2, val.string())));
    Host::reset_globals_for_test();
}

/* Pins: an evaluation whose script has a time limit (--maxtime 100, one
 * section) and that is still running 61 s after a later one has ended is
 * not passed over: the later rows wait for it, the rows stand in the order
 * of the evaluations, and the journal has no "did not return".
 * Before the fix: it was passed over after 60 s, whatever the limit, and
 * its row stood after that of evaluation 4. */
TEST_CASE("a slow evaluation within the time limit of its scripts keeps its "
          "place in the result files", "[pc_lines_e2e][.]") {
    tadah::core::PeriodicTable::initialize();
    using Rows = std::vector<std::size_t>;
    const SlowRun run = run_with_slow_evaluation(" --maxtime 100");
    INFO(run.journal);
    CHECK(run.while_running == Rows{1});
    CHECK(run.once_returned == Rows{1, 2, 3, 4});
    CHECK(run.at_the_end == Rows{1, 2, 3, 4, 5});
    CHECK(run.journal.find("did not return") == std::string::npos);
    CHECK(run.journal.find("out of order") == std::string::npos);
}

/* Pins: without a time limit an evaluation that is still running 61 s after
 * a later one has ended is passed over, with a WARNING that its rows come
 * later, and its row is written when it returns, once, before the run
 * ends. */
TEST_CASE("a slow evaluation without a time limit is passed over and its "
          "rows are written when it returns", "[pc_lines_e2e][.]") {
    tadah::core::PeriodicTable::initialize();
    using Rows = std::vector<std::size_t>;
    const SlowRun run = run_with_slow_evaluation("");
    INFO(run.journal);
    CHECK(run.while_running == Rows{1, 3, 4});
    CHECK(run.once_returned == Rows{1, 3, 4, 2});
    CHECK(run.at_the_end == Rows{1, 3, 4, 2, 5});
    CHECK_THAT(line_with(run.journal, "did not return"),
               Catch::Contains("WARNING") &&
                   Catch::Contains("result files: evaluation 2 did not return "
                                   "within 60 s; its rows come later, out of "
                                   "order, if it returns"));
}
