// SPDX-License-Identifier: LGPL-2.1-or-later
// DenseAdjointSolver tests.
//
// No LAMMPS, no pair_tadah. The solver is the
// LDLT-driven half of the IFT chain, fed by the Hessian
// (LammpsHessianAssembler) and the observable rhs (ObservableHandle);
// verifying it in isolation lets the sims_grad chain rule trust the
// result.

#include "catch2/catch.hpp"

#include "dense_test_support.h"

#include <tadah/core/finite.h>
#include <tadah/solvers/adjoint_solver.h>

#include <algorithm>
#include <cmath>

using solvers_test::aed_type;
using solvers_test::Matrix;
using solvers_test::identity;
using solvers_test::max_abs;
using solvers_test::max_abs_diff;

TEST_CASE("adjoint_solver — diagonal-plus-noise H: λ matches H.inverse() · rhs "
          "to 1e-12",
          "[adjoint_solver][adjoint]")
{
    const std::size_t n = 12;
    /* Deterministic small symmetric perturbation of 100 I. */
    Matrix H = identity(n, 100.0);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j)
            H(i, j) += 0.5 * (0.01 * std::sin(0.5 * i + 0.3 * j) +
                              0.01 * std::sin(0.5 * j + 0.3 * i));

    aed_type rhs(n);
    for (std::size_t i = 0; i < n; ++i) rhs(i) = 0.7 + 0.13 * i;

    /* n_atom_dofs=0 disables acoustic projection; we want a clean
     * matrix-inverse comparison without rhs being clipped. */
    tadah::solvers::DenseAdjointSolver solver(H, /*n_atom_dofs=*/0);
    aed_type lambda;
    solver.solve(rhs, lambda);
    CHECK_FALSE(solver.regularised());

    /* H^-1 rhs by an independent route: Cholesky (H is positive
     * definite). */
    const aed_type expected = solvers_test::solve_spd(H, rhs);
    const double rel = max_abs_diff(lambda, expected)
                       / std::max(1.0, max_abs(expected));
    CHECK(rel < 1e-12);
}

TEST_CASE("adjoint_solver — zero rhs returns zero λ via fast-path "
          "(no factorisation use)",
          "[adjoint_solver][adjoint]")
{
    const Matrix H = identity(6, 2.0);
    tadah::solvers::DenseAdjointSolver solver(H);
    const aed_type zero(6);
    aed_type lambda;
    solver.solve(zero, lambda);
    REQUIRE(lambda.size() == 6);
    CHECK(max_abs(lambda) == 0.0);
}

TEST_CASE("adjoint_solver — acoustic translation in rhs is projected out: "
          "λ identical with/without the constant shift",
          "[adjoint_solver][adjoint]")
{
    const int Natoms = 3;
    const int n_atom = 3 * Natoms;
    const int n_box  = 1;
    const std::size_t n = n_atom + n_box;

    Matrix H = identity(n, 10.0);
    /* Tri-diagonal coupling so the solve isn't trivial. */
    for (std::size_t i = 0; i + 1 < n; ++i) {
        H(i, i + 1) = 0.1;
        H(i + 1, i) = 0.1;
    }

    aed_type rhs1(n);
    for (std::size_t i = 0; i < n; ++i) rhs1(i) = 0.5 * (i + 1) - 1.0;

    /* rhs2 = rhs1 + uniform x-translation on the atom block. After
     * acoustic projection, both rhs vectors project to the same point
     * in row-space → λ must be identical. */
    aed_type rhs2 = rhs1;
    for (int i = 0; i < Natoms; ++i) rhs2(3 * i + 0) += 1.23;

    tadah::solvers::DenseAdjointSolver solver(H, n_atom);
    aed_type lam1, lam2;
    solver.solve(rhs1, lam1);
    solver.solve(rhs2, lam2);

    CHECK(max_abs_diff(lam1, lam2) < 1e-10);
}

