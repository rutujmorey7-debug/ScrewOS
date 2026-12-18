#include "system_controls.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <memory>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <map>


namespace screw::shell {

SystemControls::SystemControls(Tools t, QObject* parent) : QObject(parent), nmcli_(t.nmcli), ppctl_(t.powerprofilesctl) {
  if (nmcli_.isEmpty()) nmcli_ = QStandardPaths::findExecutable("nmcli");
  if (ppctl_.isEmpty()) ppctl_ = QStandardPaths::findExecutable("powerprofilesctl");
}

SystemControls::~SystemControls() {
  for (auto* p : findChildren<QProcess*>()) {
    p->disconnect(this);
    if (p->state() != QProcess::NotRunning) {
      p->kill();
      p->waitForFinished(500);
    }
  }
}

void SystemControls::run(const QString& program, const QStringList& args, const QByteArray& input, Callback cb) {
  if (program.isEmpty()) {
    if (cb) cb(false, {});
    return;
  }
  auto* p = new QProcess(this);
  p->setProcessChannelMode(QProcess::MergedChannels);
  auto done = std::make_shared<bool>(false);
  auto finish = [this, p, done, cb] {
    if (*done) return;
    *done = true;
    const QString out = QString::fromLocal8Bit(p->readAllStandardOutput());
    const bool ok = p->exitStatus() == QProcess::NormalExit && p->exitCode() == 0;
    p->deleteLater();
    if (cb) cb(ok, out);
  };
  connect(p, &QProcess::finished, this, finish);
  connect(p, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) finish();
  });
  QTimer::singleShot(30000, p, [p] {  // generous: connecting to a network can take a while
    if (p->state() != QProcess::NotRunning) p->kill();
  });
  p->start(program, args);
  if (!input.isEmpty()) p->write(input);
  p->closeWriteChannel();
}

QStringList SystemControls::splitTerse(const QString& line) {
  QStringList out;
  QString cur;
  for (int i = 0; i < line.size(); ++i) {
    const QChar c = line[i];
    if (c == '\\' && i + 1 < line.size()) {
      cur += line[++i];
    } else if (c == ':') {
      out << cur;
      cur.clear();
    } else {
      cur += c;
    }
  }
  out << cur;
  return out;
}

QList<SystemControls::WifiNetwork> SystemControls::parseWifiList(const QString& output) {
  std::map<QString, WifiNetwork> bySsid;
  for (const QString& line : output.split('\n', Qt::SkipEmptyParts)) {
    const QStringList f = splitTerse(line);  // ACTIVE,SSID,SIGNAL,SECURITY
    if (f.size() < 4 || f[1].isEmpty()) continue;
    WifiNetwork n;
    n.active = f[0] == "yes";
    n.ssid = f[1];
    n.signal = qBound(0, f[2].toInt(), 100);
    n.security = f[3] == "--" ? QString() : f[3];
    auto it = bySsid.find(n.ssid);
    if (it == bySsid.end()) bySsid[n.ssid] = n;
    else {
      it->second.active = it->second.active || n.active;
      it->second.signal = std::max(it->second.signal, n.signal);
    }
  }
  QList<WifiNetwork> out;
  for (auto& [k, v] : bySsid) {
    (void)k;
    out << v;
  }
  std::sort(out.begin(), out.end(), [](const WifiNetwork& a, const WifiNetwork& b) {
    if (a.active != b.active) return a.active;
    if (a.signal != b.signal) return a.signal > b.signal;
    return a.ssid < b.ssid;
  });
  return out;
}

void SystemControls::refresh() {
  if (networkAvailable()) {
    nm({"-t", "-f", "WIFI,WWAN", "radio"}, [this](bool ok, const QString& out) {
      if (!ok) return;
      const QStringList f = splitTerse(out.trimmed().section('\n', 0, 0));
      if (f.size() < 2) return;
      networkKnown_ = true;
      wifiEnabled_ = f[0] == "enabled";
      wwanEnabled_ = f[1] == "enabled";
      emit changed();
    });
    nm({"-t", "-f", "ACTIVE,SSID,SIGNAL,SECURITY", "dev", "wifi", "list", "--rescan", "no"}, [this](bool ok, const QString& out) {
      if (!ok) return;
      networks_ = parseWifiList(out);
      activeSsid_.clear();
      for (const auto& n : networks_) {
        if (n.active) activeSsid_ = n.ssid;
      }
      emit changed();
      emit networksChanged();
    });
  }
  if (powerProfilesAvailable()) {
    run(ppctl_, {"get"}, {}, [this](bool ok, const QString& out) {
      if (!ok) return;
      profile_ = out.trimmed();
      emit changed();
    });
  }
}

