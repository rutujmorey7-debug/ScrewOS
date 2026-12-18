#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>

#include "screw/core/filesystem_monitor.h"
#include "test_framework.h"

using namespace screw::core;
namespace fs = std::filesystem;

namespace {

fs::path makeTempDir(const std::string& tag) {
  const auto dir = fs::temp_directory_path() / ("screw-test-" + tag + "-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

bool has(const std::vector<FsEvent>& events, FsEventType type, const std::string& path) {
  for (const FsEvent& e : events) {
    if (e.type == type && e.path == path) return true;
  }
  return false;
}

/// Polls until `done(events)` or the timeout; returns everything collected.
std::vector<FsEvent> collect(FilesystemMonitor& monitor,
                             const std::function<bool(const std::vector<FsEvent>&)>& done,
                             int timeoutMs = 2000) {
  std::vector<FsEvent> all;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  while (std::chrono::steady_clock::now() < deadline && !done(all)) {
    for (FsEvent& e : monitor.poll(50)) all.push_back(std::move(e));
  }
  return all;
}

}  // namespace

SCREW_TEST(monitor_reportsCreateModifyAttribMoveDelete) {
  const fs::path dir = makeTempDir("fsm1");
  FilesystemMonitor monitor;
  CHECK(monitor.addWatch(dir.string()).isOk());
  CHECK_EQ(monitor.watchCount(), static_cast<std::size_t>(1));

  const std::string a = (dir / "a.txt").string();
  const std::string b = (dir / "b.txt").string();

  { std::ofstream(a) << "hello"; }
  auto events = collect(monitor, [&](const auto& e) { return has(e, FsEventType::Modified, a); });
  CHECK(has(events, FsEventType::Created, a));
  CHECK(has(events, FsEventType::Modified, a));
  for (const FsEvent& e : events) CHECK_EQ(e.watchRoot, dir.string());

  CHECK(::chmod(a.c_str(), 0600) == 0);
  events = collect(monitor, [&](const auto& e) { return has(e, FsEventType::AttributesChanged, a); });
  CHECK(has(events, FsEventType::AttributesChanged, a));

  fs::rename(a, b);
  events = collect(monitor, [&](const auto& e) { return has(e, FsEventType::MovedTo, b); });
  CHECK(has(events, FsEventType::MovedFrom, a));
  CHECK(has(events, FsEventType::MovedTo, b));

  fs::remove(b);
  events = collect(monitor, [&](const auto& e) { return has(e, FsEventType::Deleted, b); });
  CHECK(has(events, FsEventType::Deleted, b));

  fs::remove_all(dir);
}

SCREW_TEST(monitor_marksDirectoryEvents) {
  const fs::path dir = makeTempDir("fsm2");
  FilesystemMonitor monitor;
  CHECK(monitor.addWatch(dir.string()).isOk());
  fs::create_directory(dir / "sub");
  const auto events = collect(monitor, [&](const auto& e) { return !e.empty(); });
  CHECK(has(events, FsEventType::Created, (dir / "sub").string()));
  for (const FsEvent& e : events) CHECK(e.isDirectory);
  fs::remove_all(dir);
}

SCREW_TEST(monitor_nonRecursiveIgnoresSubdirectoryContents) {
  const fs::path dir = makeTempDir("fsm3");
  fs::create_directory(dir / "sub");
  FilesystemMonitor monitor;
  CHECK(monitor.addWatch(dir.string(), false).isOk());
  CHECK_EQ(monitor.watchCount(), static_cast<std::size_t>(1));
  { std::ofstream(dir / "sub" / "inner.txt") << "x"; }
  const auto events = monitor.poll(300);
  CHECK(events.empty());
  fs::remove_all(dir);
}

SCREW_TEST(monitor_recursiveWatchesExistingAndNewDirectories) {
  const fs::path dir = makeTempDir("fsm4");
  fs::create_directories(dir / "one" / "two");
  FilesystemMonitor monitor;
  CHECK(monitor.addWatch(dir.string(), true).isOk());
  CHECK_EQ(monitor.watchCount(), static_cast<std::size_t>(3));  // root, one, one/two

  const std::string deepFile = (dir / "one" / "two" / "deep.txt").string();
  { std::ofstream(deepFile) << "x"; }
  auto events = collect(monitor, [&](const auto& e) { return has(e, FsEventType::Created, deepFile); });
  CHECK(has(events, FsEventType::Created, deepFile));

  // A directory created after the watch started is picked up automatically.
  fs::create_directory(dir / "later");
  events = collect(monitor, [&](const auto& e) { return has(e, FsEventType::Created, (dir / "later").string()); });
  CHECK_EQ(monitor.watchCount(), static_cast<std::size_t>(4));
  const std::string lateFile = (dir / "later" / "f.txt").string();
  { std::ofstream(lateFile) << "x"; }
  events = collect(monitor, [&](const auto& e) { return has(e, FsEventType::Created, lateFile); });
  CHECK(has(events, FsEventType::Created, lateFile));

  fs::remove_all(dir);
}

SCREW_TEST(monitor_rejectsInvalidAndVirtualPaths) {
  FilesystemMonitor monitor;
  const Status missing = monitor.addWatch("/nonexistent/screw/dir");
  CHECK(!missing.isOk());

  const fs::path dir = makeTempDir("fsm5");
  { std::ofstream(dir / "file") << "x"; }
  CHECK(!monitor.addWatch((dir / "file").string()).isOk());  // a file, not a directory

  const Status proc = monitor.addWatch("/proc");
  CHECK(!proc.isOk());
  CHECK(proc.message().find("virtual filesystem") != std::string::npos);
  if (fs::exists("/sys/kernel")) CHECK(!monitor.addWatch("/sys/kernel").isOk());

  CHECK_EQ(monitor.watchCount(), static_cast<std::size_t>(0));
  fs::remove_all(dir);
}

SCREW_TEST(monitor_removeWatchStopsEventsAndReportsUnknown) {
  const fs::path dir = makeTempDir("fsm6");
  FilesystemMonitor monitor;
  CHECK(monitor.addWatch(dir.string()).isOk());
  CHECK(monitor.removeWatch(dir.string()));
  CHECK(!monitor.removeWatch(dir.string()));
  CHECK_EQ(monitor.watchCount(), static_cast<std::size_t>(0));
  { std::ofstream(dir / "x") << "x"; }
  CHECK(monitor.poll(200).empty());
  fs::remove_all(dir);
}

SCREW_TEST(monitor_reportsWatchRemovedWhenDirectoryIsDeleted) {
  const fs::path dir = makeTempDir("fsm7");
  fs::create_directory(dir / "doomed");
  FilesystemMonitor monitor;
  CHECK(monitor.addWatch((dir / "doomed").string()).isOk());
  fs::remove_all(dir / "doomed");
  const auto events = collect(monitor, [&](const auto& e) {
    for (const FsEvent& x : e) if (x.type == FsEventType::WatchRemoved) return true;
    return false;
  });
  bool removed = false;
  for (const FsEvent& e : events) removed = removed || e.type == FsEventType::WatchRemoved;
  CHECK(removed);
  CHECK_EQ(monitor.watchCount(), static_cast<std::size_t>(0));
  fs::remove_all(dir);
}

SCREW_TEST(monitor_publishesOnEventBus) {
  const fs::path dir = makeTempDir("fsm8");
  EventBus bus;
  std::vector<Event> received;
  bus.subscribe("fs.*", [&](const Event& e) { received.push_back(e); });

  FilesystemMonitor monitor(&bus);
  CHECK(monitor.addWatch(dir.string()).isOk());
  const std::string path = (dir / "bus.txt").string();
  { std::ofstream(path) << "x"; }
  (void)collect(monitor, [&](const auto& e) { return has(e, FsEventType::Modified, path); });

  bool created = false;
  for (const Event& e : received) {
    if (e.topic == "fs.created" && e.data.at("path") == path) {
      created = true;
      CHECK_EQ(e.data.at("watch_root"), dir.string());
      CHECK_EQ(e.data.at("is_directory"), std::string("false"));
    }
  }
  CHECK(created);
  fs::remove_all(dir);
}

SCREW_TEST(monitor_backgroundThreadDeliversEvents) {
  const fs::path dir = makeTempDir("fsm9");
  EventBus bus;
  std::mutex m;
  std::condition_variable cv;
  bool seen = false;
  bus.subscribe("fs.created", [&](const Event&) {
    std::lock_guard<std::mutex> lock(m);
    seen = true;
    cv.notify_all();
  });

  {
    FilesystemMonitor monitor(&bus);
    CHECK(monitor.addWatch(dir.string()).isOk());
    CHECK(monitor.start().isOk());
    CHECK(monitor.isRunning());
    CHECK(!monitor.start().isOk());  // double start is rejected

    { std::ofstream(dir / "bg.txt") << "x"; }
    std::unique_lock<std::mutex> lock(m);
    CHECK(cv.wait_for(lock, std::chrono::seconds(3), [&] { return seen; }));
    lock.unlock();
    monitor.stop();
    CHECK(!monitor.isRunning());
  }  // destructor after stop() must be safe
  fs::remove_all(dir);
}
