#include "screw/root/path_policy.h"

#include <algorithm>
#include <filesystem>

#include "screw/core/permissions.h"

namespace screw::root {

namespace fs = std::filesystem;

namespace {

bool isWithin(const std::string& path, const std::string& dir) {
  if (path == dir) return true;
  if (dir == "/") return true;
  return path.size() > dir.size() && path.compare(0, dir.size(), dir) == 0 && path[dir.size()] == '/';
}

const char* const kCriticalFiles[] = {
    "/etc/passwd",  "/etc/shadow",    "/etc/group",        "/etc/gshadow",       "/etc/sudoers",
    "/etc/fstab",   "/etc/crypttab",  "/etc/ld.so.preload", "/etc/ld.so.conf",   "/etc/default/grub",
    "/etc/hosts.allow", "/etc/hosts.deny", "/etc/nsswitch.conf"};

const char* const kCriticalDirs[] = {
    "/boot",    "/dev",      "/etc/pam.d", "/etc/sudoers.d", "/etc/security", "/etc/ssh", "/lib",
    "/lib64",   "/usr/lib",  "/usr/bin",   "/usr/sbin",      "/bin",          "/sbin",    "/usr/libexec"};

}  // namespace

PathPolicy::PathPolicy(std::vector<std::string> protectedPaths, std::vector<std::string> extraCriticalPaths)
    : protected_(std::move(protectedPaths)), extraCritical_(std::move(extraCriticalPaths)) {}

bool PathPolicy::isNormalizedAbsolute(const std::string& path) {
  if (path.empty() || path.front() != '/') return false;
  if (path.find('\0') != std::string::npos) return false;
  if (path == "/") return true;
  if (path.back() == '/') return false;
  // Reject "//", "/./" and "/../" components, including a trailing "." or "..".
  std::size_t start = 1;
  while (start <= path.size()) {
    std::size_t end = path.find('/', start);
    if (end == std::string::npos) end = path.size();
    const std::string component = path.substr(start, end - start);
    if (component.empty() || component == "." || component == "..") return false;
    start = end + 1;
  }
  return true;
}

PathDecision PathPolicy::evaluate(const std::string& path) const {
  const auto deny = [](std::string why) { return PathDecision{PathVerdict::Denied, std::move(why)}; };

  if (!isNormalizedAbsolute(path)) {
    return deny("the path must be absolute and normalized (no '..', '.', '//' or trailing '/')");
  }
  if (path == "/") return deny("refusing to modify the filesystem root");

  if (isWithin(path, "/proc") || isWithin(path, "/sys")) {
    return deny("/proc and /sys are kernel interfaces, not stored files; Root Manager does not edit them");
  }

  // Resolve symlinks in the parts that exist so a link cannot smuggle us into a protected place.
  std::error_code ec;
  const fs::path resolvedPath = fs::weakly_canonical(path, ec);
  const std::string resolved = ec ? path : resolvedPath.string();
  if (isWithin(resolved, "/proc") || isWithin(resolved, "/sys")) {
    return deny("the path resolves into /proc or /sys, which Root Manager does not edit");
  }
  for (const std::string& prot : protected_) {
    std::error_code pec;
    const std::string protResolved = fs::weakly_canonical(prot, pec).string();
    if (isWithin(path, prot) || isWithin(resolved, prot) || (!pec && isWithin(resolved, protResolved))) {
      return deny("'" + prot + "' holds SCREW's own audit log or backups and is protected from modification");
    }
  }

  for (const std::string& extra : extraCritical_) {
    if (isWithin(path, extra) || isWithin(resolved, extra)) {
      return {PathVerdict::NeedsConfirmation, "'" + extra + "' is marked critical"};
    }
  }
  for (const char* file : kCriticalFiles) {
    if (path == file || resolved == file) {
      return {PathVerdict::NeedsConfirmation, std::string(file) + " is a critical system file; a mistake can lock "
                                                                  "you out or stop the system booting"};
    }
  }
  for (const char* dir : kCriticalDirs) {
    if (isWithin(path, dir) || isWithin(resolved, dir)) {
      return {PathVerdict::NeedsConfirmation,
              std::string(dir) + " contains boot, device, authentication or system program files; a mistake can "
                                 "stop the system working"};
    }
  }
  return {PathVerdict::Allowed, ""};
}

}  // namespace screw::root