TEST_CASE("adjoint_solver — Tikhonov bump kicks in on near-singular H",
          "[adjoint_solver][adjoint]")
{
    const std::size_t n = 4;
    Matrix H = identity(n);
    /* Drive the smallest pivot below kPivotThreshold (1e-8). */
    H(0, 0) = 1e-15;

    tadah::solvers::DenseAdjointSolver solver(H, 0);
    CHECK(solver.regularised());
    CHECK(solver.min_pivot() == 1e-15);

    /* After regularisation, the system is still solvable and gives a
     * sensible answer on a well-conditioned rhs (the rhs entry on the
     * tiny diagonal is effectively absorbed by the Tikhonov bump). */
    const aed_type rhs = solvers_test::filled(n, 1.0);
    aed_type lambda;
    solver.solve(rhs, lambda);
    /* Bits, not std::isfinite: a fast-math build may fold that to true. */
    CHECK(std::all_of(lambda.begin(), lambda.end(),
                      [](double x) { return tadah::core::is_finite(x); }));
}

TEST_CASE("adjoint_solver — an exactly singular H takes the Tikhonov bump "
          "and solves the bumped system",
          "[adjoint_solver][adjoint]")
{
    /* Pins: a zero row and column (D exactly singular, dsytrf's info > 0)
     * gives min_pivot() 0, the bump, and lambda = rhs / (H + 1e-8 I): 1e8
     * on the zero row, 1/2 elsewhere. */
    Matrix H = identity(3, 2.0);
    H(1, 1) = 0.0;
    tadah::solvers::DenseAdjointSolver solver(H, 0);
    CHECK(solver.regularised());
    CHECK(solver.min_pivot() == 0.0);

    aed_type lambda;
    solver.solve(solvers_test::filled(3, 1.0), lambda);
    CHECK(lambda(0) == Approx(1.0 / (2.0 + 1e-8)).epsilon(1e-14));
    CHECK(lambda(1) == Approx(1e8).epsilon(1e-12));
    CHECK(lambda(2) == Approx(1.0 / (2.0 + 1e-8)).epsilon(1e-14));
}

TEST_CASE("adjoint_solver — a well-conditioned indefinite H with a zero "
          "diagonal is solved without the Tikhonov bump",
          "[adjoint_solver][adjoint]")
{
    /* H = [0 1; 1 0] (+) 3: eigenvalues -1, 1, 3. The factorisation takes
     * the leading block as one 2x2 pivot, whose eigenvalues are -1 and 1,
     * so the pivot test sees 1 and leaves H as it is.
     * Pins: not regularised, min_pivot() 1, lambda (2, 1, 1) exactly for
     * rhs (1, 2, 3).
     * Before the change: the factorisation with 1x1 pivots only stops at
     * the zero diagonal; the solver bumped the diagonal (regularised) and
     * solved H + 1e-8 I. */
    Matrix H(3, 3);
    H(0, 1) = 1.0;
    H(1, 0) = 1.0;
    H(2, 2) = 3.0;
    tadah::solvers::DenseAdjointSolver solver(H, 0);
    CHECK_FALSE(solver.regularised());
    CHECK(solver.min_pivot() == Approx(1.0).epsilon(1e-15));

    aed_type lambda;
    solver.solve(aed_type{1.0, 2.0, 3.0}, lambda);
    CHECK(lambda(0) == Approx(2.0).epsilon(1e-15));
    CHECK(lambda(1) == Approx(1.0).epsilon(1e-15));
    CHECK(lambda(2) == Approx(1.0).epsilon(1e-15));
}

TEST_CASE("adjoint_solver — the pivot test of a diagonal H is its smallest "
          "absolute diagonal entry",
          "[adjoint_solver][adjoint]")
{
    /* Pins: diag(5, -2e-8, 3) passes the pivot test (|-2e-8| >= 1e-8) and
     * diag(5, -5e-9, 3) does not. */
    Matrix H = identity(3, 5.0);
    H(2, 2) = 3.0;
    H(1, 1) = -2e-8;
    tadah::solvers::DenseAdjointSolver pass(H, 0);
    CHECK(pass.min_pivot() == 2e-8);
    CHECK_FALSE(pass.regularised());
    H(1, 1) = -5e-9;
    tadah::solvers::DenseAdjointSolver bump(H, 0);
    CHECK(bump.min_pivot() == 5e-9);
    CHECK(bump.regularised());
}

