#pragma once

#include <QString>
#include <QStringList>

namespace screw::settings::sysinfo {

/// Real system information read from /proc, /etc and /sys. Every function returns an empty string / zero when the
/// source is missing; callers show "Unknown" rather than inventing a value. Roots are parameters so tests can use fake trees.
QString prettyOsName(const QString& etcRoot = "/etc");      ///< PRETTY_NAME from os-release.
QString osVersionId(const QString& etcRoot = "/etc");
QString kernelRelease(const QString& procRoot = "/proc");   ///< /proc/sys/kernel/osrelease.
QString cpuModel(const QString& procRoot = "/proc");        ///< First "model name" of /proc/cpuinfo.
int cpuThreads(const QString& procRoot = "/proc");
qint64 memTotalKb(const QString& procRoot = "/proc");
qint64 memAvailableKb(const QString& procRoot = "/proc");
double uptimeSeconds(const QString& procRoot = "/proc");
QString hostName();
QString architecture();

QString formatBytes(qint64 bytes);        ///< "1.5 GB" (1024-based units, one decimal).
QString formatDuration(double seconds);   ///< "3 days, 4 hours" / "12 minutes".

/// Account name shown in Settings: the full name from the passwd GECOS field or the login name, plus the login name and
/// whether the account may administer the system (root or a member of sudo/admin/wheel).
struct UserInfo {
  QString displayName;
  QString login;
  bool administrator = false;
  qint64 uid = -1;
};
UserInfo currentUser();

}  // namespace screw::settings::sysinfo
