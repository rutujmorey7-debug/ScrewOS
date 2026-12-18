#include "screw/core/system_info.h"

#include <sys/utsname.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <sstream>

#include "screw/core/file_utils.h"

namespace screw::core {

namespace {

std::string_view trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

/// Calls fn(line) for each line of text.
template <typename Fn>
void forEachLine(std::string_view text, Fn&& fn) {
  std::size_t pos = 0;
  while (pos < text.size()) {
    std::size_t end = text.find('\n', pos);
    if (end == std::string_view::npos) end = text.size();
    fn(text.substr(pos, end - pos));
    pos = end + 1;
  }
}

std::optional<std::uint64_t> parseUnsigned(std::string_view s) {
  s = trim(s);
  if (s.empty()) return std::nullopt;
  std::uint64_t value = 0;
  const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
  if (ec != std::errc() || ptr != s.data() + s.size()) return std::nullopt;
  return value;
}

/// "  8023000 kB" -> 8023000
std::optional<std::uint64_t> parseKiBValue(std::string_view s) {
  s = trim(s);
  if (s.size() >= 2 && s.substr(s.size() - 2) == "kB") s = trim(s.substr(0, s.size() - 2));
  return parseUnsigned(s);
}

}  // namespace

std::optional<OsRelease> parseOsRelease(std::string_view text) {
  OsRelease os;
  bool sawName = false;
  forEachLine(text, [&](std::string_view rawLine) {
    const std::string_view line = trim(rawLine);
    if (line.empty() || line.front() == '#') return;
    const std::size_t eq = line.find('=');
    if (eq == std::string_view::npos) return;
    const std::string_view key = trim(line.substr(0, eq));
    std::string_view value = trim(line.substr(eq + 1));
    if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') &&
        value.back() == value.front()) {
      value = value.substr(1, value.size() - 2);
    }
    if (key == "PRETTY_NAME") {
      os.prettyName = std::string(value);
      sawName = true;
    } else if (key == "NAME") {
      os.name = std::string(value);
      sawName = true;
    } else if (key == "VERSION_ID") {
      os.version = std::string(value);
    } else if (key == "ID") {
      os.id = std::string(value);
    }
  });
  if (!sawName) return std::nullopt;
  if (os.prettyName.empty()) os.prettyName = os.name;
  return os;
}

std::optional<std::string> parseCpuModel(std::string_view text) {
  std::optional<std::string> model;
  forEachLine(text, [&](std::string_view line) {
    if (model) return;
    if (line.substr(0, 10) != "model name") return;
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos) return;
    const std::string_view value = trim(line.substr(colon + 1));
    if (!value.empty()) model = std::string(value);
  });
  return model;
}

std::optional<MemoryInfo> parseMemInfo(std::string_view text) {
  MemoryInfo info;
  bool sawTotal = false;
  forEachLine(text, [&](std::string_view line) {
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos) return;
    const std::string_view key = trim(line.substr(0, colon));
    const std::string_view rest = line.substr(colon + 1);
    if (key == "MemTotal") {
      if (const auto v = parseKiBValue(rest)) {
        info.totalKiB = *v;
        sawTotal = true;
      }
    } else if (key == "MemAvailable") {
      info.availableKiB = parseKiBValue(rest);
    } else if (key == "SwapTotal") {
      info.swapTotalKiB = parseKiBValue(rest);
    } else if (key == "SwapFree") {
      info.swapFreeKiB = parseKiBValue(rest);
    }
  });
  if (!sawTotal) return std::nullopt;
  return info;
}

std::optional<double> parseUptime(std::string_view text) {
  text = trim(text);
  const std::size_t space = text.find_first_of(" \t");
  const std::string_view first = text.substr(0, space);
  if (first.empty()) return std::nullopt;
  double value = 0.0;
  const auto [ptr, ec] = std::from_chars(first.data(), first.data() + first.size(), value);
  if (ec != std::errc() || ptr != first.data() + first.size() || value < 0.0) return std::nullopt;
  return value;
}

