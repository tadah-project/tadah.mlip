// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/engines/upgrade_engine.h>

#include <tadah/core/logger.h>
#include <tadah/mlip/command_options.h>
#include <tadah/mlip/potential_upgrade.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace tadah {
namespace mlip {
namespace engines {

namespace {

namespace fs = std::filesystem;

/* The file of the --hotvar values beside the potential @p potential, as a
 * nested fit writes it: stage2_hotvar.tadah in its directory. */
std::string hotvar_path(const std::string &potential) {
  const fs::path p(potential);
  const fs::path name("stage2_hotvar.tadah");
  return (p.has_parent_path() ? p.parent_path() / name : name).string();
}

/* Writes @p text to the file @p path, @p what ("the potential file
 * pot.tadah"), over an existing one; a file that cannot be written is an
 * error. */
void write_file(const std::string &path, const std::string &text,
                const std::string &what) {
  std::ofstream out(path);
  out << text;
  out.close();
  if (!out) throw std::runtime_error("Cannot write " + what + ".");
}

}  // namespace

void UpgradeEngine::validate(const Task &task) {
  const core::Context &c = task.getContext();
  require_command_options(
      c, "UPGRADE", "its keys are POTENTIAL, CONFIG, OUTFILE and VERBOSE");
  const bool config = c.has_stored("CONFIG");
  const std::string old_path = c.get<std::string>(config ? "CONFIG"
                                                         : "POTENTIAL");
  const std::string new_path = c.get<std::string>("OUTFILE");
  std::error_code ec;
  if (fs::equivalent(old_path, new_path, ec) || old_path == new_path)
    throw std::runtime_error(
        "tadah upgrade: -o " + new_path +
        (config ? " names the configuration that --config reads"
                : " names the potential that -p reads") +
        ", which the command does not write over: -o names another file");
}

int UpgradeEngine::run(Task &task) {
  const core::Context &c = task.getContext();
  const std::string new_path = c.get<std::string>("OUTFILE");
  if (c.has_stored("CONFIG")) {
    const ConfigurationUpgrade upgrade =
        upgrade_configuration(c.get<std::string>("CONFIG"), new_path);
    write_file(new_path, upgrade.text, "the configuration file " + new_path);
    if (core::Logger::instance().getLogLevel() >= core::LogLevel::WARNING) {
      for (const std::string &line : upgrade.report) std::cout << line << "\n";
      std::cout << "Wrote " << new_path << "\n";
    }
    if (upgrade.kept.empty()) return EXIT_SUCCESS;
    std::cout.flush();
    std::cerr << "WARNING: " << upgrade.kept << "\n";
    return EXIT_FAILURE;
  }
  const std::string old_path = c.get<std::string>("POTENTIAL");
  const PotentialUpgrade upgrade = upgrade_potential(old_path, new_path);
  // Both files are opened before either is written, for appending, which
  // changes neither: a file of the --hotvar values that cannot be opened
  // leaves the file at -o as it was, and no potential where none stood.
  // An existing file of either name is then written over, and the report
  // says so of the file of the --hotvar values, which -o does not name.
  const std::string hotvar =
      upgrade.hotvar.empty() ? std::string() : hotvar_path(new_path);
  const std::string potential_file = "the potential file " + new_path;
  const std::string hotvar_file =
      hotvar + ", the file of the --hotvar values";
  std::error_code ec;
  const bool potential_existed = fs::exists(new_path, ec);
  const bool hotvar_existed = !hotvar.empty() && fs::exists(hotvar, ec);
  {
    std::ofstream pot(new_path, std::ios::app);
    if (!pot.is_open())
      throw std::runtime_error("Cannot open " + potential_file +
                               " for writing.");
    if (!hotvar.empty() && !std::ofstream(hotvar, std::ios::app).is_open()) {
      pot.close();
      if (!potential_existed) fs::remove(new_path, ec);
      throw std::runtime_error("Cannot open " + hotvar_file +
                               ", for writing.");
    }
  }
  write_file(new_path, upgrade.text, potential_file);
  if (!hotvar.empty()) write_file(hotvar, upgrade.hotvar, hotvar_file);
  if (core::Logger::instance().getLogLevel() >= core::LogLevel::WARNING) {
    std::ostream &os = std::cout;
    for (const std::string &line : upgrade.report) os << line << "\n";
    os << "Wrote " << new_path << "\n";
    if (!hotvar.empty())
      os << "Wrote " << hotvar << ", the --hotvar values of " << old_path
         << (hotvar_existed ? ", over the file " + hotvar + " that stood "
                              "beside " + new_path
                            : std::string())
         << "\n";
  }
  return EXIT_SUCCESS;
}

}  // namespace engines
}  // namespace mlip
}  // namespace tadah
