#include "screw/explorer/directory_listing.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>

#include "screw/explorer/path_utils.h"

namespace screw::explorer {

namespace {

core::FileType typeFromMode(mode_t mode) {
  if (S_ISREG(mode)) return core::FileType::Regular;
  if (S_ISDIR(mode)) return core::FileType::Directory;
  if (S_ISLNK(mode)) return core::FileType::Symlink;
  if (S_ISBLK(mode)) return core::FileType::BlockDevice;
  if (S_ISCHR(mode)) return core::FileType::CharDevice;
  if (S_ISFIFO(mode)) return core::FileType::Fifo;
  if (S_ISSOCK(mode)) return core::FileType::Socket;
  return core::FileType::Unknown;
}

/// Caches uid/gid -> name lookups: a directory usually has few distinct owners but many files.
class NameCache {
 public:
  const std::string& user(std::uint32_t uid) {
    const auto it = users_.find(uid);
    if (it != users_.end()) return it->second;
    const auto info = core::lookupUser(uid);
    return users_.emplace(uid, info ? info->name : std::string()).first->second;
  }
  const std::string& group(std::uint32_t gid) {
    const auto it = groups_.find(gid);
    if (it != groups_.end()) return it->second;
    const auto info = core::lookupGroup(gid);
    return groups_.emplace(gid, info ? info->name : std::string()).first->second;
  }

 private:
  std::map<std::uint32_t, std::string> users_;
  std::map<std::uint32_t, std::string> groups_;
};

bool isGroupedWithDirectories(const FileEntry& e) { return e.isEnterable(); }

int typeRank(const FileEntry& e) {
  switch (e.type) {
    case core::FileType::Directory: return 0;
    case core::FileType::Symlink: return e.symlinkToDirectory ? 0 : 1;
    case core::FileType::Regular: return 2;
    default: return 3;
  }
}

}  // namespace

void sortEntries(std::vector<FileEntry>& entries, const ListOptions& options) {
  const auto byName = [](const FileEntry& a, const FileEntry& b) {
    const int c = naturalCompare(a.name, b.name);
    if (c != 0) return c;
    return a.name.compare(b.name);  // total order: "a" vs "A" vs "a0"/"a00"
  };

  std::stable_sort(entries.begin(), entries.end(), [&](const FileEntry& a, const FileEntry& b) {
    if (options.directoriesFirst && isGroupedWithDirectories(a) != isGroupedWithDirectories(b)) {
      return isGroupedWithDirectories(a);  // never flipped by `ascending`
    }
    int c = 0;
    switch (options.sortKey) {
      case SortKey::Name: c = byName(a, b); break;
      case SortKey::Size:
        c = a.sizeBytes < b.sizeBytes ? -1 : (a.sizeBytes > b.sizeBytes ? 1 : 0);
        break;
      case SortKey::Modified: c = a.modified < b.modified ? -1 : (a.modified > b.modified ? 1 : 0); break;
      case SortKey::Type: c = typeRank(a) - typeRank(b); break;
    }
    if (c == 0) return byName(a, b) < 0;  // ties always by name, ascending
    return options.ascending ? c < 0 : c > 0;
  });
}

std::string formatSize(std::uint64_t bytes) {
  char buf[48];
  if (bytes < 1024) {
    std::snprintf(buf, sizeof buf, "%llu B", static_cast<unsigned long long>(bytes));
    return buf;
  }
  static const char* const kUnits[] = {"KiB", "MiB", "GiB", "TiB", "PiB"};
  double value = static_cast<double>(bytes) / 1024.0;
  std::size_t unit = 0;
  while (value >= 1024.0 && unit + 1 < std::size(kUnits)) {
    value /= 1024.0;
    ++unit;
  }
  std::snprintf(buf, sizeof buf, "%.1f %s", value, kUnits[unit]);
  return buf;
}

core::Status listDirectory(const std::string& path, const ListOptions& options, Listing& out) {
  DIR* dir = ::opendir(path.c_str());
  if (dir == nullptr) {
    const int err = errno;
    return core::Status::failure("cannot open '" + path + "': " + std::strerror(err));
  }
  const int dirFd = ::dirfd(dir);

  Listing result;
  result.path = path;
  result.virtualFilesystem = core::isVirtualFilesystemPath(path);

  NameCache names;
  errno = 0;
  while (const struct dirent* ent = ::readdir(dir)) {
    const std::string name = ent->d_name;
    if (name == "." || name == "..") continue;
    const bool hidden = name.front() == '.';
    if (hidden && !options.showHidden) continue;
    if (result.entries.size() >= options.maxEntries) {
      result.truncated = true;
      break;
    }

    FileEntry entry;
    entry.name = name;
    entry.path = path == "/" ? "/" + name : path + "/" + name;
    entry.isHidden = hidden;

    struct stat st {};
    if (::fstatat(dirFd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) {
      const int err = errno;
      if (err == ENOENT) continue;  // removed while we were listing
      entry.inspectFailed = true;
      result.warnings.push_back("cannot inspect '" + entry.path + "': " + std::strerror(err));
      result.entries.push_back(std::move(entry));
      continue;
    }

    entry.type = typeFromMode(st.st_mode);
    entry.permissions = static_cast<unsigned>(st.st_mode) & 07777U;
    entry.modeString = core::formatModeString(entry.type, entry.permissions);
    entry.uid = st.st_uid;
    entry.gid = st.st_gid;
    entry.owner = names.user(st.st_uid);
    entry.group = names.group(st.st_gid);
    entry.sizeBytes = static_cast<std::uint64_t>(st.st_size);
    entry.sizeIsMeaningful = !result.virtualFilesystem && entry.type != core::FileType::Directory;
    entry.modified = std::chrono::system_clock::from_time_t(st.st_mtim.tv_sec) +
                     std::chrono::duration_cast<std::chrono::system_clock::duration>(
                         std::chrono::nanoseconds(st.st_mtim.tv_nsec));

    if (entry.type == core::FileType::Symlink) {
      char target[4096];
      const ssize_t n = ::readlinkat(dirFd, name.c_str(), target, sizeof target - 1);
      if (n >= 0) entry.symlinkTarget.assign(target, static_cast<std::size_t>(n));
      struct stat resolved {};
      if (::fstatat(dirFd, name.c_str(), &resolved, 0) != 0) {
        entry.symlinkBroken = true;
      } else {
        entry.symlinkToDirectory = S_ISDIR(resolved.st_mode);
      }
    }
    result.entries.push_back(std::move(entry));
    errno = 0;
  }
  if (errno != 0) {
    result.warnings.push_back(std::string("reading '") + path + "' stopped early: " + std::strerror(errno));
  }
  ::closedir(dir);

  sortEntries(result.entries, options);
  out = std::move(result);
  return core::Status::success();
}

}  // namespace screw::explorer
