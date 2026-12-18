// Wi-Fi / airplane / battery saver / brightness controls, tested with fake nmcli and powerprofilesctl scripts and a fake
// sysfs tree. These tests prove the command construction and parsing, not behaviour on real radios.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <chrono>
#include <functional>
#include <thread>

#include "system_controls.h"
#include "test_framework.h"

using screw::shell::BrightnessControl;
using screw::shell::SystemControls;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_system_controls";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
bool waitFor(const std::function<bool()>& pred, int ms = 5000) {
  ensureApp();
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (pred()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return pred();
}
void writeFile(const QString& path, const QString& body, bool exec = false) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  f.open(QIODevice::WriteOnly | QIODevice::Truncate);
  f.write(body.toUtf8());
  f.close();
  if (exec) f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}
QString readFile(const QString& path) {
  QFile f(path);
  return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
}  // namespace

SCREW_TEST(terse_parsing_handles_escaped_colons) {
  const auto f = SystemControls::splitTerse("yes:My\\:Net:80:WPA2");
  CHECK_EQ(f.size(), 4);
  CHECK(f[1] == "My:Net");
  CHECK(SystemControls::splitTerse("a\\\\b:c")[0] == "a\\b");
}

SCREW_TEST(wifi_list_is_merged_sorted_and_skips_hidden) {
  const auto l = SystemControls::parseWifiList(
      "no:Cafe:40:WPA2\nyes:Home:70:WPA2 WPA3\nno:Home:90:WPA2\nno::55:WPA2\nno:Open:30:--\nbroken line\n");
  CHECK_EQ(l.size(), 3);
  CHECK(l[0].ssid == "Home" && l[0].active && l[0].signal == 90);  // duplicates merged, active first
  CHECK(l[1].ssid == "Cafe");
  CHECK(l[2].ssid == "Open" && l[2].security.isEmpty());
}

SCREW_TEST(no_tools_is_unavailable) {
  ensureApp();
  const QByteArray old = qgetenv("PATH");
  qputenv("PATH", "/nonexistent");
  SystemControls c;
  qputenv("PATH", old);
  CHECK(!c.networkAvailable());
  CHECK(!c.powerProfilesAvailable());
  c.refresh();
  c.setWifiEnabled(true);
  c.setBatterySaver(true);
  waitFor([] { return false; }, 100);
  CHECK(!c.networkKnown());
  CHECK(!c.airplane());  // unknown is not "airplane on"
}

SCREW_TEST(nmcli_wifi_airplane_connect_disconnect) {
  ensureApp();
  QTemporaryDir dir;
  const QString d = dir.path();
  writeFile(d + "/radio", "enabled:enabled\n");
  writeFile(d + "/nmcli",
            "#!/bin/sh\necho \"$@\" >> " + d + "/args\n"
            "case \"$*\" in\n"
            "  *WIFI,WWAN*) cat " + d + "/radio;;\n"
            "  *\"radio wifi off\"*) echo disabled:enabled > " + d + "/radio;;\n"
            "  *\"radio all off\"*) echo disabled:disabled > " + d + "/radio;;\n"
            "  *\"radio all on\"*) echo enabled:enabled > " + d + "/radio;;\n"
            "  *\"wifi list\"*) printf 'yes:Home:70:WPA2\\nno:Cafe\\\\:Bar:40:WPA2\\n';;\n"
            "  *\"wifi connect Locked\"*) read pw; echo \"$pw\" > " + d + "/pw; exit 0;;\n"
            "  *\"wifi connect Wrong\"*) echo 'Error: Secrets were required, but not provided.'; exit 4;;\n"
            "  *\"-f DEVICE,TYPE,STATE\"*) printf 'lo:loopback:unmanaged\\nwlan0:wifi:connected\\n';;\n"
            "  *\"dev disconnect wlan0\"*) exit 0;;\n"
            "esac\n",
            true);
  SystemControls c({d + "/nmcli", "/nonexistent"});
  CHECK(c.networkAvailable());
  c.refresh();
  CHECK(waitFor([&] { return c.networkKnown() && !c.networks().isEmpty(); }));
  CHECK(c.wifiEnabled());
  CHECK(!c.airplane());
  CHECK(c.activeSsid() == "Home");
  CHECK_EQ(c.networks().size(), 2);
  CHECK(c.networks()[1].ssid == "Cafe:Bar");

  c.setWifiEnabled(false);
  CHECK(waitFor([&] { return !c.wifiEnabled(); }));
  c.setAirplane(true);
  CHECK(waitFor([&] { return c.airplane(); }));
  c.setAirplane(false);
  CHECK(waitFor([&] { return c.wifiEnabled() && !c.airplane(); }));

  bool done = false, ok = false;
  QString msg;
  QObject::connect(&c, &SystemControls::connectFinished, [&](const QString&, bool o, const QString& m) { done = true; ok = o; msg = m; });
  c.connectTo("Locked", "s3cret pass");
  CHECK(waitFor([&] { return done; }));
  CHECK(ok);
  CHECK(readFile(d + "/pw").trimmed() == "s3cret pass");              // the password arrived on stdin ...
  CHECK(!readFile(d + "/args").contains("s3cret"));                   // ... and never on the command line
  done = false;
  c.connectTo("Wrong", "x");
  CHECK(waitFor([&] { return done; }));
  CHECK(!ok);
  CHECK(msg.contains("Secrets were required"));
  done = false;
  c.connectTo("-evil", "x");  // option-looking names are refused, not passed to nmcli
  CHECK(done && !ok);
  CHECK(!readFile(d + "/args").contains("-evil"));

  c.disconnectWifi();
  CHECK(waitFor([&] { return readFile(d + "/args").contains("dev disconnect wlan0"); }));
}

SCREW_TEST(power_profile_battery_saver) {
  ensureApp();
  QTemporaryDir dir;
  const QString d = dir.path();
  writeFile(d + "/prof", "balanced\n");
  writeFile(d + "/powerprofilesctl",
            "#!/bin/sh\nif [ \"$1\" = get ]; then cat " + d + "/prof; fi\nif [ \"$1\" = set ]; then echo \"$2\" > " + d + "/prof; fi\n", true);
  SystemControls c({"/nonexistent", d + "/powerprofilesctl"});
  c.refresh();
  CHECK(waitFor([&] { return c.powerProfileKnown(); }));
  CHECK(!c.batterySaver());
  c.setBatterySaver(true);
  CHECK(waitFor([&] { return c.batterySaver(); }));
  c.setBatterySaver(false);
  CHECK(waitFor([&] { return !c.batterySaver(); }));
}

SCREW_TEST(brightness_reads_writes_and_never_goes_dark) {
  QTemporaryDir dir;
  const QString d = dir.path();
  BrightnessControl none(d);
  CHECK(!none.available());
  CHECK_EQ(none.percent(), -1);
  CHECK(!none.setPercent(50).isEmpty());
  writeFile(d + "/class/backlight/intel_backlight/max_brightness", "1000\n");
  writeFile(d + "/class/backlight/intel_backlight/brightness", "250\n");
  BrightnessControl b(d);
  CHECK(b.available());
  CHECK(b.writable());
  CHECK_EQ(b.percent(), 25);
  CHECK(b.setPercent(80).isEmpty());
  CHECK_EQ(b.percent(), 80);
  CHECK(b.setPercent(0).isEmpty());
  CHECK_EQ(b.percent(), 5);  // clamped: a black screen is never offered
}
