#include "explorer_state.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QXmlStreamReader>

#include <unistd.h>

namespace screw::explorer_app {

// ---------------------------------------------------------------- Prefs
Prefs& Prefs::instance() {
  static Prefs p;
  return p;
}

Prefs::Prefs() { useFile(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/screw-os/explorer.json"); }

void Prefs::useBackend(Getter get, Setter set) {
  get_ = std::move(get);
  set_ = std::move(set);
}

void Prefs::useFile(const QString& path) {
  filePath_ = path;
  get_ = [this](const QString& key) {
    QFile f(filePath_);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    return QJsonDocument::fromJson(f.readAll()).object().value(key).toString();
  };
  set_ = [this](const QString& key, const QString& value) {
    QJsonObject o;
    {
      QFile f(filePath_);
      if (f.open(QIODevice::ReadOnly)) o = QJsonDocument::fromJson(f.readAll()).object();
    }
    if (value.isEmpty()) o.remove(key);
    else o.insert(key, value);
    QDir().mkpath(QFileInfo(filePath_).absolutePath());
    QSaveFile out(filePath_);
    if (out.open(QIODevice::WriteOnly)) {
      out.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
      out.commit();
    }
  };
}

QString Prefs::get(const QString& key, const QString& def) const {
  const QString v = get_ ? get_("explorer." + key) : QString();
  return v.isEmpty() ? def : v;
}
bool Prefs::has(const QString& key) const { return get_ && !get_("explorer." + key).isEmpty(); }
bool Prefs::getBool(const QString& key, bool def) const {
  const QString v = get(key);
  return v.isEmpty() ? def : (v == "1" || v == "true");
}
int Prefs::getInt(const QString& key, int def) const {
  bool ok = false;
  const int n = get(key).toInt(&ok);
  return ok ? n : def;
}
QStringList Prefs::getList(const QString& key, const QStringList& def) const {
  const QString v = get(key);
  if (v.isEmpty()) return def;
  const QJsonDocument d = QJsonDocument::fromJson(v.toUtf8());
  if (!d.isArray()) return def;
  QStringList out;
  for (const QJsonValue x : d.array())
    if (x.isString()) out << x.toString();
  return out;
}
void Prefs::set(const QString& key, const QString& value) {
  if (set_) set_("explorer." + key, value);
  emit changed(key);
}
void Prefs::setList(const QString& key, const QStringList& v) {
  QJsonArray a;
  for (const QString& s : v) a.append(s);
  // An explicitly empty list must stay distinguishable from "never set", so it is stored as "[]".
  set(key, QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)));
}

// ---------------------------------------------------------------- places
QString DriveInfo::title() const {
  if (network) return (label.isEmpty() ? device : label) + " (network)";
  const QString name = label.isEmpty() ? QString("Local Disk") : label;
  return name + " (" + root + ")";
}

namespace places {
namespace {
struct Std {
  QStandardPaths::StandardLocation loc;
  const char* title;
  const char* key;
};
const Std kStd[] = {{QStandardPaths::DesktopLocation, "Desktop", "desktop"},     {QStandardPaths::DownloadLocation, "Downloads", "downloads"},
                    {QStandardPaths::DocumentsLocation, "Documents", "documents"}, {QStandardPaths::PicturesLocation, "Pictures", "pictures"},
                    {QStandardPaths::MusicLocation, "Music", "music"},           {QStandardPaths::MoviesLocation, "Videos", "videos"}};

bool isNetworkFs(const QString& t) {
  static const QStringList n = {"nfs", "nfs4", "cifs", "smb3", "smbfs", "fuse.sshfs", "sshfs", "davfs", "fuse.davfs", "afs", "ceph", "9p"};
  return n.contains(t);
}
}  // namespace

QString homeFolder() { return QDir::homePath(); }

QList<PlaceEntry> standardFolders() {
  QList<PlaceEntry> out;
  for (const Std& s : kStd) {
    const QString p = QStandardPaths::writableLocation(s.loc);
    if (!p.isEmpty() && QFileInfo(p).isDir() && p != QDir::homePath()) out.append({QDir::cleanPath(p), s.title, s.key});
  }
  return out;
}

QString titleFor(const QString& path) {
  const QString clean = QDir::cleanPath(path);
  for (const PlaceEntry& e : standardFolders())
    if (e.path == clean) return e.title;
  if (clean == QDir::homePath()) return "Home folder";
  if (clean == "/") return "Linux Files";
  return QFileInfo(clean).fileName();
}
QString iconKeyFor(const QString& path) {
  const QString clean = QDir::cleanPath(path);
  for (const PlaceEntry& e : standardFolders())
    if (e.path == clean) return e.iconKey;
  return "folder";
}

QList<DriveInfo> drives() {
  QList<DriveInfo> out;
  static const QStringList pseudo = {"proc", "sysfs", "tmpfs", "devtmpfs", "devpts", "cgroup", "cgroup2", "overlay", "squashfs", "securityfs", "debugfs",
                                     "tracefs", "configfs", "fusectl", "mqueue", "hugetlbfs", "pstore", "bpf", "autofs", "binfmt_misc", "efivarfs", "ramfs", "nsfs"};
  for (const QStorageInfo& v : QStorageInfo::mountedVolumes()) {
    if (!v.isValid() || !v.isReady()) continue;
    const QString root = v.rootPath();
    const QString fs = QString::fromUtf8(v.fileSystemType());
    const QString dev = QString::fromUtf8(v.device());
    const bool net = isNetworkFs(fs);
    if (net) continue;
    if (root.startsWith("/proc") || root.startsWith("/sys") || root.startsWith("/dev") || root.startsWith("/snap") || root.startsWith("/boot") ||
        root.startsWith("/run/user") || root.startsWith("/var/lib/docker") || root.startsWith("/var/snap"))
      continue;
    const bool real = v.isRoot() || dev.startsWith("/dev/");
    if (!real && pseudo.contains(fs)) continue;
    if (pseudo.contains(fs) && !v.isRoot()) continue;
    if (!real && !fs.startsWith("fuse")) continue;
    DriveInfo d;
    d.root = root;
    d.device = dev;
    d.label = v.name();
    d.fsType = fs;
    d.total = v.bytesTotal();
    d.free = v.bytesAvailable();
    d.readOnly = v.isReadOnly();
    d.isSystem = v.isRoot();
    if (d.total <= 0) continue;
    out.append(d);
  }
  return out;
}

QList<DriveInfo> networkLocations() {
  QList<DriveInfo> out;
  for (const QStorageInfo& v : QStorageInfo::mountedVolumes()) {
    const QString fs = QString::fromUtf8(v.fileSystemType());
    if (!v.isValid() || !isNetworkFs(fs)) continue;
    DriveInfo d;
    d.root = v.rootPath();
    d.device = QString::fromUtf8(v.device());
    d.fsType = fs;
    d.total = v.bytesTotal();
    d.free = v.bytesAvailable();
    d.readOnly = v.isReadOnly();
    d.network = true;
    out.append(d);
  }
  // GVFS mounts (smb://, sftp://, ... mounted by a file-manager service) appear as folders here.
  const QString gvfs = QString("/run/user/%1/gvfs").arg(::getuid());
  for (const QFileInfo& fi : QDir(gvfs).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
    DriveInfo d;
    d.root = fi.absoluteFilePath();
    d.device = fi.fileName();
    d.fsType = "gvfs";
    d.network = true;
    out.append(d);
  }
  return out;
}

QStringList pinned() {
  QStringList defaults;
  for (const PlaceEntry& e : standardFolders()) defaults << e.path;
  if (!Prefs::instance().has("pinned")) return defaults;
  QStringList out;
  for (const QString& p : Prefs::instance().getList("pinned"))
    if (QFileInfo(p).isDir()) out << p;  // a pinned folder that no longer exists is simply not shown
  return out;
}
bool isPinned(const QString& path) { return pinned().contains(QDir::cleanPath(path)); }
bool pin(const QString& path) {
  const QString clean = QDir::cleanPath(path);
  QStringList list = pinned();
  if (!QFileInfo(clean).isDir() || list.contains(clean)) return false;
  list << clean;
  Prefs::instance().setList("pinned", list);
  return true;
}
bool unpin(const QString& path) {
  QStringList list = pinned();
  if (list.removeAll(QDir::cleanPath(path)) == 0) return false;
  Prefs::instance().setList("pinned", list);
  return true;
}
bool movePinned(const QString& path, int newIndex) {
  QStringList list = pinned();
  const int old = list.indexOf(QDir::cleanPath(path));
  if (old < 0) return false;
  const QString v = list.takeAt(old);
  list.insert(qBound(0, newIndex, static_cast<int>(list.size())), v);
  Prefs::instance().setList("pinned", list);
  return true;
}

QList<RecentFile> recentFiles(int max) {
  QMap<QString, QDateTime> all;
  // 1) opened through the Explorer: "<epoch>|<path>"
  for (const QString& e : Prefs::instance().getList("recent")) {
    const int bar = e.indexOf('|');
    if (bar < 0) continue;
    all[e.mid(bar + 1)] = QDateTime::fromSecsSinceEpoch(e.left(bar).toLongLong());
  }
  // 2) the desktop-wide list other applications keep (freedesktop recently-used.xbel)
  QFile x(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/recently-used.xbel");
  if (x.open(QIODevice::ReadOnly)) {
    QXmlStreamReader r(&x);
    while (!r.atEnd()) {
      if (r.readNext() == QXmlStreamReader::StartElement && r.name() == u"bookmark") {
        const QUrl u(r.attributes().value("href").toString());
        const QDateTime t = QDateTime::fromString(r.attributes().value("visited").toString(), Qt::ISODate);
        if (u.isLocalFile()) {
          const QString p = u.toLocalFile();
          if (!all.contains(p) || all[p] < t) all[p] = t;
        }
      }
    }
  }
  QList<RecentFile> out;
  for (auto it = all.begin(); it != all.end(); ++it)
    if (QFileInfo(it.key()).isFile()) out.append({it.key(), it.value()});
  std::sort(out.begin(), out.end(), [](const RecentFile& a, const RecentFile& b) { return a.when > b.when; });
  if (out.size() > max) out = out.mid(0, max);
  return out;
}

void addRecent(const QString& path) {
  QStringList list;
  const QString entry = QString::number(QDateTime::currentSecsSinceEpoch()) + "|" + path;
  list << entry;
  for (const QString& e : Prefs::instance().getList("recent"))
    if (e.mid(e.indexOf('|') + 1) != path) list << e;
  while (list.size() > 100) list.removeLast();
  Prefs::instance().setList("recent", list);
}

void clearRecent() { Prefs::instance().setList("recent", {}); }
}  // namespace places

// ---------------------------------------------------------------- Location
QString Location::title() const {
  switch (kind) {
    case Home: return "Home";
    case Gallery: return "Gallery";
    case ThisPC: return "This PC";
    case Network: return "Network";
    case Trash: return "Recycle Bin";
    case Recent: return "Recent files";
    case Search: return "Search results in " + places::titleFor(path);
    case Zip: {
      if (!inner.isEmpty()) {
        QString t = inner;
        t.chop(1);
        return t.section('/', -1);
      }
      return QFileInfo(path).fileName();
    }
    case Path: return path == "/" ? QString("Linux Files") : places::titleFor(path);
  }
  return {};
}

QString Location::toString() const {
  switch (kind) {
    case Path: return path;
    case Home: return "screw:home";
    case Gallery: return "screw:gallery";
    case ThisPC: return "screw:thispc";
    case Network: return "screw:network";
    case Trash: return "screw:trash";
    case Recent: return "screw:recent";
    case Search: return "screw:search?" + QString::fromUtf8(QUrl::toPercentEncoding(path)) + "&" + QString::fromUtf8(QUrl::toPercentEncoding(query));
    case Zip: return "screw:zip?" + QString::fromUtf8(QUrl::toPercentEncoding(path)) + "&" + QString::fromUtf8(QUrl::toPercentEncoding(inner));
  }
  return {};
}

Location Location::fromString(const QString& s) {
  if (s.startsWith('/')) return folder(s);
  if (s == "screw:home") return special(Home);
  if (s == "screw:gallery") return special(Gallery);
  if (s == "screw:thispc") return special(ThisPC);
  if (s == "screw:network") return special(Network);
  if (s == "screw:trash") return special(Trash);
  if (s == "screw:recent") return special(Recent);
  auto two = [&](const QString& prefix, QString& a, QString& b) {
    const QStringList parts = s.mid(prefix.size()).split('&');
    if (parts.size() != 2) return false;
    a = QUrl::fromPercentEncoding(parts[0].toUtf8());
    b = QUrl::fromPercentEncoding(parts[1].toUtf8());
    return true;
  };
  QString a, b;
  if (s.startsWith("screw:search?") && two("screw:search?", a, b)) return search(a, b);
  if (s.startsWith("screw:zip?") && two("screw:zip?", a, b)) return zip(a, b);
  return special(Home);
}

}  // namespace screw::explorer_app
