#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace screw::core {

/// One process as reported by /proc/<pid>/stat (+ cmdline, + owner of /proc/<pid>).
struct ProcessInfo {
  int pid = 0;
  int ppid = 0;
  std::string name;          ///< "comm" (kernel-truncated to 15 chars).
  char state = '?';          ///< R, S, D, Z, T, ...
  unsigned long long utimeTicks = 0;      ///< User CPU time in clock ticks.
  unsigned long long stimeTicks = 0;      ///< Kernel CPU time in clock ticks.
  unsigned long long startTimeTicks = 0;  ///< Start time since boot, in ticks.
  long threads = 0;
  std::uint64_t rssKiB = 0;  ///< Resident set size.
  unsigned uid = 0;          ///< Owner of /proc/<pid> (the process's effective uid).
  std::string cmdline;       ///< Arguments joined by spaces; empty for kernel threads.
  /// CPU use since the previous sample (100 = one fully busy core). Empty for a
  /// process first seen in this sample.
  std::optional<double> cpuPercent;
};

/// Parses the text of /proc/<pid>/stat. The command name may contain spaces
/// and parentheses; the last ')' terminates it. `pageSizeBytes` converts the
/// RSS page count. Fills pid, ppid, name, state, times, threads, rssKiB.
/// Returns nullopt if the text is malformed.
std::optional<ProcessInfo> parseProcStat(std::string_view text, long pageSizeBytes);

/// CPU percentage from a tick delta: 100 means one core fully used.
/// Returns 0 for non-positive elapsed time or tick rate.
double cpuPercentFromTicks(unsigned long long deltaTicks, double elapsedSeconds, long clkTck);

/// Samples all processes and tracks CPU use between successive calls.
class ProcessMonitor {
 public:
  /// `procRoot` is "/proc" in production; tests point it at a fixture tree.
  explicit ProcessMonitor(std::string procRoot = "/proc");

  /// Returns all visible processes sorted by pid. Processes that exit while
  /// being read are skipped. cpuPercent is set for processes seen in the
  /// previous call (same pid and start time).
  std::vector<ProcessInfo> sample();

 private:
  struct Previous {
    unsigned long long totalTicks;
    unsigned long long startTimeTicks;
  };

  std::string procRoot_;
  std::map<int, Previous> previous_;
  std::optional<std::chrono::steady_clock::time_point> previousTime_;
};

}  // namespace screw::core
