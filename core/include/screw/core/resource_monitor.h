#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "screw/core/system_info.h"

namespace screw::core {

/// Cumulative CPU time counters (clock ticks) from the "cpu" line of /proc/stat.
struct CpuTimes {
  std::uint64_t user = 0, nice = 0, system = 0, idle = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;

  std::uint64_t total() const noexcept { return user + nice + system + idle + iowait + irq + softirq + steal; }
  std::uint64_t idleAll() const noexcept { return idle + iowait; }
};

struct LoadAverage {
  double one = 0.0, five = 0.0, fifteen = 0.0;
};

/// Parses the aggregate "cpu " line of /proc/stat. Older kernels may omit the
/// trailing columns (iowait onward); at least user, nice, system and idle are required.
std::optional<CpuTimes> parseCpuTimes(std::string_view procStatText);

/// Overall CPU busy percentage (0-100) between two samples. Returns nullopt if
/// the counters did not advance or went backwards.
std::optional<double> cpuUsagePercent(const CpuTimes& previous, const CpuTimes& current);

/// Parses /proc/loadavg.
std::optional<LoadAverage> parseLoadAvg(std::string_view text);

/// One reading of overall system resources.
struct ResourceSample {
  std::optional<double> cpuPercent;  ///< Empty on the first sample (needs a baseline).
  std::optional<LoadAverage> load;
  std::optional<MemoryInfo> memory;
};

/// Samples system-wide CPU, load and memory.
class ResourceMonitor {
 public:
  /// `procRoot` is "/proc" in production; tests point it at a fixture tree.
  explicit ResourceMonitor(std::string procRoot = "/proc");

  /// Reads current values. The first call has no cpuPercent; later calls
  /// report usage since the previous call.
  ResourceSample sample();

 private:
  std::string procRoot_;
  std::optional<CpuTimes> previousCpu_;
};

}  // namespace screw::core
