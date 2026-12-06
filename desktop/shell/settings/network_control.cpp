#include "network_control.h"

#include <QRegularExpression>
#include <QStandardPaths>

#include "../system_controls.h"
#include "../tool_runner.h"

namespace screw::settings {

using shell::SystemControls;

NetControl::NetControl(QString nmcli, QObject* parent) : QObject(parent), program_(std::move(nmcli)) {
  if (program_.isEmpty()) program_ = QStandardPaths::findExecutable("nmcli");
  reason_ = program_.isEmpty() ? "NetworkManager (nmcli) is not installed." : "Network information has not been read yet.";
}

bool NetControl::hasDevice(const QString& type) const {
  for (const NetDevice& d : devices_)
    if (d.type == type) return true;
  return false;
}

bool NetControl::validUuid(const QString& s) {
  static const QRegularExpression re("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$");
  return re.match(s).hasMatch();
}

QList<NetDevice> NetControl::parseDevices(const QString& terse) {
  QList<NetDevice> out;
  for (const QString& line : terse.split('\n', Qt::SkipEmptyParts)) {
    const QStringList f = SystemControls::splitTerse(line);
    if (f.size() < 3 || f[0].isEmpty()) continue;
    out.push_back({f[0], f[1], f[2], f.size() > 3 ? f[3] : QString()});
  }
  return out;
}

QList<NetProfile> NetControl::parseProfiles(const QString& terse) {
  QList<NetProfile> out;
  for (const QString& line : terse.split('\n', Qt::SkipEmptyParts)) {
    const QStringList f = SystemControls::splitTerse(line);
    if (f.size() < 3 || !validUuid(f[1])) continue;
    out.push_back({f[0], f[1], f[2], f.size() > 3 ? f[3] : QString()});
  }
  return out;
}

QMap<QString, NetDeviceInfo> NetControl::parseDeviceShow(const QString& terse) {
  // `nmcli -t dev show` prints KEY:VALUE lines, devices separated by a blank line; GENERAL.DEVICE starts a block.
  QMap<QString, NetDeviceInfo> out;
  NetDeviceInfo cur;
  auto flush = [&] {
    if (!cur.name.isEmpty()) out.insert(cur.name, cur);
    cur = {};
  };
  for (const QString& line : terse.split('\n')) {
    const int colon = line.indexOf(':');
    if (colon < 0) continue;
    QString key = line.left(colon);
    QString val = line.mid(colon + 1);
    val.replace("\\:", ":").replace("\\\\", "\\");
    key.remove(QRegularExpression("\\[\\d+\\]$"));
    if (key == "GENERAL.DEVICE") {
      flush();
      cur.name = val;
    } else if (key == "GENERAL.TYPE") cur.type = val;
    else if (key == "GENERAL.STATE") {
      static const QRegularExpression st("^\\d+ \\((.*)\\)$");  // "100 (connected)"
      const auto m = st.match(val);
      cur.state = m.hasMatch() ? m.captured(1) : val;
    }
    else if (key == "GENERAL.CONNECTION") cur.connection = val == "--" ? QString() : val;
    else if (key == "GENERAL.HWADDR") cur.hwAddress = val == "--" ? QString() : val;
    else if (key == "GENERAL.MTU") cur.mtu = val;
    else if (key == "IP4.GATEWAY") cur.gateway = val == "--" ? QString() : val;
    else if (key == "IP4.ADDRESS" && !val.isEmpty()) cur.ipv4 << val;
    else if (key == "IP6.ADDRESS" && !val.isEmpty()) cur.ipv6 << val;
    else if ((key == "IP4.DNS" || key == "IP6.DNS") && !val.isEmpty()) cur.dns << val;
  }
  flush();
  return out;
}

void NetControl::refresh() {
  if (!toolInstalled()) return;
  shell::runTool(this, program_, {"-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device"}, 6000, [this](const shell::ToolResult& r) {
    if (!r.started || !r.ok) {
      known_ = false;
      devices_.clear();
      profiles_.clear();
      reason_ = !r.started ? "nmcli could not be started: " + r.error
                           : (r.error.isEmpty() ? QString("NetworkManager did not answer.") : "NetworkManager is not available: " + r.error.section('\n', 0, 0));
      emit refreshed();
      return;
    }
    devices_ = parseDevices(r.output);
    shell::runTool(this, program_, {"-t", "-f", "NAME,UUID,TYPE,DEVICE", "connection", "show"}, 6000, [this](const shell::ToolResult& r2) {
      profiles_ = r2.ok ? parseProfiles(r2.output) : QList<NetProfile>();
      known_ = true;
      reason_.clear();
      emit refreshed();
    });
  });
}

void NetControl::loadDetails() {
  if (!toolInstalled()) return;
  shell::runTool(this, program_, {"-t", "device", "show"}, 8000, [this](const shell::ToolResult& r) {
    details_ = r.ok ? parseDeviceShow(r.output) : QMap<QString, NetDeviceInfo>();
    details_.remove("lo");
    emit detailsReady();
  });
}

QString NetControl::send(const QStringList& args) {
  if (!toolInstalled()) return reason_;
  shell::runTool(this, program_, args, 30000, [this](const shell::ToolResult& r) {
    emit applied(r.ok, r.ok ? QString() : (r.error.isEmpty() ? r.output.trimmed().left(160) : r.error.section('\n', 0, 0).left(160)));
    refresh();
  });
  return {};
}

QString NetControl::activate(const QString& uuid) {
  if (!validUuid(uuid)) return "Unknown connection.";
  return send({"connection", "up", "uuid", uuid});
}
QString NetControl::deactivate(const QString& uuid) {
  if (!validUuid(uuid)) return "Unknown connection.";
  return send({"connection", "down", "uuid", uuid});
}
QString NetControl::forget(const QString& uuid) {
  if (!validUuid(uuid)) return "Unknown connection.";
  return send({"connection", "delete", "uuid", uuid});
}
QString NetControl::connectDevice(const QString& device, bool on) {
  bool known = false;
  for (const NetDevice& d : devices_) known = known || (d.name == device && d.type == "ethernet");
  if (!known) return "Unknown network adapter.";
  return send({"device", on ? "connect" : "disconnect", device});
}

}  // namespace screw::settings
