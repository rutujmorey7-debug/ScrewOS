#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "screw/core/status.h"

namespace screw::core {

/// Metadata of one stored backup of a regular file.
struct BackupRecord {
  std::string id;            ///< "YYYYMMDDTHHMMSSZ-xxxxxxxx" (UTC time + 8 random hex digits).
  std::string originalPath;  ///< Absolute path the content was copied from.
  unsigned mode = 0;         ///< Permission bits (0..07777) of the original.
  std::uint32_t uid = 0;
  std::uint32_t gid = 0;
  std::uint64_t sizeBytes = 0;
  std::string sha256;        ///< Digest of the stored content, checked again on restore.
  std::string reason;        ///< Why the backup was made, e.g. "before edit".
  std::chrono::system_clock::time_point time;
};

struct RestoreOptions {
  /// Restore here instead of the original path.
  std::optional<std::string> targetOverride;
  /// First back up the file that is about to be overwritten, so a restore can itself be
  /// undone. Strongly recommended; the backup id is reported in RestoreResult.
  bool backupCurrent = true;
};

struct RestoreResult {
  std::string restoredTo;
  std::optional<std::string> preRestoreBackupId;  ///< Set when the target existed and was saved.
};

/// A directory of file backups with integrity checking.
///
/// Layout: <root>/<id>.data (content, mode 0600) and <root>/<id>.meta (JSON, mode 0600).
/// The root directory is created with mode 0700. A backup becomes visible only when its .meta
/// file is written, which happens after the content is complete and synced, so a crash never
/// yields a listed backup with partial content.
///
/// Only regular files (not symlinks, devices, directories) up to `maxFileBytes` are backed up.
/// Restore verifies size and SHA-256 first and refuses a damaged backup. Ids are validated, so
/// they can never name files outside the store.
///
/// Extended attributes, ACLs and SELinux labels are not saved.
/// Not safe for concurrent use of the same store directory by several processes while
/// listing/removing; creating backups concurrently is safe.
class BackupStore {
 public:
  static constexpr std::uint64_t kDefaultMaxFileBytes = 64ULL << 20;  // 64 MiB

  explicit BackupStore(std::string rootDir, std::uint64_t maxFileBytes = kDefaultMaxFileBytes);

  const std::string& rootDir() const noexcept { return root_; }

  /// Copies `path` into the store. `path` must be absolute.
  Status backupFile(const std::string& path, const std::string& reason, BackupRecord& out);

  /// All readable backups, newest first. Damaged or unreadable .meta files are skipped and
  /// counted in `skipped` when non-null.
  Status list(std::vector<BackupRecord>& out, std::size_t* skipped = nullptr) const;

  /// Backups of one original path, newest first.
  Status listFor(const std::string& originalPath, std::vector<BackupRecord>& out) const;

  Status find(const std::string& id, BackupRecord& out) const;

  /// Writes the stored content back (atomically, with the recorded mode and owner).
  Status restore(const std::string& id, const RestoreOptions& options, RestoreResult& result);

  /// Deletes a backup. Returns an error if the id is unknown.
  Status remove(const std::string& id);

  /// True for strings of the exact form produced by backupFile().
  static bool isValidId(std::string_view id) noexcept;

 private:
  std::string dataPath(const std::string& id) const { return root_ + "/" + id + ".data"; }
  std::string metaPath(const std::string& id) const { return root_ + "/" + id + ".meta"; }
  Status ensureRoot() const;

  std::string root_;
  std::uint64_t maxFileBytes_;
};

}  // namespace screw::core
