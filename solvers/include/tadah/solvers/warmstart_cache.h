// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/*
 * Per-(chain, script, hot-var) warm-start cache.
 *
 * Heavy LAMMPS scripts (e.g. computing elastic constants from a relaxed
 * BCC bulk) start with a box/relax minimisation from some lattice guess.
 * After one HPO evaluation the relaxed lattice constant is known --
 * passing it back as the next eval's input lets the relax start near
 * the converged state, reducing the minimise from ~340 iter to ~3-5.
 *
 * The user opts in by adding `--hotvar <name> <min> <max> [<initial>]`
 * to a PC_LAMMPS line. The framework then:
 *   - injects `variable <name> equal <cached-or-initial>` before the
 *     hot script runs (so it can use ${<name>} as the seed);
 *   - reads <name> back after the script runs;
 *   - validates <name> against [min, max] (an out-of-range value is
 *     treated as an unphysical-potential signal -- the eval is failscored
 *     and cold scripts are skipped, via a run-local abort flag);
 *   - caches the in-range value here for the next eval AND propagates
 *     it as `${<name>}` to the cold scripts that read it in the *same*
 *     eval.
 *
 * WHY PER-CHAIN (the determinism fix, 2026-07-15)
 * -----------------------------------------------
 * ANNEAL_PT / ANNEAL_PA run K chains (replicas / walkers) concurrently.
 * If the warm-start slot were keyed by (script, name) only, all K chains
 * would share ONE box/relax seed, and last-writer-wins across concurrently
 * running chains is execution-order dependent -- so any change to fan-out
 * order (the shared ScriptExecutor, or LPT scheduling) would perturb the
 * seed and thus the (chaotic, ppm-sensitive) relaxation basin, silently
 * changing results. Keying the runtime cache by the chain's GLOBAL slot
 * index makes each chain warm-start from its OWN previous converged value,
 * so results are independent of which worker runs which script when.
 *
 * Three maps:
 *   - `chain_cache`    : (chain, script, name) -> value.  The live per-chain
 *     warm seed, written by run_lammps after each successful hot script.
 *   - `warm_prime_map` : (script, name) -> value.  The FALLBACK for a chain's
 *     first eval (no chain entry yet). Written ONLY by WARM priming, before
 *     the run -- never during it -- so the fallback is a DETERMINISTIC value,
 *     never a value another chain is concurrently promoting.
 *   - `best_hot_map`   : (script, name) -> value.  The values of the best
 *     evaluation: primed by WARM, updated at the serialized new-global-best
 *     point. Read ONLY by the gradient path -- NEVER as an eval fallback --
 *     so its updates can't make a running eval order-dependent. Keeping
 *     fallback (static) and best (dynamic) separate is what closes the
 *     init-epoch promote-vs-fallback race.
 *
 * The current chain is bridged via a thread_local: the annealing drivers
 * set `current_chain()` to the global slot before each chain's rung;
 * operator() copies it into EvalResult::chain_id; run_lammps keys the
 * cache by r.chain_id. Serial and single-sequence optimisers leave it at
 * the default 0 (one implicit chain), so their behaviour is unchanged.
 *
 * Why per-(script, name) within a chain and not per-name globally: two hot
 * scripts may each declare `--hotvar a0 ...` and converge to different a0
 * values depending on their own minimiser tolerances / fix box/relax flags.
 * Each script gets its own warm-start slot so a different basin in one
 * doesn't poison the seed of the other.
 *
 * The WARM init strategy (init_strategies.cpp) primes both (script, name) maps
 * from the kHotvarFile beside its seed (below), which the publication of the
 * best potential writes with the values of its evaluation, so a cold
 * restart picks up exactly where the previous run's best converged to.
 *
 * No environment variables -- all knobs (ranges, initial, what's hot)
 * are declared per PC_LAMMPS line in config.hpo.
 */

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

#include <tadah/solvers/durable_best.h>
#include <tadah/solvers/probe_phase.h>

namespace tadah::solvers::warmstart {

/* Global slot of the chain whose eval is running on THIS thread. Set by the
 * parallel annealing drivers before each chain's rung (PT/PA); read by
 * NFP_Host::operator() into EvalResult::chain_id. Default 0 = the single
 * implicit chain of serial anneal / NLOPT / dlib / gradient optimisers. */
inline std::size_t& current_chain() {
    static thread_local std::size_t c = 0;
    return c;
}

/* (chain, script, varname) -> cached value. */
struct Key {
    std::size_t chain;
    std::string script;
    std::string name;
    bool operator==(const Key& o) const noexcept {
        return chain == o.chain && script == o.script && name == o.name;
    }
};
struct KeyHash {
    std::size_t operator()(const Key& k) const noexcept {
        std::size_t h = std::hash<std::size_t>{}(k.chain) * 1099511628211ull;
        h ^= std::hash<std::string>{}(k.script) * 1315423911u;
        h ^= std::hash<std::string>{}(k.name);
        return h;
    }
};
/* (script, varname) -> value, for the persistence/fallback seed map. */
struct SeedKey {
    std::string script;
    std::string name;
    bool operator==(const SeedKey& o) const noexcept {
        return script == o.script && name == o.name;
    }
};
struct SeedKeyHash {
    std::size_t operator()(const SeedKey& k) const noexcept {
        return std::hash<std::string>{}(k.script) * 1315423911u
             ^ std::hash<std::string>{}(k.name);
    }
};

inline std::mutex& mtx() { static std::mutex m; return m; }
inline std::unordered_map<Key, double, KeyHash>& chain_cache() {
    static std::unordered_map<Key, double, KeyHash> m;
    return m;
}
/* Fallback seed for a chain's FIRST eval (no chain entry yet). Written ONLY
 * by WARM priming, before the run -- never during it -- so the fallback is
 * static and a chain's first eval reads a DETERMINISTIC value, never a value
 * another chain is concurrently promoting. This is the determinism-critical
 * separation from best_hot below. */
inline std::unordered_map<SeedKey, double, SeedKeyHash>& warm_prime_map() {
    static std::unordered_map<SeedKey, double, SeedKeyHash> m;
    return m;
}
/* Best-so-far hot values. Written by WARM priming AND at the serialized
 * new-global-best point; read ONLY by the (single-threaded) gradient path --
 * NEVER as an eval fallback -- so its updates cannot make a running eval
 * order-dependent. */
inline std::unordered_map<SeedKey, double, SeedKeyHash>& best_hot_map() {
    static std::unordered_map<SeedKey, double, SeedKeyHash> m;
    return m;
}
/* Compound identity of the batch applied to best_hot_map. It uses exactly the
 * same loss/rank/slot/eval ordering as durable best-potential publication, so
 * an exact-loss tie cannot leave the HOT snapshot and potential file pointing
 * at different candidates. Protected by mtx(). */
inline std::optional<durable_best::Key>& best_hot_key() {
    static std::optional<durable_best::Key> key;
    return key;
}

/* Lookup for the given chain: the chain's own value if present, else the
 * STATIC warm-prime fallback, else nullopt (caller then uses the decl's
 * `initial`). Never consults best_hot, so a concurrent new-best promotion
 * cannot perturb a first eval. */
/* Cache key for the calling context. During an off-budget probe phase the
 * probes get their own key space above every real chain index, so a probe's
 * converged hot variable can never be handed to a chain as if the chain had
 * produced it (warm-start selection bias was the run15/16/17 artefact).
 *
 * This offsets the CACHE KEY only. current_chain() itself is untouched: it
 * becomes EvalResult::chain_id and from there the fixed-width SLOT column,
 * the durable-best comparison key and `# HPO_SOURCE_SLOT`. */
inline std::size_t cache_chain(std::size_t chain) {
    return probe::active() ? probe::kWarmstartBase + chain : chain;
}

inline std::optional<double> get(std::size_t chain,
                                 const std::string& script,
                                 const std::string& name) {
    chain = cache_chain(chain);
    std::lock_guard<std::mutex> lg(mtx());
    auto it = chain_cache().find({chain, script, name});
    if (it != chain_cache().end()) return it->second;
    auto st = warm_prime_map().find({script, name});
    if (st != warm_prime_map().end()) return st->second;
    return std::nullopt;
}

/* Store this chain's freshly converged value. Range-check is the caller's
 * responsibility (the framework holds the per-decl [min, max]). */
inline void set(std::size_t chain,
                const std::string& script,
                const std::string& name,
                double value) {
    chain = cache_chain(chain);
    std::lock_guard<std::mutex> lg(mtx());
    chain_cache()[{chain, script, name}] = value;
}

/* Single-entry helper for setup/tests. Concurrent new-best publication must
 * use promote_batch() so a delayed older worker cannot roll the map back.
 * Does NOT touch warm_prime_map (the eval fallback stays static). */
inline void promote(const std::string& script,
                    const std::string& name,
                    double value) {
    std::lock_guard<std::mutex> lg(mtx());
    best_hot_map()[{script, name}] = value;
}

/* Atomically replace the HOT snapshot with every value produced by one
 * completed compound-best evaluation. Clearing first is important: a
 * candidate that legitimately omits a HOT value must not inherit that value
 * from an older potential. Returns false for a stale batch. */
inline bool promote_batch(
    const durable_best::Key& key,
    const std::vector<std::tuple<std::string, std::string, double>>& values) {
    std::lock_guard<std::mutex> lg(mtx());
    if (!std::isfinite(key.loss) || key.rank < 0) return false;
    if (best_hot_key() && !durable_best::precedes(key, *best_hot_key()))
        return false;
    best_hot_map().clear();
    for (const auto& value : values) {
        best_hot_map()[{std::get<0>(value), std::get<1>(value)}] =
            std::get<2>(value);
    }
    best_hot_key() = key;
    return true;
}

/* Best hot value for (script, name) -- used by the single-threaded analytical
 * gradient path (no chain context). */
inline std::optional<double> best_get(const std::string& script,
                                      const std::string& name) {
    std::lock_guard<std::mutex> lg(mtx());
    auto st = best_hot_map().find({script, name});
    if (st != best_hot_map().end()) return st->second;
    return std::nullopt;
}

/* WARM priming (from the kHotvarFile beside its seed). Seeds BOTH the static
 * fallback (so restarted chains start where the best converged) AND the best
 * map (so a subsequent dump preserves the values if nothing beats them). */
inline void prime(const std::string& script,
                  const std::string& name,
                  double value) {
    std::lock_guard<std::mutex> lg(mtx());
    warm_prime_map()[{script, name}] = value;
    best_hot_map()[{script, name}]   = value;
    best_hot_key().reset();
}

/* Reset ALL warm-start state (per-chain cache + both seed maps). Primarily a
 * test-isolation helper; also safe to call at a hard run boundary. */
inline void clear() {
    std::lock_guard<std::mutex> lg(mtx());
    chain_cache().clear();
    warm_prime_map().clear();
    best_hot_map().clear();
    best_hot_key().reset();
}

/* Start a run of run_nfp(), before its WARM init strategy primes the seed
 * maps (run_nfp calls it before NFPTargets is built): forget everything an
 * earlier run in this process left -- every chain's value, WARM's static
 * fallback, the best snapshot. warm_prime_map is otherwise written only by
 * WARM priming and read by a chain's first evaluation, so a run without
 * WARM after one with a WARM seed of --hotvar values started its values
 * from that earlier run's seed, not from their initial values. */
inline void begin_run() {
    clear();
}

/* Start a new run: forget every chain's value an earlier run in this process
 * converged to (chain_cache) and the best snapshot, keep WARM's static
 * fallback. A chain's first evaluation then reads warm_prime_map (WARM) or
 * nothing (its --hotvar initial value), as in a run of its own process: the
 * cache is keyed by (chain, script, name), so a second run in the process
 * with the same script read the first run's last relaxed value instead.
 * NFP_Host::prepare_best_publication() calls it at the start of every run;
 * WARM primes warm_prime_map before (and begin_run() cleared it before
 * that). */
inline void reset_for_fresh_run() {
    std::lock_guard<std::mutex> lg(mtx());
    chain_cache().clear();
    best_hot_map().clear();
    best_hot_key().reset();
}

/* Start a new output generation without discarding WARM's static fallback.
 * NFPTargets parses/loads WARM before the run binds its best-potential
 * publication; the fresh run must forget the prior best snapshot/key while
 * keeping warm_prime_map available to seed the first evaluation. */
inline void reset_best_snapshot_for_fresh_run() {
    std::lock_guard<std::mutex> lg(mtx());
    best_hot_map().clear();
    best_hot_key().reset();
}

/* The file of the --hotvar values of the best potential of a nested fit,
 * beside the potential (hotvar_path()): its first line "RUN <identity>",
 * the identity of the run whose potential the values belong to (the
 * HPO_SOURCE_RUN of that potential), then one line "<script> <name>
 * <value>" for each value the evaluation of the potential produced. The
 * publication of each best potential writes it anew with the potential
 * (durable_best::Companion), and METHOD WARM reads the file beside its
 * seed when the identities agree. No line of a potential carries the
 * values. */
inline constexpr const char* kHotvarFile = "stage2_hotvar.tadah";

/* The kHotvarFile beside the potential @p potential: in its directory, the
 * working directory for a name without one. */
inline std::string hotvar_path(const std::string& potential) {
    const std::filesystem::path p(potential);
    return (p.has_parent_path() ? p.parent_path() / kHotvarFile
                                : std::filesystem::path(kHotvarFile))
        .string();
}

/* The text of kHotvarFile for the run @p run and the values of one
 * evaluation, in the order of their script, name and value, each with 17
 * digits after the point, so that a warm start reads the value back
 * exactly. */
inline std::string hotvar_text(
    const std::string& run,
    std::vector<std::tuple<std::string, std::string, double>> values) {
    std::sort(values.begin(), values.end());
    std::ostringstream os;
    os << "RUN " << run << "\n";
    os << std::scientific << std::setprecision(17);
    for (const auto& value : values)
        os << std::get<0>(value) << " " << std::get<1>(value) << " "
           << std::get<2>(value) << "\n";
    return os.str();
}

/* Whether @p text is one whole finite number, then in @p v. */
inline bool parse_finite(const std::string& text, double& v) {
    char* end = nullptr;
    v = std::strtod(text.c_str(), &end);
    return !text.empty() && end == text.c_str() + text.size() &&
           std::isfinite(v);
}

/* What a kHotvarFile holds: the identity of the run, and the values. */
struct HotvarFile {
    std::string run;
    std::vector<std::tuple<std::string, std::string, double>> values;
};

/* Reads the kHotvarFile at @p path; nullopt when there is no file. Throws
 * std::runtime_error naming the file and the line for a file that cannot
 * be read and for a line that is not of its form: a first line other than
 * "RUN <identity>", a line of values other than "<script> <name> <value>"
 * with a finite number. */
inline std::optional<HotvarFile> read_hotvar_file(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) && !ec) return std::nullopt;
        throw std::runtime_error(path + " cannot be read");
    }
    HotvarFile out;
    std::string line;
    std::size_t n = 0;
    const auto refuse = [&](const std::string& form) {
        throw std::runtime_error(
            path + ": line " + std::to_string(n) + " is not " + form + ": '" +
            line + "'");
    };
    while (std::getline(in, line)) {
        ++n;
        std::istringstream words(line);
        if (n == 1) {
            std::string tag, run, extra;
            if (!(words >> tag >> run) || tag != "RUN" || (words >> extra))
                refuse("RUN <identity>");
            out.run = run;
            continue;
        }
        std::string script, name, value, extra;
        if (!(words >> script)) continue;  /* a blank line */
        double v = 0.0;
        if (!(words >> name >> value) || (words >> extra) ||
            !parse_finite(value, v))
            refuse("<script> <name> <value>");
        out.values.emplace_back(script, name, v);
    }
    if (n == 0) {
        line.clear();
        n = 1;
        refuse("RUN <identity>");
    }
    return out;
}

} // namespace tadah::solvers::warmstart
