// NetworkManager (nmcli) and Bluetooth (bluetoothctl) controls: parsing with real-format samples, command construction,
// validation and error handling with fake tool scripts that log their arguments.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <chrono>
#include <functional>
#include <thread>

#include "settings/bluetooth_control.h"
#include "settings/network_control.h"
#include "system_controls.h"
#include "sound_player.h"
#include "test_framework.h"
#include "tool_runner.h"

using namespace screw::settings;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_network_bluetooth";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
bool waitFor(const std::function<bool()>& pred, int ms = 6000) {
  ensureApp();
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (pred()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
  }
  return pred();
}
QString writeScript(const QString& dir, const QString& name, const QString& body) {
  const QString path = dir + "/" + name;
  QFile f(path);
  f.open(QIODevice::WriteOnly | QIODevice::Truncate);
  f.write(("#!/bin/sh\n" + body + "\n").toUtf8());
  f.close();
  QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner);
  return path;
}
QString readFile(const QString& path) {
  QFile f(path);
  return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
struct Applied {
  QList<QPair<bool, QString>> v;
  template <class Obj, class Sig>
  Applied(Obj* o, Sig sig) { QObject::connect(o, sig, o, [this](bool ok, const QString& e) { v.push_back({ok, e}); }); }
  int count() const { return static_cast<int>(v.size()); }
};
const char* kUuid1 = "11111111-2222-3333-4444-555555555555";
const char* kUuid2 = "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee";
}  // namespace

SCREW_TEST(net_parse_devices_profiles_and_details) {
  const auto devs = NetControl::parseDevices("eth0:ethernet:connected:Wired connection 1\nwlan0:wifi:disconnected:\nlo:loopback:unmanaged:\n\nbroken\n");
  CHECK_EQ(devs.size(), 3);
  CHECK(devs[0].connected() && devs[0].connection == "Wired connection 1");
  CHECK(!devs[1].connected() && devs[1].type == "wifi");
  const auto profs = NetControl::parseProfiles(QString("My Home:%1:802-11-wireless:wlan0\nwg\\:office:%2:wireguard:\nbad:not-a-uuid:vpn:\n").arg(kUuid1, kUuid2));
  CHECK_EQ(profs.size(), 2);  // the entry with an invalid UUID is dropped
  CHECK(profs[0].isWifi() && profs[0].active());
  CHECK(profs[1].name == "wg:office" && profs[1].isVpn() && !profs[1].active());
  const QString show =
      "GENERAL.DEVICE:eth0\nGENERAL.TYPE:ethernet\nGENERAL.HWADDR:02\\:FC\\:00\\:00\\:00\\:01\nGENERAL.MTU:1400\nGENERAL.STATE:100 (connected)\nGENERAL.CONNECTION:Wired\n"
      "IP4.ADDRESS[1]:192.0.2.2/24\nIP4.ADDRESS[2]:192.0.2.3/24\nIP4.GATEWAY:192.0.2.1\nIP4.DNS[1]:1.1.1.1\nIP6.ADDRESS[1]:fe80\\:\\:1/64\nIP6.GATEWAY:\n\n"
      "GENERAL.DEVICE:lo\nGENERAL.TYPE:loopback\nGENERAL.STATE:10 (unmanaged)\nGENERAL.CONNECTION:--\n";
  const auto d = NetControl::parseDeviceShow(show);
  CHECK_EQ(d.size(), 2);
  const NetDeviceInfo e = d.value("eth0");
  CHECK(e.hwAddress == "02:FC:00:00:00:01" && e.mtu == "1400" && e.state == "connected" && e.connection == "Wired");
  CHECK(e.ipv4.size() == 2 && e.ipv4[0] == "192.0.2.2/24" && e.gateway == "192.0.2.1" && e.dns == QStringList{"1.1.1.1"});
  CHECK(e.ipv6.size() == 1 && e.ipv6[0] == "fe80::1/64");
  CHECK(d.value("lo").connection.isEmpty() && d.value("lo").state == "unmanaged");
  CHECK(NetControl::parseDevices("").isEmpty() && NetControl::parseProfiles("junk").isEmpty() && NetControl::parseDeviceShow("junk").isEmpty());
}

