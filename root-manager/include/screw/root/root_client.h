#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "screw/core/audit_log.h"
#include "screw/core/backup_store.h"
#include "screw/core/process_runner.h"
#include "screw/core/status.h"

namespace screw::root {

/// What a privileged call reports back.
struct ClientResult {
  bool ok = false;
  bool denied = false;    ///< Refused by Root Manager policy or missing confirmation (not an error in the call).
  bool cancelled = false; ///< The user dismissed the authentication dialog or is not authorized.
  std::string message;
  std::string backupId;   ///< Backup made or the previous version saved, when one exists.
};

/// Unprivileged side of Root Manager, used by Explorer, Control Center and the Terminal.
///
/// Each call runs `pkexec <helper> <command> ...`, so polkit asks the user to authenticate as an
/// administrator every time (the policy uses auth_admin, not auth_admin_keep). This process never
/// gains privileges; the desktop must not run as root.
class RootClient {
 public:
  using Runner = std::function<core::CommandResult(const std::vector<std::string>& argv,
                                                   std::chrono::milliseconds timeout, std::string_view input)>;

  /// `helperPath` is the installed screw-root-helper (it must equal the path in the polkit
  /// policy). `runner` is replaceable for tests. `elevate` = false skips pkexec and runs the
  /// helper directly, which only makes sense when this process is already root (CLI/tests).
  explicit RootClient(std::string helperPath, Runner runner = nullptr, bool elevate = true);

  /// Replaces or creates a file. `content` is sent to the helper's stdin.
  ClientResult editFile(const std::string& path, std::string_view content, bool confirmCritical = false);
  ClientResult changeMode(const std::string& path, unsigned mode, bool confirmCritical = false);
  ClientResult changeOwner(const std::string& path, std::optional<std::uint32_t> uid,
                           std::optional<std::uint32_t> gid, bool confirmCritical = false);
  ClientResult restoreBackup(const std::string& backupId, bool confirmCritical = false);

  /// Lists backups (all, or only those of `path`).
  core::Status listBackups(std::vector<core::BackupRecord>& out, const std::optional<std::string>& path = {});

  /// The most recent audit entries, oldest first.
  core::Status recentAudit(std::vector<core::AuditEntry>& out, std::size_t count = 100);

  /// argv for one helper call, for inspection and tests.
  std::vector<std::string> buildArgv(const std::vector<std::string>& helperArgs) const;

 private:
  ClientResult run(const std::vector<std::string>& helperArgs, std::string_view input,
                   std::chrono::milliseconds timeout);
  core::Status runListing(const std::vector<std::string>& helperArgs, std::string& stdoutText);

  std::string helper_;
  Runner runner_;
  bool elevate_;
};

}  // namespace screw::root