TEST_CASE("adjoint_solver — round-trip H·λ ≈ rhs_projected within 1e-8",
          "[adjoint_solver][adjoint]")
{
    const int Natoms = 4;
    const int n_atom = 3 * Natoms;
    const int n_box  = 1;
    const std::size_t n = n_atom + n_box;

    Matrix H = identity(n, 10.0);
    for (std::size_t i = 0; i + 1 < n; ++i) {
        H(i, i + 1) = 0.05;
        H(i + 1, i) = 0.05;
    }

    aed_type rhs(n);
    for (std::size_t i = 0; i < n; ++i)
        rhs(i) = (i % 2 == 0 ? 1.0 : -1.0) * 0.3 * (i + 1);

    tadah::solvers::DenseAdjointSolver solver(H, n_atom);
    aed_type lambda;
    solver.solve(rhs, lambda);

    /* Manually project rhs the same way the solver does (per-axis
     * centroid subtraction over the atom block) to verify the round
     * trip on the projected system, not the raw rhs. */
    aed_type rhs_proj = rhs;
    for (int axis = 0; axis < 3; ++axis) {
        double sum = 0.0;
        for (int i = 0; i < Natoms; ++i) sum += rhs_proj(3 * i + axis);
        const double mean = sum / static_cast<double>(Natoms);
        for (int i = 0; i < Natoms; ++i) rhs_proj(3 * i + axis) -= mean;
    }

    const double diff = max_abs_diff(H * lambda, rhs_proj);
    CHECK(diff < 1e-8);
}

TEST_CASE("adjoint_solver — rejects size mismatches and non-square H",
          "[adjoint_solver][adjoint]")
{
    const Matrix Hsq = identity(5);
    Matrix Hnon(5, 3);
    for (std::size_t i = 0; i < 3; ++i) Hnon(i, i) = 1.0;

    CHECK_THROWS_AS(tadah::solvers::DenseAdjointSolver(Hnon, 0),
                    std::runtime_error);

    /* n_atom_dofs > rows is rejected. */
    CHECK_THROWS_AS(tadah::solvers::DenseAdjointSolver(Hsq, 6),
                    std::runtime_error);

    /* Once constructed, solve() rejects rhs-size mismatch. */
    tadah::solvers::DenseAdjointSolver s(Hsq, 0);
    const aed_type bad_rhs = solvers_test::filled(3, 1.0);
    aed_type lambda;
    CHECK_THROWS_AS(s.solve(bad_rhs, lambda), std::runtime_error);
}

TEST_CASE("adjoint_solver — multiple solves on the same factorisation "
          "stay consistent (factorisation isn't invalidated between calls)",
          "[adjoint_solver][adjoint]")
{
    const std::size_t n = 8;
    Matrix H = identity(n, 5.0);
    for (std::size_t i = 0; i + 1 < n; ++i) {
        H(i, i + 1) = 0.2;
        H(i + 1, i) = 0.2;
    }

    tadah::solvers::DenseAdjointSolver solver(H, 0);

    const aed_type rhs1 = solvers_test::filled(n, 1.0);
    aed_type rhs2(n);
    for (std::size_t i = 0; i < n; ++i) rhs2(i) = std::cos(0.5 * i);

    aed_type lam1, lam2, lam1_again;
    solver.solve(rhs1, lam1);
    solver.solve(rhs2, lam2);
    solver.solve(rhs1, lam1_again);

    CHECK(max_abs_diff(lam1, lam1_again) < 1e-14);

    /* Linearity: H · (lam1 + lam2) = rhs1 + rhs2. */
    const aed_type lam_sum = lam1 + lam2;
    const aed_type rhs_sum = rhs1 + rhs2;
    const double diff = max_abs_diff(H * lam_sum, rhs_sum);
    CHECK(diff < 1e-10);
}
