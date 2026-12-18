#include "screw/core/resource_monitor.h"

#include <algorithm>
#include <charconv>
#include <vector>

#include "screw/core/file_utils.h"

namespace screw::core {

namespace {

template <typename T>
bool parseNumber(std::string_view s, T& out) {
  const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
  return ec == std::errc() && ptr == s.data() + s.size();
}

std::vector<std::string_view> splitFields(std::string_view line) {
  std::vector<std::string_view> fields;
  std::size_t pos = 0;
  while (pos < line.size()) {
    while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) ++pos;
    const std::size_t start = pos;
    while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t') ++pos;
    if (pos > start) fields.push_back(line.substr(start, pos - start));
  }
  return fields;
}

}  // namespace

std::optional<CpuTimes> parseCpuTimes(std::string_view text) {
  std::size_t pos = 0;
  while (pos < text.size()) {
    std::size_t end = text.find('\n', pos);
    if (end == std::string_view::npos) end = text.size();
    const std::vector<std::string_view> f = splitFields(text.substr(pos, end - pos));
    pos = end + 1;
    if (f.empty() || f[0] != "cpu") continue;  // "cpu0", "cpu1", ... are per-core lines
    if (f.size() < 5) return std::nullopt;

    CpuTimes t;
    std::uint64_t* const slots[] = {&t.user, &t.nice, &t.system, &t.idle,
                                    &t.iowait, &t.irq, &t.softirq, &t.steal};
    for (std::size_t i = 0; i < 8 && i + 1 < f.size(); ++i) {
      if (!parseNumber(f[i + 1], *slots[i])) return std::nullopt;
    }
    return t;
  }
  return std::nullopt;
}

std::optional<double> cpuUsagePercent(const CpuTimes& previous, const CpuTimes& current) {
  if (current.total() <= previous.total() || current.idleAll() < previous.idleAll()) {
    return std::nullopt;
  }
  const double totalDelta = static_cast<double>(current.total() - previous.total());
  const double idleDelta = static_cast<double>(current.idleAll() - previous.idleAll());
  const double busy = (totalDelta - idleDelta) / totalDelta * 100.0;
  return std::clamp(busy, 0.0, 100.0);
}

std::optional<LoadAverage> parseLoadAvg(std::string_view text) {
  const std::vector<std::string_view> f = splitFields(text.substr(0, text.find('\n')));
  if (f.size() < 3) return std::nullopt;
  LoadAverage load;
  if (!parseNumber(f[0], load.one) || !parseNumber(f[1], load.five) || !parseNumber(f[2], load.fifteen)) {
    return std::nullopt;
  }
  return load;
}

ResourceMonitor::ResourceMonitor(std::string procRoot) : procRoot_(std::move(procRoot)) {}

ResourceSample ResourceMonitor::sample() {
  ResourceSample out;

  if (const auto text = readTextFile(procRoot_ + "/stat")) {
    if (const auto cpu = parseCpuTimes(*text)) {
      if (previousCpu_) out.cpuPercent = cpuUsagePercent(*previousCpu_, *cpu);
      previousCpu_ = *cpu;
    }
  }
  if (const auto text = readTextFile(procRoot_ + "/loadavg")) out.load = parseLoadAvg(*text);
  if (const auto text = readTextFile(procRoot_ + "/meminfo")) out.memory = parseMemInfo(*text);
  return out;
}

}  // namespace screw::core
