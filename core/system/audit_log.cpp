#include "screw/core/audit_log.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>

#include "screw/core/file_utils.h"
#include "screw/core/flat_json.h"

namespace screw::core {

namespace {

std::string formatTime(std::chrono::system_clock::time_point tp) {
  using namespace std::chrono;
  const auto secs = time_point_cast<seconds>(tp);
  const auto millis = duration_cast<milliseconds>(tp - secs).count();
  const std::time_t tt = system_clock::to_time_t(secs);
  std::tm tm{};
  gmtime_r(&tt, &tm);
  char buf[128];  // sized for the worst case of every int field, which the compiler cannot bound
  std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02d.%03lldZ", tm.tm_year + 1900, tm.tm_mon + 1,
                tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, static_cast<long long>(millis));
  return buf;
}

std::optional<std::chrono::system_clock::time_point> parseTime(const std::string& text) {
  int y, mo, d, h, mi, s;
  int ms = 0;
  char tail = 0;
  if (std::sscanf(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d.%3d%c", &y, &mo, &d, &h, &mi, &s, &ms, &tail) != 8 ||
      tail != 'Z') {
    return std::nullopt;
  }
  if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || s > 60) return std::nullopt;
  std::tm tm{};
  tm.tm_year = y - 1900;
  tm.tm_mon = mo - 1;
  tm.tm_mday = d;
  tm.tm_hour = h;
  tm.tm_min = mi;
  tm.tm_sec = s;
  const std::time_t tt = timegm(&tm);
  if (tt == static_cast<std::time_t>(-1)) return std::nullopt;
  return std::chrono::system_clock::from_time_t(tt) + std::chrono::milliseconds(ms);
}

}  // namespace

std::string AuditLog::formatLine(const AuditEntry& e) {
  return toFlatJson({JsonField::string("time", formatTime(e.time)), JsonField::number("uid", e.uid),
                     JsonField::string("user", e.user), JsonField::string("action", e.action),
                     JsonField::string("target", e.target), JsonField::string("result", e.result),
                     JsonField::string("detail", e.detail)});
}

std::optional<AuditEntry> AuditLog::parseLine(std::string_view line) {
  const auto fields = parseFlatJson(line);
  if (!fields) return std::nullopt;
  for (const char* key : {"time", "uid", "user", "action", "target", "result"}) {
    if (fields->find(key) == fields->end()) return std::nullopt;
  }

  AuditEntry e;
  const auto time = parseTime(fields->at("time"));
  if (!time) return std::nullopt;
  e.time = *time;

  const std::string& uidText = fields->at("uid");
  char* end = nullptr;
  errno = 0;
  const unsigned long long uid = std::strtoull(uidText.c_str(), &end, 10);
  if (errno != 0 || end == uidText.c_str() || *end != '\0' || uid > 0xFFFFFFFFULL) return std::nullopt;
  e.uid = static_cast<std::uint32_t>(uid);

  e.user = fields->at("user");
  e.action = fields->at("action");
  e.target = fields->at("target");
  e.result = fields->at("result");
  if (const auto it = fields->find("detail"); it != fields->end()) e.detail = it->second;
  return e;
}

Status AuditLog::append(const AuditEntry& entry) {
  if (path_.empty()) return Status::failure("audit log path is empty");
  const std::string line = formatLine(entry) + "\n";

  std::lock_guard<std::mutex> lock(mutex_);

  const std::filesystem::path p(path_);
  if (p.has_parent_path()) {
    std::error_code ec;
    if (!std::filesystem::exists(p.parent_path(), ec)) {
      std::filesystem::create_directories(p.parent_path(), ec);
      if (ec) {
        return Status::failure("cannot create audit log directory '" + p.parent_path().string() +
                               "': " + ec.message());
      }
      ::chmod(p.parent_path().c_str(), 0750);
    }
  }

  const int fd = ::open(path_.c_str(), O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0640);
  if (fd < 0) {
    return Status::failure("cannot open audit log '" + path_ + "': " + std::strerror(errno));
  }

  const char* data = line.data();
  std::size_t left = line.size();
  while (left > 0) {
    const ssize_t n = ::write(fd, data, left);
    if (n < 0) {
      if (errno == EINTR) continue;
      const int err = errno;
      ::close(fd);
      return Status::failure(std::string("cannot write audit log: ") + std::strerror(err));
    }
    data += n;
    left -= static_cast<std::size_t>(n);
  }
  if (::fsync(fd) != 0) {
    const int err = errno;
    ::close(fd);
    return Status::failure(std::string("cannot sync audit log: ") + std::strerror(err));
  }
  ::close(fd);
  return Status::success();
}

Status AuditLog::readAll(std::vector<AuditEntry>& out, std::size_t* skippedLines) const {
  out.clear();
  if (skippedLines != nullptr) *skippedLines = 0;

  std::error_code ec;
  if (!std::filesystem::exists(path_, ec)) return Status::success();  // no log yet

  const std::optional<std::string> text = readTextFile(path_, 256U << 20);
  if (!text) return Status::failure("cannot read audit log '" + path_ + "'");

  std::size_t pos = 0;
  while (pos < text->size()) {
    std::size_t end = text->find('\n', pos);
    if (end == std::string::npos) end = text->size();
    const std::string_view line(text->data() + pos, end - pos);
    pos = end + 1;
    if (line.empty()) continue;
    if (auto entry = parseLine(line)) {
      out.push_back(std::move(*entry));
    } else if (skippedLines != nullptr) {
      ++*skippedLines;
    }
  }
  return Status::success();
}

}  // namespace screw::core
