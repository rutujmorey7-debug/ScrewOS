#include "screw/appfs/safe_fs.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>

#include "screw/packaging/manifest.h"

#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE (1 << 0)
#endif

namespace screw::appfs {

using core::Status;

namespace {

std::string err(const char* what, const std::string& path, int e) { return std::string(what) + " '" + path + "': " + std::strerror(e); }

std::vector<std::string> splitPath(const std::string& relative) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (true) {
    const auto slash = relative.find('/', start);
    parts.push_back(relative.substr(start, slash == std::string::npos ? std::string::npos : slash - start));
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  return parts;
}

struct Fd {
  int fd = -1;
  Fd() = default;
  explicit Fd(int f) : fd(f) {}
  ~Fd() {
    if (fd >= 0) ::close(fd);
  }
  Fd(Fd&& o) noexcept : fd(o.fd) { o.fd = -1; }
  Fd& operator=(Fd&& o) noexcept {
    if (this != &o) {
      if (fd >= 0) ::close(fd);
      fd = o.fd;
      o.fd = -1;
    }
    return *this;
  }
  Fd(const Fd&) = delete;
  Fd& operator=(const Fd&) = delete;
};

/// Opens the directory that contains `relative`, one component at a time without following links.
Status openParent(int rootFd, const std::string& relative, bool create, Fd& parent, std::string& leaf) {
  if (!packaging::isSafeRelativePath(relative)) return Status::failure("unsafe path '" + relative + "'");
  const auto parts = splitPath(relative);
  Fd cur(::fcntl(rootFd, F_DUPFD_CLOEXEC, 0));
  if (cur.fd < 0) return Status::failure(err("cannot use storage root", relative, errno));
  for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
    int next = ::openat(cur.fd, parts[i].c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (next < 0 && errno == ENOENT && create) {
      if (::mkdirat(cur.fd, parts[i].c_str(), 0700) != 0 && errno != EEXIST) {
        return Status::failure(err("cannot create folder", parts[i], errno));
      }
      next = ::openat(cur.fd, parts[i].c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    }
    if (next < 0) {
      return Status::failure(errno == ELOOP || errno == ENOTDIR
                                 ? "'" + parts[i] + "' is a link or not a folder; access refused"
                                 : err("cannot open folder", parts[i], errno));
    }
    cur = Fd(next);
  }
  leaf = parts.back();
  parent = std::move(cur);
  return Status::success();
}

int renameNoReplaceAt(int fromDir, const char* from, int toDir, const char* to) {
#ifdef SYS_renameat2
  if (::syscall(SYS_renameat2, fromDir, from, toDir, to, RENAME_NOREPLACE) == 0) return 0;
  if (errno != ENOSYS && errno != EINVAL) return -1;
#endif
  struct stat st {};
  if (::fstatat(toDir, to, &st, AT_SYMLINK_NOFOLLOW) == 0) {
    errno = EEXIST;
    return -1;
  }
  return ::renameat(fromDir, from, toDir, to);
}

Status removeAt(int dirFd, const std::string& name, bool recursive, int depth) {
  struct stat st {};
  if (::fstatat(dirFd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) return Status::failure(err("cannot inspect", name, errno));
  if (!S_ISDIR(st.st_mode)) {
    if (::unlinkat(dirFd, name.c_str(), 0) != 0) return Status::failure(err("cannot delete", name, errno));
    return Status::success();
  }
  if (!recursive) {
    if (::unlinkat(dirFd, name.c_str(), AT_REMOVEDIR) != 0) return Status::failure(err("cannot remove folder", name, errno));
    return Status::success();
  }
  if (depth > 200) return Status::failure("folder nesting is too deep");
  const int fd = ::openat(dirFd, name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) return Status::failure(err("cannot open folder", name, errno));
  DIR* dir = ::fdopendir(fd);
  if (dir == nullptr) {
    ::close(fd);
    return Status::failure(err("cannot read folder", name, errno));
  }
  std::vector<std::string> names;
  while (const dirent* e = ::readdir(dir)) {
    const std::string n = e->d_name;
    if (n != "." && n != "..") names.push_back(n);
  }
  Status result = Status::success();
  for (const auto& n : names) {
    if (auto s = removeAt(::dirfd(dir), n, true, depth + 1); !s.isOk()) {
      result = s;
      break;
    }
  }
  ::closedir(dir);
  if (!result.isOk()) return result;
  if (::unlinkat(dirFd, name.c_str(), AT_REMOVEDIR) != 0) return Status::failure(err("cannot remove folder", name, errno));
  return Status::success();
}

Status sizeOfDir(int fd, std::uint64_t& bytes, std::uint64_t* files, int depth) {
  if (depth > 200) return Status::failure("folder nesting is too deep");
  DIR* dir = ::fdopendir(fd);
  if (dir == nullptr) {
    ::close(fd);
    return Status::failure(std::string("cannot read folder: ") + std::strerror(errno));
  }
  Status result = Status::success();
  while (const dirent* e = ::readdir(dir)) {
    const std::string n = e->d_name;
    if (n == "." || n == "..") continue;
    struct stat st {};
    if (::fstatat(::dirfd(dir), n.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
    if (S_ISREG(st.st_mode)) {
      bytes += static_cast<std::uint64_t>(st.st_size);
      if (files != nullptr) ++*files;
    } else if (S_ISDIR(st.st_mode)) {
      const int sub = ::openat(::dirfd(dir), n.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
      if (sub < 0) continue;
      if (auto s = sizeOfDir(sub, bytes, files, depth + 1); !s.isOk()) {
        result = s;
        break;
      }
    }
  }
  ::closedir(dir);
  return result;
}

}  // namespace

SafeRoot::~SafeRoot() {
  if (fd_ >= 0) ::close(fd_);
}
SafeRoot::SafeRoot(SafeRoot&& o) noexcept : fd_(o.fd_) { o.fd_ = -1; }
SafeRoot& SafeRoot::operator=(SafeRoot&& o) noexcept {
  if (this != &o) {
    if (fd_ >= 0) ::close(fd_);
    fd_ = o.fd_;
    o.fd_ = -1;
  }
  return *this;
}

Status SafeRoot::open(const std::string& rootPath, SafeRoot& out) {
  const int fd = ::open(rootPath.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0) return Status::failure(err("cannot open storage folder", rootPath, errno));
  out = SafeRoot(fd);
  return Status::success();
}

Status SafeRoot::readFile(const std::string& relative, std::size_t maxBytes, std::string& out) const {
  Fd parent;
  std::string leaf;
  if (auto s = openParent(fd_, relative, false, parent, leaf); !s.isOk()) return s;
  Fd file(::openat(parent.fd, leaf.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  if (file.fd < 0) return Status::failure(errno == ELOOP ? "'" + relative + "' is a link; access refused" : err("cannot read", relative, errno));
  struct stat st {};
  if (::fstat(file.fd, &st) != 0 || !S_ISREG(st.st_mode)) return Status::failure("'" + relative + "' is not a regular file");
  if (static_cast<std::uint64_t>(st.st_size) > maxBytes) return Status::failure("'" + relative + "' is larger than the allowed " + std::to_string(maxBytes) + " bytes");
  std::string data(static_cast<std::size_t>(st.st_size), '\0');
  std::size_t got = 0;
  while (got < data.size()) {
    const ssize_t n = ::read(file.fd, &data[got], data.size() - got);
    if (n < 0) {
      if (errno == EINTR) continue;
      return Status::failure(err("read error in", relative, errno));
    }
    if (n == 0) break;
    got += static_cast<std::size_t>(n);
  }
  data.resize(got);
  out = std::move(data);
  return Status::success();
}

Status SafeRoot::writeFile(const std::string& relative, const std::string& content, const WriteOptions& options,
                           std::string (*sizeCheck)(void*, std::uint64_t, std::uint64_t), void* context) const {
  Fd parent;
  std::string leaf;
  if (auto s = openParent(fd_, relative, true, parent, leaf); !s.isOk()) return s;
  struct stat existing {};
  std::uint64_t previous = 0;
  if (::fstatat(parent.fd, leaf.c_str(), &existing, AT_SYMLINK_NOFOLLOW) == 0) {
    if (!S_ISREG(existing.st_mode)) return Status::failure("'" + relative + "' exists and is not a regular file");
    if (!options.overwrite) return Status::failure("'" + relative + "' already exists");
    previous = static_cast<std::uint64_t>(existing.st_size);
  }
  if (sizeCheck != nullptr) {
    const std::string problem = sizeCheck(context, previous, content.size());
    if (!problem.empty()) return Status::failure(problem);
  }
  static std::atomic<unsigned> counter{0};
  const std::string tmp = ".screwtmp." + std::to_string(::getpid()) + "." + std::to_string(counter.fetch_add(1));
  Fd file(::openat(parent.fd, tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, options.mode));
  if (file.fd < 0) return Status::failure(err("cannot create file in", relative, errno));
  Status result = Status::success();
  std::size_t done = 0;
  while (done < content.size()) {
    const ssize_t n = ::write(file.fd, content.data() + done, content.size() - done);
    if (n < 0) {
      if (errno == EINTR) continue;
      result = Status::failure(err("cannot write", relative, errno));
      break;
    }
    done += static_cast<std::size_t>(n);
  }
  if (result.isOk() && ::fsync(file.fd) != 0) result = Status::failure(err("cannot flush", relative, errno));
  file = Fd();
  if (result.isOk()) {
    const int rc = options.overwrite ? ::renameat(parent.fd, tmp.c_str(), parent.fd, leaf.c_str())
                                     : renameNoReplaceAt(parent.fd, tmp.c_str(), parent.fd, leaf.c_str());
    if (rc != 0) result = Status::failure(errno == EEXIST ? "'" + relative + "' already exists" : err("cannot put in place", relative, errno));
  }
  if (!result.isOk()) {
    ::unlinkat(parent.fd, tmp.c_str(), 0);
    return result;
  }
  (void)::fsync(parent.fd);
  return result;
}

Status SafeRoot::makeDirectories(const std::string& relative) const {
  Fd parent;
  std::string leaf;
  if (auto s = openParent(fd_, relative, true, parent, leaf); !s.isOk()) return s;
  if (::mkdirat(parent.fd, leaf.c_str(), 0700) != 0 && errno != EEXIST) return Status::failure(err("cannot create folder", relative, errno));
  struct stat st {};
  if (::fstatat(parent.fd, leaf.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISDIR(st.st_mode)) {
    return Status::failure("'" + relative + "' exists and is not a folder");
  }
  return Status::success();
}

Status SafeRoot::rename(const std::string& from, const std::string& to, bool overwrite) const {
  Fd fromParent, toParent;
  std::string fromLeaf, toLeaf;
  if (auto s = openParent(fd_, from, false, fromParent, fromLeaf); !s.isOk()) return s;
  if (auto s = openParent(fd_, to, true, toParent, toLeaf); !s.isOk()) return s;
  struct stat st {};
  if (::fstatat(fromParent.fd, fromLeaf.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) return Status::failure(err("cannot move", from, errno));
  if (overwrite) {
    struct stat dst {};
    if (::fstatat(toParent.fd, toLeaf.c_str(), &dst, AT_SYMLINK_NOFOLLOW) == 0 && (S_ISDIR(dst.st_mode) != S_ISDIR(st.st_mode))) {
      return Status::failure("cannot replace '" + to + "': a file cannot replace a folder or the other way round");
    }
  }
  const int rc = overwrite ? ::renameat(fromParent.fd, fromLeaf.c_str(), toParent.fd, toLeaf.c_str())
                           : renameNoReplaceAt(fromParent.fd, fromLeaf.c_str(), toParent.fd, toLeaf.c_str());
  if (rc != 0) return Status::failure(errno == EEXIST || errno == ENOTEMPTY ? "'" + to + "' already exists" : err("cannot move", from, errno));
  return Status::success();
}

Status SafeRoot::remove(const std::string& relative, bool recursive) const {
  Fd parent;
  std::string leaf;
  if (auto s = openParent(fd_, relative, false, parent, leaf); !s.isOk()) return s;
  return removeAt(parent.fd, leaf, recursive, 0);
}

bool SafeRoot::exists(const std::string& relative) const {
  Fd parent;
  std::string leaf;
  if (!openParent(fd_, relative, false, parent, leaf).isOk()) return false;
  struct stat st {};
  return ::fstatat(parent.fd, leaf.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0;
}

Status SafeRoot::list(const std::string& relative, std::vector<std::string>& names) const {
  names.clear();
  int dirFd = -1;
  if (relative.empty()) {
    dirFd = ::openat(fd_, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);  // new open file description: own read offset
  } else {
    Fd parent;
    std::string leaf;
    if (auto s = openParent(fd_, relative, false, parent, leaf); !s.isOk()) return s;
    dirFd = ::openat(parent.fd, leaf.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  }
  if (dirFd < 0) return Status::failure(err("cannot open folder", relative, errno));
  DIR* dir = ::fdopendir(dirFd);
  if (dir == nullptr) {
    ::close(dirFd);
    return Status::failure(err("cannot read folder", relative, errno));
  }
  while (const dirent* e = ::readdir(dir)) {
    const std::string n = e->d_name;
    if (n != "." && n != "..") names.push_back(n);
  }
  ::closedir(dir);
  return Status::success();
}

Status SafeRoot::totalSize(const std::string& relative, std::uint64_t& bytes, std::uint64_t* files) const {
  bytes = 0;
  if (files != nullptr) *files = 0;
  int dirFd = -1;
  if (relative.empty()) {
    dirFd = ::openat(fd_, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);  // new open file description: own read offset
  } else {
    Fd parent;
    std::string leaf;
    if (auto s = openParent(fd_, relative, false, parent, leaf); !s.isOk()) return s;
    dirFd = ::openat(parent.fd, leaf.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  }
  if (dirFd < 0) return Status::failure(err("cannot open folder", relative, errno));
  return sizeOfDir(dirFd, bytes, files, 0);
}

std::uint64_t SafeRoot::fileSize(const std::string& relative) const {
  Fd parent;
  std::string leaf;
  if (!openParent(fd_, relative, false, parent, leaf).isOk()) return 0;
  struct stat st {};
  if (::fstatat(parent.fd, leaf.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(st.st_mode)) return 0;
  return static_cast<std::uint64_t>(st.st_size);
}

Status removeTree(const std::string& path) {
  if (path.empty() || path[0] != '/' || path == "/") return Status::failure("refusing to remove '" + path + "'");
  const auto slash = path.rfind('/');
  const std::string parentPath = slash == 0 ? "/" : path.substr(0, slash);
  const std::string leaf = path.substr(slash + 1);
  if (leaf.empty() || leaf == "." || leaf == "..") return Status::failure("refusing to remove '" + path + "'");
  Fd parent(::open(parentPath.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (parent.fd < 0) return Status::failure(err("cannot open", parentPath, errno));
  struct stat st {}, pst {};
  if (::fstatat(parent.fd, leaf.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) {
    return errno == ENOENT ? Status::success() : Status::failure(err("cannot inspect", path, errno));
  }
  if (S_ISDIR(st.st_mode) && ::fstat(parent.fd, &pst) == 0 && pst.st_dev != st.st_dev) {
    return Status::failure("'" + path + "' is a mount point; it is not removed");
  }
  return removeAt(parent.fd, leaf, true, 0);
}

}  // namespace screw::appfs
