// SPDX-License-Identifier: LGPL-2.1-or-later
/*
 * The end of a run of tadah train says why the solver of a stage stopped,
 * from the run's status (the journal's "Solver status"): "converged" for
 * a tolerance, "stopped at" MAXEVAL, MAXTIME or STOPVAL for a limit, in the
 * forms of NLopt, of the drivers of run_end.h and of ASA, with a note after
 * the reason; "stopped" for every other ending. A fitted value at a bound
 * is named with its value, its side and its bound; the values named are
 * those of the potential that the run wrote: the marks of this rank's best
 * when that rank published it at that evaluation, else one line that names
 * the journal of the rank that did.
 * Before the change: no such line; why a search stopped and a value at a
 * bound were in the journal alone. Before the fix of the ranks: on several
 * MPI ranks the marks of rank 0's best stood for a potential that another
 * rank had published.
 */

#include "catch2/catch.hpp"

#include <tadah/solvers/bound_audit.h>
#include <tadah/solvers/run_end.h>

#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using tadah::solvers::BoundMarks;
using tadah::solvers::BoundOccupancy;
using tadah::solvers::bound_line;
using tadah::solvers::bound_lines;
using tadah::solvers::solver_end_line;
namespace durable_best = tadah::solvers::durable_best;

TEST_CASE("solver_end_line: converged, stopped at a limit, or stopped, "
          "with the run's status",
          "[run_end]") {
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"XTOL_REACHED -- parameter tolerance converged", "converged"},
      {"FTOL_REACHED -- function tolerance converged", "converged"},
      {"DLIB:BFGS: FTOL_ABS reached", "converged"},
      {"DLIB:BFGS: tol_gradinf reached", "converged"},
      {"TADAH:ANNEAL: FTOL plateau", "converged"},
      {"MAXEVAL_REACHED -- maximum evaluations exhausted",
       "stopped at MAXEVAL"},
      {"MAXTIME_REACHED -- maximum time exhausted", "stopped at MAXTIME"},
      {"STOPVAL_REACHED -- objective below stopval threshold",
       "stopped at STOPVAL"},
      {"TADAH:GRID: MAXEVAL reached", "stopped at MAXEVAL"},
      {"DLIB:GFS: MAXTIME exceeded", "stopped at MAXTIME"},
      {"TADAH:ANNEAL_PT: STOPVAL reached", "stopped at STOPVAL"},
      {"ASA: MAXEVAL reached", "stopped at MAXEVAL"},
      // A note after the reason: the failed starts of MULTISTART.
      {"DLIB:BFGS: MAXEVAL reached (1 of 3 starts failed; the WARNING "
       "lines give the reasons)",
       "stopped at MAXEVAL"},
      {"XTOL_REACHED -- parameter tolerance converged (1 of 3 starts "
       "failed; the WARNING lines give the reasons)",
       "converged"},
      // Neither a tolerance nor a limit.
      {"TADAH:GRID: all grid points evaluated", "stopped"},
      {"TADAH:ANNEAL: T_MIN reached", "stopped"},
      {"DLIB:BFGS: no step within the bounds", "stopped"},
      {"SUCCESS -- generic success", "stopped"},
      {"STOPPED -- nlopt roundoff-limited", "stopped"},
      {"STOPPED -- no usable gradient: the loss is not finite", "stopped"},
      {"STOPPED -- stagnation: no new best in 50 evaluations after 2 "
       "restart(s)",
       "stopped"},
      {"STOPPED -- no evaluation produced a usable loss", "stopped"},
      {"SHUTDOWN (SIGTERM)", "stopped"},
      // A reason that names a limit inside another ending is no limit.
      {"STOPPED -- no usable gradient: MAXEVAL reached", "stopped"}};
  for (const auto &[status, how] : cases) {
    INFO(status);
    CHECK(solver_end_line(2, status) ==
          "Stage 2: the solver " + how + " (" + status + ")");
  }
}

