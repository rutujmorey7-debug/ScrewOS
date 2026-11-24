#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "screw/core/status.h"

namespace screw::core {

enum class FileType { Regular, Directory, Symlink, BlockDevice, CharDevice, Fifo, Socket, Unknown };

/// What the operating system reports about one path (symbolic links are NOT followed).
struct FileInfo {
  std::string path;
  FileType type = FileType::Unknown;
  unsigned permissions = 0;     ///< Mode bits 07777 (rwx, setuid, setgid, sticky).
  std::uint32_t uid = 0;
  std::uint32_t gid = 0;
  std::string owner;            ///< User name, empty if the uid has no passwd entry.
  std::string group;            ///< Group name, empty if the gid has no group entry.
  std::uint64_t sizeBytes = 0;  ///< st_size; for /proc and /sys files this is not the content size.
  std::string symlinkTarget;    ///< Only for symlinks.
  /// True if the path is on procfs or sysfs. Such files are kernel interfaces,
  /// not stored data: sizes are meaningless and inotify does not report changes.
  bool onVirtualFilesystem = false;
  /// "-rwxr-xr-x"-style string including setuid/setgid/sticky markers.
  std::string modeString;
};

enum class Access : int { Read = 4, Write = 2, Execute = 1 };

struct UserInfo {
  std::uint32_t uid = 0;
  std::uint32_t gid = 0;
  std::string name;
  std::string home;
  std::string shell;
};

struct GroupInfo {
  std::uint32_t gid = 0;
  std::string name;
};

/// Reads ownership and permissions of `path` with lstat(2). Read-only.
Status inspectPath(const std::string& path, FileInfo& out);

/// ls(1)-style rendering of a file type and mode, e.g. "drwxrwxrwt" for 01777 directories,
/// "-rwsr-xr-x" for 04755 files ('S'/'T' when the execute bit is missing).
std::string formatModeString(FileType type, unsigned permissions);

/// Parses an octal mode such as "755" or "4755" (1-4 digits, 0-7). Returns nullopt otherwise.
std::optional<unsigned> parseOctalMode(std::string_view text);

/// True if the current effective user could access `path` with the given
/// right (follows symlinks, honours ACLs and capabilities via faccessat(2)).
bool hasAccess(const std::string& path, Access access);

/// True if the path is on procfs or sysfs (see FileInfo::onVirtualFilesystem).
bool isVirtualFilesystemPath(const std::string& path);

std::optional<UserInfo> lookupUser(std::uint32_t uid);
std::optional<UserInfo> lookupUser(const std::string& name);
std::optional<GroupInfo> lookupGroup(std::uint32_t gid);
std::optional<GroupInfo> lookupGroup(const std::string& name);

/// Effective uid of this process.
std::uint32_t currentUid();
bool isRoot();

const char* toString(FileType type) noexcept;

}  // namespace screw::core
