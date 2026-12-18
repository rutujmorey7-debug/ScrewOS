#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "screw/core/audit_log.h"
#include "screw/core/backup_store.h"
#include "screw/root/path_policy.h"

namespace screw::root {

/// Who is asking, and what they have explicitly confirmed.
struct RequestContext {
  std::uint32_t uid = 0;   ///< The *real* requesting user (from pkexec), recorded in the audit log.
  std::string user;
  bool confirmCritical = false;  ///< The user acknowledged the critical-path warning.
};

enum class ResultKind { Ok, Denied, Failed };

struct OperationResult {
  ResultKind kind = ResultKind::Failed;
  std::string message;   ///< Explanation; for Ok, a short summary.
  std::string backupId;  ///< Backup made (edit) or saved before overwrite (restore); may be empty.

  bool ok() const noexcept { return kind == ResultKind::Ok; }
  static OperationResult success(std::string message = {}, std::string backupId = {}) {
    return {ResultKind::Ok, std::move(message), std::move(backupId)};
  }
  static OperationResult denied(std::string message) { return {ResultKind::Denied, std::move(message), {}}; }
  static OperationResult failed(std::string message) { return {ResultKind::Failed, std::move(message), {}}; }
};

/// Privileged file operations with backup, policy checks and audit logging.
///
/// This class performs the operations with the privileges of the *calling process*; it is meant
/// to run inside screw-root-helper (started through polkit's pkexec), never in the desktop.
///
/// For every request, in this order:
///  1. PathPolicy decides (Denied / NeedsConfirmation / Allowed). Refusals are audited
///     ("denied") and nothing else happens.
///  2. An "started" audit entry is written. If the audit log cannot be written, the operation is
///     refused: privileged changes are never made unrecorded.
///  3. editFile and restoreBackup back up the existing file first and refuse to continue if that
///     fails. Changes are applied atomically.
///  4. The outcome ("ok" or "failed") is audited.
///
/// Threat model: polkit authorization is the security boundary. These guard rails stop mistakes
/// and keep a trustworthy record; they do not defend against an administrator who deliberately
/// uses another root shell, and a user who can swap directories during a call can still race the
/// path checks (they could not do more than the helper already lets them do as an authorized admin).
class RootOperations {
 public:
  /// Largest file content accepted by editFile (matches the backup size limit).
  static constexpr std::size_t kMaxContentBytes = core::BackupStore::kDefaultMaxFileBytes;

  /// The pointers must outlive this object.
  RootOperations(core::BackupStore* backups, core::AuditLog* audit, PathPolicy policy);

  /// Replaces (or creates) a regular file. An existing file is backed up first; its mode and
  /// owner are kept unless it is new (0644, caller's identity).
  OperationResult editFile(const RequestContext& ctx, const std::string& path, std::string_view content);

  /// Changes permission bits (0..07777) of a regular file or directory (symlinks are refused).
  /// Setting setuid/setgid needs confirmation, like critical paths.
  OperationResult changeMode(const RequestContext& ctx, const std::string& path, unsigned mode);

  /// Changes owner and/or group (unset = keep) of a regular file or directory. Note that the
  /// kernel clears setuid/setgid bits on a regular file when its owner changes.
  OperationResult changeOwner(const RequestContext& ctx, const std::string& path, std::optional<std::uint32_t> uid,
                              std::optional<std::uint32_t> gid);

  /// Restores a stored backup over its original path (the current file is backed up first).
  OperationResult restoreBackup(const RequestContext& ctx, const std::string& backupId);

 private:
  /// Policy check + start entry. Returns an engaged result when the request must not proceed.
  std::optional<OperationResult> admit(const RequestContext& ctx, const std::string& action,
                                       const std::string& path, const std::string& detail,
                                       const std::string& extraConfirmReason = {});
  void finish(const RequestContext& ctx, const std::string& action, const std::string& path,
              const OperationResult& result, const std::string& detail);
  core::Status record(const RequestContext& ctx, const std::string& action, const std::string& path,
                      const std::string& result, const std::string& detail);

  core::BackupStore* backups_;
  core::AuditLog* audit_;
  PathPolicy policy_;
};

}  // namespace screw::root
