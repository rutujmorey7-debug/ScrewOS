#include "screw/root/root_client.h"

#include <unistd.h>

#include <cstdio>

#include "screw/core/flat_json.h"

namespace screw::root {

namespace {

// Interaction with the polkit dialog can take a while; the helper itself is quick.
constexpr std::chrono::milliseconds kMutatingTimeout{5 * 60 * 1000};
constexpr std::chrono::milliseconds kListingTimeout{2 * 60 * 1000};

std::string octalMode(unsigned mode) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%o", mode & 07777U);
  return buf;
}

std::string lastLine(const std::string& text) {
  std::size_t end = text.size();
  while (end > 0 && (text[end - 1] == '\n' || text[end - 1] == '\r')) --end;
  const std::size_t start = text.rfind('\n', end == 0 ? 0 : end - 1);
  return text.substr(start == std::string::npos ? 0 : start + 1, end - (start == std::string::npos ? 0 : start + 1));
}

std::string trimmed(const std::string& s) {
  std::size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\n' || s[a] == '\r' || s[a] == '\t')) ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\n' || s[b - 1] == '\r' || s[b - 1] == '\t')) --b;
  return s.substr(a, b - a);
}

std::optional<std::uint64_t> parseU64(const std::string& s) {
  if (s.empty()) return std::nullopt;
  char* end = nullptr;
  const unsigned long long v = std::strtoull(s.c_str(), &end, 10);
  return *end == '\0' ? std::optional<std::uint64_t>(v) : std::nullopt;
}

}  // namespace

RootClient::RootClient(std::string helperPath, Runner runner, bool elevate)
    : helper_(std::move(helperPath)), runner_(std::move(runner)), elevate_(elevate) {
  if (!runner_) {
    runner_ = [](const std::vector<std::string>& argv, std::chrono::milliseconds timeout, std::string_view input) {
      return core::runCommand(argv, timeout, input);
    };
  }
}

std::vector<std::string> RootClient::buildArgv(const std::vector<std::string>& helperArgs) const {
  std::vector<std::string> argv;
  if (elevate_) argv.emplace_back("pkexec");
  argv.push_back(helper_);
  argv.insert(argv.end(), helperArgs.begin(), helperArgs.end());
  return argv;
}

ClientResult RootClient::run(const std::vector<std::string>& helperArgs, std::string_view input,
                             std::chrono::milliseconds timeout) {
  ClientResult result;
  const core::CommandResult cmd = runner_(buildArgv(helperArgs), timeout, input);

  if (!cmd.started) {
    result.message = cmd.startError.empty() ? "cannot start the privileged helper" : cmd.startError;
    if (elevate_) result.message += " (is polkit's pkexec installed?)";
    return result;
  }
  if (cmd.timedOut) {
    result.message = "timed out waiting for the privileged helper";
    return result;
  }
  // pkexec: 126 = not authorized or the dialog was dismissed, 127 = authentication could not be obtained.
  if (elevate_ && cmd.exitCode == 126) {
    result.cancelled = true;
    result.message = "administrator authorization was declined or the dialog was dismissed";
    return result;
  }
  if (elevate_ && cmd.exitCode == 127) {
    result.cancelled = true;
    result.message = "administrator authentication failed";
    return result;
  }

  const auto fields = core::parseFlatJson(lastLine(cmd.stdoutText));
  if (!fields || fields->find("status") == fields->end()) {
    std::string detail = trimmed(cmd.stderrText);
    if (detail.empty()) detail = "exit code " + std::to_string(cmd.exitCode);
    result.message = "unexpected reply from the privileged helper: " + detail;
    return result;
  }
  const std::string& status = fields->at("status");
  if (const auto it = fields->find("message"); it != fields->end()) result.message = it->second;
  if (const auto it = fields->find("backup_id"); it != fields->end()) result.backupId = it->second;
  result.ok = status == "ok" && cmd.exitCode == 0;
  result.denied = status == "denied";
  return result;
}

ClientResult RootClient::editFile(const std::string& path, std::string_view content, bool confirmCritical) {
  std::vector<std::string> args{"edit"};
  if (confirmCritical) args.emplace_back("--confirm-critical");
  args.push_back(path);
  return run(args, content, kMutatingTimeout);
}

ClientResult RootClient::changeMode(const std::string& path, unsigned mode, bool confirmCritical) {
  std::vector<std::string> args{"chmod"};
  if (confirmCritical) args.emplace_back("--confirm-critical");
  args.push_back(octalMode(mode));
  args.push_back(path);
  return run(args, {}, kMutatingTimeout);
}

