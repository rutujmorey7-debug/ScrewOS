#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace screw::core {

/// Fields from os-release(5).
struct OsRelease {
  std::string prettyName;  ///< PRETTY_NAME, falling back to NAME.
  std::string name;
  std::string version;
  std::string id;
};

/// Fields from uname(2).
struct KernelInfo {
  std::string sysname;
  std::string release;
  std::string machine;
};

struct CpuInfo {
  std::string model;           ///< "model name" from /proc/cpuinfo.
  unsigned logicalCores = 0;   ///< Online logical processors.
};

/// Values from /proc/meminfo, in KiB.
struct MemoryInfo {
  std::uint64_t totalKiB = 0;
  std::optional<std::uint64_t> availableKiB;
  std::optional<std::uint64_t> swapTotalKiB;
  std::optional<std::uint64_t> swapFreeKiB;
};

/// A point-in-time view of the running system. Every field is read from the
/// operating system; a field the system could not provide is left empty and an
/// explanation is added to `errors`. Nothing is estimated or invented.
struct SystemSnapshot {
  std::optional<std::string> hostname;
  std::optional<OsRelease> os;
  std::optional<KernelInfo> kernel;
  std::optional<CpuInfo> cpu;
  std::optional<MemoryInfo> memory;
  std::optional<double> uptimeSeconds;
  std::vector<std::string> errors;
};

// --- Parsers (pure functions, unit-tested against fixtures) ---------------

/// Parses os-release(5) text. Returns nullopt if neither PRETTY_NAME nor NAME is present.
std::optional<OsRelease> parseOsRelease(std::string_view text);

/// Returns the first "model name" entry of /proc/cpuinfo text.
std::optional<std::string> parseCpuModel(std::string_view text);

/// Parses /proc/meminfo text. Returns nullopt if MemTotal is missing or malformed.
std::optional<MemoryInfo> parseMemInfo(std::string_view text);

/// Parses /proc/uptime text (first field, seconds).
std::optional<double> parseUptime(std::string_view text);

// --- Collection -----------------------------------------------------------

/// Reads hostname, os-release, uname, /proc/cpuinfo, /proc/meminfo and /proc/uptime.
SystemSnapshot collectSystemSnapshot();

// --- Formatting -----------------------------------------------------------

/// "59s", "2m 5s", "1h 1m", "1d 1h 1m".
std::string formatDuration(double seconds);

/// Formats a size given in KiB: "512 KiB", "2.0 MiB", "7.7 GiB".
std::string formatKiB(std::uint64_t kib);

/// Multi-line human-readable report of a snapshot.
std::string formatSnapshot(const SystemSnapshot& snapshot);

}  // namespace screw::core
