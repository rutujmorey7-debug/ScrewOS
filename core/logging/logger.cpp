#include "screw/core/logger.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <iomanip>

namespace screw::core {

namespace {

const char* paddedTag(LogLevel level) noexcept {
  switch (level) {
    case LogLevel::Trace: return "TRACE";
    case LogLevel::Debug: return "DEBUG";
    case LogLevel::Info: return "INFO ";
    case LogLevel::Warning: return "WARN ";
    case LogLevel::Error: return "ERROR";
    case LogLevel::Critical: return "CRIT ";
  }
  return "?????";
}

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

}  // namespace

const char* toString(LogLevel level) noexcept {
  switch (level) {
    case LogLevel::Trace: return "trace";
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warning: return "warning";
    case LogLevel::Error: return "error";
    case LogLevel::Critical: return "critical";
  }
  return "unknown";
}

std::optional<LogLevel> parseLogLevel(std::string_view text) {
  const std::string name = lower(text);
  if (name == "trace") return LogLevel::Trace;
  if (name == "debug") return LogLevel::Debug;
  if (name == "info") return LogLevel::Info;
  if (name == "warning" || name == "warn") return LogLevel::Warning;
  if (name == "error") return LogLevel::Error;
  if (name == "critical" || name == "crit" || name == "fatal") return LogLevel::Critical;
  return std::nullopt;
}

Logger& Logger::instance() {
  static Logger logger;
  return logger;
}

void Logger::setConsoleEnabled(bool enabled) {
  std::lock_guard<std::mutex> lock(mutex_);
  console_ = enabled;
}

Status Logger::setLogFile(const std::string& path) {
  if (path.empty()) return Status::failure("log file path is empty");

  const std::filesystem::path fsPath(path);
  if (fsPath.has_parent_path()) {
    std::error_code ec;
    std::filesystem::create_directories(fsPath.parent_path(), ec);
    if (ec) {
      return Status::failure("cannot create log directory '" + fsPath.parent_path().string() +
                             "': " + ec.message());
    }
  }

  std::ofstream stream(path, std::ios::out | std::ios::app);
  if (!stream.is_open()) {
    const int err = errno;
    return Status::failure("cannot open log file '" + path + "': " + std::strerror(err));
  }

  std::lock_guard<std::mutex> lock(mutex_);
  if (file_.is_open()) file_.close();
  file_ = std::move(stream);
  return Status::success();
}

void Logger::closeLogFile() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (file_.is_open()) file_.close();
}

std::size_t Logger::addSink(Sink sink) {
  std::lock_guard<std::mutex> lock(mutex_);
  sinks_.push_back(std::move(sink));
  return sinks_.size();
}

void Logger::clearSinks() {
  std::lock_guard<std::mutex> lock(mutex_);
  sinks_.clear();
}

std::string Logger::format(const LogRecord& record) {
  using namespace std::chrono;
  const auto secs = time_point_cast<seconds>(record.time);
  const auto millis = duration_cast<milliseconds>(record.time - secs).count();
  const std::time_t tt = system_clock::to_time_t(secs);

  std::tm tm{};
  gmtime_r(&tt, &tm);

  std::ostringstream out;
  out << std::put_time(&tm, "%Y-%m-%dT%H:%M:%S") << '.' << std::setw(3) << std::setfill('0')
      << millis << "Z [" << paddedTag(record.level) << "] " << record.component << ": "
      << record.message;
  return out.str();
}

void Logger::log(LogLevel level, std::string_view component, std::string_view message) {
  if (!isEnabled(level)) return;

  LogRecord record;
  record.time = std::chrono::system_clock::now();
  record.level = level;
  record.component = std::string(component);
  record.message = std::string(message);
  const std::string line = format(record);

  std::vector<Sink> sinks;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (console_) {
      std::fprintf(stderr, "%s\n", line.c_str());
    }
    if (file_.is_open()) {
      file_ << line << '\n';
      file_.flush();
    }
    sinks = sinks_;
  }
  for (const Sink& sink : sinks) sink(record);
}

}  // namespace screw::core
