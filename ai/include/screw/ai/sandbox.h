#pragma once

#include <sys/types.h>

#include <chrono>
#include <string>

#include "screw/ai/tools.h"

namespace screw::ai {

/// Who a tool call runs as, and how much it may consume.
struct SandboxIdentity {
  uid_t uid = 0;
  gid_t gid = 0;
  std::string home;
};

struct SandboxLimits {
  unsigned cpuSeconds = 20;
  /// 0 = no limit. Address-space limits cannot be combined with AddressSanitizer (its shadow memory needs terabytes of
  /// address space), so sanitizer builds - which exist only for testing - default to no limit.
#if defined(__SANITIZE_ADDRESS__)
  unsigned long long addressSpaceBytes = 0;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
  unsigned long long addressSpaceBytes = 0;
#else
  unsigned long long addressSpaceBytes = 2048ull * 1024 * 1024;
#endif
#else
  unsigned long long addressSpaceBytes = 2048ull * 1024 * 1024;
#endif
  unsigned long long fileSizeBytes = 64ull * 1024 * 1024;
  unsigned maxProcesses = 64;  ///< Per user; protects against fork bombs started through run_command.
  std::chrono::seconds wallTime{45};
};

/// Runs ONE tool call in a forked child that has dropped to `who` (the user who asked), cannot gain privileges
/// (no_new_privs), and is bounded by rlimits and a wall-clock timeout. Confirmations are relayed to `confirm` in the
/// parent and audit entries to `audit` in the parent, so the child never writes the log. The ToolHost's taint flag is
/// updated from the child's result. The child never runs as root: a request for uid 0 is refused.
///
/// If the process cannot switch user (it lacks CAP_SETUID and `who.uid` differs from its own), the call is refused
/// rather than run with the wrong identity.
ToolResult executeSandboxed(ToolHost& host, const ToolCall& call, const SandboxIdentity& who, const SandboxLimits& limits, const Confirmer& confirm,
                            const std::function<void(const core::AuditEntry&)>& audit);

}  // namespace screw::ai
