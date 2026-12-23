// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/*
 * run_end.h -- why an optimiser search ended: one vocabulary for the
 * drivers that name their own endings.
 *
 * Every optimiser run records why it ended (NFPLog::set_status); the run's
 * journal trailer ("Solver status") is the status of the run that ended
 * the whole run (run_driver.h), and a normal end without one is an internal
 * error there. The drivers of TADAH (RANDOM, GRID, ANNEAL, ANNEAL_PT,
 * ANNEAL_PA) and DLIB (GFS, BFGS) record "<LIB>:<ALGO>: <reason>" with a
 * fixed reason text from this table, so a script can match it; the
 * numbers (the evaluations made, a tolerance and whether it is the default)
 * are in the journal's stop line, never in the status.
 * NLopt keeps its own result strings
 * ("MAXEVAL_REACHED -- maximum evaluations exhausted", nlopt_result_str)
 * and ASA "ASA: <reason>"; a gradient that is not finite ends a search
 * with its own status (gradient_stop_status, gradient_provider.h), and
 * RESTART with "STOPPED -- stagnation: ...".
 *
 *   EndReason     status text                 the stop
 *   MaxEval       MAXEVAL reached             MAXEVAL spent
 *   MaxTime       MAXTIME exceeded            MAXTIME passed
 *   StopVal       STOPVAL reached             a loss at or below STOPVAL
 *   FtolAbs       FTOL_ABS reached            DLIB:BFGS: the loss changed by
 *                                             less than FTOL_ABS from one
 *                                             iteration to the next
 *   GradTol       tol_gradinf reached         PARAM tol_gradinf: the largest
 *                                             component of the gradient
 *                                             (DLIB:BFGS: GradientMaxStop)
 *   TMin          T_MIN reached               the annealing schedule cooled
 *                                             below T_MIN
 *   FtolPlateau   FTOL plateau                the annealers' FTOL_ABS /
 *                                             FTOL_REL plateau rule
 *   GridDone      all grid points evaluated   TADAH:GRID's whole grid
 *   NoDims        no search dimension         an annealer with no OPTIM
 *                                             dimension to move
 *   NoStep        no step within the OPTIM    DLIB:BFGS: neither its step
 *                 box                         nor the steepest-descent one
 *                                             BFGS falls back to moves the
 *                                             point, as far as it takes it:
 *                                             each coordinate is at a bound
 *                                             its gradient points out of, or
 *                                             its step is below its
 *                                             rounding; or the line search
 *                                             from that farthest step came
 *                                             back to the point (a stop test
 *                                             that an unchanged point does
 *                                             not meet: PARAM tol_gradinf,
 *                                             or FTOL_ABS 0)
 *   Revisit       back at an earlier point    DLIB:BFGS: an iteration moved
 *                                             the point without an
 *                                             evaluation -- every point it
 *                                             asked for answered from the
 *                                             run's record -- and so came
 *                                             back to a point where the
 *                                             search had stood, its loss
 *                                             and gradient unchanged: on a
 *                                             plateau of the loss's
 *                                             rounding, under a stop test
 *                                             that does not end it there
 *                                             (FTOL_ABS 0, PARAM
 *                                             tol_gradinf), it goes round
 *                                             points it has, and MAXEVAL,
 *                                             which counts evaluations,
 *                                             never ends it
 */

#include <tadah/core/number_format.h>
#include <tadah/solvers/bound_audit.h>
#include <tadah/solvers/durable_best.h>
#include <tadah/solvers/nfp_log.h>

#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace tadah::solvers {

enum class EndReason {
    MaxEval, MaxTime, StopVal, FtolAbs, GradTol, TMin, FtolPlateau,
    GridDone, NoDims, NoStep, Revisit
};

/* The fixed text of `r` (the table above). */
inline const char* end_reason_text(EndReason r)
{
    switch (r) {
        case EndReason::MaxEval:     return "MAXEVAL reached";
        case EndReason::MaxTime:     return "MAXTIME exceeded";
        case EndReason::StopVal:     return "STOPVAL reached";
        case EndReason::FtolAbs:     return "FTOL_ABS reached";
        case EndReason::GradTol:     return "tol_gradinf reached";
        case EndReason::TMin:        return "T_MIN reached";
        case EndReason::FtolPlateau: return "FTOL plateau";
        case EndReason::GridDone:    return "all grid points evaluated";
        case EndReason::NoDims:      return "no fitted value";
        case EndReason::NoStep:      return "no step within the bounds";
        case EndReason::Revisit:     return "back at an earlier point";
    }
    return "";   // unreachable: every enumerator is listed
}

