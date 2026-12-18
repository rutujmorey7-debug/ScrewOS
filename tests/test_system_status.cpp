#include <unistd.h>

#include <filesystem>
#include <fstream>

#include "screw/desktop/system_status.h"
#include "test_framework.h"

using namespace screw::desktop;
namespace fs = std::filesystem;

namespace {
void put(const fs::path& p, const std::string& text) {
  fs::create_directories(p.parent_path());
  std::ofstream(p) << text;
}
struct Sys {
  fs::path root;
  Sys() {
    root = fs::temp_directory_path() / ("screw-test-sys-" + std::to_string(::getpid()));
    fs::remove_all(root);
    fs::create_directories(root);
  }
  ~Sys() { fs::remove_all(root); }
};
}  // namespace

SCREW_TEST(status_noHardwareMeansNoIndicators) {
  Sys s;
  CHECK(!readBattery(s.root.string()).has_value());
  CHECK(readNetworks(s.root.string()).empty());
  CHECK(!readBacklight(s.root.string()).has_value());
  CHECK(!readBattery("/definitely/not/here").has_value());
}

SCREW_TEST(status_batteryIgnoresMainsAndPeripherals) {
  Sys s;
  put(s.root / "class/power_supply/AC/type", "Mains\n");
  put(s.root / "class/power_supply/hidpp_battery_0/type", "Battery\n");
  put(s.root / "class/power_supply/hidpp_battery_0/scope", "Device\n");
  put(s.root / "class/power_supply/hidpp_battery_0/capacity", "10\n");
  CHECK(!readBattery(s.root.string()).has_value());
  put(s.root / "class/power_supply/BAT0/type", "Battery\n");
  put(s.root / "class/power_supply/BAT0/capacity", "73\n");
  put(s.root / "class/power_supply/BAT0/status", "Discharging\n");
  const auto b = readBattery(s.root.string());
  CHECK(b.has_value());
  CHECK_EQ(b->percent, 73);
  CHECK_EQ(b->state, std::string("Discharging"));
  CHECK_EQ(b->device, std::string("BAT0"));
  put(s.root / "class/power_supply/BAT0/capacity", "garbage\n");
  CHECK(!readBattery(s.root.string()).has_value());  // unparsable = unavailable, never a made-up number
  put(s.root / "class/power_supply/BAT0/capacity", "250\n");
  CHECK(!readBattery(s.root.string()).has_value());
}

SCREW_TEST(status_networksSkipLoopbackAndVirtualDevices) {
  Sys s;
  put(s.root / "class/net/lo/operstate", "unknown\n");
  put(s.root / "class/net/docker0/operstate", "up\n");
  put(s.root / "class/net/eth0/device/x", "");
  put(s.root / "class/net/eth0/operstate", "down\n");
  put(s.root / "class/net/wlan0/wireless/x", "");
  put(s.root / "class/net/wlan0/operstate", "up\n");
  const auto nets = readNetworks(s.root.string());
  CHECK_EQ(nets.size(), static_cast<std::size_t>(2));
  CHECK_EQ(nets[0].interface, std::string("eth0"));
  CHECK(!nets[0].up && !nets[0].wireless);
  CHECK_EQ(nets[1].interface, std::string("wlan0"));
  CHECK(nets[1].up && nets[1].wireless);
}

SCREW_TEST(status_backlightPercentAndWritability) {
  Sys s;
  put(s.root / "class/backlight/intel_backlight/brightness", "480\n");
  put(s.root / "class/backlight/intel_backlight/max_brightness", "960\n");
  const auto b = readBacklight(s.root.string());
  CHECK(b.has_value());
  CHECK_EQ(b->percent, 50);
  put(s.root / "class/backlight/intel_backlight/max_brightness", "0\n");
  CHECK(!readBacklight(s.root.string()).has_value());  // no division by zero, no fake value
}

SCREW_TEST(status_soundCardsParsedFromProcAsound) {
  const auto dir = std::filesystem::temp_directory_path() / ("screw-snd-" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir / "asound");
  CHECK(screw::desktop::readSoundCards(dir.string()).empty());  // no cards file: no indicator
  { std::ofstream(dir / "asound" / "cards") << " 0 [PCH            ]: HDA-Intel - HDA Intel PCH\n                      HDA Intel PCH at 0x1 irq 30\n 1 [Loopback       ]: Loopback - Loopback\n"; }
  const auto cards = screw::desktop::readSoundCards(dir.string());
  CHECK_EQ(cards.size(), static_cast<std::size_t>(2));
  CHECK_EQ(cards[0], std::string("PCH"));
  { std::ofstream(dir / "asound" / "cards") << "--- no soundcards ---\n"; }
  CHECK(screw::desktop::readSoundCards(dir.string()).empty());
  std::filesystem::remove_all(dir);
}
