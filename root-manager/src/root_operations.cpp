#include "screw/root/root_operations.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

#include "screw/core/atomic_write.h"
#include "screw/core/logger.h"
#include "screw/core/sha256.h"

namespace screw::root {

namespace {

std::string octal(unsigned mode) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%04o", mode & 07777U);
  return buf;
}

std::string ownerText(std::uint32_t uid, std::uint32_t gid) {
  return std::to_string(uid) + ":" + std::to_string(gid);
}

/// Owns an O_PATH descriptor and the /proc/self/fd path that refers to the very same inode.
/// Using that path for chmod/chown avoids a check-then-use race on the final path component and
/// never opens (and so never triggers side effects of) device nodes or FIFOs.
class PathHandle {
 public:
  PathHandle() = default;
  PathHandle(const PathHandle&) = delete;
  PathHandle& operator=(const PathHandle&) = delete;
  ~PathHandle() {
    if (fd_ >= 0) ::close(fd_);
  }

  /// Opens `path` without following a final symlink and accepts only files and directories.
  std::optional<std::string> open(const std::string& path) {
    fd_ = ::open(path.c_str(), O_PATH | O_NOFOLLOW | O_CLOEXEC);
    if (fd_ < 0) return "cannot open '" + path + "': " + std::strerror(errno);
    if (::fstat(fd_, &st_) != 0) return "cannot inspect '" + path + "': " + std::strerror(errno);
    if (S_ISLNK(st_.st_mode)) return "refusing to change '" + path + "': it is a symbolic link";
    if (!S_ISREG(st_.st_mode) && !S_ISDIR(st_.st_mode)) {
      return "refusing to change '" + path + "': only regular files and directories are supported";
    }
    return std::nullopt;
  }

  std::string procPath() const { return "/proc/self/fd/" + std::to_string(fd_); }
  const struct stat& stat() const { return st_; }

 private:
  int fd_ = -1;
  struct stat st_ {};
};

}  // namespace

RootOperations::RootOperations(core::BackupStore* backups, core::AuditLog* audit, PathPolicy policy)
    : backups_(backups), audit_(audit), policy_(std::move(policy)) {}

core::Status RootOperations::record(const RequestContext& ctx, const std::string& action, const std::string& path,
                                    const std::string& result, const std::string& detail) {
  core::AuditEntry entry;
  entry.uid = ctx.uid;
  entry.user = ctx.user;
  entry.action = action;
  entry.target = path;
  entry.result = result;
  entry.detail = detail;
  return audit_->append(entry);
}

std::optional<OperationResult> RootOperations::admit(const RequestContext& ctx, const std::string& action,
                                                     const std::string& path, const std::string& detail,
                                                     const std::string& extraConfirmReason) {
  const auto refuse = [&](const std::string& why) {
    if (core::Status s = record(ctx, action, path, "denied", why); !s) {
      SCREW_LOG_ERROR("root", "cannot audit a refused request: " << s.message());
    }
    return OperationResult::denied(why);
  };

  const PathDecision decision = policy_.evaluate(path);
  if (decision.verdict == PathVerdict::Denied) return refuse(decision.reason);

  std::string confirmedNote;
  if (decision.verdict == PathVerdict::NeedsConfirmation) {
    if (!ctx.confirmCritical) return refuse("confirmation required: " + decision.reason);
    confirmedNote = "; critical path confirmed by user";
  }
  if (!extraConfirmReason.empty()) {
    if (!ctx.confirmCritical) return refuse("confirmation required: " + extraConfirmReason);
    confirmedNote += "; security-sensitive change confirmed by user";
  }

  if (core::Status s = record(ctx, action, path, "started", detail + confirmedNote); !s) {
    return OperationResult::failed("the audit log is unavailable (" + s.message() +
                                   "); refusing to make an unrecorded privileged change");
  }
  return std::nullopt;
}

void RootOperations::finish(const RequestContext& ctx, const std::string& action, const std::string& path,
                            const OperationResult& result, const std::string& detail) {
  const std::string text = result.ok() ? detail : (detail.empty() ? result.message : result.message + "; " + detail);
  if (core::Status s = record(ctx, action, path, result.ok() ? "ok" : "failed", text); !s) {
    // The change itself is done; do not report it as failed (a retry could repeat it).
    SCREW_LOG_ERROR("root", "operation completed but its audit entry could not be written: " << s.message());
  }
}