/* The run's status for a search of `backend` ("DLIB:BFGS") that `r`
 * ended: "DLIB:BFGS: MAXEVAL reached". */
inline std::string end_status(const std::string& backend, EndReason r)
{
    return backend + ": " + end_reason_text(r);
}

/* Records that `r` ended the search of `backend`: the run's status
 * (end_status), for a driver that writes its own stop line. */
inline void record_end(const std::string& backend, EndReason r)
{
    NFPLog::instance().set_status(end_status(backend, r));
}

/* The stop line "<backend> stopped: <reason> after <detail>" on stdout
 * ("[stage 2] ...") and in the journal, then the run's status (record_end).
 * `detail` says what the search spent and, for a tolerance, its value:
 * "51 evaluation(s): the loss changed by less than FTOL_ABS = 1e-07
 * (default) from one iteration to the next". */
inline void report_end(const std::string& backend, EndReason r,
                       const std::string& detail)
{
    const std::string msg = backend + " stopped: " + end_reason_text(r) +
                            " after " + detail;
    std::cout << "[stage 2] " << msg << "\n";
    NFPLog::instance().info(msg);
    record_end(backend, r);
}

/* How a run's status says its search ended, for the end of a run of
 * `tadah train`: converged (a tolerance: NLopt's FTOL_REACHED and
 * XTOL_REACHED; FTOL_ABS, tol_gradinf and the FTOL plateau of the drivers
 * of the table above), stopped at a limit (MAXEVAL, MAXTIME, STOPVAL, of
 * NLopt or of the table above, ASA's among them), or stopped otherwise: a
 * schedule that ran out (T_MIN, a finished grid), an end the algorithm
 * chose or met (NLopt's own stop, no usable gradient, no step), the
 * stagnation stop, a signal, no usable loss. A note that follows the reason
 * (the failed starts of MULTISTART, ASA's dimension) does not change it. */
struct SolverEnd {
    enum class Kind { Converged, Limit, Other };
    Kind kind = Kind::Other;
    std::string limit;   // under Limit: MAXEVAL, MAXTIME or STOPVAL
};

inline SolverEnd solver_end(const std::string& status)
{
    const auto starts = [](const std::string& s, const std::string& prefix) {
        return s.compare(0, prefix.size(), prefix) == 0;
    };
    const auto limit = [](const char* key) {
        return SolverEnd{SolverEnd::Kind::Limit, key};
    };
    const SolverEnd converged{SolverEnd::Kind::Converged, {}};
    /* NLopt's result strings, "<CODE> -- <text>" (nlopt_result_str). */
    if (starts(status, "MAXEVAL_REACHED -- ")) return limit("MAXEVAL");
    if (starts(status, "MAXTIME_REACHED -- ")) return limit("MAXTIME");
    if (starts(status, "STOPVAL_REACHED -- ")) return limit("STOPVAL");
    if (starts(status, "FTOL_REACHED -- ") || starts(status, "XTOL_REACHED -- "))
        return converged;
    /* "<backend>: <reason>" (end_status, ASA's "ASA: <reason>"): the
     * backend is one word. */
    const std::size_t colon = status.find(": ");
    if (colon == std::string::npos || status.find(' ') < colon) return {};
    const std::string reason = status.substr(colon + 2);
    if (starts(reason, end_reason_text(EndReason::MaxEval))) return limit("MAXEVAL");
    if (starts(reason, end_reason_text(EndReason::MaxTime))) return limit("MAXTIME");
    if (starts(reason, end_reason_text(EndReason::StopVal))) return limit("STOPVAL");
    for (const EndReason r : {EndReason::FtolAbs, EndReason::GradTol,
                              EndReason::FtolPlateau})
        if (starts(reason, end_reason_text(r))) return converged;
    return {};
}

/* The line of the end of a run of `tadah train` that says why the solver of
 * stage `stage` stopped, with the run's status (the journal's "Optimiser
 * status"): "Stage 2: the solver converged (XTOL_REACHED -- parameter
 * tolerance converged)", "Stage 2: the solver stopped at MAXEVAL
 * (TADAH:GRID: MAXEVAL reached)", "Stage 2: the solver stopped (TADAH:GRID:
 * all grid points evaluated)" (solver_end). */
