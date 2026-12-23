// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/*
 * The one way the library tests give a search its lines and run it.
 *
 * A test that runs nested fitting as a library call gives the context its
 * target file with set_target_file() and runs the search with
 * run_search(); neither adds the key HPOTARGET nor calls run_nfp() itself.
 * How the lines of the target file reach run_nfp() is then decided here
 * alone: a change of that way edits these two functions, not every test.
 * run_search() gives the run the stage input of the file (StageInput,
 * nfp_targets.h) in place of the key HPOTARGET: the lines of the file read
 * as `tadah train` reads the lines of a STAGE2 block, each with its origin
 * in the file. The run reads the stage, and its context holds no
 * HPOTARGET.
 *
 * The file is then written in the grammar of a stage, as the body of a
 * STAGE2 block: the run settings that the module reads (WORKERS,
 * PC_ISOLATION, QFLUSH, ...), the FIT lines, each with the key that a
 * candidate writes (FIT LAMBDA (1), as `tadah train` lowers
 * STAGE1.OBJECTIVE.LAMBDA (1): the test gives the context of stage 1 in
 * code), the OBJECTIVE block and the SOLVER block.
 *
 * A test that is about the key HPOTARGET or about the call run_nfp()
 * itself (its refusal of a context without the key, what it does with
 * the key provenance) keeps them, and says so in a comment; so does a
 * test that is about the forms of today's target file.
 * test_search_run.cpp tests these two functions.
 */

#include "scratch_tmpdir.h"

#include <tadah/core/config_lines.h>
#include <tadah/core/config_tree.h>
#include <tadah/core/context.h>
#include <tadah/core/core_user_config_parser.h>
#include <tadah/solvers/engines/all_engines.h>
#include <tadah/solvers/nfp.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_run.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <regex>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace solvers_test {

/* Gives @p ctx the target file @p path: the file of the search's lines
 * that run_search() reads. The context keeps the path under the key
 * HPOTARGET, as --hpotarget gives it, which run_search() takes out for the
 * run. A target file the context had before is replaced. */
inline void set_target_file(tadah::core::Context& ctx,
                            const std::string& path)
{
    if (ctx.has_stored("HPOTARGET")) ctx.remove("HPOTARGET");
    ctx.add("HPOTARGET", path);
}

namespace detail {

/* @p o, a place in the configuration of target_stage(), where it is in the
 * target file @p file: one line before, in that file. */
inline void name_in_file(tadah::core::LineOrigin& o, const std::string& file)
{
    o.file = file;
    o.first -= 1;
    o.last -= 1;
}

inline void name_in_file(tadah::core::ConfigNode& node,
                         const std::string& file)
{
    name_in_file(node.origin, file);
    name_in_file(node.end, file);
    for (tadah::core::LogicalLine& l : node.lines)
        name_in_file(l.origin, file);
    for (tadah::core::ConfigNode& b : node.blocks) name_in_file(b, file);
}

/* @p text, a refusal of the reader of the configuration @p configuration,
 * with each place in it ("line 4 of <configuration>", "lines 4 to 5 of
 * <configuration>") named where it is in the target file @p file. */
inline std::string named_in_file(const std::string& text,
                                 const std::string& configuration,
                                 const std::string& file)
{
    std::string escaped;
    for (const char c : configuration) {
        if (std::string("\\^$.|?*+()[]{}/").find(c) != std::string::npos)
            escaped += '\\';
        escaped += c;
    }
    const std::regex place("(lines? )([0-9]+)( to ([0-9]+))? of " + escaped);
    std::string out;
    std::string::const_iterator rest = text.begin();
    for (std::sregex_iterator m(text.begin(), text.end(), place), end;
         m != end; ++m) {
        out.append(rest, (*m)[0].first);
        out += (*m)[1].str() + std::to_string(std::stoul((*m)[2]) - 1);
        if ((*m)[3].matched)
            out += " to " + std::to_string(std::stoul((*m)[4]) - 1);
        out += " of " + file;
        rest = (*m)[0].second;
    }
    out.append(rest, text.end());
    return out;
}

}  // namespace detail

