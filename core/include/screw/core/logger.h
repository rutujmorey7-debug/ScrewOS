#pragma once

#include <atomic>
#include <chrono>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "screw/core/status.h"

namespace screw::core {

/// Severity of a log message, lowest to highest.
enum class LogLevel { Trace = 0, Debug, Info, Warning, Error, Critical };

/// Lower-case name of a level ("info", "warning", ...).
const char* toString(LogLevel level) noexcept;

/// Parses a level name case-insensitively. Accepts "warn" for Warning and
/// "crit"/"fatal" for Critical. Returns nullopt for unknown names.
std::optional<LogLevel> parseLogLevel(std::string_view text);

/// One emitted log message.
struct LogRecord {
  std::chrono::system_clock::time_point time;
  LogLevel level = LogLevel::Info;
  std::string component;
  std::string message;
};

/// Thread-safe logger with console, file and custom sinks.
///
/// Output line format (UTC):
///   2026-11-24T09:26:00.123Z [INFO ] component: message
///
/// Use Logger::instance() for the process-wide logger; independent instances
/// can be constructed (for example in tests).
class Logger {
 public:
  using Sink = std::function<void(const LogRecord&)>;

  Logger() = default;
  Logger(const Logger&) = delete;
  Logger& operator=(const Logger&) = delete;

  /// Process-wide logger. Console output is enabled, level is Info.
  static Logger& instance();

  void setLevel(LogLevel level) noexcept { level_.store(static_cast<int>(level)); }
  LogLevel level() const noexcept { return static_cast<LogLevel>(level_.load()); }

  /// True if a message of this level would be emitted.
  bool isEnabled(LogLevel level) const noexcept { return static_cast<int>(level) >= level_.load(); }

  /// Enables or disables writing to stderr.
  void setConsoleEnabled(bool enabled);

  /// Appends log output to `path`, creating parent directories as needed.
  /// Replaces any previously configured log file.
  Status setLogFile(const std::string& path);

  /// Stops file logging.
  void closeLogFile();

  /// Registers a custom sink. Sinks are invoked outside the logger's internal
  /// lock, so a sink may itself log. Returns the number of registered sinks.
  std::size_t addSink(Sink sink);

  /// Removes all custom sinks.
  void clearSinks();

  /// Emits a message if `level` is enabled.
  void log(LogLevel level, std::string_view component, std::string_view message);

  /// Formats a record as a single line (no trailing newline).
  static std::string format(const LogRecord& record);

 private:
  std::atomic<int> level_{static_cast<int>(LogLevel::Info)};
  std::mutex mutex_;
  bool console_ = true;
  std::ofstream file_;
  std::vector<Sink> sinks_;
};

}  // namespace screw::core

/// Logs a stream expression through the global logger, e.g.
///   SCREW_LOG_INFO("core", "loaded " << n << " keys");
/// The expression is only evaluated when the level is enabled.
#define SCREW_LOG(level, component, expr)                                    \
  do {                                                                       \
    ::screw::core::Logger& screw_logger_ = ::screw::core::Logger::instance(); \
    if (screw_logger_.isEnabled(level)) {                                    \
      std::ostringstream screw_stream_;                                      \
      screw_stream_ << expr;                                                 \
      screw_logger_.log(level, component, screw_stream_.str());              \
    }                                                                        \
  } while (0)

#define SCREW_LOG_TRACE(component, expr) SCREW_LOG(::screw::core::LogLevel::Trace, component, expr)
#define SCREW_LOG_DEBUG(component, expr) SCREW_LOG(::screw::core::LogLevel::Debug, component, expr)
#define SCREW_LOG_INFO(component, expr) SCREW_LOG(::screw::core::LogLevel::Info, component, expr)
#define SCREW_LOG_WARN(component, expr) SCREW_LOG(::screw::core::LogLevel::Warning, component, expr)
#define SCREW_LOG_ERROR(component, expr) SCREW_LOG(::screw::core::LogLevel::Error, component, expr)
#define SCREW_LOG_CRITICAL(component, expr) SCREW_LOG(::screw::core::LogLevel::Critical, component, expr)
