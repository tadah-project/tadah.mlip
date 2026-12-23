// SPDX-License-Identifier: LGPL-2.1-or-later
// Small dense-algebra helpers for the tests of the adjoint gradient, on
// Tadah!'s own vector and matrix types (tadah::core::aed_type, the
// column-major tadah::core::Matrix) and LAPACK.
#ifndef TADAH_SOLVERS_TESTS_DENSE_TEST_SUPPORT_H
#define TADAH_SOLVERS_TESTS_DENSE_TEST_SUPPORT_H

#include <tadah/core/finite.h>
#include <tadah/core/lapack.h>
#include <tadah/core/maths.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace solvers_test {

using tadah::core::aed_type;
using tadah::core::Matrix;

/* n x n identity times s. */
inline Matrix identity(std::size_t n, double s = 1.0)
{
    Matrix m(n, n);
    for (std::size_t i = 0; i < n; ++i) m(i, i) = s;
    return m;
}

/* A vector of n copies of v. */
inline aed_type filled(std::size_t n, double v)
{
    aed_type x(n);
    for (std::size_t i = 0; i < n; ++i) x(i) = v;
    return x;
}

/* The larger of m and |x|; infinity when x is not finite (tested on its
 * bits: a fast-math build may fold std::isfinite to true), so that a NaN
 * fails every tolerance below. */
inline double max_abs_step(double m, double x)
{
    if (!tadah::core::is_finite(x))
        return std::numeric_limits<double>::infinity();
    return std::max(m, std::abs(x));
}

/* Largest absolute entry; 0 for an empty vector. */
inline double max_abs(const aed_type& v)
{
    double m = 0.0;
    for (const double x : v) m = max_abs_step(m, x);
    return m;
}

/* Largest absolute entry of a - b (equal sizes). */
inline double max_abs_diff(const aed_type& a, const aed_type& b)
{
    if (a.size() != b.size())
        throw std::invalid_argument("max_abs_diff: sizes differ");
    double m = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
        m = max_abs_step(m, a(i) - b(i));
    return m;
}

/* Largest |m(i, j) - m(j, i)| of a square matrix. */
inline double max_asymmetry(const Matrix& m)
{
    double a = 0.0;
    for (std::size_t j = 0; j < m.cols(); ++j)
        for (std::size_t i = 0; i < m.rows(); ++i)
            a = max_abs_step(a, m(i, j) - m(j, i));
    return a;
}

/* x = A^-1 b for a symmetric positive definite A (LAPACK dposv, Cholesky):
 * a solve independent of the solver under test. */
inline aed_type solve_spd(Matrix A, aed_type b)
{
    int n = static_cast<int>(A.rows());
    int nrhs = 1;
    int info = 0;
    char uplo = 'L';
    if (n > 0)
        tadah::core::dposv_(&uplo, &n, &nrhs, A.data(), &n, b.ptr(), &n,
                            &info);
    if (info != 0)
        throw std::runtime_error("solve_spd: dposv info " +
                                 std::to_string(info));
    return b;
}

/* The eigenvalues of a symmetric matrix, ascending (LAPACK dsyev). */
inline std::vector<double> symmetric_eigenvalues(Matrix A)
{
    const int n = static_cast<int>(A.rows());
    std::vector<double> w(static_cast<std::size_t>(n));
    if (n == 0) return w;
    const char jobz = 'N';
    const char uplo = 'L';
    int info = 0;
    int lwork = -1;
    double wq = 0.0;
    tadah::core::dsyev_(&jobz, &uplo, &n, A.data(), &n, w.data(), &wq, &lwork,
                        &info);
    lwork = std::max(1, static_cast<int>(wq));
    std::vector<double> work(static_cast<std::size_t>(lwork));
    tadah::core::dsyev_(&jobz, &uplo, &n, A.data(), &n, w.data(), work.data(),
                        &lwork, &info);
    if (info != 0)
        throw std::runtime_error("symmetric_eigenvalues: dsyev info " +
                                 std::to_string(info));
    return w;
}

}  // namespace solvers_test

#endif  // TADAH_SOLVERS_TESTS_DENSE_TEST_SUPPORT_H
