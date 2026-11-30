#include "screw/desktop/system_status.h"

#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace screw::desktop {

namespace fs = std::filesystem;

namespace {

std::optional<std::string> readTrimmed(const fs::path& p) {
  std::ifstream in(p);
  std::string s;
  if (!in || !std::getline(in, s)) return std::nullopt;
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
  return s;
}

std::optional<long> readLong(const fs::path& p) {
  const auto s = readTrimmed(p);
  if (!s || s->empty()) return std::nullopt;
  char* end = nullptr;
  const long v = std::strtol(s->c_str(), &end, 10);
  if (end == nullptr || *end != '\0') return std::nullopt;
  return v;
}

std::vector<fs::path> children(const fs::path& dir) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) out.push_back(it->path());
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace

std::optional<BatteryStatus> readBattery(const std::string& sysRoot) {
  for (const auto& dir : children(fs::path(sysRoot) / "class/power_supply")) {
    if (readTrimmed(dir / "type").value_or("") != "Battery") continue;
    if (readTrimmed(dir / "scope").value_or("") == "Device") continue;  // peripherals (mouse, headset)
    const auto cap = readLong(dir / "capacity");
    if (!cap || *cap < 0 || *cap > 100) continue;
    return BatteryStatus{static_cast<int>(*cap), readTrimmed(dir / "status").value_or("Unknown"), dir.filename().string()};
  }
  return std::nullopt;
}

std::vector<NetworkStatus> readNetworks(const std::string& sysRoot) {
  std::vector<NetworkStatus> out;
  for (const auto& dir : children(fs::path(sysRoot) / "class/net")) {
    const std::string name = dir.filename().string();
    if (name == "lo") continue;
    std::error_code ec;
    const bool wireless = fs::exists(dir / "wireless", ec) || fs::exists(dir / "phy80211", ec);
    const bool physical = fs::exists(dir / "device", ec);  // virtual devices (bridges, veth, docker0) have none
    if (!physical && !wireless) continue;
    out.push_back({name, readTrimmed(dir / "operstate").value_or("") == "up", wireless});
  }
  return out;
}

std::optional<BacklightStatus> readBacklight(const std::string& sysRoot) {
  for (const auto& dir : children(fs::path(sysRoot) / "class/backlight")) {
    const auto cur = readLong(dir / "brightness"), max = readLong(dir / "max_brightness");
    if (!cur || !max || *max <= 0 || *cur < 0) continue;
    BacklightStatus b;
    b.percent = static_cast<int>(std::min<long>(100, (*cur * 100 + *max / 2) / *max));
    b.device = dir.filename().string();
    b.writable = ::access((dir / "brightness").c_str(), W_OK) == 0;
    return b;
  }
  return std::nullopt;
}

std::vector<std::string> readSoundCards(const std::string& procRoot) {
  std::vector<std::string> cards;
  std::ifstream in(procRoot + "/asound/cards");
  std::string line;
  while (std::getline(in, line)) {
    // "  0 [PCH            ]: HDA-Intel - HDA Intel PCH"  (the second, indented line describes the same card)
    const auto bracket = line.find('[');
    const auto close = line.find(']');
    if (bracket == std::string::npos || close == std::string::npos || close < bracket) continue;
    std::string name = line.substr(bracket + 1, close - bracket - 1);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    if (!name.empty() && cards.size() < 16) cards.push_back(name);
  }
  return cards;
}

}  // namespace screw::desktop
