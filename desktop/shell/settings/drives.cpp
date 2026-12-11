#include "drives.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

namespace screw::settings {

QStringList lsblkArgs() {
  return {"-J", "-b", "-o", "NAME,PATH,TYPE,FSTYPE,LABEL,UUID,SIZE,MOUNTPOINTS,RM,RO,PKNAME,MODEL,FSAVAIL,FSUSED,HOTPLUG"};
}

bool isSystemMountpoint(const QString& mp) {
  static const QStringList exact{"/", "/boot", "/boot/efi", "/usr", "/var", "/home", "/etc", "/opt", "/srv", "/cdrom", "/bin", "/sbin", "/lib", "[SWAP]"};
  if (exact.contains(mp)) return true;
  return mp.startsWith("/run/live") || mp.startsWith("/lib/live") || mp.startsWith("/usr/") || mp.startsWith("/var/") || mp.startsWith("/boot/");
}

QString humanSize(qint64 b) {
  const char* u[] = {"B", "KB", "MB", "GB", "TB"};
  double v = static_cast<double>(b);
  int i = 0;
  while (v >= 1000 && i < 4) { v /= 1000; ++i; }
  return QString::number(v, 'f', i == 0 ? 0 : (v < 10 ? 1 : 0)) + " " + u[i];
}

namespace {
bool truthy(const QJsonValue& v) { return v.isBool() ? v.toBool() : (v.toString() == "1" || v.toInt() == 1); }
qint64 num(const QJsonValue& v) {
  if (v.isNull() || v.isUndefined()) return -1;
  if (v.isString()) { bool ok = false; const qint64 n = v.toString().toLongLong(&ok); return ok ? n : -1; }
  return static_cast<qint64>(v.toDouble(-1));
}
void walk(const QJsonObject& o, const QString& parentDisk, QList<Volume>* out) {
  Volume v;
  v.name = o["name"].toString();
  v.path = o["path"].toString();
  v.type = o["type"].toString();
  v.fstype = o["fstype"].toString();
  v.label = o["label"].toString();
  v.uuid = o["uuid"].toString();
  v.model = o["model"].toString().trimmed();
  v.size = num(o["size"]);
  v.avail = num(o["fsavail"]);
  v.used = num(o["fsused"]);
  v.removable = truthy(o["rm"]);
  v.readOnly = truthy(o["ro"]);
  v.hotplug = truthy(o["hotplug"]);
  v.parentDisk = o["pkname"].toString().isEmpty() ? parentDisk : o["pkname"].toString();
  for (const QJsonValue& m : o["mountpoints"].toArray())
    if (!m.isNull() && !m.toString().isEmpty()) v.mountpoints << m.toString();
  if (o["mountpoint"].isString() && !o["mountpoint"].toString().isEmpty() && !v.mountpoints.contains(o["mountpoint"].toString())) v.mountpoints << o["mountpoint"].toString();
  for (const QString& m : v.mountpoints) v.system |= isSystemMountpoint(m);
  if (v.fstype == "swap") v.system = true;
  const QJsonArray kids = o["children"].toArray();
  const bool container = !kids.isEmpty() && v.fstype.isEmpty();  // a disk with a partition table: its partitions are what matter
  const bool relevant = (v.type == "part" || v.type == "loop" || v.type == "disk" || v.type == "rom") && !v.path.isEmpty() && !v.name.startsWith("zram") && !v.name.startsWith("ram");
  if (relevant && !container) {
    // Children of a mounted-system disk (crypt/lvm) are not handled here: they are listed only through their own entries.
    out->append(v);
  }
  for (const QJsonValue& k : kids) walk(k.toObject(), v.type == "disk" ? v.name : parentDisk, out);
}
}  // namespace

QList<Volume> parseLsblk(const QByteArray& json, QString* error) {
  QList<Volume> out;
  QJsonParseError pe;
  const QJsonDocument d = QJsonDocument::fromJson(json, &pe);
  if (d.isNull() || !d.isObject()) { if (error) *error = "Could not read the drive list (" + pe.errorString() + ")."; return out; }
  for (const QJsonValue& v : d.object()["blockdevices"].toArray()) walk(v.toObject(), QString(), &out);
  return out;
}

QString readProcFilesystems() {
  QFile f("/proc/filesystems");
  return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

bool ntfs3gInstalled() {
  return !QStandardPaths::findExecutable("mount.ntfs-3g").isEmpty() || !QStandardPaths::findExecutable("ntfs-3g").isEmpty() ||
         QFile::exists("/sbin/mount.ntfs-3g") || QFile::exists("/usr/sbin/mount.ntfs-3g");
}

FsSupport fsSupport(const QString& fstype, const QString& procFs, bool ntfs3g) {
  FsSupport s;
  const QStringList lines = procFs.split('\n');
  auto kernelHas = [&](const QString& n) {
    for (const QString& l : lines)
      if (l.trimmed().split(QRegularExpression("\\s+")).last() == n) return true;
    return false;
  };
  const QString owned = "File ownership is stored on the drive. If you cannot write to it, the files belong to another user; SCREW OS never changes ownership of a drive for you.";
  const QString flat = "This filesystem has no Linux ownership: when mounted, every file appears to belong to you.";
  if (fstype == "ext2" || fstype == "ext3" || fstype == "ext4") {
    s = {fstype, true, kernelHas(fstype), {}, owned, {}};
  } else if (fstype == "btrfs") {
    s = {"Btrfs", true, kernelHas("btrfs"), {}, owned, {}};
  } else if (fstype == "xfs") {
    s = {"XFS", true, kernelHas("xfs"), {}, owned, {}};
  } else if (fstype == "vfat") {
    s = {"FAT32 / FAT", true, kernelHas("vfat"), {}, flat, {}};
  } else if (fstype == "exfat") {
    s = {"exFAT", true, kernelHas("exfat"), {}, flat, {}};
  } else if (fstype == "ntfs") {
    s = {"NTFS (Windows)", true, kernelHas("ntfs3") || ntfs3g, "ntfs3g", flat + " Mounted read-only unless you allow writing, because Windows may have left it hibernated.", {}};
  } else {
    s.display = fstype.isEmpty() ? QString("filesystem not detected") : fstype;
    s.driverNote = fstype.isEmpty() ? "No filesystem was recognised on this partition. Nothing is changed, and SCREW OS never formats a drive for you."
                                    : "This filesystem type is not supported for mounting here.";
    return s;
  }
  if (!s.driver) s.driverNote = "The driver for " + s.display + " is not available on this system" + (s.installSet.isEmpty() ? " (this kernel was built without it)." : ".");
  return s;
}

}  // namespace screw::settings
