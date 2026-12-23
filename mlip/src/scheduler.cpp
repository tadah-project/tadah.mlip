// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/scheduler.h>
#include <tadah/mlip/engines/engine_factory.h>
#include <tadah/mlip/fit/ranks.h>
#include <tadah/core/logger.h>
#include <tadah/core/utils.h>
#include <algorithm>
#include <string>
#include <iostream>
#include <sstream>

namespace tadah {
namespace mlip {

Scheduler::Scheduler() {}

void Scheduler::addTask(const Task &task) {
  tasks_.push_back(task);
}
void Scheduler::addTasks(std::vector<Task> tasks) {
  tasks_.insert(tasks_.end(), tasks.begin(), tasks.end());
}

int Scheduler::execute() {
  // Every task's engine first: a task this program has no engine for (one
  // it was built without, such as hpo in a tadah without TADAH_ENABLE_SOLVERS)
  // is refused before an earlier task runs.
  for (const auto &task : tasks_)
    mlip::engines::EngineFactory::require(task.getTaskName());

  for (auto &task : tasks_) {

    core::Context context = task.getContext();

    auto engine = mlip::engines::EngineFactory::create(task.getTaskName());
    engine->validate(task);

    // The command as it is typed: "tadah data sample" for DATA.sample;
    // after the validation, whose refusal is printed alone (tadah train
    // prints a configuration on standard output with its refusal). On
    // several MPI ranks rank 0 alone logs it: another rank's line would
    // join the configuration that rank 0 prints with its refusal.
    if (fit::program_ranks().rank == 0) {
      std::string command = "tadah " + core::to_lower(task.getTaskName());
      std::replace(command.begin(), command.end(), '.', ' ');
      core::Logger::instance().log(core::LogLevel::INFO, "Running ", command);
    }

    const int status = engine->run(task);

    // An engine that reports failure through its status stops the run;
    // the status reaches the process exit code through the CLI.
    if (status != 0) return status;
  }
  return 0;
}

} // namespace mlip
} // namespace tadah
