// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/*
 * noise_calibration.h -- the evaluations of the noise calibration
 * (CALIBRATION of a NOISE block): the seed point, evaluated n times.
 *
 * On several MPI ranks every rank makes its own n evaluations, and the
 * ranks agree after each one on how it ended (agree_on_rank_stop,
 * run_stop.h). An exception that leaves an evaluation on one rank -- a
 * signal stop, a best potential that could not be saved -- therefore ends
 * the calibration of every rank once the evaluations then running have
 * ended, and no rank enters the solver's collectives without the others.
 * The price is that each evaluation starts when the slowest rank has ended
 * the one before.
 */

#include <tadah/solvers/run_stop.h>

#include <cstddef>
#include <exception>
#include <string>
#include <vector>

namespace tadah::solvers {

/** The losses of @p n evaluations of @p host at @p seed. A collective on
 *  several MPI ranks: every rank calls it with the same @p n. Throws as
 *  agree_on_rank_stop() does when an evaluation throws on any rank. */
template <class Host, class Vec>
std::vector<double> noise_calibration_losses(const Host& host,
                                             const Vec& seed, std::size_t n)
{
    /* The losses of the evaluations made: n is up to INT_MAX, and room
     * for all of them (16 GiB) is not taken before the first. */
    std::vector<double> losses;
    for (std::size_t i = 0; i < n; ++i) {
        std::exception_ptr error;
        try {
            losses.push_back(host(seed));
        } catch (...) {
            error = std::current_exception();
        }
        agree_on_rank_stop(error, [] {
            return std::string(
                "the noise calibration failed on another MPI rank");
        });
    }
    return losses;
}

}  // namespace tadah::solvers
