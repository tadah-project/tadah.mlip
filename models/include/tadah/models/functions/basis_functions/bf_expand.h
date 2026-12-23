// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef BF_EXPAND_H
#define BF_EXPAND_H
#include <tadah/models/functions/basis_functions/bf_base.h>

namespace tadah {
namespace models {

/**
 * @brief Each descriptor component and its square:
 * \f$ E = \sum_p (c_{p1} x_p + c_{p2} x_p^2) \f$.
 *
 * Its MPARAMS value is K, the number of terms of each component: 2, the
 * one value it takes. The linear parameters are those of BF_Linear, one
 * per component in descriptor order, then one per square in the same
 * order. An intercept column of BIAS true is its own square and gets
 * none: a descriptor of D components with N intercept columns has
 * 2D - N linear parameters.
 */
struct BF_Expand : public virtual BF_Base {

    /** @brief K = 2 and no intercept components (the registry's instance,
     *  which states mparams()). */
    BF_Expand();

    /**
     * @brief K from MPARAMS (1) and N from BIAS and ATOM of @p c.
     * @throws std::runtime_error without MPARAMS, or with K other than 2.
     */
    BF_Expand(const tadah::core::Context &c);

    std::string label = "BF_Expand"; ///< Label identifying the basis function.

    std::string get_label() const override;

    /** \brief K, an integer > 0. See Function_Base::mparams(). */
    std::vector<MParamSlot> mparams() const override;

    /** \brief The descriptor's intercept columns, 0 .. N-1, as BF_Linear's.
     *  See Function_Base::intercept_columns(). */
    std::vector<size_t> intercept_columns(const tadah::core::Context &c) const override;

    /** @brief dsize linear weights and dsize - N squares: 2 dsize - N. */
    std::size_t weights_count(std::size_t dsize) const override;

    double epredict(const tadah::core::t_type &weights,
                    const tadah::core::aed_type &aed) const override;

    double fpredict(const tadah::core::t_type &weights, const tadah::core::fd_type &fdij,
                    const tadah::core::aed_type &aedi, const size_t k) const override;

    tadah::core::force_type fpredict(const tadah::core::t_type &weights,
                                     const tadah::core::fd_type &fdij,
                                     const tadah::core::aed_type &aedi) const override;

    /** \brief grad(p) = c_p1 + 2 c_p2 x_p (c_p1 alone for p < N). See
     *  Function_Base::egradient(). */
    void egradient(const tadah::core::t_type &weights, const tadah::core::aed_type &aed,
                   tadah::core::aed_type &grad) const override;

    /** @brief N, the intercept components, which get no square. */
    std::size_t intercepts() const { return n_int; }

private:
    int K = 2;
    std::size_t n_int = 0;
};
} // namespace models
} // namespace tadah
#endif
