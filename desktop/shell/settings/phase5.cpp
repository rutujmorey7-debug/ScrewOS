#include "phase5.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <functional>
#include <QStandardPaths>

namespace screw::settings {
namespace {
QString under(const QString& root, const QString& abs) { return root.isEmpty() ? abs : root + abs; }
QByteArray slurp(const QString& path, qint64 max = 1 << 20) {
  QFile f(path);
  return f.open(QIODevice::ReadOnly) ? f.read(max) : QByteArray();
}
bool exeExists(const QString& root, const QStringList& rels) {
  for (const QString& r : rels) {
    const QFileInfo fi(under(root, r));
    if (fi.exists() && fi.isExecutable()) return true;
  }
  return false;
}
}  // namespace

// ---- firewall ---------------------------------------------------------------------------------------------------------------------
bool validFirewallPort(const QString& proto, const QString& port) {
  if (proto != "tcp" && proto != "udp") return false;
  static const QRegularExpression digits("^[0-9]{1,5}$");
  if (!digits.match(port).hasMatch()) return false;
  const int n = port.toInt();
  return n >= 1 && n <= 65535;
}

FirewallState readFirewallState(const QString& root) {
  FirewallState s;
  s.enabled = QFileInfo::exists(under(root, "/var/lib/screw/firewall.enabled"));
  s.nftPresent = exeExists(root, {"/usr/sbin/nft", "/sbin/nft", "/usr/bin/nft"});
  const QList<QByteArray> lines = slurp(under(root, "/etc/screw/firewall.ports")).split('\n');
  for (const QByteArray& l : lines) {
    const QStringList p = QString::fromUtf8(l).trimmed().split(' ');
    if (p.size() == 2 && validFirewallPort(p[0], p[1])) s.ports.append({p[0], p[1].toInt()});
  }
  return s;
}

// ---- updates ----------------------------------------------------------------------------------------------------------------------
QList<Upgradable> parseUpgradable(const QString& text) {
  QList<Upgradable> out;
  static const QRegularExpression re(R"(^([a-z0-9][a-z0-9+.\-]*)/\S+\s+(\S+)\s+\S+\s+\[upgradable from: ([^\]]+)\])");
  for (const QString& line : text.split('\n')) {
    const auto m = re.match(line.trimmed());
    if (m.hasMatch()) out.append({m.captured(1), m.captured(2), m.captured(3)});
  }
  return out;
}
bool rebootRequired(const QString& root) { return QFileInfo::exists(under(root, "/run/reboot-required")) || QFileInfo::exists(under(root, "/var/run/reboot-required")); }
qint64 lastAptUpdate(const QString& root) {
  const QFileInfo fi(under(root, "/var/lib/apt/periodic/update-success-stamp"));
  return fi.exists() ? fi.lastModified().toSecsSinceEpoch() : 0;
}

// ---- environment variables --------------------------------------------------------------------------------------------------------
bool validEnvName(const QString& name) {
  static const QRegularExpression re("^[A-Za-z_][A-Za-z0-9_]{0,127}$");
  return re.match(name).hasMatch();
}
bool validEnvValue(const QString& value, QString* why) {
  if (value.size() > 4096) { if (why) *why = "The value is too long."; return false; }
  for (const QChar c : value)
    if (c.unicode() < 0x20 || c.unicode() == 0x7f) { if (why) *why = "The value cannot contain line breaks or control characters."; return false; }
  return true;
}
QList<EnvVar> parseEnvFile(const QString& text) {
  QList<EnvVar> out;
  for (const QString& raw : text.split('\n')) {
    const QString l = raw.trimmed();
    if (l.isEmpty() || l.startsWith('#')) continue;
    const int eq = l.indexOf('=');
    if (eq <= 0) continue;
    const QString n = l.left(eq).trimmed();
    QString v = l.mid(eq + 1);
    if (v.size() >= 2 && v.startsWith('"') && v.endsWith('"')) v = v.mid(1, v.size() - 2).replace("\\\"", "\"").replace("\\\\", "\\");
    if (validEnvName(n) && validEnvValue(v)) out.append({n, v});
  }
  return out;
}
QString serializeEnvFile(const QList<EnvVar>& vars) {
  QString t = "# Written by SCREW OS Settings (Developer > Environment variables). Applied at the next sign-in (systemd environment.d).\n";
  for (const EnvVar& v : vars) {
    QString val = v.value;
    val.replace("\\", "\\\\").replace("\"", "\\\"");
    t += v.name + "=\"" + val + "\"\n";
  }
  return t;
}
QString envFilePath(const QString& configHome) { return configHome + "/environment.d/50-screw-settings.conf"; }
bool saveEnvFile(const QString& configHome, const QList<EnvVar>& vars, QString* error) {
  const QString path = envFilePath(configHome);
  if (!QDir().mkpath(QFileInfo(path).absolutePath())) { if (error) *error = "Cannot create " + QFileInfo(path).absolutePath(); return false; }
  QSaveFile f(path);
  if (!f.open(QIODevice::WriteOnly) || f.write(serializeEnvFile(vars).toUtf8()) < 0 || !f.commit()) { if (error) *error = "Cannot write " + path; return false; }
  return true;
}

// ---- device security --------------------------------------------------------------------------------------------------------------
SecureBoot readSecureBoot(const QString& root) {
  if (!QFileInfo::exists(under(root, "/sys/firmware/efi"))) return SecureBoot::NotEfi;
  const QDir d(under(root, "/sys/firmware/efi/efivars"));
  const QStringList f = d.entryList({"SecureBoot-*"}, QDir::Files);
  if (f.isEmpty()) return SecureBoot::Unknown;
  const QByteArray b = slurp(d.filePath(f.first()), 16);
  if (b.size() < 5) return SecureBoot::Unknown;
  return b.at(4) == 1 ? SecureBoot::Enabled : SecureBoot::Disabled;
}
int countCryptDevices(const QByteArray& json) {
  const QJsonDocument doc = QJsonDocument::fromJson(json);
  if (!doc.isObject() || !doc.object().contains("blockdevices")) return -1;
  int n = 0;
  std::function<void(const QJsonArray&)> walk = [&](const QJsonArray& a) {
    for (const QJsonValue v : a) {
      const QJsonObject o = v.toObject();
      if (o.value("type").toString() == "crypt") ++n;
      walk(o.value("children").toArray());
    }
  };
  walk(doc.object().value("blockdevices").toArray());
  return n;
}
int videoDeviceCount(const QString& root) { return QDir(under(root, "/dev")).entryList({"video[0-9]*"}, QDir::System | QDir::Files | QDir::NoDotAndDotDot).size(); }
bool soundCardPresent(const QString& root) { return !slurp(under(root, "/proc/asound/cards")).trimmed().isEmpty() && !slurp(under(root, "/proc/asound/cards")).contains("no soundcards"); }
bool locationServicePresent(const QString& root) { return exeExists(root, {"/usr/libexec/geoclue", "/usr/lib/geoclue-2.0/geoclue"}); }

// ---- gaming -----------------------------------------------------------------------------------------------------------------------
QStringList parseControllers(const QString& text) {
  QStringList out;
  for (const QString& block : text.split("\n\n")) {
    QString name;
    bool js = false;
    for (const QString& l : block.split('\n')) {
      if (l.startsWith("N: Name=")) name = l.mid(8).trimmed().remove('"');
      else if (l.startsWith("H: Handlers=") && QRegularExpression("\\bjs[0-9]+\\b").match(l).hasMatch()) js = true;
    }
    if (js && !name.isEmpty() && !out.contains(name)) out << name;
  }
  return out;
}

GamingStatus detectGaming(const QString& root, const QString& home) {
  GamingStatus g;
  g.gamemode = exeExists(root, {"/usr/bin/gamemoderun", "/usr/games/gamemoderun"});
  g.mangohud = exeExists(root, {"/usr/bin/mangohud", "/usr/games/mangohud"});
  g.steam = exeExists(root, {"/usr/bin/steam", "/usr/games/steam"}) || (!home.isEmpty() && QFileInfo::exists(under(root, home + "/.steam/steam")));
  for (const char* lib : {"/usr/lib/x86_64-linux-gnu/libvulkan.so.1", "/usr/lib/aarch64-linux-gnu/libvulkan.so.1", "/usr/lib/libvulkan.so.1", "/usr/lib64/libvulkan.so.1"})
    if (QFileInfo::exists(under(root, lib))) g.vulkan = true;
  g.controllers = parseControllers(QString::fromUtf8(slurp(under(root, "/proc/bus/input/devices"))));
  const QDir drm(under(root, "/sys/class/drm"));
  for (const QString& card : drm.entryList({"card[0-9]"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
    const QString vendor = QString::fromUtf8(slurp(drm.filePath(card + "/device/vendor"), 16)).trimmed().toLower();
    if (vendor.isEmpty()) continue;
    const QString drv = QFileInfo(drm.filePath(card + "/device/driver")).isSymLink() ? QFileInfo(QFileInfo(drm.filePath(card + "/device/driver")).symLinkTarget()).fileName() : QString();
    QString name = vendor == "0x10de" ? "NVIDIA" : vendor == "0x1002" ? "AMD" : vendor == "0x8086" ? "Intel" : vendor == "0x1af4" ? "Virtual GPU (virtio)" : "GPU " + vendor;
    g.gpus << name + (drv.isEmpty() ? QString() : " (" + drv + ")");
  }
  if (!home.isEmpty()) {
    for (const QString& base : {home + "/.steam/steam/compatibilitytools.d", home + "/.local/share/Steam/compatibilitytools.d", home + "/.local/share/Steam/steamapps/common"}) {
      const QDir d(under(root, base));
      for (const QString& e : d.entryList({"*Proton*", "*proton*"}, QDir::Dirs | QDir::NoDotAndDotDot))
        if (!g.protonTools.contains(e)) g.protonTools << e;
    }
  }
  return g;
}

}  // namespace screw::settings
