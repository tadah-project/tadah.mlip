// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* stage_cases.h -- a configuration with a FITMODE block of a nested fit,
 * read as `tadah train -c` reads its STAGE2: the configuration parsed by
 * the task factory of the command, its block resolved and lowered by
 * tadah::mlip::fit::fitmode_input, and the stage read by the parser of the
 * module (NFPTargets on the stage input and the context of stage 1). The
 * frozen corpus of nested fits (test_nested_fit_corpus.cpp) reads its
 * inputs with it, in the directory of a case of nfptarget_cases.h. */

#include "nfptarget_cases.h"

#include <tadah/core/context.h>
#include <tadah/solvers/engines/all_engines.h>
#include <tadah/solvers/nfp_log.h>
#include <tadah/solvers/nfp_targets.h>
#include <tadah/solvers/nfp_targets_testing.h>
#include <tadah/mlip/fit/fitmode_registry.h>
#include <tadah/mlip/fit/fitmode_run.h>
#include <tadah/mlip/itask_input.h>
#include <tadah/mlip/task.h>
#include <tadah/mlip/task_factory.h>

#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace stage_cases {

/* The input of `tadah train -c <configuration>`. */
class TrainInput : public tadah::mlip::ITaskInput {
public:
    explicit TrainInput(const std::string& configuration)
    {
        data_["CONFIG"] = {configuration};
    }
    std::string getTaskName() const override { return "TRAIN"; }
    std::unordered_map<std::string, std::vector<std::string>>
    getKeyValueData() const override
    {
        return data_;
    }

private:
    std::unordered_map<std::string, std::vector<std::string>> data_;
};

/* What the parser of STAGE2 gives for a configuration. */
struct Read {
    std::string kind;      // ".dump" or ".error"
    std::string text;      // the description of the parse, or the refusal
    std::string out, err;  // what the read printed on std::cout, std::cerr
};

/* The configuration @p configuration, a file of the working directory,
 * read as `tadah train -c` reads its STAGE2 (the file comment): the
 * description of the parse (tadah::solvers::testing::describe_parse) or the
 * message that refused the file, and what the read printed, each seed
 * that the parse drew for the run written <seed drawn for the run>
 * (nfptarget_cases::without_drawn_seeds). A configuration without a
 * STAGE2 is refused with the message "the configuration has no STAGE2".
 * Each read starts the state of a run afresh, as a run of the command does
 * (NFPLog::reset_for_test: a note that a run prints once is printed by the
 * read of each configuration that gives it). */
inline Read read_stage(const std::string& configuration)
{
    using namespace tadah;
    solvers::engines::registerAllSolversEngines();
    solvers::NFPLog::instance().reset_for_test();
    Read r;
    // The context of stage 1, which the targets read while they live.
    core::Context ctx;
    std::unique_ptr<solvers::NFPTargets> t;
    {
        const nfptarget_cases::Printed printed;
        try {
            const std::vector<mlip::Task> tasks =
                mlip::TaskFactory().createTasksFromInput(
                    TrainInput(configuration));
            const mlip::Task& task = tasks.front();
            const mlip::fit::FitModeRun run = mlip::fit::fitmode_input(
                task.getTrees(), task.getContext(), task.getKeyProvenance(),
                mlip::fit::program_registry());
            if (!run.input.stage)
                throw std::runtime_error("the configuration has no STAGE2");
            ctx = run.input.context;
            t = std::make_unique<solvers::NFPTargets>(
                ctx, solvers::StageInput(*run.input.stage));
        } catch (const std::exception& e) {
            r.kind = ".error";
            r.text = e.what();
        }
        r.out = printed.out();
        r.err = printed.err();
    }
    if (t) {
        r.kind = ".dump";
        r.text = solvers::testing::describe_parse(*t);
        const std::vector<std::uint64_t> seeds = solvers::testing::drawn_seeds(*t);
        r.out = nfptarget_cases::without_drawn_seeds(r.out, seeds);
        r.err = nfptarget_cases::without_drawn_seeds(r.err, seeds);
    }
    return r;
}

}  // namespace stage_cases
