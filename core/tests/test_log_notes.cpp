// SPDX-License-Identifier: LGPL-2.1-or-later
// LogNotes (logger.h): while one lives, the Logger holds its messages at
// WARNING level, whatever its level, and writes none of them; take() gives
// them in their order and holds none after. A message at ERROR level first
// writes those held, as messages at WARNING level by the level, then
// itself; the destructor writes those still held the same way. Another
// LogNotes beside it is refused. Messages at INFO level are written by the
// level, as without one.
// Before the change: no LogNotes exists, and a warning is written at once or
// not at all.

#include "catch2/catch.hpp"

#include <tadah/core/logger.h>

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace tadah::core;

namespace {

/* Captures std::cout and sets the Logger level; restores both afterwards. */
class OutCapture {
public:
  explicit OutCapture(LogLevel level)
      : old_level_(Logger::instance().getLogLevel()),
        old_out_(std::cout.rdbuf(out_.rdbuf())) {
    Logger::instance().setLogLevel(level);
  }
  ~OutCapture() {
    std::cout.rdbuf(old_out_);
    Logger::instance().setLogLevel(old_level_);
  }
  OutCapture(const OutCapture &) = delete;
  OutCapture &operator=(const OutCapture &) = delete;
  /* What the Logger wrote, without the time at the start of each line. */
  std::string text() const {
    std::istringstream in(out_.str());
    std::string out;
    for (std::string line; std::getline(in, line);)
      out += line.substr(line.find("] ") + 2) + "\n";
    return out;
  }

private:
  LogLevel old_level_;
  std::ostringstream out_;
  std::streambuf *old_out_;
};

}  // namespace

TEST_CASE("LogNotes holds the warnings at every level and gives them in "
          "their order",
          "[logger][log_notes]") {
  for (const LogLevel level : {LogLevel::ERROR, LogLevel::WARNING,
                               LogLevel::INFO}) {
    INFO(static_cast<int>(level));
    OutCapture out(level);
    std::vector<std::string> held;
    {
      LogNotes notes;
      CHECK(Logger::instance().holdsNotes());
      Logger::instance().log(LogLevel::WARNING, "first ", 1);
      Logger::instance().log(LogLevel::INFO, "a step");
      Logger::instance().log(LogLevel::WARNING, "HINT: second");
      held = notes.take();
      CHECK(notes.take().empty());
    }
    CHECK_FALSE(Logger::instance().holdsNotes());
    CHECK(held == std::vector<std::string>{"first 1", "HINT: second"});
    CHECK(out.text() ==
          (level >= LogLevel::INFO ? "INFO: a step\n" : ""));
  }
}

TEST_CASE("LogNotes: an error writes the warnings held before itself, and "
          "the destructor those still held, by the level",
          "[logger][log_notes]") {
  SECTION("at WARNING") {
    OutCapture out(LogLevel::WARNING);
    {
      LogNotes notes;
      Logger::instance().log(LogLevel::WARNING, "a finding");
      Logger::instance().log(LogLevel::ERROR, "the refusal");
      Logger::instance().log(LogLevel::WARNING, "after it");
      CHECK(out.text() == "WARNING: a finding\nERROR: the refusal\n");
    }
    CHECK(out.text() ==
          "WARNING: a finding\nERROR: the refusal\nWARNING: after it\n");
  }
  SECTION("at ERROR, which writes no warning") {
    OutCapture out(LogLevel::ERROR);
    {
      LogNotes notes;
      Logger::instance().log(LogLevel::WARNING, "a finding");
      Logger::instance().log(LogLevel::ERROR, "the refusal");
      Logger::instance().log(LogLevel::WARNING, "after it");
    }
    CHECK(out.text() == "ERROR: the refusal\n");
  }
}

TEST_CASE("LogNotes: one lives at a time", "[logger][log_notes]") {
  LogNotes notes;
  CHECK_THROWS_AS(LogNotes(), std::logic_error);
  CHECK(Logger::instance().holdsNotes());
}