ClientResult RootClient::changeOwner(const std::string& path, std::optional<std::uint32_t> uid,
                                     std::optional<std::uint32_t> gid, bool confirmCritical) {
  if (!uid && !gid) {
    ClientResult r;
    r.message = "neither a new owner nor a new group was given";
    return r;
  }
  std::vector<std::string> args{"chown"};
  if (confirmCritical) args.emplace_back("--confirm-critical");
  args.push_back((uid ? std::to_string(*uid) : std::string()) + (gid ? ":" + std::to_string(*gid) : std::string()));
  args.push_back(path);
  return run(args, {}, kMutatingTimeout);
}

ClientResult RootClient::restoreBackup(const std::string& backupId, bool confirmCritical) {
  std::vector<std::string> args{"restore"};
  if (confirmCritical) args.emplace_back("--confirm-critical");
  args.push_back(backupId);
  return run(args, {}, kMutatingTimeout);
}

core::Status RootClient::runListing(const std::vector<std::string>& helperArgs, std::string& stdoutText) {
  const core::CommandResult cmd = runner_(buildArgv(helperArgs), kListingTimeout, {});
  if (!cmd.started) return core::Status::failure(cmd.startError);
  if (cmd.timedOut) return core::Status::failure("timed out waiting for the privileged helper");
  if (elevate_ && (cmd.exitCode == 126 || cmd.exitCode == 127)) {
    return core::Status::failure("administrator authorization was declined or failed");
  }
  if (cmd.exitCode != 0) {
    const auto fields = core::parseFlatJson(lastLine(cmd.stdoutText));
    if (fields && fields->count("message")) return core::Status::failure(fields->at("message"));
    return core::Status::failure("the privileged helper failed (exit code " + std::to_string(cmd.exitCode) + ")");
  }
  stdoutText = cmd.stdoutText;
  return core::Status::success();
}

core::Status RootClient::listBackups(std::vector<core::BackupRecord>& out, const std::optional<std::string>& path) {
  std::vector<std::string> args{"list-backups"};
  if (path) args.push_back(*path);
  std::string text;
  if (core::Status s = runListing(args, text); !s) return s;

  std::vector<core::BackupRecord> records;
  std::size_t pos = 0;
  while (pos < text.size()) {
    std::size_t end = text.find('\n', pos);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(pos, end - pos);
    pos = end + 1;
    if (line.empty()) continue;
    const auto f = core::parseFlatJson(line);
    if (!f) return core::Status::failure("unreadable backup list from the helper");
    core::BackupRecord r;
    const auto mode = parseU64(f->count("mode") ? f->at("mode") : "");
    const auto uid = parseU64(f->count("uid") ? f->at("uid") : "");
    const auto gid = parseU64(f->count("gid") ? f->at("gid") : "");
    const auto size = parseU64(f->count("size") ? f->at("size") : "");
    const auto time = parseU64(f->count("time") ? f->at("time") : "");
    if (!f->count("id") || !f->count("path") || !mode || !uid || !gid || !size || !time) {
      return core::Status::failure("incomplete backup record from the helper");
    }
    r.id = f->at("id");
    r.originalPath = f->at("path");
    r.mode = static_cast<unsigned>(*mode);
    r.uid = static_cast<std::uint32_t>(*uid);
    r.gid = static_cast<std::uint32_t>(*gid);
    r.sizeBytes = *size;
    r.sha256 = f->count("sha256") ? f->at("sha256") : "";
    r.reason = f->count("reason") ? f->at("reason") : "";
    r.time = std::chrono::system_clock::from_time_t(static_cast<std::time_t>(*time));
    records.push_back(std::move(r));
  }
  out = std::move(records);
  return core::Status::success();
}

core::Status RootClient::recentAudit(std::vector<core::AuditEntry>& out, std::size_t count) {
  std::string text;
  if (core::Status s = runListing({"show-audit", std::to_string(count)}, text); !s) return s;
  std::vector<core::AuditEntry> entries;
  std::size_t pos = 0;
  while (pos < text.size()) {
    std::size_t end = text.find('\n', pos);
    if (end == std::string::npos) end = text.size();
    const std::string_view line(text.data() + pos, end - pos);
    pos = end + 1;
    if (line.empty()) continue;
    if (auto entry = core::AuditLog::parseLine(line)) entries.push_back(std::move(*entry));
  }
  out = std::move(entries);
  return core::Status::success();
}

}  // namespace screw::root
