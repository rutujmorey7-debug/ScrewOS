#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "screw/core/status.h"

namespace screw::core {

/// One audited action. Written as one line of JSON.
struct AuditEntry {
  std::chrono::system_clock::time_point time = std::chrono::system_clock::now();
  std::uint32_t uid = 0;  ///< The real user who asked for the action (not the elevated uid).
  std::string user;       ///< Name for `uid`, if known.
  std::string action;     ///< e.g. "edit-file", "chmod", "restore".
  std::string target;     ///< Path or unit the action applied to.
  std::string result;     ///< "ok", "failed" or "denied".
  std::string detail;     ///< Free-form, e.g. old and new mode, backup id, error text.
};

/// Append-only audit trail of privileged actions (SCREW Root Manager).
///
/// Format: one JSON object per line (see flat_json.h), with keys time, uid, user, action,
/// target, result and detail. Newlines and control characters inside values are escaped, so
/// a hostile file name can never forge an extra log line.
///
/// append() opens the file with O_APPEND, writes the entry with a single write(2) and fsyncs,
/// so an entry that was acknowledged survives a crash. The file is created with mode 0640.
/// The log is *tamper-evident only against accidents*: root can edit it. Shipping it to a
/// remote or write-once store is future work.
class AuditLog {
 public:
  explicit AuditLog(std::string path) : path_(std::move(path)) {}

  const std::string& path() const noexcept { return path_; }

  /// Appends one entry, creating the file and its directory (mode 0750) if needed.
  Status append(const AuditEntry& entry);

  /// Reads every well-formed entry in file order. Lines that cannot be parsed are skipped and
  /// counted in `skippedLines` (when non-null). A missing log file is an empty log.
  Status readAll(std::vector<AuditEntry>& out, std::size_t* skippedLines = nullptr) const;

  /// Serializes an entry as a single JSON line (no trailing newline).
  static std::string formatLine(const AuditEntry& entry);

  /// Parses a line produced by formatLine(). Returns nullopt if it is malformed or lacks a
  /// required key (time, uid, user, action, target, result).
  static std::optional<AuditEntry> parseLine(std::string_view line);

 private:
  std::string path_;
  std::mutex mutex_;
};

}  // namespace screw::core
