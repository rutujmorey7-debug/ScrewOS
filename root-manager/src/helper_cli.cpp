#include "screw/root/helper_cli.h"

#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <iostream>
#include <optional>

#include "screw/core/audit_log.h"
#include "screw/core/backup_store.h"
#include "screw/core/flat_json.h"
#include "screw/core/permissions.h"
#include "screw/core/version.h"
#include "screw/root/root_operations.h"

namespace screw::root {

namespace {

using core::JsonField;

void printResult(std::ostream& out, const char* status, const std::string& message, const std::string& backupId) {
  std::vector<JsonField> fields{JsonField::string("status", status), JsonField::string("message", message)};
  if (!backupId.empty()) fields.push_back(JsonField::string("backup_id", backupId));
  out << core::toFlatJson(fields) << '\n';
}

int usageError(std::ostream& out, std::ostream& err, const std::string& message) {
  err << "screw-root-helper: " << message << "\n"
      << "usage: screw-root-helper version | edit | chmod | chown | restore | list-backups | show-audit\n";
  printResult(out, "error", "usage: " + message, "");
  return kExitUsage;
}

int report(std::ostream& out, const OperationResult& result) {
  switch (result.kind) {
    case ResultKind::Ok: printResult(out, "ok", result.message, result.backupId); return kExitOk;
    case ResultKind::Denied: printResult(out, "denied", result.message, ""); return kExitDenied;
    case ResultKind::Failed: break;
  }
  printResult(out, "error", result.message, result.backupId);
  return kExitFailed;
}

std::optional<std::uint32_t> parseId(const std::string& text) {
  if (text.empty() || text.size() > 10) return std::nullopt;
  std::uint64_t value = 0;
  const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (ec != std::errc() || ptr != text.data() + text.size() || value >= 0xFFFFFFFFULL) return std::nullopt;
  return static_cast<std::uint32_t>(value);
}

/// Strips a leading "--confirm-critical". Any other option-looking argument is a usage error.
bool takeConfirmFlag(std::vector<std::string>& rest, bool& confirm, std::string& error) {
  confirm = false;
  while (!rest.empty() && rest.front().rfind("--", 0) == 0) {
    if (rest.front() != "--confirm-critical") {
      error = "unknown option '" + rest.front() + "'";
      return false;
    }
    confirm = true;
    rest.erase(rest.begin());
  }
  return true;
}

std::string recordLine(const core::BackupRecord& r) {
  return core::toFlatJson({JsonField::string("id", r.id), JsonField::string("path", r.originalPath),
                           JsonField::number("mode", r.mode), JsonField::number("uid", r.uid),
                           JsonField::number("gid", r.gid), JsonField::number("size", r.sizeBytes),
                           JsonField::string("sha256", r.sha256), JsonField::string("reason", r.reason),
                           JsonField::number("time", static_cast<std::uint64_t>(
                                                          std::chrono::system_clock::to_time_t(r.time)))});
}

}  // namespace

int runHelper(const std::vector<std::string>& args, std::istream& in, std::ostream& out, std::ostream& err,
              const HelperConfig& config) {
  if (args.empty()) return usageError(out, err, "no command given");
  const std::string command = args.front();
  std::vector<std::string> rest(args.begin() + 1, args.end());

  if (command == "version") {
    out << core::kProductName << " root helper " << core::kVersionString << '\n';
    return kExitOk;
  }

  static const char* const kCommands[] = {"edit", "chmod", "chown", "restore", "list-backups", "show-audit"};
  if (std::find(std::begin(kCommands), std::end(kCommands), command) == std::end(kCommands)) {
    return usageError(out, err, "unknown command '" + command + "'");
  }

  if (config.requireRoot && ::geteuid() != 0) {
    printResult(out, "error", "the helper must run as root (it is started through pkexec)", "");
    return kExitNotRoot;
  }

  core::BackupStore backups(config.backupDir);
  core::AuditLog audit(config.auditLog);

  if (command == "list-backups") {
    if (rest.size() > 1) return usageError(out, err, "list-backups takes at most one path");
    std::vector<core::BackupRecord> records;
    const core::Status s = rest.empty() ? backups.list(records) : backups.listFor(rest[0], records);
    if (!s) {
      printResult(out, "error", s.message(), "");
      return kExitFailed;
    }
    for (const core::BackupRecord& r : records) out << recordLine(r) << '\n';
    return kExitOk;
  }

  if (command == "show-audit") {
    if (rest.size() > 1) return usageError(out, err, "show-audit takes at most one count");
    std::size_t count = 100;
    if (!rest.empty()) {
      const auto n = parseId(rest[0]);
      if (!n || *n == 0 || *n > 10000) return usageError(out, err, "count must be between 1 and 10000");
      count = *n;
    }
    std::vector<core::AuditEntry> entries;
    if (const core::Status s = audit.readAll(entries); !s) {
      printResult(out, "error", s.message(), "");
      return kExitFailed;
    }
    const std::size_t first = entries.size() > count ? entries.size() - count : 0;
    for (std::size_t i = first; i < entries.size(); ++i) out << core::AuditLog::formatLine(entries[i]) << '\n';
    return kExitOk;
  }

  // Mutating commands.
  std::string optionError;
  RequestContext ctx;
  if (!takeConfirmFlag(rest, ctx.confirmCritical, optionError)) return usageError(out, err, optionError);
  ctx.uid = config.callerUid;
  if (const auto user = core::lookupUser(config.callerUid)) {
    ctx.user = user->name;
  } else {
    ctx.user = "uid:" + std::to_string(config.callerUid);
  }

  RootOperations ops(&backups, &audit, PathPolicy(config.protectedPaths, config.extraCriticalPaths));

  if (command == "edit") {
    if (rest.size() != 1) return usageError(out, err, "edit needs exactly one path");
    std::string content;
    char buffer[65536];
    while (in.read(buffer, sizeof buffer) || in.gcount() > 0) {
      content.append(buffer, static_cast<std::size_t>(in.gcount()));
      if (content.size() > RootOperations::kMaxContentBytes) {
        printResult(out, "error", "the new content is too large", "");
        return kExitFailed;
      }
    }
    return report(out, ops.editFile(ctx, rest[0], content));
  }

  if (command == "chmod") {
    if (rest.size() != 2) return usageError(out, err, "chmod needs a mode and a path");
    const auto mode = core::parseOctalMode(rest[0]);
    if (!mode) return usageError(out, err, "the mode must be 1-4 octal digits");
    return report(out, ops.changeMode(ctx, rest[1], *mode));
  }

  if (command == "chown") {
    if (rest.size() != 2) return usageError(out, err, "chown needs an owner spec and a path");
    const std::string& spec = rest[0];
    const std::size_t colon = spec.find(':');
    const std::string ownerText = spec.substr(0, colon);
    const std::string groupText = colon == std::string::npos ? std::string() : spec.substr(colon + 1);

    std::optional<std::uint32_t> uid, gid;
    if (!ownerText.empty()) {
      uid = parseId(ownerText);
      if (!uid) {
        const auto user = core::lookupUser(ownerText);
        if (!user) {
          printResult(out, "error", "unknown user '" + ownerText + "'", "");
          return kExitFailed;
        }
        uid = user->uid;
      }
    }
    if (!groupText.empty()) {
      gid = parseId(groupText);
      if (!gid) {
        const auto group = core::lookupGroup(groupText);
        if (!group) {
          printResult(out, "error", "unknown group '" + groupText + "'", "");
          return kExitFailed;
        }
        gid = group->gid;
      }
    }
    if (!uid && !gid) return usageError(out, err, "the owner spec names neither a user nor a group");
    return report(out, ops.changeOwner(ctx, rest[1], uid, gid));
  }

  // restore
  if (rest.size() != 1) return usageError(out, err, "restore needs exactly one backup id");
  return report(out, ops.restoreBackup(ctx, rest[0]));
}

}  // namespace screw::root
