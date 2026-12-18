#pragma once
// Drive and filesystem detection for SCREW OS Settings. Detection is read-only (lsblk, /proc/filesystems); mounting goes through the
// privileged helper (screw-admin-helper mount/umount). There is no formatting code anywhere in SCREW OS.
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace screw::settings {

struct Volume {
  QString path, name, label, uuid, fstype, type, parentDisk, model;
  qint64 size = 0, used = -1, avail = -1;
  QStringList mountpoints;
  bool removable = false, readOnly = false, hotplug = false;
  bool system = false;  ///< hosts the running system, the live medium, or swap: never offered for (un)mounting
  bool mounted() const { return !mountpoints.isEmpty(); }
  QString title() const { return !label.isEmpty() ? label : (name.isEmpty() ? path : name); }
};

struct FsSupport {
  QString display;        ///< "ext4", "NTFS (Windows)"...
  bool mountable = false; ///< one of the supported filesystems
  bool driver = false;    ///< a usable driver exists on this system right now
  QString installSet;     ///< helper package set that provides a missing driver ("" if none)
  QString permissionNote; ///< what the user should know about file ownership
  QString driverNote;     ///< why it cannot be mounted here, if it cannot
};

/// Parses `lsblk -J -b -o NAME,PATH,TYPE,FSTYPE,LABEL,UUID,SIZE,MOUNTPOINTS,RM,RO,PKNAME,MODEL,FSAVAIL,FSUSED,HOTPLUG` output.
/// Returns only things a person can act on: partitions, loop devices, disks and optical drives that carry a filesystem or none at all.
QList<Volume> parseLsblk(const QByteArray& json, QString* error = nullptr);

/// `procFilesystems` and `ntfs3gPresent` are parameters so tests can describe other machines; the UI passes the real ones.
FsSupport fsSupport(const QString& fstype, const QString& procFilesystems, bool ntfs3gPresent);
QString readProcFilesystems();
bool ntfs3gInstalled();

bool isSystemMountpoint(const QString& mp);
QString humanSize(qint64 bytes);
QStringList lsblkArgs();

}  // namespace screw::settings
