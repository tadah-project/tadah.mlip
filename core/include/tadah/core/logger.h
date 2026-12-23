// SPDX-License-Identifier: LGPL-2.1-or-later
#ifndef TADAH_CORE_LOGGER_H
#define TADAH_CORE_LOGGER_H

#include <iostream>
#include <sstream>
#include <mutex>
#include <string>
#include <chrono>
#include <ctime>
#include <fstream>
#include <unordered_map>
#include <stdexcept>
#include <algorithm>
#include <cctype>
#include <vector>

#include <tadah/core/utils.h>

namespace tadah {
namespace core {

class LogNotes;

/**
 * @brief Enumerates severity levels for logging.
 *
 * Lower numeric values output only the most critical messages.
 * Increasing values enable more verbose output.
 */
enum class LogLevel {
  ERROR = 0,    ///< Critical error messages only.
  WARNING = 1,  ///< Warning messages.
  INFO = 2,     ///< Basic informational messages.
  DEBUG = 3,    ///< Debug messages for development.
  TRACE = 4     ///< Detailed trace messages for maximum verbosity.
};

/**
 * @brief Logger class for centralized, thread-safe logging.
 *
 * Implements a singleton pattern: one log level and one optional log
 * file for the process.
 *
 * Log levels can be specified either with an integer or with a string (e.g. "INFO", "ERROR").
 * Log files are opened in append mode.
 */
class Logger {
public:
  static Logger& instance();

  // Global log level setters (overloaded for int or string).
  void setLogLevel(LogLevel level);
  void setLogLevel(int level);
  void setLogLevel(const std::string &levelStr);

  LogLevel getLogLevel() const;

  /** Whether a LogNotes lives, which holds the messages at WARNING level
   *  whatever the level: a caller that logs a warning only at the level
   *  WARNING or above logs it then too. */
  bool holdsNotes() const;

  // Global log file setter.
  bool setLogFile(const std::string &filename);

  // Converts a string (or integer in string form) to a LogLevel.
  static LogLevel stringToLogLevel(const std::string &s) {
    // Try integer conversion first.
    try {
      int num = std::stoi(s);
      if (num < 0 || num > 4)
        throw std::out_of_range("Log level out of range");
      return static_cast<LogLevel>(num);
    } catch (const std::exception&) {
      // Fallback to string comparison.
      std::string tmp = s;
      std::transform(tmp.begin(), tmp.end(), tmp.begin(), ::toupper);
      if (tmp == "TRACE")
        return LogLevel::TRACE;
      else if (tmp == "DEBUG")
        return LogLevel::DEBUG;
      else if (tmp == "INFO")
        return LogLevel::INFO;
      else if (tmp == "WARNING" || tmp == "WARN")
        return LogLevel::WARNING;
      else if (tmp == "ERROR")
        return LogLevel::ERROR;
      else
        throw std::runtime_error("Unrecognized log level: " + s);
    }
  }

  // Global logging function.
  template <typename... Args>
  void log(LogLevel messageLevel, Args&&... args) {
    logInternal(messageLevel, std::forward<Args>(args)...);
  }

private:
  friend class LogNotes;
  Logger();
  std::string logLevelToString(LogLevel level) const;
  std::string getCurrentTime() const;

  template <typename... Args>
  void logInternal(LogLevel messageLevel, Args&&... args) {
    #if !defined(DEBUG_BUILD)
      if (messageLevel == LogLevel::DEBUG || messageLevel == LogLevel::TRACE)
        return;
    #endif

    // A message at WARNING level is held by a LogNotes, whatever the level.
    if (messageLevel > currentLevel && messageLevel != LogLevel::WARNING)
      return;

    std::lock_guard<std::mutex> lock(mutex_);
    if (notes_ && messageLevel == LogLevel::WARNING) {
      std::ostringstream text;
      appendToStream(text, std::forward<Args>(args)...);
      notes_->push_back(text.str());
      return;
    }
    if (notes_ && messageLevel == LogLevel::ERROR)
      writeHeld();
    if (messageLevel > currentLevel)
      return;
    std::ostringstream text;
    appendToStream(text, std::forward<Args>(args)...);
    write(messageLevel, text.str());
  }

  /** Writes @p text as a message at @p level, with the time and the level,
   *  to standard output and the log file; the caller holds mutex_. */
  void write(LogLevel level, const std::string &text);

  /** Writes the messages a LogNotes holds as messages at WARNING level,
   *  when the level is WARNING or above, and holds none; the caller holds
   *  mutex_. */
  void writeHeld();

private:
  LogLevel currentLevel;
  mutable std::mutex mutex_;
  bool fileLoggingEnabled;
  std::ofstream fileStream;
  /** The messages the LogNotes that lives holds; null without one. */
  std::vector<std::string> *notes_ = nullptr;

};

/**
 * @brief Holds the messages of the Logger at WARNING level while it lives,
 *        in place of writing them, whatever the level of the Logger.
 *
 * Its owner writes them in a form of its own once its work is done (take():
 * the warnings and hints of the checks of `tadah train --dry-run`). A
 * message at ERROR level first writes the messages held, in their order,
 * as the Logger writes a message at WARNING level (at the level WARNING or
 * above, with the time), then itself; the destructor writes those still
 * held the same way, so that a run that stops at an error prints what a
 * run without the holder prints. One lives at a time.
 */
class LogNotes {
public:
  /** @throws std::logic_error when another LogNotes lives. */
  LogNotes();
  ~LogNotes();
  LogNotes(const LogNotes &) = delete;
  LogNotes &operator=(const LogNotes &) = delete;

  /** The messages held, without the time and the level, in the order they
   *  were logged; it holds none after. */
  std::vector<std::string> take();

private:
  std::vector<std::string> held_;
};
} // namespace core
} // namespace tadah
#endif // LOGGER_H
