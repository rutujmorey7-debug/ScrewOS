// Phase 5 logic: firewall state files, apt update parsing, environment.d files, security and gaming detection against fixture trees.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <cstdio>

#include "settings/phase5.h"
#include "test_framework.h"

using namespace screw::settings;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_phase5";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
void put(const QString& path, const QByteArray& data) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  f.open(QIODevice::WriteOnly);
  f.write(data);
}
}  // namespace

SCREW_TEST(firewall_state_reads_marker_and_ports_and_ignores_junk) {
  ensureApp();
  QTemporaryDir t;
  const QString r = t.path();
  CHECK(!readFirewallState(r).enabled);
  put(r + "/var/lib/screw/firewall.enabled", "1\n");
  put(r + "/etc/screw/firewall.ports", "tcp 22\nudp 5000\nicmp 9\ntcp 99999\ntcp 22;rm\n\ntcp 8080\n");
  const FirewallState s = readFirewallState(r);
  CHECK(s.enabled);
  CHECK_EQ(s.ports.size(), 3);
  CHECK(s.ports[0].first == "tcp" && s.ports[0].second == 22);
  CHECK(s.ports[2].second == 8080);
  CHECK(!s.nftPresent);
  put(r + "/usr/sbin/nft", "x");
  QFile::setPermissions(r + "/usr/sbin/nft", QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  CHECK(readFirewallState(r).nftPresent);
  CHECK(validFirewallPort("tcp", "1") && validFirewallPort("udp", "65535"));
  CHECK(!validFirewallPort("tcp", "0") && !validFirewallPort("tcp", "65536") && !validFirewallPort("icmp", "5") && !validFirewallPort("tcp", "-1") && !validFirewallPort("tcp", "1 2") && !validFirewallPort("tcp", ""));
}

SCREW_TEST(apt_upgradable_list_parses) {
  const QString text =
      "Listing... Done\n"
      "libssl3t64/noble-updates,noble-security 3.0.13-0ubuntu3.5 amd64 [upgradable from: 3.0.13-0ubuntu3.4]\n"
      "g++-13/noble-updates 13.3.0-6ubuntu2~24.04 amd64 [upgradable from: 13.2.0-23ubuntu4]\n"
      "WARNING: apt does not have a stable CLI interface.\n"
      "garbage line\n";
  const auto u = parseUpgradable(text);
  CHECK_EQ(u.size(), 2);
  CHECK(u[0].name == "libssl3t64" && u[0].newVersion == "3.0.13-0ubuntu3.5" && u[0].oldVersion == "3.0.13-0ubuntu3.4");
  CHECK(u[1].name == "g++-13");
  CHECK(parseUpgradable("").isEmpty());
  QTemporaryDir t;
  CHECK(!rebootRequired(t.path()));
  put(t.path() + "/run/reboot-required", "*** System restart required ***\n");
  CHECK(rebootRequired(t.path()));
  CHECK_EQ(lastAptUpdate(t.path()), 0);
  put(t.path() + "/var/lib/apt/periodic/update-success-stamp", "");
  CHECK(lastAptUpdate(t.path()) > 1000000);
}

SCREW_TEST(environment_file_round_trips_and_rejects_bad_input) {
  ensureApp();
  CHECK(validEnvName("PATH") && validEnvName("_x1") && !validEnvName("1A") && !validEnvName("A-B") && !validEnvName("") && !validEnvName("A=B") && !validEnvName("A B"));
  QString why;
  CHECK(validEnvValue("/opt/bin:${PATH}", &why));
  CHECK(!validEnvValue("a\nb", &why) && !why.isEmpty());
  CHECK(!validEnvValue(QString(5000, 'x')));
  const QList<EnvVar> v = {{"EDITOR", "code --wait"}, {"QUOTED", "say \"hi\" \\ there"}, {"EMPTY", ""}};
  const QString text = serializeEnvFile(v);
  const auto back = parseEnvFile(text);
  CHECK_EQ(back.size(), 3);
  CHECK(back[1].value == "say \"hi\" \\ there");
  CHECK(back[2].value.isEmpty());
  // Hostile lines in a hand-edited file are dropped, not executed or kept.
  const auto hostile = parseEnvFile("OK=1\nbad name=2\n=3\n# c\nX=\"a\"\n$(id)=4\n");
  CHECK_EQ(hostile.size(), 2);
  QTemporaryDir t;
  QString err;
  CHECK(saveEnvFile(t.path(), v, &err));
  CHECK(QFileInfo::exists(envFilePath(t.path())));
  QFile f(envFilePath(t.path()));
  f.open(QIODevice::ReadOnly);
  CHECK_EQ(parseEnvFile(QString::fromUtf8(f.readAll())).size(), 3);
  CHECK(!saveEnvFile("/proc/definitely/not/writable", v, &err) && !err.isEmpty());
}

SCREW_TEST(security_status_comes_from_the_fixture_tree) {
  ensureApp();
  QTemporaryDir t;
  const QString r = t.path();
  CHECK(readSecureBoot(r) == SecureBoot::NotEfi);
  QDir().mkpath(r + "/sys/firmware/efi/efivars");
  CHECK(readSecureBoot(r) == SecureBoot::Unknown);
  put(r + "/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c", QByteArray("\x06\x00\x00\x00\x01", 5));
  CHECK(readSecureBoot(r) == SecureBoot::Enabled);
  put(r + "/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c", QByteArray("\x06\x00\x00\x00\x00", 5));
  CHECK(readSecureBoot(r) == SecureBoot::Disabled);
  CHECK_EQ(countCryptDevices(R"({"blockdevices":[{"name":"sda","type":"disk","children":[{"name":"sda2","type":"part","children":[{"name":"luks","type":"crypt"}]}]},{"name":"sdb","type":"disk"}]})"), 1);
  CHECK_EQ(countCryptDevices(R"({"blockdevices":[]})"), 0);
  CHECK_EQ(countCryptDevices("nonsense"), -1);
  CHECK_EQ(videoDeviceCount(r), 0);
  put(r + "/dev/video0", "");
  put(r + "/dev/video1", "");
  put(r + "/dev/videoX", "");
  CHECK_EQ(videoDeviceCount(r), 2);
  CHECK(!soundCardPresent(r));
  put(r + "/proc/asound/cards", " 0 [PCH            ]: HDA-Intel - HDA Intel PCH\n");
  CHECK(soundCardPresent(r));
  put(r + "/proc/asound/cards", "--- no soundcards ---\n");
  CHECK(!soundCardPresent(r));
  CHECK(!locationServicePresent(r));
}

SCREW_TEST(gaming_detection_reads_controllers_gpus_and_proton) {
  ensureApp();
  const QString devices =
      "I: Bus=0003 Vendor=045e Product=028e Version=0110\nN: Name=\"Microsoft X-Box 360 pad\"\nH: Handlers=event5 js0\n\n"
      "I: Bus=0011 Vendor=0001 Product=0001 Version=ab41\nN: Name=\"AT Translated Set 2 keyboard\"\nH: Handlers=sysrq kbd event3 leds\n\n"
      "I: Bus=0003 Vendor=054c Product=09cc Version=8111\nN: Name=\"Sony DualShock 4\"\nH: Handlers=event6 js1\n";
  const QStringList c = parseControllers(devices);
  CHECK_EQ(c.size(), 2);
  CHECK(c.contains("Microsoft X-Box 360 pad") && c.contains("Sony DualShock 4"));
  QTemporaryDir t;
  const QString r = t.path();
  put(r + "/proc/bus/input/devices", devices.toUtf8());
  put(r + "/sys/class/drm/card0/device/vendor", "0x1002\n");
  put(r + "/sys/class/drm/card1/device/vendor", "0x8086\n");
  put(r + "/usr/lib/x86_64-linux-gnu/libvulkan.so.1", "x");
  put(r + "/usr/bin/gamemoderun", "x");
  QFile::setPermissions(r + "/usr/bin/gamemoderun", QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  QDir().mkpath(r + "/home/u/.steam/steam/compatibilitytools.d/GE-Proton9-1");
  QDir().mkpath(r + "/home/u/.steam/steam/compatibilitytools.d/other-tool");
  const GamingStatus g = detectGaming(r, "/home/u");
  CHECK(g.gamemode && !g.mangohud && g.vulkan && g.steam);
  CHECK_EQ(g.gpus.size(), 2);
  CHECK(g.gpus[0].startsWith("AMD") && g.gpus[1].startsWith("Intel"));
  CHECK_EQ(g.protonTools.size(), 1);
  CHECK(g.protonTools[0] == "GE-Proton9-1");
  CHECK_EQ(g.controllers.size(), 2);
  const GamingStatus empty = detectGaming(QTemporaryDir().path() + "/none", "/home/u");
  CHECK(!empty.gamemode && !empty.steam && empty.gpus.isEmpty() && empty.controllers.isEmpty());
}