OperationResult RootOperations::editFile(const RequestContext& ctx, const std::string& path,
                                         std::string_view content) {
  if (content.size() > kMaxContentBytes) {
    return OperationResult::failed("the new content is larger than " + std::to_string(kMaxContentBytes) + " bytes");
  }
  const std::string contentDigest = core::sha256Hex(content);
  const std::string intent = "write " + std::to_string(content.size()) + " bytes, sha256 " + contentDigest;
  if (auto refused = admit(ctx, "edit-file", path, intent)) return *refused;

  std::string backupId;
  struct stat st {};
  if (::lstat(path.c_str(), &st) == 0) {
    core::BackupRecord rec;
    const core::Status backup = backups_->backupFile(path, "before edit by " + ctx.user, rec);
    if (!backup) {
      const OperationResult result =
          OperationResult::failed("cannot back up the current file, so it was not changed: " + backup.message());
      finish(ctx, "edit-file", path, result, "");
      return result;
    }
    backupId = rec.id;
  } else if (errno != ENOENT) {
    const OperationResult result =
        OperationResult::failed("cannot inspect '" + path + "': " + std::strerror(errno));
    finish(ctx, "edit-file", path, result, "");
    return result;
  }

  const core::Status written = core::atomicWriteFile(path, content);
  OperationResult result =
      written ? OperationResult::success(backupId.empty() ? "created new file" : "file replaced", backupId)
              : OperationResult::failed(written.message() + (backupId.empty() ? "" : " (the file is unchanged)"));
  result.backupId = backupId;
  finish(ctx, "edit-file", path, result,
         backupId.empty() ? "new file, sha256 " + contentDigest : "backup " + backupId + ", sha256 " + contentDigest);
  return result;
}

OperationResult RootOperations::changeMode(const RequestContext& ctx, const std::string& path, unsigned mode) {
  if (mode > 07777U) return OperationResult::failed("invalid mode");
  const std::string extra = (mode & 06000U) != 0
                                ? "setting the setuid/setgid bit lets a program run with another user's rights"
                                : std::string();
  if (auto refused = admit(ctx, "chmod", path, "set mode " + octal(mode), extra)) return *refused;

  PathHandle handle;
  OperationResult result;
  std::string detail;
  if (const auto problem = handle.open(path)) {
    result = OperationResult::failed(*problem);
  } else {
    const unsigned oldMode = static_cast<unsigned>(handle.stat().st_mode) & 07777U;
    detail = octal(oldMode) + " -> " + octal(mode);
    if (::chmod(handle.procPath().c_str(), static_cast<mode_t>(mode)) != 0) {
      result = OperationResult::failed(std::string("chmod failed: ") + std::strerror(errno));
    } else {
      result = OperationResult::success("mode changed from " + octal(oldMode) + " to " + octal(mode));
    }
  }
  finish(ctx, "chmod", path, result, detail);
  return result;
}

OperationResult RootOperations::changeOwner(const RequestContext& ctx, const std::string& path,
                                            std::optional<std::uint32_t> uid, std::optional<std::uint32_t> gid) {
  if (!uid && !gid) return OperationResult::failed("neither a new owner nor a new group was given");
  const std::string wanted = (uid ? std::to_string(*uid) : "-") + ":" + (gid ? std::to_string(*gid) : "-");
  if (auto refused = admit(ctx, "chown", path, "set owner " + wanted)) return *refused;

  PathHandle handle;
  OperationResult result;
  std::string detail;
  if (const auto problem = handle.open(path)) {
    result = OperationResult::failed(*problem);
  } else {
    const std::string before = ownerText(handle.stat().st_uid, handle.stat().st_gid);
    const std::string after = ownerText(uid ? *uid : handle.stat().st_uid, gid ? *gid : handle.stat().st_gid);
    detail = before + " -> " + after;
    const uid_t u = uid ? static_cast<uid_t>(*uid) : static_cast<uid_t>(-1);
    const gid_t g = gid ? static_cast<gid_t>(*gid) : static_cast<gid_t>(-1);
    if (::chown(handle.procPath().c_str(), u, g) != 0) {
      result = OperationResult::failed(std::string("chown failed: ") + std::strerror(errno));
    } else {
      result = OperationResult::success("owner changed from " + before + " to " + after);
    }
  }
  finish(ctx, "chown", path, result, detail);
  return result;
}

OperationResult RootOperations::restoreBackup(const RequestContext& ctx, const std::string& backupId) {
  core::BackupRecord rec;
  if (const core::Status found = backups_->find(backupId, rec); !found) {
    if (core::Status s = record(ctx, "restore", backupId, "failed", found.message()); !s) {
      SCREW_LOG_ERROR("root", "cannot audit a failed restore: " << s.message());
    }
    return OperationResult::failed(found.message());
  }
  if (auto refused = admit(ctx, "restore", rec.originalPath, "backup " + backupId)) return *refused;

  core::RestoreResult restored;
  const core::Status s = backups_->restore(backupId, {}, restored);
  OperationResult result = s ? OperationResult::success("restored backup " + backupId + " to " + rec.originalPath)
                             : OperationResult::failed(s.message());
  if (s && restored.preRestoreBackupId) result.backupId = *restored.preRestoreBackupId;
  finish(ctx, "restore", rec.originalPath, result,
         "backup " + backupId + (result.backupId.empty() ? "" : ", previous version saved as " + result.backupId));
  return result;
}

}  // namespace screw::root
