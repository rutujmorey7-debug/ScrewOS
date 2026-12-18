#pragma once

#include <string>
#include <vector>

#include "screw/core/permissions.h"

namespace screw::explorer {

/// A readable explanation of who may do what with a file, for the Explorer's properties panel.
struct PermissionReport {
  /// One line per fact, e.g. "Owner: alice (1000) - can read, write".
  std::vector<std::string> lines;
  /// Things worth the user's attention (world-writable, setuid, ...). Empty for ordinary files.
  std::vector<std::string> warnings;
  /// What the *current* user can actually do, as the kernel decides (ACLs and root's
  /// privileges included). For symbolic links this describes the link's target.
  bool youCanRead = false;
  bool youCanWrite = false;
  bool youCanExecute = false;
};

/// The permission bits of one class ("rwx" -> "read, write, execute"; "---" -> "no access").
/// For directories the words are "list", "create and delete entries" and "enter".
std::string describePermissionBits(unsigned bits, bool isDirectory);

/// Builds the report from information obtained with core::inspectPath().
/// Access checks run against the live filesystem for `info.path`.
PermissionReport describePermissions(const core::FileInfo& info);

}  // namespace screw::explorer
