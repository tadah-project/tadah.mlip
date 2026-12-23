// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/*
 * result_drain.h -- the drains of NFP_Host's ordered result buffer.
 *
 * While a run is going (drain_ready_results, called by
 * NFP_Host::submit_result), queued results are written in iteration order,
 * and the writer stops at a missing iteration: the evaluation that owns it
 * may still be running. When the iteration stays missing for longer than a
 * limit (result_wait_limit_ms), the writer passes over it with a journal
 * warning. A result that arrives after its iteration was passed over is
 * late: it is written at once, out of order, and leaves the buffer, so the
 * buffer holds only iterations at or above the cursor.
 *
 * At the end of the run (drain_remaining_results, called by
 * NFP_Host::flush_remaining) nothing is running any more, and stopping at a
 * missing iteration would silently drop every later row. The final drain
 * therefore writes the contiguous rows first and then every row still
 * buffered, in iteration order, with a journal warning that names the
 * rows written out of sequence and the iterations that have no row.
 *
 * Nothing is dropped silently: a row whose write throws is dropped with a
 * warning that names its evaluation (write_or_warn).
 */

#include <tadah/solvers/host_messages.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace tadah::solvers {

struct ResultDrainReport {
    std::size_t in_order = 0;    // contiguous from the cursor
    std::size_t stranded = 0;    // behind a missing iteration
    std::size_t late     = 0;    // below the cursor: the writer had passed
                                 // over their iteration before they came
    std::size_t dropped  = 0;    // the write threw
    std::size_t n_missing = 0;   // iterations with no row, below the last
                                 // stranded one
    std::vector<std::size_t> missing;   // the first few of them
};

namespace detail {
inline std::string list_iterations(const std::vector<std::size_t>& v,
                                   std::size_t total)
{
    std::string s;
    for (std::size_t i = 0; i < v.size(); ++i)
        s += (i ? ", " : "") + std::to_string(v[i]);
    if (total > v.size())
        s += " and " + std::to_string(total - v.size()) + " more";
    return s;
}

/* Writes one row through `write`; a throw becomes a warning. False: the row
 * is not written. */
template<class Row, class WriteFn, class WarnFn>
bool write_or_warn(std::size_t iter, const Row& row, WriteFn& write,
                   WarnFn& warn)
{
    try {
        write(row);
        return true;
    } catch (const std::exception& e) {
        warn("result files: the rows of evaluation " + std::to_string(iter) +
             " are not written: " + e.what());
    } catch (...) {
        warn("result files: the rows of evaluation " + std::to_string(iter) +
             " are not written: an error that carries no message");
    }
    return false;
}

/* Writes and removes the rows contiguous from the cursor `next`, which ends
 * at the first iteration that `buf` does not hold. A row whose write throws
 * is dropped and passed. Adds to the two counts. */
template<class Row, class WriteFn, class WarnFn>
void drain_contiguous(std::map<std::size_t, Row>& buf,
                      std::atomic<std::size_t>& next, WriteFn& write,
                      WarnFn& warn, std::size_t& written,
                      std::size_t& dropped)
{
    for (auto it = buf.find(next.load()); it != buf.end();
         it = buf.find(next.load())) {
        ++(write_or_warn(it->first, it->second, write, warn) ? written
                                                             : dropped);
        buf.erase(it);
        ++next;
    }
}

/* The warning that names the first few late iterations, `n_late` in all. */
inline std::string late_results_warning(const std::vector<std::size_t>& iters,
                                        std::size_t n_late)
{
    return "result files: " + std::to_string(n_late) +
           " late result(s) of evaluation(s) " +
           list_iterations(iters, n_late) +
           " arrived after the writer had passed them; they are written "
           "out of order";
}

inline constexpr std::size_t kListedIterations = 10;
}  // namespace detail

/* How long the writer waits for a missing evaluation, in ms, beyond the time
 * that the limits of its scripts allow: for its training and prediction, and
 * for all of it when a script has no limit. */
inline constexpr std::int64_t kResultWaitMs = 60'000;

/* The limit of drain_ready_results for evaluations whose scripts may run for
 * `scripts_s` seconds in all (scripts_run_limit_seconds; nullopt: a script
 * has no limit, so nothing tells a slow evaluation from one that hangs).
 * The wait starts once a later evaluation has ended, thus after the missing
 * one has started. */
inline std::int64_t result_wait_limit_ms(std::optional<double> scripts_s)
{
    if (!scripts_s) return kResultWaitMs;
    /* A sum of limits may exceed 64-bit ms: about 1.5e8 years then. */
    constexpr double kMaxScriptsMs = 0x1p62;
    const double ms = *scripts_s * 1000.0;
    return kResultWaitMs +
           static_cast<std::int64_t>(ms < kMaxScriptsMs ? ms : kMaxScriptsMs);
}

struct ReadyDrainReport {
    std::size_t in_order = 0;    // contiguous from the cursor, also after a
                                 // passed-over gap
    std::size_t late     = 0;    // below the cursor: passed over before
    std::size_t dropped  = 0;    // the write threw
    bool gap_found  = false;     // this call started the timer of a gap
    bool gap_passed = false;     // this call passed over a gap
    std::size_t gap_first = 0;   // the gap found or passed over: iterations
    std::size_t gap_next  = 0;   // [gap_first, gap_next)
};

