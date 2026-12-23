// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/solvers/adjoint_solver.h>

#include <tadah/core/lapack.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

namespace tadah::solvers {

namespace {

/* Factorises the symmetric A in place, P A P^T = L D L^T (dsytrf, lower
 * triangle), and returns the pivot test's value: the smallest absolute
 * eigenvalue of D's 1x1 and 2x2 blocks, 0 when D is exactly singular
 * (dsytrf's info > 0). */
double factorise(tadah::core::Matrix& A, std::vector<int>& ipiv)
{
    int n = static_cast<int>(A.rows());
    ipiv.assign(static_cast<std::size_t>(n), 0);
    if (n == 0) return 0.0;
    char uplo = 'L';
    int lda = n;
    int info = 0;
    int lwork = -1;
    double wq = 0.0;
    tadah::core::dsytrf_(&uplo, &n, A.data(), &lda, ipiv.data(), &wq, &lwork,
                         &info);
    lwork = std::max(1, static_cast<int>(wq));
    std::vector<double> work(static_cast<std::size_t>(lwork));
    tadah::core::dsytrf_(&uplo, &n, A.data(), &lda, ipiv.data(), work.data(),
                         &lwork, &info);
    if (info < 0) {
        throw std::logic_error(
            "DenseAdjointSolver: dsytrf rejected argument " +
            std::to_string(-info));
    }
    if (info > 0) return 0.0;

    double min_pivot = std::numeric_limits<double>::max();
    for (int k = 0; k < n; ++k) {
        if (ipiv[static_cast<std::size_t>(k)] > 0 || k + 1 == n) {
            /* A 1x1 block. */
            min_pivot = std::min(min_pivot, std::abs(A(k, k)));
        } else {
            /* A 2x2 block in rows k, k+1 (both pivots negative and equal):
             * [a b; b c], eigenvalues m -/+ r. */
            const double a = A(k, k);
            const double b = A(k + 1, k);
            const double c = A(k + 1, k + 1);
            const double m = 0.5 * (a + c);
            const double r = std::hypot(0.5 * (a - c), b);
            min_pivot = std::min({min_pivot, std::abs(m - r), std::abs(m + r)});
            ++k;
        }
    }
    return min_pivot;
}

}  // namespace

DenseAdjointSolver::DenseAdjointSolver(tadah::core::Matrix H, int n_atom_dofs)
    : n_atom_dofs_(n_atom_dofs < 0 ? 0 : n_atom_dofs),
      n_total_(static_cast<int>(H.rows()))
{
    if (H.rows() != H.cols()) {
        throw std::runtime_error("DenseAdjointSolver: H must be square");
    }
    if (n_atom_dofs_ > n_total_) {
        throw std::runtime_error(
            "DenseAdjointSolver: n_atom_dofs exceeds H.rows()");
    }

    factor_ = H;
    min_pivot_ = factorise(factor_, ipiv_);

    /* An empty H, or one whose D is exactly singular, also takes the
     * bump (min_pivot_ 0). */
    if (min_pivot_ < kPivotThreshold) {
        for (int i = 0; i < n_total_; ++i) H(i, i) += kTikhonovBump;
        factor_ = std::move(H);
        regularised_ = true;
        if (n_total_ > 0 && factorise(factor_, ipiv_) == 0.0) {
            throw std::runtime_error(
                "DenseAdjointSolver: LDLT failed even after Tikhonov bump");
        }
    }
}

void DenseAdjointSolver::solve(const tadah::core::aed_type& rhs,
                               tadah::core::aed_type& lambda)
{
    if (rhs.size() != static_cast<std::size_t>(n_total_)) {
        throw std::runtime_error(
            "DenseAdjointSolver: rhs size does not match H.rows()");
    }

    /* Fast-path: identically-zero rhs => lambda = 0. Pairs with
     * `ObservableHandle::dg_dx_is_zero` so the caller can
     * skip the call entirely; this catch is the defensive belt. */
    if (std::all_of(rhs.begin(), rhs.end(),
                    [](double v) { return v == 0.0; })) {
        lambda = tadah::core::aed_type(static_cast<std::size_t>(n_total_));
        return;
    }

    tadah::core::aed_type r(rhs);

    /* Acoustic translation-mode projection. For each cartesian axis,
     * subtract the per-axis mean of the atom block. The mode vectors
     * are (1,0,0,1,0,0,...), (0,1,0,...), (0,0,1,...) on the atom block and
     * zero on the box block; orthogonalising rhs against them lets the
     * LDLT solve absorb the null-space without polluting box DOFs. */
    if (n_atom_dofs_ > 0 && (n_atom_dofs_ % 3 == 0)) {
        const int N = n_atom_dofs_ / 3;
        for (int axis = 0; axis < 3; ++axis) {
            double sum = 0.0;
            for (int i = 0; i < N; ++i) sum += r(3 * i + axis);
            const double mean = sum / static_cast<double>(N);
            for (int i = 0; i < N; ++i) r(3 * i + axis) -= mean;
        }
    }

    char uplo = 'L';
    int n = n_total_;
    int nrhs = 1;
    int info = 0;
    tadah::core::dsytrs_(&uplo, &n, &nrhs, factor_.data(), &n, ipiv_.data(),
                         r.ptr(), &n, &info);
    if (info < 0) {
        throw std::logic_error(
            "DenseAdjointSolver: dsytrs rejected argument " +
            std::to_string(-info));
    }
    lambda = std::move(r);
}

}  // namespace tadah::solvers
