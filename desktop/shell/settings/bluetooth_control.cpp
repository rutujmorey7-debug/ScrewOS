#include "bluetooth_control.h"

#include <QRegularExpression>
#include <QStandardPaths>

#include "../tool_runner.h"

namespace screw::settings {

BluetoothControl::BluetoothControl(QString program, QObject* parent) : QObject(parent), program_(std::move(program)) {
  if (program_.isEmpty()) program_ = QStandardPaths::findExecutable("bluetoothctl");
  reason_ = program_.isEmpty() ? "Bluetooth tools (bluetoothctl, part of BlueZ) are not installed." : "Bluetooth has not been read yet.";
}

bool BluetoothControl::validMac(const QString& mac) {
  static const QRegularExpression re("^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$");
  return re.match(mac).hasMatch();
}

BluetoothControl::Controller BluetoothControl::parseShow(const QString& text) {
  Controller c;
  for (const QString& raw : text.split('\n')) {
    const QString line = raw.trimmed();
    if (line.startsWith("Controller ")) c.present = true;
    else if (line.startsWith("Powered:")) c.powered = line.contains("yes");
    else if (line.startsWith("Discovering:")) c.discovering = line.contains("yes");
    else if (line.startsWith("Alias:")) c.name = line.mid(6).trimmed();
  }
  return c;
}

QList<BtDevice> BluetoothControl::parseDevices(const QString& text) {
  static const QRegularExpression re("^Device\\s+((?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2})\\s*(.*)$");
  QList<BtDevice> out;
  for (const QString& line : text.split('\n')) {
    const auto m = re.match(line.trimmed());
    if (!m.hasMatch()) continue;
    BtDevice d;
    d.mac = m.captured(1).toUpper();
    d.name = m.captured(2).trimmed();
    if (d.name.isEmpty()) d.name = d.mac;
    out.push_back(d);
  }
  return out;
}

void BluetoothControl::parseInfo(const QString& text, BtDevice& d) {
  for (const QString& raw : text.split('\n')) {
    const QString line = raw.trimmed();
    if (line.startsWith("Paired:")) d.paired = line.contains("yes");
    else if (line.startsWith("Connected:")) d.connected = line.contains("yes");
    else if (line.startsWith("Trusted:")) d.trusted = line.contains("yes");
    else if (line.startsWith("Icon:")) d.icon = line.mid(5).trimmed();
    else if (line.startsWith("Alias:") && (d.name.isEmpty() || d.name == d.mac)) d.name = line.mid(6).trimmed();
  }
}

void BluetoothControl::refresh() {
  if (!toolInstalled()) return;
  // With bluetoothd not running bluetoothctl waits forever; the timeout turns that into a clear answer.
  shell::runTool(this, program_, {"show"}, 4000, [this](const shell::ToolResult& r) {
    const Controller c = parseShow(r.output);
    known_ = false;
    devices_.clear();
    if (!r.started) reason_ = "bluetoothctl could not be started: " + r.error;
    else if (r.error == "timed out") reason_ = "The Bluetooth service (bluetoothd) is not running.";
    else if (!c.present) {
      const QString msg = (r.output + "\n" + r.error).trimmed().section('\n', 0, 0);
      reason_ = msg.contains("No default controller", Qt::CaseInsensitive) ? "No Bluetooth adapter was found." : (msg.isEmpty() ? QString("Bluetooth is not available.") : "Bluetooth is not available: " + msg.left(120));
    } else {
      known_ = true;
      reason_.clear();
      powered_ = c.powered;
      scanning_ = c.discovering;
      adapter_ = c.name;
    }
    if (!known_) {
      emit refreshed();
      return;
    }
    shell::runTool(this, program_, {"devices"}, 5000, [this](const shell::ToolResult& r2) {
      devices_ = r2.ok ? parseDevices(r2.output) : QList<BtDevice>();
      if (devices_.size() > 40) devices_.erase(devices_.begin() + 40, devices_.end());
      loadInfos(0);
    });
  });
}

void BluetoothControl::loadInfos(int index) {
  if (index >= devices_.size()) {
    emit refreshed();
    return;
  }
  shell::runTool(this, program_, {"info", devices_[index].mac}, 4000, [this, index](const shell::ToolResult& r) {
    if (r.ok) parseInfo(r.output, devices_[index]);
    loadInfos(index + 1);
  });
}

QString BluetoothControl::send(const QStringList& args, int timeoutMs) {
  if (!toolInstalled()) return reason_;
  if (!known_) return reason_;
  shell::runTool(this, program_, args, timeoutMs, [this](const shell::ToolResult& r) {
    // bluetoothctl prints failures on stdout and may still exit 0, so look for its failure wording too.
    const QString text = (r.output + "\n" + r.error);
    const bool failed = !r.ok || text.contains("Failed to") || text.contains("org.bluez.Error");
    QString msg;
    if (failed) {
      for (const QString& l : text.split('\n'))
        if (l.contains("Failed") || l.contains("Error")) {
          msg = l.trimmed();
          break;
        }
      if (msg.isEmpty()) msg = r.error.isEmpty() ? "The Bluetooth command failed." : r.error.section('\n', 0, 0);
    }
    emit applied(!failed, msg.left(160));
    refresh();
  });
  return {};
}

QString BluetoothControl::setPowered(bool on) { return send({"power", on ? "on" : "off"}, 10000); }

QString BluetoothControl::scan(int seconds) {
  if (scanning_) return "Already scanning.";
  seconds = qBound(3, seconds, 30);
  const QString e = send({"--timeout", QString::number(seconds), "scan", "on"}, (seconds + 5) * 1000);
  if (e.isEmpty()) {
    scanning_ = true;
    emit refreshed();
  }
  return e;
}

QString BluetoothControl::pair(const QString& mac) {
  if (!validMac(mac)) return "Invalid device address.";
  if (!known_) return reason_;
  // Pair, then trust (so it reconnects later) and connect. One applied() for the whole flow.
  auto failure = [](const shell::ToolResult& r) {
    const QString text = r.output + "\n" + r.error;
    if (r.ok && !text.contains("Failed to") && !text.contains("org.bluez.Error")) return QString();
    for (const QString& l : text.split('\n'))
      if (l.contains("Failed") || l.contains("Error")) return l.trimmed().left(160);
    return QString("The Bluetooth command failed.");
  };
  shell::runTool(this, program_, {"pair", mac}, 45000, [this, mac, failure](const shell::ToolResult& r) {
    const QString e = failure(r);
    if (!e.isEmpty()) {
      emit applied(false, e);
      refresh();
      return;
    }
    shell::runTool(this, program_, {"trust", mac}, 8000, [this, mac, failure](const shell::ToolResult&) {
      shell::runTool(this, program_, {"connect", mac}, 30000, [this, failure](const shell::ToolResult& r3) {
        const QString e3 = failure(r3);
        emit applied(e3.isEmpty(), e3.isEmpty() ? QString() : "Paired, but could not connect: " + e3);
        refresh();
      });
    });
  });
  return {};
}

QString BluetoothControl::connectDevice(const QString& mac, bool on) {
  if (!validMac(mac)) return "Invalid device address.";
  return send({on ? "connect" : "disconnect", mac}, 30000);
}

QString BluetoothControl::remove(const QString& mac) {
  if (!validMac(mac)) return "Invalid device address.";
  return send({"remove", mac}, 10000);
}

}  // namespace screw::settings
