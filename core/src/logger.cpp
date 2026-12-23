// SPDX-License-Identifier: LGPL-2.1-or-later
#include <tadah/core/logger.h>

namespace tadah {
namespace core {

Logger& Logger::instance() {
  static Logger logger_instance;
  return logger_instance;
}

Logger::Logger() : currentLevel(LogLevel::ERROR), fileLoggingEnabled(false) { }

void Logger::setLogLevel(LogLevel level) {
  std::lock_guard<std::mutex> lock(mutex_);
  currentLevel = level;
}

void Logger::setLogLevel(int level) {
  setLogLevel(static_cast<LogLevel>(level));
}

void Logger::setLogLevel(const std::string &levelStr) {
  setLogLevel(stringToLogLevel(levelStr));
}

LogLevel Logger::getLogLevel() const {
  return currentLevel;
}

bool Logger::holdsNotes() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return notes_ != nullptr;
}

bool Logger::setLogFile(const std::string &filename) {
  std::lock_guard<std::mutex> lock(mutex_);
  fileStream.open(filename.c_str(), std::ios::out | std::ios::app);
  fileLoggingEnabled = fileStream.is_open();
  return fileLoggingEnabled;
}

std::string Logger::logLevelToString(LogLevel level) const {
  switch (level) {
    case LogLevel::TRACE: return "TRACE";
    case LogLevel::DEBUG: return "DEBUG";
    case LogLevel::INFO:  return "INFO";
    case LogLevel::WARNING: return "WARNING";
    case LogLevel::ERROR: return "ERROR";
    default:              return "LOG";
  }
}

void Logger::write(LogLevel level, const std::string &text) {
  const std::string finalMessage =
      "[" + getCurrentTime() + "] " + logLevelToString(level) + ": " + text;
  std::cout << finalMessage << "\n";
  if (fileStream.is_open()) {
    fileStream << finalMessage << "\n";
    fileStream.flush();
  }
}

void Logger::writeHeld() {
  if (!notes_) return;
  std::vector<std::string> held;
  held.swap(*notes_);
  if (LogLevel::WARNING > currentLevel) return;
  for (const std::string &text : held) write(LogLevel::WARNING, text);
}

LogNotes::LogNotes() {
  Logger &logger = Logger::instance();
  std::lock_guard<std::mutex> lock(logger.mutex_);
  if (logger.notes_)
    throw std::logic_error("LogNotes: another LogNotes lives");
  logger.notes_ = &held_;
}

LogNotes::~LogNotes() {
  Logger &logger = Logger::instance();
  std::lock_guard<std::mutex> lock(logger.mutex_);
  logger.writeHeld();
  logger.notes_ = nullptr;
}

std::vector<std::string> LogNotes::take() {
  Logger &logger = Logger::instance();
  std::lock_guard<std::mutex> lock(logger.mutex_);
  std::vector<std::string> held;
  held.swap(held_);
  return held;
}

std::string Logger::getCurrentTime() const {
  using namespace std::chrono;
  auto now = system_clock::now();
  std::time_t now_c = system_clock::to_time_t(now);
  std::string timeStr = std::ctime(&now_c);
  if (!timeStr.empty() && timeStr.back() == '\n')
    timeStr.pop_back();
  return timeStr;
}
} // namespace core
} // namespace tadah
