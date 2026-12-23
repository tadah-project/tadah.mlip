// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_SOLVERS_ADJOINT_SOLVER_H
#define TADAH_SOLVERS_ADJOINT_SOLVER_H

#include <tadah/core/maths.h>

#include <vector>

namespace tadah::solvers {

/* Dense LDLT solver for the IFT-adjoint system  H . lambda = rhs.
 *
 * H is assembled by `LammpsHessianAssembler` at the
 * relaxed atomic state x*. It is symmetric by construction, with a
 * null-space of (at most) 3 acoustic translation modes on the
 * atom block; box DOFs sit at the tail of the vector and are not
 * part of the projection.
 *
 * - **LDLT, not LLT.** A relaxed-but-not-converged minimiser can
 *   leave small negative pivots on near-zero modes; the symmetric
 *   indefinite factorisation P H P^T = L D L^T (LAPACK dsytrf,
 *   Bunch-Kaufman pivoting; D has 1x1 and 2x2 blocks) handles them
 *   without throwing.
 * - **Acoustic projection.** For each cartesian axis, subtract the
 *   per-axis mean of the atom block from `rhs` before solving;
 *   the translation modes are then orthogonal to the projected rhs.
 *   Skipped when `n_atom_dofs` is 0 (or the constructor's default
 *   sentinel, in which case the whole vector is treated as box DOFs).
 * - **Tikhonov fallback.** If the smallest pivot of the initial LDLT
 *   (`min_pivot()`: the smallest absolute eigenvalue of D's blocks) drops
 *   below `kPivotThreshold` (or D is exactly singular), `kTikhonovBump`
 *   is added to the diagonal once and the system re-factored;
 *   `regularised()` reflects this.
 * - **Zero-rhs fast path.** The observable's `dg_dx_is_zero` flag promises
 *   the rhs is identically zero (e.g. cohesive E per atom at x*).
 *   The solver short-circuits to `lambda = 0` without touching the LDLT.
 */
class DenseAdjointSolver {
public:
    /// Pivot magnitude below which the constructor applies a Tikhonov bump.
    static constexpr double kPivotThreshold = 1.0e-8;
    /// Amount added to the diagonal on the Tikhonov retry.
    static constexpr double kTikhonovBump   = 1.0e-8;

    /* Factorise H. `n_atom_dofs` defaults to -1, in which case the
     * full H is treated as box-only and acoustic projection is
     * skipped; pass the atom-DOF count (3 x n_atoms) explicitly to
     * enable the projection. H may be modified internally on the
     * Tikhonov retry. */
    explicit DenseAdjointSolver(tadah::core::Matrix H, int n_atom_dofs = -1);

    /// lambda = H^-1 . (rhs projected). Resizes `lambda` to H.rows() doubles.
    void solve(const tadah::core::aed_type& rhs, tadah::core::aed_type& lambda);

    /// True if the ctor applied a Tikhonov diagonal bump to make H factorable.
    bool regularised() const { return regularised_; }

    /// The pivot test's value on the initial factorisation of H: the
    /// smallest absolute eigenvalue of the 1x1 and 2x2 blocks of D; 0 when
    /// D is exactly singular or H has no rows.
    double min_pivot() const { return min_pivot_; }

    /// Number of atom DOFs (0..H.rows()) carrying acoustic projection.
    int  n_atom_dofs() const { return n_atom_dofs_; }
    /// Total DOF count, == H.rows() at construction time.
    int  n_total() const     { return n_total_; }

private:
    tadah::core::Matrix factor_;   /* L and D, as dsytrf leaves them */
    std::vector<int>    ipiv_;     /* dsytrf's pivots and block sizes */
    int    n_atom_dofs_ = 0;
    int    n_total_     = 0;
    bool   regularised_ = false;
    double min_pivot_   = 0.0;
};

}  // namespace tadah::solvers

#endif  // TADAH_SOLVERS_ADJOINT_SOLVER_H
