#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "screw/core/status.h"

namespace screw::appfs {

/// File operations confined to a directory ("the root"), immune to path traversal AND symlink
/// tricks: every path component is opened with openat(O_NOFOLLOW) relative to a descriptor, so
/// a symbolic link anywhere below the root (for instance one the app created itself) is refused
/// instead of followed, and ".." cannot occur because relative paths are validated first.
///
/// `relative` paths must satisfy packaging::isSafeRelativePath (no leading '/', no "." / "..",
/// no empty segments, no control characters, at most 255 bytes).
class SafeRoot {
 public:
  /// Opens `rootPath`, which must be a real directory (not a symlink).
  static core::Status open(const std::string& rootPath, SafeRoot& out);

  SafeRoot() = default;
  ~SafeRoot();
  SafeRoot(SafeRoot&& other) noexcept;
  SafeRoot& operator=(SafeRoot&& other) noexcept;
  SafeRoot(const SafeRoot&) = delete;
  SafeRoot& operator=(const SafeRoot&) = delete;

  bool isOpen() const noexcept { return fd_ >= 0; }

  /// Reads a regular file. Fails if it is larger than `maxBytes`, is not a regular file, or any
  /// component is a symlink.
  core::Status readFile(const std::string& relative, std::size_t maxBytes, std::string& out) const;

  /// Atomically writes (temp file + fsync + rename), creating parent folders (mode 0700).
  /// Without `overwrite` an existing file is never replaced. Reports the previous size via
  /// `previousSize` (0 if the file did not exist) before anything is changed when
  /// `sizeCheck` is given: sizeCheck(previousSize) returning a non-empty string aborts the write
  /// with that message (used for quotas).
  struct WriteOptions {
    bool overwrite = true;
    unsigned mode = 0600;
  };
  core::Status writeFile(const std::string& relative, const std::string& content, const WriteOptions& options,
                         std::string (*sizeCheck)(void* context, std::uint64_t previousSize, std::uint64_t newSize) = nullptr,
                         void* context = nullptr) const;

  core::Status makeDirectories(const std::string& relative) const;
  /// Renames inside the root. Without `overwrite` an existing destination is an error.
  core::Status rename(const std::string& from, const std::string& to, bool overwrite) const;
  /// Removes a file, or a directory (only if `recursive` or it is empty). Never follows symlinks;
  /// a symlink is removed as a link. The root itself cannot be removed with this call.
  core::Status remove(const std::string& relative, bool recursive) const;
  bool exists(const std::string& relative) const;
  /// Lists names (not paths) directly inside `relative` ("" = the root).
  core::Status list(const std::string& relative, std::vector<std::string>& names) const;
  /// Sum of regular-file sizes (st_size) below `relative` ("" = root); symlinks are not followed
  /// and count as zero. `files` (optional) receives the number of regular files.
  core::Status totalSize(const std::string& relative, std::uint64_t& bytes, std::uint64_t* files = nullptr) const;
  /// Size of a regular file, 0 if absent.
  std::uint64_t fileSize(const std::string& relative) const;

 private:
  explicit SafeRoot(int fd) : fd_(fd) {}
  int fd_ = -1;
};

/// Removes a directory tree by path without following symlinks; refuses to cross filesystems
/// (mount points) and refuses "/" and relative paths. Used for app folders the OS itself owns.
core::Status removeTree(const std::string& absolutePath);

}  // namespace screw::appfs
