// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/*
 * host_messages.h -- journal lines of NFP_Host that a script may read, built
 * in one place so that the host writes them and the tests pin them from the
 * same text.
 *
 *   evaluation_error_warning   the WARNING of an evaluation that stopped on
 *                              an error (NFP_Host::operator(): it scores
 *                              FAILSCORE)
 *   result_gap_warning         the WARNING of the result writer when
 *                              evaluations did not return within its
 *                              time limit and it passes over them
 */

#include <cstddef>
#include <cstdint>
#include <string>

namespace tadah::solvers {

/* "eval <iter>: the evaluation stopped on an error and scores FAILSCORE:
 * <what>". */
inline std::string evaluation_error_warning(std::size_t iter,
                                            const std::string& what)
{
    return "eval " + std::to_string(iter) +
           ": the evaluation stopped on an error and scores FAILSCORE: " +
           what;
}

/* "eval <iter>: the evaluation stopped on an error that carries no message
 * and scores FAILSCORE": an exception that is not a std::exception. */
inline std::string evaluation_error_warning(std::size_t iter)
{
    return "eval " + std::to_string(iter) +
           ": the evaluation stopped on an error that carries no message "
           "and scores FAILSCORE";
}

/* The evaluations [first, next) did not return within @p seconds:
 * "result files: evaluation <first> did not return within <s> s; its rows
 * come later, out of order, if it returns", or "evaluations <first> to
 * <next - 1> ... their rows ... if they return", followed by " (stages still
 * running: [<stuck_stages>])" when @p stuck_stages is not empty. */
inline std::string result_gap_warning(std::size_t first, std::size_t next,
                                      std::int64_t seconds,
                                      const std::string& stuck_stages)
{
    const bool one = next == first + 1;
    return "result files: " +
           (one ? "evaluation " + std::to_string(first)
                : "evaluations " + std::to_string(first) + " to " +
                      std::to_string(next - 1)) +
           " did not return within " + std::to_string(seconds) + " s; " +
           (one ? "its rows come later, out of order, if it returns"
                : "their rows come later, out of order, if they return") +
           (stuck_stages.empty()
                ? std::string{}
                : " (stages still running: [" + stuck_stages + "])");
}

}  // namespace tadah::solvers
