// screw-root-helper: the only SCREW program that runs with root privileges.
//
// Installed to <libexecdir>/screw/screw-root-helper and started via polkit:
//   pkexec <libexecdir>/screw/screw-root-helper <command> ...
// The polkit action (org.screwos.root.helper) requires administrator authentication for every
// call. State locations are compile-time constants, never taken from arguments or environment.

#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "screw/root/helper_cli.h"

#ifndef SCREW_BACKUP_DIR
#error "SCREW_BACKUP_DIR must be defined by the build system"
#endif
#ifndef SCREW_AUDIT_LOG
#error "SCREW_AUDIT_LOG must be defined by the build system"
#endif

namespace {

/// pkexec records the invoking user in PKEXEC_UID. Used only for the audit trail: it carries no
/// authority (anyone who can set it already runs as root).
unsigned long long callerUid() {
  const char* text = std::getenv("PKEXEC_UID");
  if (text != nullptr && *text != '\0') {
    char* end = nullptr;
    const unsigned long long value = std::strtoull(text, &end, 10);
    if (*end == '\0' && value < 0xFFFFFFFFULL) return value;
  }
  return ::getuid();
}

std::string parentDirectory(const std::string& path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string::npos || slash == 0 ? std::string("/") : path.substr(0, slash);
}

}  // namespace

int main(int argc, char** argv) {
  ::umask(027);

  screw::root::HelperConfig config;
  config.backupDir = SCREW_BACKUP_DIR;
  config.auditLog = SCREW_AUDIT_LOG;
  config.protectedPaths = {config.backupDir, parentDirectory(config.auditLog)};
  config.callerUid = static_cast<std::uint32_t>(callerUid());
  config.requireRoot = true;

  const std::vector<std::string> args(argv + 1, argv + argc);
  return screw::root::runHelper(args, std::cin, std::cout, std::cerr, config);
}
