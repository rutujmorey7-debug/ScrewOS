#include "screw/explorer/disk_usage.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <set>
#include <utility>

#include "screw/core/permissions.h"
#include "screw/explorer/path_utils.h"

namespace screw::explorer {

namespace {

struct Walker {
  const UsageOptions& options;
  const std::atomic<bool>& cancel;
  UsageReport& report;
  dev_t rootDev;
  std::set<std::pair<dev_t, ino_t>> seen;  // inodes with st_nlink > 1 already counted

  /// Adds one inode's sizes to `acc`, counting hard-linked inodes only once.
  void account(const struct stat& st, UsageEntry& acc) {
    if (S_ISDIR(st.st_mode)) {
      ++report.directoryCount;
    } else if (S_ISLNK(st.st_mode)) {
      ++report.symlinkCount;
    } else {
      ++report.fileCount;
      if (st.st_nlink > 1 && !seen.insert({st.st_dev, st.st_ino}).second) {
        ++report.hardLinkDuplicates;
        return;
      }
    }
    acc.allocatedBytes += static_cast<std::uint64_t>(st.st_blocks) * 512U;
    acc.apparentBytes += S_ISREG(st.st_mode) || S_ISLNK(st.st_mode) ? static_cast<std::uint64_t>(st.st_size) : 0;
  }

  void walkDirectory(const std::string& path, UsageEntry& acc) {
    if (cancel.load()) {
      report.cancelled = true;
      return;
    }
    const int fd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
      ++report.unreadableDirectories;
      return;
    }
    DIR* dir = ::fdopendir(fd);
    if (dir == nullptr) {
      ::close(fd);
      ++report.unreadableDirectories;
      return;
    }
    std::vector<std::string> subdirs;
    while (const dirent* ent = ::readdir(dir)) {
      if (cancel.load()) {
        report.cancelled = true;
        break;
      }
      const std::string name = ent->d_name;
      if (name == "." || name == "..") continue;
      struct stat st {};
      if (::fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
      if (S_ISDIR(st.st_mode)) {
        if (!options.crossMountPoints && st.st_dev != rootDev) {
          ++report.skippedMounts;
          continue;
        }
        account(st, acc);
        subdirs.push_back(path == "/" ? "/" + name : path + "/" + name);
      } else {
        account(st, acc);
      }
    }
    ::closedir(dir);
    for (const auto& sub : subdirs) {
      if (report.cancelled) return;
      walkDirectory(sub, acc);
    }
  }
};

}  // namespace

core::Status measureUsage(const UsageOptions& options, const std::atomic<bool>& cancel, UsageReport& out) {
  out = {};
  const auto root = normalizePath(options.root);
  if (!root) return core::Status::failure("path must be absolute");
  if (core::isVirtualFilesystemPath(*root)) {
    return core::Status::failure("'" + *root + "' is a kernel interface (procfs/sysfs): its file sizes are "
                                 "not real disk usage, so it is not measured");
  }
  struct stat rootStat {};
  if (::lstat(root->c_str(), &rootStat) != 0) {
    return core::Status::failure("cannot measure '" + *root + "': " + std::strerror(errno));
  }
  out.total.path = *root;
  Walker w{options, cancel, out, rootStat.st_dev, {}};
  w.account(rootStat, out.total);
  if (!S_ISDIR(rootStat.st_mode)) return core::Status::success();

  // Walk each direct child separately so per-child totals are available.
  const int fd = ::open(root->c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd < 0) {
    ++out.unreadableDirectories;
    return core::Status::success();
  }
  DIR* dir = ::fdopendir(fd);
  if (dir == nullptr) {
    ::close(fd);
    ++out.unreadableDirectories;
    return core::Status::success();
  }
  std::vector<std::pair<std::string, struct stat>> children;
  while (const dirent* ent = ::readdir(dir)) {
    const std::string name = ent->d_name;
    if (name == "." || name == "..") continue;
    struct stat st {};
    if (::fstatat(fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
    children.emplace_back(name, st);
  }
  ::closedir(dir);

  for (const auto& [name, st] : children) {
    if (out.cancelled || cancel.load()) {
      out.cancelled = true;
      break;
    }
    if (S_ISDIR(st.st_mode) && !options.crossMountPoints && st.st_dev != rootStat.st_dev) {
      ++out.skippedMounts;
      continue;
    }
    UsageEntry entry;
    entry.path = *root == "/" ? "/" + name : *root + "/" + name;
    w.account(st, entry);
    if (S_ISDIR(st.st_mode)) w.walkDirectory(entry.path, entry);
    out.total.allocatedBytes += entry.allocatedBytes;
    out.total.apparentBytes += entry.apparentBytes;
    out.children.push_back(std::move(entry));
  }
  std::sort(out.children.begin(), out.children.end(), [](const UsageEntry& a, const UsageEntry& b) {
    return a.allocatedBytes != b.allocatedBytes ? a.allocatedBytes > b.allocatedBytes : a.path < b.path;
  });
  if (out.children.size() > options.topChildren) out.children.resize(options.topChildren);
  return core::Status::success();
}

}  // namespace screw::explorer