inline std::string solver_end_line(int stage, const std::string& status)
{
    const SolverEnd e = solver_end(status);
    const std::string how =
        e.kind == SolverEnd::Kind::Converged ? std::string("converged")
        : e.kind == SolverEnd::Kind::Limit   ? "stopped at " + e.limit
                                             : std::string("stopped");
    return "Stage " + std::to_string(stage) + ": the solver " + how + " (" +
           status + ")";
}

/* The line of the end of a run of `tadah train` that names a value that
 * stage `stage` fitted and that lies at or near a bound, the mark `m` of the
 * bound-occupancy audit (bound_audit.h: within 2 % of the width between
 * the bounds, in the coordinate of its shape), the value `name` as its FIT
 * line names it, and the bound as the line gives it. A value on the bound
 * up to the rounding of its map (m.gap_real and m.gap_u, its distance in
 * the real coordinate and in that of its shape, below kAtBound of the width
 * of the bounds in each: bounds many decades apart under LOG give a value
 * near the lower one a small real distance and a large one in the shape)
 * lies at it, with six significant digits: "Stage 2: RCUT2B (1)
 * 4.9 lies at its upper bound 4.9" for a best of 4.8999999999999995. Any
 * other lies near it, with its distance from the bound as a share of the
 * width of the bounds, in the real coordinate whatever the shape: "Stage 2:
 * RCUTMB (1) 6.98052 lies near its upper bound 7 (0.6 % of the width of its
 * bounds away)". A value that near its bound reads as the bound at six
 * digits is written in full. A lower bound that the RHOFORM of the model
 * sets (Mark::hard) is said to be that limit. */
inline std::string bound_line(int stage, const std::string& name,
                              const BoundOccupancy::Mark& m)
{
    constexpr double kAtBound = 1e-9;
    const bool at = m.gap_real < kAtBound && m.gap_u < kAtBound;
    const std::string bound = core::format_roundtrip(m.real_bound);
    std::string value = core::format_sig(m.real_value, 6);
    if (!at && value == core::format_sig(m.real_bound, 6))
        value = core::format_roundtrip(m.real_value);
    std::string line = "Stage " + std::to_string(stage) + ": " + name + " " +
                       value + " lies " + (at ? "at" : "near") + " its " +
                       (m.hi ? "upper" : "lower") + " bound " + bound;
    if (!at) {
        const double share = 100.0 * m.gap_real;
        line += " (" +
                (share < 0.01 ? std::string("less than 0.01")
                              : core::format_sig(share, share < 10 ? 2 : 3)) +
                " % of the width of its bounds away)";
    }
    if (m.hard) line += ", the least value that its RHOFORM allows";
    return line;
}

/* The lines of the end of a run of `tadah train` that name the values of
 * the potential `potential` that stage `stage` fitted and that lie at or
 * near a bound. `published` is the key of that potential
 * (durable_best::Key: the MPI rank and the evaluation that published it;
 * none: the run wrote none, and no line is said); `best` the marks of the latest best of this rank,
 * `rank`. When that best is the potential, a line of each mark
 * (bound_line(), the value named by `names`, in the order of the search
 * space); otherwise, a best that another rank found, one line that names
 * the journal of that rank, `journal(rank)`, whose bound occupancy holds
 * them: "Stage 2: best_pot.tadah holds the best evaluation of MPI rank 1,
 * whose journal train.log.r1 says which fitted values lie at or near a bound". */
inline std::vector<std::string> bound_lines(
    int stage, const std::vector<std::string>& names, const BoundMarks& best,
    int rank, const std::string& potential,
    const std::optional<durable_best::Key>& published,
    const std::function<std::string(int)>& journal)
{
    std::vector<std::string> lines;
    if (!published) return lines;
    if (published->rank != rank || published->eval != best.eval) {
        lines.push_back("Stage " + std::to_string(stage) + ": " + potential +
                        " holds the best evaluation of MPI rank " +
                        std::to_string(published->rank) + ", whose journal " +
                        journal(published->rank) +
                        " says which fitted values lie at or near a bound");
        return lines;
    }
    for (const BoundOccupancy::Mark& m : best.marks)
        lines.push_back(bound_line(
            stage, m.dim < names.size() ? names[m.dim] : logidx::dim_label(m.dim),
            m));
    return lines;
}

}  // namespace tadah::solvers