SCREW_TEST(net_control_validates_and_builds_commands) {
  ensureApp();
  QTemporaryDir t;
  const QString log = t.path() + "/log.txt";
  const QString nm = writeScript(t.path(), "nmcli",
      "case \"$*\" in\n*DEVICE,TYPE,STATE,CONNECTION*) printf 'eth0:ethernet:connected:Wired\\nwlan0:wifi:disconnected:\\n';;\n"
      "*NAME,UUID,TYPE,DEVICE*) printf 'Wired:" + QString(kUuid1) + ":802-3-ethernet:eth0\\n';;\n*) echo \"$@\" >> '" + log + "';; esac");
  NetControl nc(nm);
  CHECK(nc.toolInstalled() && !nc.known());
  nc.refresh();
  CHECK(waitFor([&] { return nc.known(); }));
  CHECK_EQ(nc.devices().size(), 2);
  CHECK(nc.hasDevice("wifi") && !nc.hasDevice("bridge"));
  CHECK_EQ(nc.profiles().size(), 1);
  // Refused requests never run the tool: option injection, bad UUIDs, unknown/non-ethernet devices.
  CHECK(!nc.activate("--help").isEmpty());
  CHECK(!nc.forget("not-a-uuid").isEmpty());
  CHECK(!nc.deactivate("").isEmpty());
  CHECK(!nc.connectDevice("wlan0", true).isEmpty());  // Wi-Fi is not an Ethernet adapter
  CHECK(!nc.connectDevice("-h", true).isEmpty());
  CHECK(!QFile::exists(log));
  Applied applied(&nc, &NetControl::applied);
  auto step = [&](int n, const QString& expected) {
    CHECK(waitFor([&] { return applied.count() == n; }));
    CHECK(applied.v[n - 1].first);
    CHECK(readFile(log).trimmed() == expected);
    QFile::remove(log);
    return true;
  };
  CHECK(nc.activate(kUuid2).isEmpty());
  CHECK(step(1, QString("connection up uuid ") + kUuid2));
  CHECK(nc.deactivate(kUuid2).isEmpty());
  CHECK(step(2, QString("connection down uuid ") + kUuid2));
  CHECK(nc.forget(kUuid1).isEmpty());
  CHECK(step(3, QString("connection delete uuid ") + kUuid1));
  CHECK(nc.connectDevice("eth0", false).isEmpty());
  CHECK(step(4, "device disconnect eth0"));
}

SCREW_TEST(net_control_reports_missing_tool_dead_networkmanager_and_failures) {
  ensureApp();
  QTemporaryDir t;
  {
    const QByteArray oldPath = qgetenv("PATH");
    QTemporaryDir emptyBin;
    qputenv("PATH", emptyBin.path().toUtf8());
    NetControl nc;
    qputenv("PATH", oldPath);
    CHECK(!nc.toolInstalled() && nc.unavailableReason().contains("not installed"));
    nc.refresh();
    CHECK(!nc.activate(kUuid1).isEmpty());
  }
  {
    NetControl nc(writeScript(t.path(), "dead", "echo 'Error: NetworkManager is not running.' >&2; exit 8"));
    nc.refresh();
    CHECK(waitFor([&] { return !nc.unavailableReason().contains("not been read"); }));
    CHECK(!nc.known() && nc.unavailableReason().contains("NetworkManager is not running"));
  }
  {
    NetControl nc(t.path() + "/missing");
    nc.refresh();
    CHECK(waitFor([&] { return nc.unavailableReason().contains("could not be started"); }));
  }
  {  // A failing change is reported with nmcli's message.
    const QString nm = writeScript(t.path(), "fail", "case \"$*\" in *DEVICE,TYPE*) echo 'eth0:ethernet:connected:x';; *NAME,UUID*) ;; *) echo 'Error: Connection activation failed.' >&2; exit 4;; esac");
    NetControl nc(nm);
    nc.refresh();
    CHECK(waitFor([&] { return nc.known(); }));
    Applied applied(&nc, &NetControl::applied);
    CHECK(nc.activate(kUuid1).isEmpty());
    CHECK(waitFor([&] { return applied.count() == 1; }));
    CHECK(!applied.v[0].first && applied.v[0].second.contains("activation failed"));
  }
}

SCREW_TEST(bluetooth_parse_show_devices_and_info) {
  const auto c = BluetoothControl::parseShow("Controller AA:BB:CC:DD:EE:FF (public)\n\tName: host\n\tAlias: My Laptop\n\tPowered: yes\n\tDiscovering: no\n");
  CHECK(c.present && c.powered && !c.discovering && c.name == "My Laptop");
  CHECK(!BluetoothControl::parseShow("No default controller available\n").present);
  CHECK(!BluetoothControl::parseShow("").present);
  const auto devs = BluetoothControl::parseDevices("Device 00:11:22:33:44:55 Sony WH-1000XM4\nDevice 66:77:88:99:AA:BB 66-77-88-99-AA-BB\nDevice zz bad\ngarbage\nDevice 00:11:22:33:44:66\n");
  CHECK_EQ(devs.size(), 3);
  CHECK(devs[0].mac == "00:11:22:33:44:55" && devs[0].name == "Sony WH-1000XM4");
  CHECK(devs[2].name == devs[2].mac);  // unnamed devices show their address
  BtDevice d = devs[0];
  BluetoothControl::parseInfo("Device 00:11:22:33:44:55 (public)\n\tAlias: Headset\n\tIcon: audio-headset\n\tPaired: yes\n\tTrusted: yes\n\tConnected: no\n", d);
  CHECK(d.paired && d.trusted && !d.connected && d.icon == "audio-headset" && d.name == "Sony WH-1000XM4");
  CHECK(BluetoothControl::validMac("00:11:22:33:44:5f") && !BluetoothControl::validMac("--help") && !BluetoothControl::validMac("00:11:22:33:44") && !BluetoothControl::validMac("00:11:22:33:44:55; rm"));
}

