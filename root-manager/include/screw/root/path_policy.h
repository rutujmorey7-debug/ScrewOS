#pragma once

#include <string>
#include <vector>

namespace screw::root {

enum class PathVerdict {
  Allowed,
  NeedsConfirmation,  ///< Security-critical: allowed only with explicit confirmation.
  Denied              ///< Never allowed through Root Manager.
};

struct PathDecision {
  PathVerdict verdict = PathVerdict::Denied;
  std::string reason;  ///< Human-readable; empty when Allowed.
};

/// Guard rails for privileged file operations.
///
/// This is protection against *mistakes* and against tampering with SCREW's own records, not a
/// sandbox against an authorized administrator (who could use any root shell). Policy:
///  - Denied: relative or non-normalized paths (anything containing "..", "//", "/./", a trailing
///    slash or a NUL byte), the filesystem root itself, /proc and /sys (virtual filesystems), and
///    anything inside the `protectedPaths` (the audit log and backup store), including via symlinks.
///  - NeedsConfirmation: boot files, device nodes, system binaries and libraries, account and
///    authentication files (passwd, shadow, group, sudoers, PAM, ssh, fstab, ...).
///  - Allowed: everything else.
class PathPolicy {
 public:
  /// `protectedPaths` are files or directories that Root Manager must never modify.
  /// `extraCriticalPaths` are further files or directories that need confirmation, in addition
  /// to the built-in list (used by tests so they never touch real system files).
  explicit PathPolicy(std::vector<std::string> protectedPaths = {},
                      std::vector<std::string> extraCriticalPaths = {});

  /// Judges a path. Pure lexical checks plus symlink resolution of existing path components.
  PathDecision evaluate(const std::string& path) const;

  /// True if `path` is a well-formed absolute normalized path.
  static bool isNormalizedAbsolute(const std::string& path);

 private:
  std::vector<std::string> protected_;
  std::vector<std::string> extraCritical_;
};

}  // namespace screw::root