void SystemControls::scan() {
  nm({"-t", "-f", "ACTIVE,SSID,SIGNAL,SECURITY", "dev", "wifi", "list", "--rescan", "yes"}, [this](bool ok, const QString& out) {
    if (!ok) {
      emit failed("Wi-Fi scan failed" + (out.trimmed().isEmpty() ? QString() : ": " + out.trimmed().left(120)));
      return;
    }
    networks_ = parseWifiList(out);
    activeSsid_.clear();
    for (const auto& n : networks_) {
      if (n.active) activeSsid_ = n.ssid;
    }
    emit changed();
    emit networksChanged();
  });
}

void SystemControls::setWifiEnabled(bool on) {
  nm({"radio", "wifi", on ? "on" : "off"}, [this](bool ok, const QString& out) {
    if (!ok) emit failed("Could not change Wi-Fi: " + out.trimmed().left(120));
    refresh();
  });
}

void SystemControls::setAirplane(bool on) {
  nm({"radio", "all", on ? "off" : "on"}, [this](bool ok, const QString& out) {
    if (!ok) emit failed("Could not change airplane mode: " + out.trimmed().left(120));
    refresh();
  });
}

void SystemControls::connectTo(const QString& ssid, const QString& password) {
  if (ssid.isEmpty() || ssid.startsWith('-')) {
    emit connectFinished(ssid, false, "Unsupported network name");
    return;
  }
  QStringList args = {"--ask", "dev", "wifi", "connect", ssid};
  const QByteArray input = password.isEmpty() ? QByteArray() : password.toUtf8() + "\n";
  if (password.isEmpty()) args.removeFirst();  // no password to read: plain connect (saved or open network)
  nm(args, [this, ssid](bool ok, const QString& out) {
    emit connectFinished(ssid, ok, ok ? QString() : out.trimmed().left(160));
    refresh();
  }, input);
}

void SystemControls::disconnectWifi() {
  nm({"-t", "-f", "DEVICE,TYPE,STATE", "dev"}, [this](bool ok, const QString& out) {
    if (!ok) return;
    for (const QString& line : out.split('\n', Qt::SkipEmptyParts)) {
      const QStringList f = splitTerse(line);
      if (f.size() >= 3 && f[1] == "wifi" && f[2].startsWith("connected")) {
        nm({"dev", "disconnect", f[0]}, [this](bool ok2, const QString& o2) {
          if (!ok2) emit failed("Could not disconnect: " + o2.trimmed().left(120));
          refresh();
        });
        return;
      }
    }
    emit failed("No Wi-Fi connection to disconnect");
  });
}

void SystemControls::setBatterySaver(bool on) {
  run(ppctl_, {"set", on ? "power-saver" : "balanced"}, {}, [this](bool ok, const QString& out) {
    if (!ok) emit failed("Could not change power mode: " + out.trimmed().left(120));
    refresh();
  });
}

// ---- Brightness --------------------------------------------------------------------------------------

namespace {
QString firstDevice(const QString& root) {
  const QDir d(root + "/class/backlight");
  const auto names = d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
  return names.isEmpty() ? QString() : d.filePath(names.first());
}
int readInt(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return -1;
  bool ok = false;
  const int v = QString::fromLatin1(f.readAll()).trimmed().toInt(&ok);
  return ok ? v : -1;
}
}  // namespace

bool BrightnessControl::available() const { return !firstDevice(root_).isEmpty() && readInt(firstDevice(root_) + "/max_brightness") > 0; }
QString BrightnessControl::device() const { return QFileInfo(firstDevice(root_)).fileName(); }
bool BrightnessControl::writable() const {
  const QString d = firstDevice(root_);
  return !d.isEmpty() && QFileInfo(d + "/brightness").isWritable();
}
int BrightnessControl::percent() const {
  const QString d = firstDevice(root_);
  const int max = readInt(d + "/max_brightness"), cur = readInt(d + "/brightness");
  if (d.isEmpty() || max <= 0 || cur < 0) return -1;
  return qBound(0, static_cast<int>(100.0 * cur / max + 0.5), 100);
}
QString BrightnessControl::setPercent(int percent) {
  const QString d = firstDevice(root_);
  const int max = readInt(d + "/max_brightness");
  if (d.isEmpty() || max <= 0) return "No backlight device";
  percent = qBound(5, percent, 100);  // never fully dark
  QFile f(d + "/brightness");
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return "Not allowed to change brightness (needs a udev rule or permission)";
  const int v = qMax(1, static_cast<int>(static_cast<double>(max) * percent / 100.0 + 0.5));
  if (f.write(QByteArray::number(v)) < 0) return "Writing brightness failed";
  return {};
}

}  // namespace screw::shell
