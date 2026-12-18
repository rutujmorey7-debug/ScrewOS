#include "screw/explorer/permission_report.h"

namespace screw::explorer {

std::string describePermissionBits(unsigned bits, bool isDirectory) {
  std::vector<std::string> words;
  if (bits & 4U) words.emplace_back(isDirectory ? "list" : "read");
  if (bits & 2U) words.emplace_back(isDirectory ? "create and delete entries" : "write");
  if (bits & 1U) words.emplace_back(isDirectory ? "enter" : "execute");
  if (words.empty()) return "no access";
  std::string out;
  for (std::size_t i = 0; i < words.size(); ++i) {
    if (i > 0) out += ", ";
    out += words[i];
  }
  return out;
}

PermissionReport describePermissions(const core::FileInfo& info) {
  PermissionReport report;
  const bool isDir = info.type == core::FileType::Directory;
  const unsigned owner = (info.permissions >> 6) & 7U;
  const unsigned group = (info.permissions >> 3) & 7U;
  const unsigned other = info.permissions & 7U;

  char octal[16];
  std::snprintf(octal, sizeof octal, "%04o", info.permissions & 07777U);
  report.lines.push_back(std::string("Type: ") + core::toString(info.type));
  report.lines.push_back("Mode: " + info.modeString + " (" + octal + ")");
  report.lines.push_back("Owner: " + (info.owner.empty() ? "uid " + std::to_string(info.uid) + " (no such user)"
                                                         : info.owner + " (" + std::to_string(info.uid) + ")") +
                         " - " + describePermissionBits(owner, isDir));
  report.lines.push_back("Group: " + (info.group.empty() ? "gid " + std::to_string(info.gid) + " (no such group)"
                                                         : info.group + " (" + std::to_string(info.gid) + ")") +
                         " - " + describePermissionBits(group, isDir));
  report.lines.push_back("Everyone else - " + describePermissionBits(other, isDir));

  if (info.type == core::FileType::Symlink) {
    report.lines.push_back("Link target: " + info.symlinkTarget);
    report.lines.push_back("The permissions of a symbolic link itself are not used; its target's apply.");
  }
  if (info.onVirtualFilesystem) {
    report.lines.push_back("This is a kernel interface (procfs/sysfs), not a stored file: its size and "
                           "permissions describe the interface, and its content is generated when read.");
  }

  report.youCanRead = core::hasAccess(info.path, core::Access::Read);
  report.youCanWrite = core::hasAccess(info.path, core::Access::Write);
  report.youCanExecute = core::hasAccess(info.path, core::Access::Execute);
  std::string you = "You (uid " + std::to_string(core::currentUid()) + ") can: ";
  std::vector<std::string> can;
  if (report.youCanRead) can.emplace_back(isDir ? "list" : "read");
  if (report.youCanWrite) can.emplace_back(isDir ? "modify" : "write");
  if (report.youCanExecute) can.emplace_back(isDir ? "enter" : "execute");
  if (can.empty()) {
    you += "nothing";
  } else {
    for (std::size_t i = 0; i < can.size(); ++i) you += (i > 0 ? ", " : "") + can[i];
  }
  report.lines.push_back(you);

  if (info.permissions & 04000U) {
    report.warnings.push_back(info.uid == 0 ? "Setuid root: this program runs with root's rights for any user."
                                            : "Setuid: this program runs with its owner's rights for any user.");
  }
  if (info.permissions & 02000U) {
    report.warnings.push_back(isDir ? "Setgid directory: new files inherit this directory's group."
                                    : "Setgid: this program runs with its group's rights for any user.");
  }
  if ((other & 2U) != 0 && info.type != core::FileType::Symlink) {
    if (isDir && (info.permissions & 01000U) != 0) {
      // sticky bit: users can only delete their own files (like /tmp) - not a warning
    } else if (isDir) {
      report.warnings.push_back("World-writable directory without the sticky bit: any user can delete or "
                                "rename other users' files here.");
    } else {
      report.warnings.push_back("World-writable file: any user can change its contents.");
    }
  }
  if (info.owner.empty() && info.type != core::FileType::Symlink) {
    report.warnings.push_back("The owner's uid has no account on this system.");
  }
  return report;
}

}  // namespace screw::explorer
