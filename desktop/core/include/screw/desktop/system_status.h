#pragma once

#include <optional>
#include <string>
#include <vector>

namespace screw::desktop {

/// Status read straight from sysfs for the top bar and quick settings. Nothing is guessed: if the
/// kernel does not expose a battery, interface or backlight, the optional/empty result says so and
/// the UI hides the indicator. `sysRoot` exists so tests can point at a fixture tree.
struct BatteryStatus {
  int percent = 0;
  std::string state;  ///< "Charging", "Discharging", "Full", "Not charging" or "Unknown" (kernel wording).
  std::string device;
};
struct NetworkStatus {
  std::string interface;
  bool up = false;        ///< operstate == "up".
  bool wireless = false;  ///< Has a "wireless" or "phy80211" entry.
};
struct BacklightStatus {
  int percent = 0;
  std::string device;
  bool writable = false;  ///< The current user may write "brightness" (usually needs a udev rule).
};

std::optional<BatteryStatus> readBattery(const std::string& sysRoot = "/sys");
/// Physical-looking interfaces (loopback and virtual bridges/veth/docker are skipped), sorted by name.
std::vector<NetworkStatus> readNetworks(const std::string& sysRoot = "/sys");
std::optional<BacklightStatus> readBacklight(const std::string& sysRoot = "/sys");
/// Names of the ALSA sound cards the kernel reports (from <procRoot>/asound/cards); empty when there is none.
/// This only says that audio hardware exists: SCREW has no volume control yet, so the taskbar shows it read-only.
std::vector<std::string> readSoundCards(const std::string& procRoot = "/proc");

}  // namespace screw::desktop