SCREW_TEST(bluetooth_control_builds_commands_and_reports_state) {
  ensureApp();
  QTemporaryDir t;
  const QString log = t.path() + "/log.txt";
  const QString mac = "00:11:22:33:44:55";
  const QString bt = writeScript(t.path(), "bluetoothctl",
      "case \"$1\" in\nshow) printf 'Controller AA:BB:CC:DD:EE:FF (public)\\n\\tAlias: host\\n\\tPowered: yes\\n\\tDiscovering: no\\n';;\n"
      "devices) printf 'Device " + mac + " Headset\\nDevice 66:77:88:99:AA:BB Mouse\\n';;\n"
      "info) if [ \"$2\" = " + mac + " ]; then printf '\\tPaired: yes\\n\\tConnected: yes\\n\\tIcon: audio-headset\\n'; else printf '\\tPaired: no\\n\\tConnected: no\\n'; fi;;\n"
      "*) echo \"$@\" >> '" + log + "';; esac");
  BluetoothControl bc(bt);
  CHECK(bc.setPowered(true).contains("not been read"));  // nothing is sent before the state is known
  bc.refresh();
  CHECK(waitFor([&] { return bc.known() && bc.devices().size() == 2 && bc.devices()[1].mac == "66:77:88:99:AA:BB" && bc.devices()[0].connected; }));
  CHECK(bc.powered() && bc.adapterName() == "host");
  CHECK(bc.devices()[0].paired && bc.devices()[0].connected && !bc.devices()[1].paired);
  CHECK(!bc.connectDevice("--help", true).isEmpty());
  CHECK(!bc.pair("zz").isEmpty());
  CHECK(!bc.remove("00:11:22:33:44:55; ls").isEmpty());
  CHECK(!QFile::exists(log));
  Applied applied(&bc, &BluetoothControl::applied);
  auto step = [&](int n, const QString& expected) {
    CHECK(waitFor([&] { return applied.count() == n; }));
    CHECK(applied.v[n - 1].first);
    CHECK(readFile(log).trimmed() == expected);
    QFile::remove(log);
    CHECK(waitFor([&] { return bc.known() && bc.devices().size() == 2 && bc.devices()[0].paired; }));
    return true;
  };
  CHECK(bc.setPowered(false).isEmpty());
  CHECK(step(1, "power off"));
  CHECK(bc.connectDevice(mac, false).isEmpty());
  CHECK(step(2, "disconnect " + mac));
  CHECK(bc.remove(mac).isEmpty());
  CHECK(step(3, "remove " + mac));
  CHECK(bc.pair("66:77:88:99:AA:BB").isEmpty());
  CHECK(waitFor([&] { return applied.count() == 4; }));
  CHECK(applied.v[3].first);
  CHECK(readFile(log).trimmed() == "pair 66:77:88:99:AA:BB\ntrust 66:77:88:99:AA:BB\nconnect 66:77:88:99:AA:BB");
}

SCREW_TEST(bluetooth_control_reports_missing_service_adapter_and_failures) {
  ensureApp();
  QTemporaryDir t;
  {
    QTemporaryDir emptyBin;
    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", emptyBin.path().toUtf8());
    BluetoothControl bc;
    qputenv("PATH", oldPath);
    CHECK(!bc.toolInstalled() && bc.unavailableReason().contains("not installed"));
    bc.refresh();
  }
  {
    BluetoothControl bc(writeScript(t.path(), "noadapter", "echo 'No default controller available'"));
    bc.refresh();
    CHECK(waitFor([&] { return !bc.unavailableReason().contains("not been read"); }));
    CHECK(!bc.known() && bc.unavailableReason().contains("No Bluetooth adapter"));
  }
  {  // bluetoothd not running: bluetoothctl waits forever; the control must give up with a clear message
    BluetoothControl bc(writeScript(t.path(), "hang", "sleep 20"));
    bc.refresh();
    CHECK(waitFor([&] { return bc.unavailableReason().contains("bluetoothd"); }, 8000));
    CHECK(!bc.known());
  }
  {  // bluetoothctl reports failures on stdout with exit code 0
    const QString bt = writeScript(t.path(), "failing", "case \"$1\" in show) printf 'Controller AA:BB:CC:DD:EE:FF (public)\\n\\tPowered: yes\\n';; devices) ;; *) echo 'Failed to connect: org.bluez.Error.Failed';; esac");
    BluetoothControl bc(bt);
    bc.refresh();
    CHECK(waitFor([&] { return bc.known(); }));
    Applied applied(&bc, &BluetoothControl::applied);
    CHECK(bc.connectDevice("00:11:22:33:44:55", true).isEmpty());
    CHECK(waitFor([&] { return applied.count() == 1; }));
    CHECK(!applied.v[0].first && applied.v[0].second.contains("Failed to connect"));
  }
}
