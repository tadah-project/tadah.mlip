// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/mlip/output/result_line.h>

#include <tadah/core/logger.h>

#include <iostream>

namespace tadah {
namespace mlip {

std::string counted(std::size_t n, const std::string &noun) {
  return std::to_string(n) + " " + noun + (n == 1 ? "" : "s");
}

std::string structures_written(const std::vector<std::size_t> &counts,
                               const std::vector<std::string> &files) {
  std::string text;
  for (std::size_t i = 0; i < files.size(); ++i)
    text += i == 0 ? counted(counts.at(0), "structure") + " written to " +
                         files[0]
                   : (i + 1 == files.size() ? " and " : ", ") +
                         std::to_string(counts.at(i)) + " to " + files[i];
  return text;
}

void print_result_line(const std::string &command, const std::string &text) {
  if (core::Logger::instance().getLogLevel() >= core::LogLevel::WARNING)
    std::cout << command << ": " << text << std::endl;
}

}  // namespace mlip
}  // namespace tadah
