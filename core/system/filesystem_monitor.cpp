#include "screw/core/filesystem_monitor.h"

#include <poll.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <filesystem>

#include "screw/core/logger.h"
#include "screw/core/permissions.h"

namespace screw::core {

namespace fs = std::filesystem;

namespace {

constexpr std::uint32_t kWatchMask = IN_CREATE | IN_DELETE | IN_MODIFY | IN_MOVED_FROM | IN_MOVED_TO |
                                     IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR;

}  // namespace

const char* topicFor(FsEventType type) noexcept {
  switch (type) {
    case FsEventType::Created: return "fs.created";
    case FsEventType::Deleted: return "fs.deleted";
    case FsEventType::Modified: return "fs.modified";
    case FsEventType::MovedFrom: return "fs.moved_from";
    case FsEventType::MovedTo: return "fs.moved_to";
    case FsEventType::AttributesChanged: return "fs.attributes_changed";
    case FsEventType::WatchRemoved: return "fs.watch_removed";
    case FsEventType::Overflow: return "fs.overflow";
  }
  return "fs.unknown";
}

FilesystemMonitor::FilesystemMonitor(EventBus* bus) : bus_(bus) {
  fd_ = ::inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
  if (fd_ < 0) {
    SCREW_LOG_ERROR("fsmonitor", "inotify_init1 failed: " << std::strerror(errno));
  }
}

FilesystemMonitor::~FilesystemMonitor() {
  stop();
  if (fd_ >= 0) ::close(fd_);
}

Status FilesystemMonitor::addOne(const std::string& dir, const std::string& root, bool recursive,
                                 std::vector<int>& added) {
  const int wd = ::inotify_add_watch(fd_, dir.c_str(), kWatchMask);
  if (wd < 0) {
    const int err = errno;
    std::string message = "cannot watch '" + dir + "': " + std::strerror(err);
    if (err == ENOSPC) message += " (inotify watch limit reached; see fs.inotify.max_user_watches)";
    return Status::failure(message);
  }
  std::lock_guard<std::mutex> lock(mutex_);
  const bool known = watches_.find(wd) != watches_.end();
  watches_[wd] = Watch{dir, root, recursive};
  if (!known) added.push_back(wd);
  return Status::success();
}

Status FilesystemMonitor::addWatch(const std::string& path, bool recursive) {
  if (fd_ < 0) return Status::failure("inotify is not available");

  std::error_code ec;
  const fs::path normalized = fs::path(path).lexically_normal();
  std::string root = normalized.string();
  while (root.size() > 1 && root.back() == '/') root.pop_back();

  if (!fs::is_directory(root, ec)) {
    return Status::failure("cannot watch '" + path + "': not a directory (or does not exist)");
  }
  if (isVirtualFilesystemPath(root)) {
    return Status::failure("cannot watch '" + path +
                           "': it is on a virtual filesystem (procfs/sysfs); the kernel does not "
                           "report changes there, so poll the files instead");
  }

  std::vector<int> added;
  Status status = addOne(root, root, recursive, added);

  if (status && recursive) {
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    for (; status && !ec && it != end; it.increment(ec)) {
      std::error_code typeEc;
      if (it->is_symlink(typeEc) || !it->is_directory(typeEc)) continue;
      status = addOne(it->path().string(), root, true, added);
    }
  }

  if (!status) {
    // Roll back so a failed call leaves no partial watches behind.
    std::lock_guard<std::mutex> lock(mutex_);
    for (const int wd : added) {
      ::inotify_rm_watch(fd_, wd);
      watches_.erase(wd);
    }
  }
  return status;
}

bool FilesystemMonitor::removeWatch(const std::string& path) {
  std::string root = fs::path(path).lexically_normal().string();
  while (root.size() > 1 && root.back() == '/') root.pop_back();

  std::lock_guard<std::mutex> lock(mutex_);
  bool removed = false;
  for (auto it = watches_.begin(); it != watches_.end();) {
    if (it->second.root == root) {
      ::inotify_rm_watch(fd_, it->first);
      it = watches_.erase(it);
      removed = true;
    } else {
      ++it;
    }
  }
  return removed;
}

std::size_t FilesystemMonitor::watchCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return watches_.size();
}