TEST_CASE("bound_line: the value to six digits, its side and its bound; a "
          "lower bound that RHOFORM sets",
          "[run_end]") {
  BoundOccupancy::Mark m;
  m.hi = true;
  m.real_value = 4.5;
  m.real_bound = 4.5;
  CHECK(bound_line(2, "RCUT2B (1)", m) ==
        "Stage 2: RCUT2B (1) 4.5 lies at its upper bound 4.5");
  // The value with six significant digits: a best one unit in the last
  // place below its bound, the rounding of its map, is at it.
  m.real_value = 4.8999999999999995;
  m.real_bound = 4.9;
  m.gap_real = 1.1e-16 / 0.9;
  CHECK(bound_line(2, "RCUT2B (1)", m) ==
        "Stage 2: RCUT2B (1) 4.9 lies at its upper bound 4.9");
  // A value off its bound lies near it, with its distance as a share of
  // the width of the bounds: 4.9 less 0.00123457 over a width of 0.9 is
  // 0.137 %.
  m.real_value = 4.89876543;
  m.gap_real = 0.00123457 / 0.9;
  CHECK(bound_line(2, "RCUT2B (1)", m) ==
        "Stage 2: RCUT2B (1) 4.89877 lies near its upper bound 4.9 (0.14 % "
        "of the width of its bounds away)");
  m.hi = false;
  m.real_value = 2.01;
  m.real_bound = 2.0;
  m.gap_real = 0.01 / 1.0;
  CHECK(bound_line(2, "CGRID2B (3)", m) ==
        "Stage 2: CGRID2B (3) 2.01 lies near its lower bound 2 (1 % of the "
        "width of its bounds away)");
  // A value that reads as its bound at six digits and is not on it is
  // written in full: the solver ended inside its bounds.
  m.real_value = 2.0000001;
  m.gap_real = 1e-7;
  CHECK(bound_line(2, "CGRID2B (3)", m) ==
        "Stage 2: CGRID2B (3) 2.0000001 lies near its lower bound 2 (less "
        "than 0.01 % of the width of its bounds away)");
  // 6.999998 under the bounds 4 and 7 is not at the bound either.
  m.hi = true;
  m.real_value = 6.999998;
  m.real_bound = 7.0;
  m.gap_real = 0.000002 / 3.0;
  CHECK(bound_line(2, "RCUTMB (1)", m) ==
        "Stage 2: RCUTMB (1) 6.999998 lies near its upper bound 7 (less than "
        "0.01 % of the width of its bounds away)");
  // The distance is that of the real coordinate, whatever the shape of the
  // value: 9 under the bounds 0.01 and 10, a share of 1 / 9.99, not of the
  // width of their logarithms.
  m.real_value = 9.0;
  m.real_bound = 10.0;
  m.gap_real = 1.0 / 9.99;
  CHECK(bound_line(2, "SGRID2B (1)", m) ==
        "Stage 2: SGRID2B (1) 9 lies near its upper bound 10 (10 % of the "
        "width of its bounds away)");
  // Bounds ten decades apart under LOG: 1.5e-08 above 1e-08 is a tiny share
  // of the real width, but 1.8 % of the width in the logarithm, so it is
  // not at the bound.
  m.hi = false;
  m.real_value = 1.5e-8;
  m.real_bound = 1e-8;
  m.gap_real = 0.5e-8 / 100.0;
  m.gap_u = std::log(1.5) / std::log(1e10);
  CHECK(bound_line(2, "SGRID2B (1)", m) ==
        "Stage 2: SGRID2B (1) 1.5e-08 lies near its lower bound 1e-08 (less "
        "than 0.01 % of the width of its bounds away)");
  m.gap_u = 0.0;
  m.real_value = 0.0;
  m.real_bound = 0.0;
  m.gap_real = 0.0;
  m.hard = true;
  CHECK(bound_line(2, "AMPGRIDMB (2)", m) ==
        "Stage 2: AMPGRIDMB (2) 0 lies at its lower bound 0, the least "
        "value that its RHOFORM allows");
  // A value near a lower bound that RHOFORM sets keeps both statements.
  m.real_value = 0.004;
  m.gap_real = 0.004 / 0.5;
  CHECK(bound_line(2, "AMPGRIDMB (2)", m) ==
        "Stage 2: AMPGRIDMB (2) 0.004 lies near its lower bound 0 (0.8 % of "
        "the width of its bounds away), the least value that its RHOFORM "
        "allows");
}

TEST_CASE("bound_lines: the values at a bound of the potential that the run "
          "wrote, from this rank's best when it is the potential, else the "
          "journal of the rank that found it",
          "[run_end]") {
  BoundMarks best;
  best.eval = 12;
  BoundOccupancy::Mark m;
  m.dim = 1;
  m.hi = true;
  m.real_value = 6.5;
  m.real_bound = 6.5;
  best.marks.push_back(m);
  const std::vector<std::string> names{"RCUT2B (1)", "RCUTMB (1)"};
  const auto journal = [](int rank) {
    return "train.log.r" + std::to_string(rank);
  };
  durable_best::Key key;
  key.rank = 0;
  key.eval = 12;
  // The potential is this rank's best: its marks.
  CHECK(bound_lines(2, names, best, 0, "best_pot.tadah", key, journal) ==
        std::vector<std::string>{
            "Stage 2: RCUTMB (1) 6.5 lies at its upper bound 6.5"});
  // Another rank found it: the journal of that rank, and no mark of this
  // rank's best.
  key.rank = 1;
  key.eval = 40;
  CHECK(bound_lines(2, names, best, 0, "best_pot.tadah", key, journal) ==
        std::vector<std::string>{
            "Stage 2: best_pot.tadah holds the best evaluation of MPI rank 1, "
            "whose journal train.log.r1 says which fitted values lie at or "
            "near a bound"});
  // The same evaluation number on another rank is another evaluation.
  key.eval = 12;
  CHECK(bound_lines(2, names, best, 0, "best_pot.tadah", key, journal)
            .front()
            .find("MPI rank 1") != std::string::npos);
  // This rank, but not its latest best: the journal of this rank.
  key.rank = 0;
  key.eval = 7;
  CHECK(bound_lines(2, names, best, 0, "best_pot.tadah", key, journal) ==
        std::vector<std::string>{
            "Stage 2: best_pot.tadah holds the best evaluation of MPI rank 0, "
            "whose journal train.log.r0 says which fitted values lie at or "
            "near a bound"});
  // No potential: nothing, also with marks.
  CHECK(bound_lines(2, names, best, 0, "best_pot.tadah", std::nullopt,
                    journal)
            .empty());
  // The potential is this rank's best without a value at a bound: nothing.
  key.eval = 12;
  CHECK(bound_lines(2, names, BoundMarks{{}, 12}, 0, "best_pot.tadah", key,
                    journal)
            .empty());
}
