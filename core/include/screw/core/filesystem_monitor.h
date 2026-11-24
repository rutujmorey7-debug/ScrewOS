#pragma once

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "screw/core/event_bus.h"
#include "screw/core/status.h"

namespace screw::core {

enum class FsEventType {
  Created,
  Deleted,
  Modified,
  MovedFrom,
  MovedTo,
  AttributesChanged,
  WatchRemoved,  ///< The watched path was deleted or unmounted; the watch is gone.
  Overflow       ///< The kernel queue overflowed: events were lost, rescan the directory.
};

/// Event bus topic for a type: "fs.created", "fs.deleted", "fs.modified", "fs.moved_from",
/// "fs.moved_to", "fs.attributes_changed", "fs.watch_removed", "fs.overflow".
const char* topicFor(FsEventType type) noexcept;

struct FsEvent {
  FsEventType type = FsEventType::Modified;
  std::string path;       ///< Full path of the affected file (empty for Overflow).
  std::string watchRoot;  ///< The path passed to addWatch() that this event belongs to.
  bool isDirectory = false;
};

/// Watches directories with inotify and reports changes.
///
/// Events are returned from poll() and, if an EventBus was given, also published
/// on the bus with data keys "path", "watch_root" and "is_directory" ("true"/"false").
///
/// Limitations (inotify semantics): only changes made after addWatch() returns are
/// seen; /proc and /sys are rejected because the kernel does not report changes there;
/// changes made through other mount namespaces or network filesystems may be missed.
///
/// Thread safety: addWatch/removeWatch may be called from any thread. poll() must not
/// be called concurrently with itself or while the background thread (start()) runs.
class FilesystemMonitor {
 public:
  /// `bus` may be null; it must outlive the monitor.
  explicit FilesystemMonitor(EventBus* bus = nullptr);
  ~FilesystemMonitor();
  FilesystemMonitor(const FilesystemMonitor&) = delete;
  FilesystemMonitor& operator=(const FilesystemMonitor&) = delete;

  /// Watches `path` (a directory). With `recursive`, all existing subdirectories are
  /// watched too, and directories created later are added automatically.
  /// Fails (leaving no partial watches) for missing paths, non-directories,
  /// procfs/sysfs, permission errors and when the inotify watch limit is reached.
  Status addWatch(const std::string& path, bool recursive = false);

  /// Removes the watch(es) added for `path`. Returns false if it was not watched.
  bool removeWatch(const std::string& path);

  /// Number of kernel watches in use (one per directory).
  std::size_t watchCount() const;

  /// Waits up to `timeoutMs` for events (0 = do not wait, negative = wait indefinitely),
  /// then returns everything that is pending.
  std::vector<FsEvent> poll(int timeoutMs);

  /// Starts a background thread that calls poll() and publishes to the bus.
  Status start();
  void stop();
  bool isRunning() const noexcept { return running_.load(); }

 private:
  struct Watch {
    std::string path;
    std::string root;
    bool recursive;
  };

  Status addOne(const std::string& dir, const std::string& root, bool recursive, std::vector<int>& added);
  std::vector<FsEvent> readEvents();

  EventBus* bus_;
  int fd_ = -1;
  mutable std::mutex mutex_;
  std::map<int, Watch> watches_;
  std::thread thread_;
  std::atomic<bool> running_{false};
};

}  // namespace screw::core
