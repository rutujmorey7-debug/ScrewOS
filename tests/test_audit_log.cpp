#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include "screw/core/audit_log.h"
#include "screw/core/file_utils.h"
#include "test_framework.h"

using namespace screw::core;
namespace fs = std::filesystem;

namespace {

fs::path makeTempDir() {
  const auto dir = fs::temp_directory_path() / ("screw-test-audit-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

AuditEntry sample(const std::string& action, const std::string& target) {
  AuditEntry e;
  e.uid = 1000;
  e.user = "alice";
  e.action = action;
  e.target = target;
  e.result = "ok";
  e.detail = "mode 0644 -> 0600";
  return e;
}

}  // namespace

SCREW_TEST(auditLog_appendsAndReadsBackInOrder) {
  const fs::path dir = makeTempDir();
  AuditLog log((dir / "logs" / "audit.jsonl").string());  // directory is created on demand
  CHECK(log.append(sample("edit-file", "/etc/hosts")).isOk());
  CHECK(log.append(sample("chmod", "/etc/shadow")).isOk());

  std::vector<AuditEntry> entries;
  std::size_t skipped = 99;
  CHECK(log.readAll(entries, &skipped).isOk());
  CHECK_EQ(skipped, static_cast<std::size_t>(0));
  CHECK_EQ(entries.size(), static_cast<std::size_t>(2));
  if (entries.size() == 2) {
    CHECK_EQ(entries[0].action, std::string("edit-file"));
    CHECK_EQ(entries[1].target, std::string("/etc/shadow"));
    CHECK_EQ(entries[0].uid, 1000U);
    CHECK_EQ(entries[0].user, std::string("alice"));
    CHECK_EQ(entries[0].result, std::string("ok"));
    CHECK_EQ(entries[0].detail, std::string("mode 0644 -> 0600"));
  }

  // A second AuditLog object appends rather than truncating.
  AuditLog again(log.path());
  CHECK(again.append(sample("restore", "/etc/fstab")).isOk());
  CHECK(log.readAll(entries).isOk());
  CHECK_EQ(entries.size(), static_cast<std::size_t>(3));
  fs::remove_all(dir);
}

SCREW_TEST(auditLog_timestampRoundTripsToMilliseconds) {
  const fs::path dir = makeTempDir();
  AuditLog log((dir / "a.jsonl").string());
  AuditEntry e = sample("x", "/y");
  e.time = std::chrono::system_clock::time_point(std::chrono::seconds(1000000000) + std::chrono::milliseconds(123));
  CHECK(log.append(e).isOk());
  CHECK(AuditLog::formatLine(e).find("2001-09-09T01:46:40.123Z") != std::string::npos);

  std::vector<AuditEntry> entries;
  CHECK(log.readAll(entries).isOk());
  CHECK_EQ(entries.size(), static_cast<std::size_t>(1));
  if (!entries.empty()) {
    CHECK(entries[0].time == e.time);
  }
  fs::remove_all(dir);
}

SCREW_TEST(auditLog_hostileValuesCannotForgeAdditionalEntries) {
  const fs::path dir = makeTempDir();
  AuditLog log((dir / "a.jsonl").string());

  // A file name that tries to end its own line and append a fake "ok" entry.
  const std::string evil = "/tmp/x\n{\"time\":\"2001-09-09T01:46:40.000Z\",\"uid\":0,\"user\":\"root\","
                           "\"action\":\"edit-file\",\"target\":\"/etc/shadow\",\"result\":\"ok\"}";
  CHECK(log.append(sample("edit-file", evil)).isOk());

  const auto text = readTextFile(log.path());
  CHECK(text.has_value());
  if (text) {
    std::size_t lines = 0;
    for (const char c : *text) lines += c == '\n' ? 1 : 0;
    CHECK_EQ(lines, static_cast<std::size_t>(1));
  }
  std::vector<AuditEntry> entries;
  CHECK(log.readAll(entries).isOk());
  CHECK_EQ(entries.size(), static_cast<std::size_t>(1));
  if (!entries.empty()) CHECK_EQ(entries[0].target, evil);  // preserved exactly, as data
  fs::remove_all(dir);
}

SCREW_TEST(auditLog_createdWithRestrictedPermissions) {
  const fs::path dir = makeTempDir();
  const fs::path logDir = dir / "var-log-screw";
  AuditLog log((logDir / "audit.jsonl").string());
  CHECK(log.append(sample("a", "/b")).isOk());
  struct stat st {};
  CHECK(::stat(log.path().c_str(), &st) == 0);
  CHECK((static_cast<unsigned>(st.st_mode) & 0777U & ~0640U) == 0);  // at most 0640 (umask may remove bits)
  CHECK((static_cast<unsigned>(st.st_mode) & 0007U) == 0);           // never world-accessible
  CHECK(::stat(logDir.c_str(), &st) == 0);
  CHECK((static_cast<unsigned>(st.st_mode) & 0007U) == 0);
  fs::remove_all(dir);
}

SCREW_TEST(auditLog_readAllSkipsAndCountsDamagedLines) {
  const fs::path dir = makeTempDir();
  AuditLog log((dir / "a.jsonl").string());
  CHECK(log.append(sample("one", "/1")).isOk());
  { std::ofstream(log.path(), std::ios::app) << "this is not json\n\n{\"time\":\"bad\"}\n{\"a\":1}\n"; }
  CHECK(log.append(sample("two", "/2")).isOk());

  std::vector<AuditEntry> entries;
  std::size_t skipped = 0;
  CHECK(log.readAll(entries, &skipped).isOk());
  CHECK_EQ(entries.size(), static_cast<std::size_t>(2));
  CHECK_EQ(skipped, static_cast<std::size_t>(3));  // blank lines are neither entries nor damage
  fs::remove_all(dir);
}

SCREW_TEST(auditLog_missingFileIsEmptyAndBadPathsFail) {
  const fs::path dir = makeTempDir();
  AuditLog missing((dir / "none.jsonl").string());
  std::vector<AuditEntry> entries{sample("stale", "/stale")};
  CHECK(missing.readAll(entries).isOk());
  CHECK(entries.empty());

  CHECK(!AuditLog("").append(sample("a", "/b")).isOk());
  CHECK(!AuditLog("/proc/screw-cannot-exist/audit.jsonl").append(sample("a", "/b")).isOk());

  // A symlink planted at the log path must not be followed.
  fs::create_symlink(dir / "elsewhere", dir / "link.jsonl");
  CHECK(!AuditLog((dir / "link.jsonl").string()).append(sample("a", "/b")).isOk());
  CHECK(!fs::exists(dir / "elsewhere"));
  fs::remove_all(dir);
}

SCREW_TEST(auditLog_parseLineRejectsIncompleteEntries) {
  CHECK(!AuditLog::parseLine("").has_value());
  CHECK(!AuditLog::parseLine("{\"uid\":1}").has_value());
  CHECK(!AuditLog::parseLine("{\"time\":\"2001-09-09T01:46:40.000Z\",\"uid\":-1,\"user\":\"u\",\"action\":\"a\","
                             "\"target\":\"t\",\"result\":\"ok\"}").has_value());
  CHECK(!AuditLog::parseLine("{\"time\":\"2001-09-09T01:46:40.000Z\",\"uid\":99999999999,\"user\":\"u\","
                             "\"action\":\"a\",\"target\":\"t\",\"result\":\"ok\"}").has_value());
  const auto ok = AuditLog::parseLine("{\"time\":\"2001-09-09T01:46:40.000Z\",\"uid\":0,\"user\":\"u\","
                                      "\"action\":\"a\",\"target\":\"t\",\"result\":\"ok\"}");
  CHECK(ok.has_value());  // detail is optional
}

SCREW_TEST(auditLog_concurrentAppendsNeverInterleave) {
  const fs::path dir = makeTempDir();
  AuditLog shared((dir / "a.jsonl").string());
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&shared, t] {
      for (int i = 0; i < 25; ++i) {
        CHECK(shared.append(sample("w" + std::to_string(t), "/path/" + std::to_string(i))).isOk());
      }
    });
  }
  for (auto& th : threads) th.join();

  // Independent AuditLog objects (as separate helper processes would use) must not interleave either.
  std::vector<std::thread> more;
  for (int t = 0; t < 4; ++t) {
    more.emplace_back([&dir, t] {
      AuditLog own((dir / "a.jsonl").string());
      for (int i = 0; i < 25; ++i) CHECK(own.append(sample("p" + std::to_string(t), "/q")).isOk());
    });
  }
  for (auto& th : more) th.join();

  std::vector<AuditEntry> entries;
  std::size_t skipped = 0;
  CHECK(shared.readAll(entries, &skipped).isOk());
  CHECK_EQ(entries.size(), static_cast<std::size_t>(200));
  CHECK_EQ(skipped, static_cast<std::size_t>(0));
  fs::remove_all(dir);
}