/* Drains `buf` (iteration -> row) while evaluations still run: the late rows
 * first, then the rows contiguous from the cursor `next`.
 *
 * When no row is due and higher iterations wait, the evaluation at the
 * cursor is missing. The first such call sets `stuck_since_ms` to `now_ms`
 * (0: no gap is timed); a later one more than `limit_ms` after it passes
 * over the missing iterations and drains on. A row that was due resets the
 * timer; a late row does not, as it says nothing about the missing one.
 *
 * `now_ms` is a monotonic time in ms, never 0. `stuck_stages()` returns the
 * text of the stages still running for the warning (result_gap_warning).
 * `write(const Row&)` and `warn(std::string)` as for
 * drain_remaining_results. */
template<class Row, class WriteFn, class WarnFn, class StagesFn>
ReadyDrainReport drain_ready_results(std::map<std::size_t, Row>& buf,
                                     std::atomic<std::size_t>& next,
                                     std::atomic<std::int64_t>& stuck_since_ms,
                                     std::int64_t now_ms,
                                     std::int64_t limit_ms, WriteFn&& write,
                                     WarnFn&& warn, StagesFn&& stuck_stages)
{
    ReadyDrainReport rep;

    /* 1. Late rows. */
    const auto due = buf.lower_bound(next.load());
    if (buf.begin() != due) {
        std::vector<std::size_t> iters;
        std::size_t n_late = 0;
        for (auto it = buf.begin(); it != due; ++it, ++n_late)
            if (n_late < detail::kListedIterations) iters.push_back(it->first);
        warn(detail::late_results_warning(iters, n_late));
        for (auto it = buf.begin(); it != due; it = buf.erase(it))
            ++(detail::write_or_warn(it->first, it->second, write, warn)
                   ? rep.late : rep.dropped);
    }

    /* 2. The rows that are due. */
    const std::size_t cursor = next.load();
    detail::drain_contiguous(buf, next, write, warn, rep.in_order,
                             rep.dropped);
    if (next.load() != cursor) {
        stuck_since_ms.store(0);
        return rep;
    }
    if (buf.empty()) return rep;

    /* 3. The evaluation at the cursor is missing. */
    const std::size_t smallest = buf.begin()->first;
    const std::int64_t since = stuck_since_ms.load();
    if (since == 0) {
        stuck_since_ms.store(now_ms);
        rep.gap_found = true;
    } else if (now_ms - since > limit_ms) {
        warn(result_gap_warning(cursor, smallest, limit_ms / 1000,
                                stuck_stages()));
        next.store(smallest);
        stuck_since_ms.store(0);
        rep.gap_passed = true;
        detail::drain_contiguous(buf, next, write, warn, rep.in_order,
                                 rep.dropped);
    } else {
        return rep;
    }
    rep.gap_first = cursor;
    rep.gap_next  = smallest;
    return rep;
}

/* Drains `buf` (iteration -> row) through `write(const Row&)`, advancing
 * `next` (the writer's cursor: the next iteration due). `warn(std::string)`
 * receives the journal warnings. Leaves `buf` empty and `next` past the
 * last row written. */
template<class Row, class WriteFn, class WarnFn>
ResultDrainReport drain_remaining_results(std::map<std::size_t, Row>& buf,
                                          std::atomic<std::size_t>& next,
                                          WriteFn&& write, WarnFn&& warn)
{
    constexpr std::size_t kListed = detail::kListedIterations;
    ResultDrainReport rep;

    /* 1. The contiguous rows, exactly as the in-run writer would. */
    detail::drain_contiguous(buf, next, write, warn, rep.in_order,
                             rep.dropped);
    if (buf.empty()) return rep;

    /* 2. Rows the in-order writer cannot reach. */
    const std::size_t cursor = next.load();   // missing: no row in buf
    const std::size_t last   = buf.rbegin()->first;
    std::vector<std::size_t> late_iters;
    std::size_t n_stranded = 0;
    for (const auto& kv : buf) {
        if (kv.first < cursor) {
            if (late_iters.size() < kListed) late_iters.push_back(kv.first);
        } else {
            ++n_stranded;
        }
    }
    const std::size_t n_late = buf.size() - n_stranded;
    if (n_stranded > 0) {
        for (std::size_t k = cursor; k < last; ++k) {
            if (buf.count(k)) continue;
            if (rep.missing.size() < kListed) rep.missing.push_back(k);
            ++rep.n_missing;
        }
        warn("result files: " + std::to_string(n_stranded) +
             " result(s) wait behind the missing evaluation" +
             (rep.n_missing == 1 ? " " : "s ") +
             detail::list_iterations(rep.missing, rep.n_missing) +
             "; they are written in the order of the evaluations (the "
             "missing evaluation" +
             (rep.n_missing == 1 ? " has" : "s have") + " no row)");
    }
    if (n_late > 0) {
        warn(detail::late_results_warning(late_iters, n_late));
    }
    for (const auto& kv : buf) {
        if (!detail::write_or_warn(kv.first, kv.second, write, warn))
            ++rep.dropped;
        else if (kv.first < cursor) ++rep.late;
        else                        ++rep.stranded;
    }
    buf.clear();
    if (last + 1 > cursor) next.store(last + 1);
    return rep;
}

}  // namespace tadah::solvers
