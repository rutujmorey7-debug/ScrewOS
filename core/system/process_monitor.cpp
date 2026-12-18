#include "screw/core/process_monitor.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>

#include "screw/core/file_utils.h"

namespace screw::core {

namespace {

template <typename T>
bool parseNumber(std::string_view s, T& out) {
  const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
  return ec == std::errc() && ptr == s.data() + s.size();
}

bool allDigits(const std::string& s) {
  return !s.empty() && std::all_of(s.begin(), s.end(),
                                   [](unsigned char c) { return std::isdigit(c) != 0; });
}

std::string readCmdline(const std::string& path) {
  std::optional<std::string> raw = readTextFile(path, 4096);
  if (!raw) return {};
  std::replace(raw->begin(), raw->end(), '\0', ' ');
  while (!raw->empty() && raw->back() == ' ') raw->pop_back();
  return *raw;
}

}  // namespace

std::optional<ProcessInfo> parseProcStat(std::string_view text, long pageSizeBytes) {
  const std::size_t open = text.find('(');
  const std::size_t close = text.rfind(')');
  if (open == std::string_view::npos || close == std::string_view::npos || close < open) {
    return std::nullopt;
  }

  ProcessInfo info;
  std::string_view pidText = text.substr(0, open);
  while (!pidText.empty() && pidText.back() == ' ') pidText.remove_suffix(1);
  if (!parseNumber(pidText, info.pid)) return std::nullopt;
  info.name = std::string(text.substr(open + 1, close - open - 1));

  // Remaining fields are numbered from 3 (state) in proc(5); tokens[n - 3].
  std::vector<std::string_view> tokens;
  std::string_view rest = text.substr(close + 1);
  std::size_t pos = 0;
  while (pos < rest.size()) {
    while (pos < rest.size() && std::isspace(static_cast<unsigned char>(rest[pos]))) ++pos;
    const std::size_t start = pos;
    while (pos < rest.size() && !std::isspace(static_cast<unsigned char>(rest[pos]))) ++pos;
    if (pos > start) tokens.push_back(rest.substr(start, pos - start));
  }
  if (tokens.size() < 22) return std::nullopt;  // need through field 24 (rss)

  if (tokens[0].size() != 1) return std::nullopt;
  info.state = tokens[0][0];
  long long rssPages = 0;
  if (!parseNumber(tokens[1], info.ppid) || !parseNumber(tokens[11], info.utimeTicks) ||
      !parseNumber(tokens[12], info.stimeTicks) || !parseNumber(tokens[17], info.threads) ||
      !parseNumber(tokens[19], info.startTimeTicks) || !parseNumber(tokens[21], rssPages)) {
    return std::nullopt;
  }
  if (rssPages < 0 || pageSizeBytes <= 0) return std::nullopt;
  info.rssKiB = static_cast<std::uint64_t>(rssPages) * static_cast<std::uint64_t>(pageSizeBytes) / 1024U;
  return info;
}

double cpuPercentFromTicks(unsigned long long deltaTicks, double elapsedSeconds, long clkTck) {
  if (!(elapsedSeconds > 0.0) || clkTck <= 0) return 0.0;
  return static_cast<double>(deltaTicks) / (elapsedSeconds * static_cast<double>(clkTck)) * 100.0;
}

ProcessMonitor::ProcessMonitor(std::string procRoot) : procRoot_(std::move(procRoot)) {}

std::vector<ProcessInfo> ProcessMonitor::sample() {
  namespace fs = std::filesystem;
  const auto now = std::chrono::steady_clock::now();
  const long pageSize = sysconf(_SC_PAGESIZE);
  const long clkTck = sysconf(_SC_CLK_TCK);
  const double elapsed =
      previousTime_ ? std::chrono::duration<double>(now - *previousTime_).count() : 0.0;

  std::vector<ProcessInfo> result;
  std::map<int, Previous> current;

  std::error_code ec;
  for (fs::directory_iterator it(procRoot_, fs::directory_options::skip_permission_denied, ec), end;
       !ec && it != end; it.increment(ec)) {
    const std::string name = it->path().filename().string();
    if (!allDigits(name)) continue;

    const std::optional<std::string> statText = readTextFile((it->path() / "stat").string(), 4096);
    if (!statText) continue;  // process exited between listing and reading
    std::optional<ProcessInfo> info = parseProcStat(*statText, pageSize);
    if (!info) continue;

    struct stat st {};
    if (::stat(it->path().c_str(), &st) == 0) info->uid = st.st_uid;
    info->cmdline = readCmdline((it->path() / "cmdline").string());

    const unsigned long long total = info->utimeTicks + info->stimeTicks;
    const auto prev = previous_.find(info->pid);
    if (prev != previous_.end() && prev->second.startTimeTicks == info->startTimeTicks &&
        total >= prev->second.totalTicks && previousTime_) {
      info->cpuPercent = cpuPercentFromTicks(total - prev->second.totalTicks, elapsed, clkTck);
    }
    current[info->pid] = {total, info->startTimeTicks};
    result.push_back(std::move(*info));
  }

  previous_ = std::move(current);
  previousTime_ = now;
  std::sort(result.begin(), result.end(),
            [](const ProcessInfo& a, const ProcessInfo& b) { return a.pid < b.pid; });
  return result;
}

}  // namespace screw::core