SystemSnapshot collectSystemSnapshot() {
  SystemSnapshot snap;

  char host[256] = {};
  if (gethostname(host, sizeof host - 1) == 0) {
    snap.hostname = std::string(host);
  } else {
    snap.errors.emplace_back("hostname: gethostname() failed");
  }

  struct utsname uts {};
  if (uname(&uts) == 0) {
    snap.kernel = KernelInfo{uts.sysname, uts.release, uts.machine};
  } else {
    snap.errors.emplace_back("kernel: uname() failed");
  }

  std::optional<std::string> osText = readTextFile("/etc/os-release");
  if (!osText) osText = readTextFile("/usr/lib/os-release");
  if (!osText) {
    snap.errors.emplace_back("os: cannot read /etc/os-release");
  } else if (!(snap.os = parseOsRelease(*osText))) {
    snap.errors.emplace_back("os: /etc/os-release has no NAME or PRETTY_NAME");
  }

  CpuInfo cpu;
  const long cores = sysconf(_SC_NPROCESSORS_ONLN);
  if (cores > 0) cpu.logicalCores = static_cast<unsigned>(cores);
  if (const auto cpuText = readTextFile("/proc/cpuinfo")) {
    if (const auto model = parseCpuModel(*cpuText)) cpu.model = *model;
  }
  if (cpu.logicalCores > 0 || !cpu.model.empty()) {
    snap.cpu = cpu;
  } else {
    snap.errors.emplace_back("cpu: no information available");
  }
  if (snap.cpu && snap.cpu->model.empty()) {
    snap.errors.emplace_back("cpu: /proc/cpuinfo has no 'model name' (common on non-x86)");
  }

  if (const auto memText = readTextFile("/proc/meminfo")) {
    if (!(snap.memory = parseMemInfo(*memText))) {
      snap.errors.emplace_back("memory: /proc/meminfo has no valid MemTotal");
    }
  } else {
    snap.errors.emplace_back("memory: cannot read /proc/meminfo");
  }

  if (const auto upText = readTextFile("/proc/uptime")) {
    if (!(snap.uptimeSeconds = parseUptime(*upText))) {
      snap.errors.emplace_back("uptime: cannot parse /proc/uptime");
    }
  } else {
    snap.errors.emplace_back("uptime: cannot read /proc/uptime");
  }

  return snap;
}

std::string formatDuration(double seconds) {
  if (!(seconds >= 0.0)) seconds = 0.0;  // also maps NaN to 0
  const auto total = static_cast<std::uint64_t>(seconds);
  const std::uint64_t days = total / 86400;
  const std::uint64_t hours = (total % 86400) / 3600;
  const std::uint64_t minutes = (total % 3600) / 60;
  const std::uint64_t secs = total % 60;

  std::ostringstream out;
  if (days > 0) {
    out << days << "d " << hours << "h " << minutes << "m";
  } else if (hours > 0) {
    out << hours << "h " << minutes << "m";
  } else if (minutes > 0) {
    out << minutes << "m " << secs << "s";
  } else {
    out << secs << "s";
  }
  return out.str();
}

std::string formatKiB(std::uint64_t kib) {
  char buf[32];
  if (kib < 1024) {
    std::snprintf(buf, sizeof buf, "%llu KiB", static_cast<unsigned long long>(kib));
  } else if (kib < 1024ULL * 1024ULL) {
    std::snprintf(buf, sizeof buf, "%.1f MiB", static_cast<double>(kib) / 1024.0);
  } else {
    std::snprintf(buf, sizeof buf, "%.1f GiB", static_cast<double>(kib) / (1024.0 * 1024.0));
  }
  return buf;
}

std::string formatSnapshot(const SystemSnapshot& s) {
  std::ostringstream out;
  const auto line = [&out](const char* label, const std::string& value) {
    out << label;
    for (std::size_t i = std::char_traits<char>::length(label); i < 10; ++i) out << ' ';
    out << value << '\n';
  };

  line("Host", s.hostname ? *s.hostname : "unavailable");
  line("OS", s.os ? s.os->prettyName : "unavailable");
  line("Kernel", s.kernel ? s.kernel->sysname + " " + s.kernel->release + " (" + s.kernel->machine + ")"
                          : "unavailable");
  if (s.cpu) {
    std::string cpu = s.cpu->model.empty() ? "model unknown" : s.cpu->model;
    cpu += " [" + std::to_string(s.cpu->logicalCores) + " logical cores]";
    line("CPU", cpu);
  } else {
    line("CPU", "unavailable");
  }
  if (s.memory) {
    std::string mem = formatKiB(s.memory->totalKiB) + " total";
    if (s.memory->availableKiB) mem += ", " + formatKiB(*s.memory->availableKiB) + " available";
    line("Memory", mem);
  } else {
    line("Memory", "unavailable");
  }
  line("Uptime", s.uptimeSeconds ? formatDuration(*s.uptimeSeconds) : "unavailable");

  for (const std::string& err : s.errors) out << "note: " << err << '\n';
  return out.str();
}

}  // namespace screw::core
