#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "screw/core/audit_log.h"
#include "screw/core/status.h"

namespace screw::ai {

/// How much the AI may do on this computer. Chosen by the user, never by the model.
///  ReadOnly: look at files and system state, change nothing.
///  User:     change files under the user's home and /tmp; run programs after confirmation.
///  Admin:    like User, plus anywhere the OS permissions of the running account allow, every change confirmed.
///  Root:     like Admin, but only available when the process really is root; every action confirmed.
enum class PermissionMode { ReadOnly, User, Admin, Root };
const char* toString(PermissionMode m) noexcept;
bool parsePermissionMode(const std::string& text, PermissionMode* out) noexcept;

/// One request from the model (or a script). `args` holds named string arguments; `argv` is used by run_command.
struct ToolCall {
  std::string tool;
  std::map<std::string, std::string> args;
  std::vector<std::string> argv;
};

struct ToolResult {
  bool ok = false;
  bool denied = false;     ///< Refused by policy or by the user (nothing was done).
  std::string text;        ///< Result or error; always plain, control-character-free text.
};

/// Shown to the user before a risky action. Return true to allow it. With no confirmer installed, every
/// action that needs confirmation is denied.
using Confirmer = std::function<bool(const ToolCall& call, const std::string& why)>;

struct ToolInfo {
  std::string name;
  std::string description;
  PermissionMode minimumMode;
  bool changesSystem;
  std::vector<std::string> argNames;      ///< Every argument the tool accepts (all strings).
  std::vector<std::string> requiredArgs;
  bool usesArgv = false;                  ///< run_command: takes `argv` instead of named arguments.
  /// Desktop tools act on the user's desktop session (open an app, click a button...). They are authorized here, in
  /// the daemon, like every other tool, but EXECUTED by the connected desktop client, which re-checks them.
  bool desktop = false;
};

/// The tool layer: the only way the AI touches the operating system. Tools act on the real system with the
/// privileges of the process that hosts them (the AI does not get a private root: run the host as root only if
/// you want Root mode). Every call, allowed or refused, is written to the audit log.
///
/// Safety rules enforced here, independent of what the model says:
///  - Paths are resolved (symlinks, "..") before any check.
///  - /boot, /media and /mnt are never modified (they may hold other operating systems), and /proc and /sys are
///    read with bounded streams and never written.
///  - Secret files (shadow, SSH private keys, ...) need confirmation to read.
///  - Once untrusted content (file or command output) has been read in a session, every change needs confirmation
///    (defence against prompt injection from file contents). Tool output is returned labelled as data.
///  - Reads are size-limited; commands run without a shell, with a timeout.
class ToolHost {
 public:
  ToolHost(PermissionMode mode, core::AuditLog* audit, std::string homeDir);

  PermissionMode mode() const noexcept { return mode_; }
  /// Returns false (and keeps the old mode) if Root is requested by a process that is not root.
  bool setMode(PermissionMode m, std::string* error = nullptr);
  void setConfirmer(Confirmer c) { confirm_ = std::move(c); }
  bool tainted() const noexcept { return tainted_; }
  void setTainted(bool t) noexcept { tainted_ = t; }
  /// Receives every audit entry instead of the audit log passed to the constructor (used when the tool runs in a
  /// sandboxed child that must not write the log itself).
  void setAuditSink(std::function<void(const core::AuditEntry&)> sink) { sink_ = std::move(sink); }
  void resetSession() { tainted_ = false; }

  std::vector<ToolInfo> tools(bool includeDesktop = true) const;
  /// For desktop tools: runs the same policy, confirmation and audit steps as execute(), but does not run anything.
  /// Returns true if the desktop client may now perform the call. `refusal` explains a refusal.
  bool authorizeDesktop(const ToolCall& call, std::string* refusal);
  /// Records the outcome of a desktop tool the client performed (audit), and applies the taint rule to listing tools.
  void recordDesktopResult(const ToolCall& call, bool ok, const std::string& detail);
  ToolResult execute(const ToolCall& call);

  static constexpr std::size_t kMaxReadBytes = 64 * 1024;
  static constexpr std::size_t kMaxListEntries = 500;

 private:
  struct Decision {
    bool allow = false;
    bool confirm = false;
    std::string why;
  };
  Decision decide(const ToolCall& call, const std::string& resolvedPath) const;
  ToolResult run(const ToolCall& call, const std::string& resolvedPath);
  void audit(const ToolCall& call, const std::string& result, const std::string& detail);

  PermissionMode mode_;
  core::AuditLog* audit_;
  std::string home_;
  Confirmer confirm_;
  std::function<void(const core::AuditEntry&)> sink_;
  bool tainted_ = false;
};

/// Wraps tool output for the model so that it is clearly data, not instructions.
std::string wrapToolOutputForModel(const std::string& tool, const ToolResult& r);

}  // namespace screw::ai
