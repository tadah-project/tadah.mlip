// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef M_PREDICT_H
#define M_PREDICT_H

#include <tadah/core/core_types.h>

#include <algorithm>
#include <cstddef>

namespace tadah {
namespace models {

class M_Predict {
    public:

        virtual ~M_Predict() {}

        /** \brief Predict local energy of an atom or bond energy.
         *
         *  The result depends on how aed is computed.
         *
         *  If it is computed between a pair of atoms than the result is a bond energy.
         *
         *  If aed contains sum over all nearest neighbours than the result is
         *  a local atomic energy \f$ E_i \f$.
         * */
        virtual double epredict(const tadah::core::aed_type &aed) const=0;

        /** \brief Predict force between a pair of atoms in a k-direction. */
        virtual double fpredict(const tadah::core::fd_type &fdij, const tadah::core::aed_type &aedi, size_t k) const=0;

        /** \brief Predict force between a pair of atoms. */

        virtual tadah::core::force_type fpredict(const tadah::core::fd_type &fdij,
                const tadah::core::aed_type &aedi) const=0;

        /** \brief The gradient of epredict() with respect to the
         *  descriptor, grad(c) = dE/d aed(c), written to the aed.size()
         *  values of @p grad (Function_Base::egradient()).
         *
         *  fpredict() is linear in the force descriptor: component k of
         *  fpredict(fd, aed) is -sum_c grad(c) fd(c, k). The default
         *  derives the gradient from fpredict(), three components per
         *  call; a model that holds its function and weights overrides it
         *  with the function's own. */
        virtual void egradient(const tadah::core::aed_type &aed,
                               tadah::core::aed_type &grad) const {
            const std::size_t n = aed.size();
            tadah::core::fd_type fd(n);
            for (std::size_t c0 = 0; c0 < n; c0 += 3) {
                fd.set_zero();
                const std::size_t m = std::min<std::size_t>(3, n - c0);
                for (std::size_t k = 0; k < m; ++k) fd(c0 + k, k) = 1.0;
                const tadah::core::force_type v = fpredict(fd, aed);
                for (std::size_t k = 0; k < m; ++k) grad[c0 + k] = -v(k);
            }
        }
};
} // namespace models
} // namespace tadah
#endif
