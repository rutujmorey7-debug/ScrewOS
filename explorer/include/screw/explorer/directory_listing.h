#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "screw/core/permissions.h"
#include "screw/core/status.h"

namespace screw::explorer {

enum class SortKey { Name, Size, Modified, Type };

struct ListOptions {
  bool showHidden = false;        ///< Include names starting with '.'.
  SortKey sortKey = SortKey::Name;
  bool ascending = true;
  bool directoriesFirst = true;   ///< Directories (and symlinks to directories) before files.
  std::size_t maxEntries = 200000;  ///< Listing stops here and sets Listing::truncated.
};

/// One directory entry as the operating system reports it (symbolic links are NOT followed
/// for the metadata; their target is reported separately).
struct FileEntry {
  std::string name;
  std::string path;  ///< Directory path + name.
  core::FileType type = core::FileType::Unknown;
  bool isHidden = false;
  std::uint64_t sizeBytes = 0;
  /// False for directories and for anything on /proc or /sys: there st_size is not the amount
  /// of data in the file (kernel interfaces generate their content on read), so UIs must not
  /// present it as a file size.
  bool sizeIsMeaningful = false;
  unsigned permissions = 0;  ///< Mode bits 07777.
  std::string modeString;    ///< "-rwxr-xr-x".
  std::uint32_t uid = 0;
  std::uint32_t gid = 0;
  std::string owner;  ///< Empty if the uid has no passwd entry.
  std::string group;
  std::chrono::system_clock::time_point modified;
  // Symbolic links only:
  std::string symlinkTarget;
  bool symlinkBroken = false;
  bool symlinkToDirectory = false;
  /// True if this entry could not be inspected (permission denied, I/O error); only the name is valid.
  bool inspectFailed = false;

  /// Directory, or a symlink that leads to one: what a file manager lets you enter.
  bool isEnterable() const noexcept {
    return type == core::FileType::Directory || (type == core::FileType::Symlink && symlinkToDirectory);
  }
};

struct Listing {
  std::string path;
  std::vector<FileEntry> entries;
  bool truncated = false;           ///< More entries existed than ListOptions::maxEntries.
  bool virtualFilesystem = false;   ///< The directory is on procfs/sysfs (kernel interfaces, not stored files).
  std::vector<std::string> warnings;  ///< Entries or conditions that could not be handled.
};

/// Lists a directory. Fails only if the directory itself cannot be opened (missing, not a
/// directory, permission denied); problems with individual entries become warnings and
/// entries with inspectFailed set. Entries that disappear while listing are skipped.
core::Status listDirectory(const std::string& path, const ListOptions& options, Listing& out);

/// Orders `entries` as `options` request. Natural, case-insensitive name order is used for the
/// name key and as the tie-breaker for every other key.
void sortEntries(std::vector<FileEntry>& entries, const ListOptions& options);

/// Human-readable size such as "512 B", "1.5 KiB", "7.7 GiB".
std::string formatSize(std::uint64_t bytes);

}  // namespace screw::explorer