/* The stage input of the target file @p path, read as `tadah train` reads
 * the lines of a STAGE2 block: the node that the reader of the
 * configuration (core::CoreUserConfigParser with the block names of
 * `tadah train`, mlip::fit::train_block_names(), those that this module
 * registers among them) reads from a configuration whose STAGE2 block
 * holds the lines of the file, line 1 of the file on its line 2. Each line
 * and block of the node is then named where it is in the file (its number
 * there, the file @p path), the node itself a node of no line of its own
 * in the file (origin.first 0), as the stage of a target file is; a
 * refusal of the reader (a block not closed, an END line of another
 * block, a block name with values) names its line in the file, the line
 * after the last of the file for the END line of the stage. A file that
 * cannot be opened is given by its path (StageInput::target_file), which
 * the run refuses as tadah hpo refuses it. */
inline tadah::solvers::StageInput target_stage(const std::string& path)
{
    std::ifstream in(path);
    if (!in) return tadah::solvers::StageInput::target_file(path);
    const std::filesystem::path configuration =
        unique_temp_path("tadah_search_run_stage_", ".train");
    {
        std::ofstream out(configuration);
        out << "STAGE2\n";
        for (std::string line; std::getline(in, line);) out << line << "\n";
        out << "ENDSTAGE2\n";
        out.close();
        if (!out)
            throw std::runtime_error("search_run: cannot write " +
                                     configuration.string());
    }
    tadah::solvers::engines::registerAllSolversEngines();
    std::vector<tadah::core::ConfigNode> trees;
    std::string refusal;
    try {
        tadah::core::CoreUserConfigParser().parse(
            configuration.string(),
            tadah::mlip::fit::train_block_names(
                tadah::mlip::fit::program_registry()),
            trees);
    } catch (const std::exception& e) {
        refusal = e.what();
    }
    std::error_code ec;
    std::filesystem::remove(configuration, ec);
    if (!refusal.empty())
        throw std::runtime_error(
            detail::named_in_file(refusal, configuration.string(), path));
    if (trees.size() != 1 || trees.front().name != "STAGE2")
        throw std::logic_error("search_run: the configuration of " + path +
                               " is not read into one STAGE2 block");
    detail::name_in_file(trees.front(), path);
    return tadah::solvers::StageInput(std::move(trees.front()));
}

/* Takes the key HPOTARGET out of a context while it lives, and gives the
 * context the path again when it ends, as set_target_file() gave it: a
 * test that runs one context more than once runs its target file each
 * time. */
class TargetKeyTakenOut {
public:
    TargetKeyTakenOut(tadah::core::Context& ctx, std::string path)
        : ctx_(ctx), path_(std::move(path))
    {
        ctx_.remove("HPOTARGET");
    }
    ~TargetKeyTakenOut() { set_target_file(ctx_, path_); }
    TargetKeyTakenOut(const TargetKeyTakenOut&) = delete;
    TargetKeyTakenOut& operator=(const TargetKeyTakenOut&) = delete;

private:
    tadah::core::Context& ctx_;
    std::string path_;
};

/* Runs nested fitting on @p ctx with the target file set_target_file()
 * gave it: run_nfp() on the stage input of the file (target_stage()), with
 * HPOTARGET out of the context for the run; returns or throws what
 * run_nfp() returns or throws, or the refusal of the reader of the file. A
 * context without a target file is run as it is, and run_nfp() refuses
 * it. */
inline int run_search(tadah::core::Context& ctx,
                      const tadah::mlip::KeyProvenance* provenance)
{
    if (!ctx.has_stored("HPOTARGET"))
        return tadah::solvers::run_nfp(ctx, provenance);
    const std::string path = ctx.get<std::string>("HPOTARGET");
    const tadah::solvers::StageInput stage = target_stage(path);
    const TargetKeyTakenOut out(ctx, path);
    return tadah::solvers::run_nfp(ctx, provenance, stage);
}

/* The same, with no record of where the context's keys came from. */
inline int run_search(tadah::core::Context& ctx)
{
    return run_search(ctx, nullptr);
}

}  // namespace solvers_test
