#include "screw/core/permissions.h"

#include <fcntl.h>
#include <grp.h>
#include <linux/magic.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <vector>

namespace screw::core {

namespace {

FileType fileTypeFromMode(mode_t mode) {
  if (S_ISREG(mode)) return FileType::Regular;
  if (S_ISDIR(mode)) return FileType::Directory;
  if (S_ISLNK(mode)) return FileType::Symlink;
  if (S_ISBLK(mode)) return FileType::BlockDevice;
  if (S_ISCHR(mode)) return FileType::CharDevice;
  if (S_ISFIFO(mode)) return FileType::Fifo;
  if (S_ISSOCK(mode)) return FileType::Socket;
  return FileType::Unknown;
}

std::size_t lookupBufferSize(int sysconfName) {
  const long size = sysconf(sysconfName);
  return size > 0 ? static_cast<std::size_t>(size) : 16384U;
}

}  // namespace

const char* toString(FileType type) noexcept {
  switch (type) {
    case FileType::Regular: return "regular file";
    case FileType::Directory: return "directory";
    case FileType::Symlink: return "symbolic link";
    case FileType::BlockDevice: return "block device";
    case FileType::CharDevice: return "character device";
    case FileType::Fifo: return "fifo";
    case FileType::Socket: return "socket";
    case FileType::Unknown: return "unknown";
  }
  return "unknown";
}

std::string formatModeString(FileType type, unsigned permissions) {
  char typeChar = '?';
  switch (type) {
    case FileType::Regular: typeChar = '-'; break;
    case FileType::Directory: typeChar = 'd'; break;
    case FileType::Symlink: typeChar = 'l'; break;
    case FileType::BlockDevice: typeChar = 'b'; break;
    case FileType::CharDevice: typeChar = 'c'; break;
    case FileType::Fifo: typeChar = 'p'; break;
    case FileType::Socket: typeChar = 's'; break;
    case FileType::Unknown: typeChar = '?'; break;
  }

  std::string out(1, typeChar);
  const auto triplet = [&](unsigned shift, bool special, char specialExec, char specialNoExec) {
    const unsigned bits = (permissions >> shift) & 7U;
    out += (bits & 4U) ? 'r' : '-';
    out += (bits & 2U) ? 'w' : '-';
    if (special) {
      out += (bits & 1U) ? specialExec : specialNoExec;
    } else {
      out += (bits & 1U) ? 'x' : '-';
    }
  };
  triplet(6, (permissions & 04000U) != 0, 's', 'S');  // setuid
  triplet(3, (permissions & 02000U) != 0, 's', 'S');  // setgid
  triplet(0, (permissions & 01000U) != 0, 't', 'T');  // sticky
  return out;
}

std::optional<unsigned> parseOctalMode(std::string_view text) {
  if (text.empty() || text.size() > 4) return std::nullopt;
  unsigned value = 0;
  for (const char c : text) {
    if (c < '0' || c > '7') return std::nullopt;
    value = value * 8U + static_cast<unsigned>(c - '0');
  }
  return value;
}

bool isVirtualFilesystemPath(const std::string& path) {
  struct statfs fs {};
  if (::statfs(path.c_str(), &fs) != 0) return false;
  return fs.f_type == PROC_SUPER_MAGIC || fs.f_type == SYSFS_MAGIC;
}

Status inspectPath(const std::string& path, FileInfo& out) {
  struct stat st {};
  if (::lstat(path.c_str(), &st) != 0) {
    const int err = errno;
    return Status::failure("cannot inspect '" + path + "': " + std::strerror(err));
  }

  FileInfo info;
  info.path = path;
  info.type = fileTypeFromMode(st.st_mode);
  info.permissions = static_cast<unsigned>(st.st_mode) & 07777U;
  info.uid = st.st_uid;
  info.gid = st.st_gid;
  info.sizeBytes = static_cast<std::uint64_t>(st.st_size);
  info.modeString = formatModeString(info.type, info.permissions);
  info.onVirtualFilesystem = isVirtualFilesystemPath(path);

  if (const auto user = lookupUser(info.uid)) info.owner = user->name;
  if (const auto group = lookupGroup(info.gid)) info.group = group->name;

  if (info.type == FileType::Symlink) {
    std::vector<char> buffer(4096);
    const ssize_t n = ::readlink(path.c_str(), buffer.data(), buffer.size());
    if (n >= 0) info.symlinkTarget.assign(buffer.data(), static_cast<std::size_t>(n));
  }

  out = std::move(info);
  return Status::success();
}

bool hasAccess(const std::string& path, Access access) {
  return ::faccessat(AT_FDCWD, path.c_str(), static_cast<int>(access), AT_EACCESS) == 0;
}

std::optional<UserInfo> lookupUser(std::uint32_t uid) {
  std::vector<char> buffer(lookupBufferSize(_SC_GETPW_R_SIZE_MAX));
  struct passwd pwd {};
  struct passwd* result = nullptr;
  int rc = 0;
  while ((rc = ::getpwuid_r(uid, &pwd, buffer.data(), buffer.size(), &result)) == ERANGE) {
    buffer.resize(buffer.size() * 2);
  }
  if (rc != 0 || result == nullptr) return std::nullopt;
  return UserInfo{pwd.pw_uid, pwd.pw_gid, pwd.pw_name, pwd.pw_dir, pwd.pw_shell};
}

std::optional<UserInfo> lookupUser(const std::string& name) {
  std::vector<char> buffer(lookupBufferSize(_SC_GETPW_R_SIZE_MAX));
  struct passwd pwd {};
  struct passwd* result = nullptr;
  int rc = 0;
  while ((rc = ::getpwnam_r(name.c_str(), &pwd, buffer.data(), buffer.size(), &result)) == ERANGE) {
    buffer.resize(buffer.size() * 2);
  }
  if (rc != 0 || result == nullptr) return std::nullopt;
  return UserInfo{pwd.pw_uid, pwd.pw_gid, pwd.pw_name, pwd.pw_dir, pwd.pw_shell};
}

std::optional<GroupInfo> lookupGroup(std::uint32_t gid) {
  std::vector<char> buffer(lookupBufferSize(_SC_GETGR_R_SIZE_MAX));
  struct group grp {};
  struct group* result = nullptr;
  int rc = 0;
  while ((rc = ::getgrgid_r(gid, &grp, buffer.data(), buffer.size(), &result)) == ERANGE) {
    buffer.resize(buffer.size() * 2);
  }
  if (rc != 0 || result == nullptr) return std::nullopt;
  return GroupInfo{grp.gr_gid, grp.gr_name};
}

std::optional<GroupInfo> lookupGroup(const std::string& name) {
  std::vector<char> buffer(lookupBufferSize(_SC_GETGR_R_SIZE_MAX));
  struct group grp {};
  struct group* result = nullptr;
  int rc = 0;
  while ((rc = ::getgrnam_r(name.c_str(), &grp, buffer.data(), buffer.size(), &result)) == ERANGE) {
    buffer.resize(buffer.size() * 2);
  }
  if (rc != 0 || result == nullptr) return std::nullopt;
  return GroupInfo{grp.gr_gid, grp.gr_name};
}

std::uint32_t currentUid() { return ::geteuid(); }

bool isRoot() { return ::geteuid() == 0; }

}  // namespace screw::core
