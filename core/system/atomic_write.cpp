#include "screw/core/atomic_write.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>

#include "screw/core/permissions.h"

namespace screw::core {

namespace {

std::string errnoText(int err) { return std::strerror(err); }

bool writeAll(int fd, const char* data, std::size_t size, int& err) {
  while (size > 0) {
    const ssize_t n = ::write(fd, data, size);
    if (n < 0) {
      if (errno == EINTR) continue;
      err = errno;
      return false;
    }
    data += n;
    size -= static_cast<std::size_t>(n);
  }
  return true;
}

void syncDirectory(const std::string& dir) {
  const int dfd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dfd >= 0) {
    (void)::fsync(dfd);
    ::close(dfd);
  }
}

}  // namespace

Status atomicWriteFile(const std::string& path, std::string_view content, const AtomicWriteOptions& options) {
  if (path.empty()) return Status::failure("path is empty");
  if (options.mode && *options.mode > 07777U) return Status::failure("invalid mode");

  const std::filesystem::path target(path);
  const std::string dir = target.has_parent_path() ? target.parent_path().string() : std::string(".");

  struct stat existing {};
  const bool exists = ::lstat(path.c_str(), &existing) == 0;
  if (!exists && errno != ENOENT) {
    return Status::failure("cannot inspect '" + path + "': " + errnoText(errno));
  }
  if (exists) {
    if (S_ISLNK(existing.st_mode)) return Status::failure("refusing to write '" + path + "': it is a symbolic link");
    if (!S_ISREG(existing.st_mode)) {
      return Status::failure("refusing to write '" + path + "': it is not a regular file");
    }
    if (existing.st_nlink > 1) {
      return Status::failure("refusing to write '" + path +
                             "': it has several hard links, which an atomic replace would detach");
    }
    if (isVirtualFilesystemPath(path)) {
      return Status::failure("refusing to write '" + path + "': it is on a virtual filesystem");
    }
  }

  const unsigned mode = options.mode ? *options.mode : (exists ? (existing.st_mode & 07777U) : 0644U);
  const std::uint32_t uid = options.uid ? *options.uid : (exists ? existing.st_uid : ::geteuid());
  const std::uint32_t gid = options.gid ? *options.gid : (exists ? existing.st_gid : ::getegid());

  std::string tmpl = dir + "/.screw-tmp-XXXXXX";
  std::vector<char> tmpPath(tmpl.begin(), tmpl.end());
  tmpPath.push_back('\0');
  const int fd = ::mkostemp(tmpPath.data(), O_CLOEXEC);  // created 0600, O_EXCL
  if (fd < 0) {
    return Status::failure("cannot create a temporary file in '" + dir + "': " + errnoText(errno));
  }

  const auto fail = [&](const std::string& what, int err) {
    ::close(fd);
    ::unlink(tmpPath.data());
    return Status::failure(what + ": " + errnoText(err));
  };

  int err = 0;
  if (!writeAll(fd, content.data(), content.size(), err)) return fail("write failed", err);

  // Owner first: chown clears setuid/setgid bits, so the mode is applied afterwards.
  if ((uid != ::geteuid() || gid != ::getegid()) && ::fchown(fd, uid, gid) != 0) {
    return fail("cannot set owner " + std::to_string(uid) + ":" + std::to_string(gid), errno);
  }
  if (::fchmod(fd, static_cast<mode_t>(mode)) != 0) return fail("cannot set mode", errno);
  if (::fsync(fd) != 0) return fail("fsync failed", errno);
  if (::close(fd) != 0) {
    ::unlink(tmpPath.data());
    return Status::failure(std::string("close failed: ") + errnoText(errno));
  }

  if (::rename(tmpPath.data(), path.c_str()) != 0) {
    const int renameErr = errno;
    ::unlink(tmpPath.data());
    return Status::failure("cannot replace '" + path + "': " + errnoText(renameErr));
  }
  syncDirectory(dir);
  return Status::success();
}

}  // namespace screw::core
