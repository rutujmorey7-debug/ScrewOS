#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace screw::root {

/// Exit codes of screw-root-helper.
inline constexpr int kExitOk = 0;
inline constexpr int kExitFailed = 1;   ///< The operation was attempted (or its preconditions failed) and did not succeed.
inline constexpr int kExitUsage = 2;    ///< Malformed command line.
inline constexpr int kExitDenied = 3;   ///< Refused by policy or missing confirmation.
inline constexpr int kExitNotRoot = 4;  ///< The helper is not running with root privileges.

/// Fixed settings of a helper build. Deliberately NOT read from the command line or the
/// environment: under pkexec those are controlled by the (merely authorized) caller.
struct HelperConfig {
  std::string backupDir;
  std::string auditLog;
  std::vector<std::string> protectedPaths;  ///< Never modifiable; normally the backup dir and the audit log's dir.
  std::vector<std::string> extraCriticalPaths;  ///< Additional paths needing confirmation (tests only; empty in production).
  std::uint32_t callerUid = 0;              ///< Real requesting user (PKEXEC_UID), for the audit trail.
  bool requireRoot = true;                  ///< Tests disable this to exercise the logic unprivileged.
};

/// Implements `screw-root-helper <command> ...`. `args` excludes the program name.
///
///   version
///   edit      [--confirm-critical] <abs-path>        new content on stdin
///   chmod     [--confirm-critical] <octal> <abs-path>
///   chown     [--confirm-critical] <owner[:group]|:group> <abs-path>   (names or numeric ids)
///   restore   [--confirm-critical] <backup-id>
///   list-backups [<abs-path>]                        one JSON object per backup
///   show-audit [<count>]                             last entries (default 100, max 10000), one JSON object per line
///
/// Every mutating command prints one JSON line on `out`:
///   {"status":"ok"|"denied"|"error","message":"...","backup_id":"..."}
/// and returns one of the kExit* codes. Diagnostics for usage errors go to `err`.
int runHelper(const std::vector<std::string>& args, std::istream& in, std::ostream& out, std::ostream& err,
              const HelperConfig& config);

}  // namespace screw::root
