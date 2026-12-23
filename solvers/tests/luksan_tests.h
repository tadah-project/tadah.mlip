// SPDX-License-Identifier: LGPL-2.1-or-later
/* Tests that name an NLopt algorithm of NLopt's Luksan solvers (LD_LBFGS,
 * LD_VAR1, LD_VAR2, the LD_TNEWTON forms) in a build that may leave them out
 * (-DNLOPT_LUKSAN=OFF, nlopt_has_luksan() in optimizer_caps.h).
 *
 * A test that checks something incidental to the algorithm (a stop rule, an
 * output file, a journal line) uses NLOPT:LD_MMA and runs in every build.
 * A test about a Luksan solver itself runs it only where it is built, and
 * checks its refusal elsewhere:
 *
 *     for (const std::string algo : {"LD_LBFGS", "LD_MMA"}) {
 *         if (!luksan_built_or_refused(algo)) continue;
 *         ... the body, which runs the algorithm ...
 *     }
 *
 * The call is true when the algorithm is not a Luksan one or the build has
 * it. Otherwise it checks that the build refuses NLOPT:<algo> with the
 * clause that names the missing solvers, and is false. */
#pragma once

#include "catch2/catch.hpp"

#include <tadah/solvers/optimizer_caps.h>

#include <regex>
#include <string>
#include <string_view>

inline bool luksan_built_or_refused(std::string_view algo)
{
    using namespace tadah::solvers;
    if (!nlopt_runs_luksan(algo) || nlopt_has_luksan()) return true;
    INFO("NLOPT:" << std::string(algo) << " in a build without NLopt's "
         "Luksan solvers");
    const char* reason = backend_refusal("NLOPT", algo);
    REQUIRE(reason != nullptr);
    CHECK_THAT(std::string(reason),
               Catch::Contains("NLopt's Luksan solvers") &&
               Catch::Contains("NLOPT_LUKSAN=OFF"));
    CHECK_THROWS_AS(optimizer_caps("NLOPT", std::string(algo)),
                    std::runtime_error);
    return false;
}

/* The registry of the target file (solvers/blueprint/nfptarget*.toml), its
 * corpus (data/nfptarget_corpus) and the tests that read them are written for
 * the default build, which has NLopt's Luksan solvers. In a build without them
 * (nlopt_has_luksan() false) they compare with that build's own list:
 *
 *   target_names_luksan(file)  whether a target file names an NLopt algorithm
 *                              that runs a Luksan solver in an ALGO line;
 *   is_luksan_refusal(error)   whether an error is the refusal of one;
 *   for_this_build(text)       a text of the registry as this build gives it:
 *                              the backends that read VECTOR_ARR (none), the
 *                              local NLopt algorithms of an INNER block and
 *                              the replacement that the refusal of
 *                              NLOPT_LD_LBFGS_NOCEDAL names.
 * A case whose file names such an algorithm is read, in such a build, as
 * refused with that refusal (luksan_refused_here()); a case whose own error
 * comes before it (a key refused at its line) keeps it. */

inline bool target_names_luksan(const std::string& file)
{
    static const std::regex algo(
        R"((^|\n)[ \t]*ALGO[ \t]+(LD_LBFGS|LD_VAR1|LD_VAR2|LD_TNEWTON)"
        R"((_RESTART|_PRECOND|_PRECOND_RESTART)?)[ \t]*(\r?\n|$))",
        std::regex::icase);
    return std::regex_search(file, algo);
}

inline bool is_luksan_refusal(const std::string& error)
{
    return error.find("NLopt's Luksan solvers, which run LD_LBFGS") !=
           std::string::npos;
}

/* True where the build has no NLopt Luksan solvers, `file` names one, and
 * the case ended in their refusal (`parse_error`, or `startup_error` when the
 * parse passed): the case is as the build gives it. */
inline bool luksan_refused_here(const std::string& file,
                                const std::string& parse_error,
                                const std::string& startup_error)
{
    return !tadah::solvers::nlopt_has_luksan() && target_names_luksan(file) &&
           is_luksan_refusal(parse_error.empty() ? startup_error
                                                 : parse_error);
}

inline std::string for_this_build(std::string text)
{
    if (tadah::solvers::nlopt_has_luksan()) return text;
    const auto replace = [&](const std::string& from, const std::string& to) {
        for (std::size_t at = text.find(from); at != std::string::npos;
             at = text.find(from, at + to.size()))
            text.replace(at, from.size(), to);
    };
    replace("NLOPT:LD_LBFGS, NLOPT:LD_TNEWTON_PRECOND, "
            "NLOPT:LD_TNEWTON_PRECOND_RESTART, NLOPT:LD_VAR1, NLOPT:LD_VAR2",
            "<none registered>");
    /* the lists of the optimisers that run from a start or refine a candidate
     * are cut after six names, with the number of the rest: the seven
     * Luksan algorithms are in it */
    replace("NLOPT:LD_CCSAQ, ... (16 more)", "NLOPT:LD_CCSAQ, ... (9 more)");
    replace("NLOPT:LD_AUGLAG_EQ, ... (17 more)",
            "NLOPT:LD_AUGLAG_EQ, ... (10 more)");
    replace("NLOPT:LD_CCSAQ, NLOPT:LD_LBFGS, NLOPT:LD_MMA, NLOPT:LD_SLSQP, "
            "NLOPT:LD_TNEWTON, NLOPT:LD_TNEWTON_PRECOND, "
            "NLOPT:LD_TNEWTON_PRECOND_RESTART, NLOPT:LD_TNEWTON_RESTART, "
            "NLOPT:LD_VAR1, NLOPT:LD_VAR2, ",
            "NLOPT:LD_CCSAQ, NLOPT:LD_MMA, NLOPT:LD_SLSQP, ");
    replace("The recommended replacement is NLOPT:LD_LBFGS, NLopt's L-BFGS",
            "NLopt's L-BFGS, NLOPT:LD_LBFGS, is not in this build: it is one "
            "of NLopt's Luksan solvers, which a build configured with "
            "NLOPT_LUKSAN=OFF leaves out. The recommended replacements are "
            "NLOPT:LD_MMA and DLIB:BFGS, gradient-based local algorithms too");
    return text;
}

/* The algorithms a target-file text names in its ALGO lines, each built or
 * refused (luksan_built_or_refused()): true when the build has every one of
 * its NLopt Luksan algorithms, false, after checking the refusal of each
 * it lacks, when it has not. */
inline bool luksan_text_built_or_refused(const std::string& target_text)
{
    static const std::regex algo(R"((^|\n)[ \t]*ALGO[ \t]+(LD_[A-Z0-9_]+))");
    bool built = true;
    for (std::sregex_iterator it(target_text.begin(), target_text.end(), algo),
         end; it != end; ++it)
        built = luksan_built_or_refused((*it)[2].str()) && built;
    return built;
}