std::vector<FsEvent> FilesystemMonitor::readEvents() {
  std::vector<FsEvent> out;
  alignas(struct inotify_event) char buffer[16384];

  for (;;) {
    const ssize_t n = ::read(fd_, buffer, sizeof buffer);
    if (n <= 0) break;  // EAGAIN: drained; other errors: nothing more to do now

    for (char* ptr = buffer; ptr < buffer + n;) {
      const auto* ev = reinterpret_cast<const struct inotify_event*>(ptr);
      ptr += sizeof(struct inotify_event) + ev->len;

      if (ev->mask & IN_Q_OVERFLOW) {
        out.push_back(FsEvent{FsEventType::Overflow, "", "", false});
        continue;
      }

      Watch watch;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = watches_.find(ev->wd);
        if (it == watches_.end()) continue;  // watch already removed by us
        watch = it->second;
        if (ev->mask & IN_IGNORED) watches_.erase(it);
      }

      const bool isDir = (ev->mask & IN_ISDIR) != 0;
      std::string path = watch.path;
      if (ev->len > 0 && ev->name[0] != '\0') path += std::string("/") + ev->name;

      FsEvent event;
      event.path = path;
      event.watchRoot = watch.root;
      event.isDirectory = isDir;

      if (ev->mask & IN_IGNORED) {
        event.type = FsEventType::WatchRemoved;
        event.isDirectory = true;
      } else if (ev->mask & (IN_DELETE_SELF | IN_MOVE_SELF)) {
        continue;  // the following IN_IGNORED (delete) or the parent's event reports this
      } else if (ev->mask & IN_CREATE) {
        event.type = FsEventType::Created;
        if (isDir && watch.recursive) {
          // Watch the new directory (and anything already inside it) right away.
          std::vector<int> added;
          (void)addOne(path, watch.root, true, added);
          std::error_code ec;
          fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec);
          const fs::recursive_directory_iterator end;
          for (; !ec && it != end; it.increment(ec)) {
            std::error_code typeEc;
            if (!it->is_symlink(typeEc) && it->is_directory(typeEc)) {
              (void)addOne(it->path().string(), watch.root, true, added);
            }
          }
        }
      } else if (ev->mask & IN_DELETE) {
        event.type = FsEventType::Deleted;
      } else if (ev->mask & IN_MODIFY) {
        event.type = FsEventType::Modified;
      } else if (ev->mask & IN_MOVED_FROM) {
        event.type = FsEventType::MovedFrom;
      } else if (ev->mask & IN_MOVED_TO) {
        event.type = FsEventType::MovedTo;
        if (isDir && watch.recursive) {
          std::vector<int> added;
          (void)addOne(path, watch.root, true, added);
        }
      } else if (ev->mask & IN_ATTRIB) {
        event.type = FsEventType::AttributesChanged;
      } else {
        continue;
      }
      out.push_back(std::move(event));
    }
  }
  return out;
}

std::vector<FsEvent> FilesystemMonitor::poll(int timeoutMs) {
  if (fd_ < 0) return {};
  struct pollfd pfd {};
  pfd.fd = fd_;
  pfd.events = POLLIN;
  const int rc = ::poll(&pfd, 1, timeoutMs);
  if (rc <= 0) return {};

  std::vector<FsEvent> events = readEvents();
  if (bus_ != nullptr) {
    for (const FsEvent& e : events) {
      bus_->publish(topicFor(e.type), {{"path", e.path},
                                       {"watch_root", e.watchRoot},
                                       {"is_directory", e.isDirectory ? "true" : "false"}});
    }
  }
  return events;
}

Status FilesystemMonitor::start() {
  if (fd_ < 0) return Status::failure("inotify is not available");
  bool expected = false;
  if (!running_.compare_exchange_strong(expected, true)) return Status::failure("monitor already running");
  thread_ = std::thread([this] {
    while (running_.load()) (void)poll(100);
  });
  return Status::success();
}

void FilesystemMonitor::stop() {
  running_.store(false);
  if (thread_.joinable()) thread_.join();
}

}  // namespace screw::core
