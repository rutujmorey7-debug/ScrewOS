#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <thread>

#include "screw/core/file_utils.h"
#include "screw/core/logger.h"
#include "test_framework.h"

using namespace screw::core;

namespace {

std::filesystem::path makeTempDir() {
  const auto dir = std::filesystem::temp_directory_path() /
                   ("screw-test-logger-" + std::to_string(::getpid()));
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  return dir;
}

}  // namespace

SCREW_TEST(parseLogLevel_acceptsKnownNames) {
  CHECK(parseLogLevel("info") == LogLevel::Info);
  CHECK(parseLogLevel("INFO") == LogLevel::Info);
  CHECK(parseLogLevel("Warn") == LogLevel::Warning);
  CHECK(parseLogLevel("warning") == LogLevel::Warning);
  CHECK(parseLogLevel("fatal") == LogLevel::Critical);
  CHECK(parseLogLevel("trace") == LogLevel::Trace);
}

SCREW_TEST(parseLogLevel_rejectsUnknown) {
  CHECK(!parseLogLevel("verbose").has_value());
  CHECK(!parseLogLevel("").has_value());
}

SCREW_TEST(toString_roundTripsThroughParse) {
  for (LogLevel level : {LogLevel::Trace, LogLevel::Debug, LogLevel::Info, LogLevel::Warning,
                         LogLevel::Error, LogLevel::Critical}) {
    CHECK(parseLogLevel(toString(level)) == level);
  }
}

SCREW_TEST(format_producesStableUtcLine) {
  LogRecord record;
  // 1,000,000,000 s after the epoch = 2001-09-09T01:46:40Z.
  record.time = std::chrono::system_clock::time_point(std::chrono::seconds(1000000000) +
                                                       std::chrono::milliseconds(7));
  record.level = LogLevel::Warning;
  record.component = "core";
  record.message = "hello";
  CHECK_EQ(Logger::format(record), std::string("2001-09-09T01:46:40.007Z [WARN ] core: hello"));
}

SCREW_TEST(level_filtersMessagesBelowThreshold) {
  Logger logger;
  logger.setConsoleEnabled(false);
  logger.setLevel(LogLevel::Warning);
  std::vector<LogRecord> seen;
  logger.addSink([&seen](const LogRecord& r) { seen.push_back(r); });

  logger.log(LogLevel::Info, "t", "dropped");
  logger.log(LogLevel::Warning, "t", "kept-warning");
  logger.log(LogLevel::Error, "t", "kept-error");

  CHECK_EQ(seen.size(), static_cast<std::size_t>(2));
  CHECK_EQ(seen[0].message, std::string("kept-warning"));
  CHECK_EQ(seen[1].level == LogLevel::Error, true);
  CHECK(!logger.isEnabled(LogLevel::Debug));
  CHECK(logger.isEnabled(LogLevel::Critical));
}

SCREW_TEST(sink_mayLogWithoutDeadlock) {
  Logger logger;
  logger.setConsoleEnabled(false);
  int calls = 0;
  logger.addSink([&](const LogRecord& r) {
    ++calls;
    if (r.message == "outer") logger.log(LogLevel::Info, "t", "inner");
  });
  logger.log(LogLevel::Info, "t", "outer");
  CHECK_EQ(calls, 2);
}

SCREW_TEST(logFile_receivesAppendedLines) {
  const auto dir = makeTempDir();
  const std::string path = (dir / "nested" / "screw.log").string();

  Logger logger;
  logger.setConsoleEnabled(false);
  Status status = logger.setLogFile(path);
  CHECK(status.isOk());
  logger.log(LogLevel::Info, "core", "first line");
  logger.log(LogLevel::Error, "core", "second line");
  logger.closeLogFile();

  // Re-opening appends rather than truncating.
  CHECK(logger.setLogFile(path).isOk());
  logger.log(LogLevel::Info, "core", "third line");
  logger.closeLogFile();

  const auto contents = readTextFile(path);
  CHECK(contents.has_value());
  if (contents) {
    CHECK(contents->find("[INFO ] core: first line") != std::string::npos);
    CHECK(contents->find("[ERROR] core: second line") != std::string::npos);
    CHECK(contents->find("[INFO ] core: third line") != std::string::npos);
  }
  std::filesystem::remove_all(dir);
}

SCREW_TEST(logFile_reportsUnwritablePath) {
  Logger logger;
  Status status = logger.setLogFile("/proc/screw-cannot-exist/x.log");
  CHECK(!status.isOk());
  CHECK(!status.message().empty());
  CHECK(!logger.setLogFile("").isOk());
}

SCREW_TEST(logger_isThreadSafe) {
  Logger logger;
  logger.setConsoleEnabled(false);
  std::mutex m;
  int count = 0;
  logger.addSink([&](const LogRecord&) {
    std::lock_guard<std::mutex> lock(m);
    ++count;
  });

  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&logger, t] {
      for (int i = 0; i < 200; ++i) logger.log(LogLevel::Info, "thread", "msg " + std::to_string(t));
    });
  }
  for (auto& th : threads) th.join();
  CHECK_EQ(count, 800);
}

SCREW_TEST(macro_skipsEvaluationWhenDisabled) {
  Logger& global = Logger::instance();
  const LogLevel previous = global.level();
  global.setLevel(LogLevel::Error);
  int evaluated = 0;
  SCREW_LOG_DEBUG("test", "value " << ++evaluated);
  CHECK_EQ(evaluated, 0);
  global.setLevel(previous);
}
