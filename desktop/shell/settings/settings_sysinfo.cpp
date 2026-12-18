#include "settings_sysinfo.h"

#include <grp.h>
#include <pwd.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <QFile>
#include <QRegularExpression>
#include <vector>

namespace screw::settings::sysinfo {

namespace {
QString readAll(const QString& path, qint64 max = 1 << 20) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  return QString::fromUtf8(f.read(max));
}
QString osReleaseValue(const QString& etcRoot, const QString& key) {
  QString text = readAll(etcRoot + "/os-release");
  const QRegularExpression re("^" + key + "=(.*)$", QRegularExpression::MultilineOption);
  const auto m = re.match(text);
  if (!m.hasMatch()) return {};
  QString v = m.captured(1).trimmed();
  if (v.size() >= 2 && (v.startsWith('"') || v.startsWith('\'')) && v.endsWith(v[0])) v = v.mid(1, v.size() - 2);
  return v;
}
qint64 memField(const QString& procRoot, const QString& name) {
  const QRegularExpression re("^" + name + ":\\s+(\\d+)\\s+kB", QRegularExpression::MultilineOption);
  const auto m = re.match(readAll(procRoot + "/meminfo"));
  return m.hasMatch() ? m.captured(1).toLongLong() : 0;
}
}  // namespace

QString prettyOsName(const QString& etcRoot) { return osReleaseValue(etcRoot, "PRETTY_NAME"); }
QString osVersionId(const QString& etcRoot) { return osReleaseValue(etcRoot, "VERSION_ID"); }
QString kernelRelease(const QString& procRoot) { return readAll(procRoot + "/sys/kernel/osrelease", 256).trimmed(); }

QString cpuModel(const QString& procRoot) {
  const QRegularExpression re("^model name\\s*:\\s*(.+)$", QRegularExpression::MultilineOption);
  const auto m = re.match(readAll(procRoot + "/cpuinfo", 1 << 18));
  return m.hasMatch() ? m.captured(1).simplified() : QString();
}

int cpuThreads(const QString& procRoot) {
  const QRegularExpression re("^processor\\s*:", QRegularExpression::MultilineOption);
  int n = 0;
  auto it = re.globalMatch(readAll(procRoot + "/cpuinfo", 1 << 20));
  while (it.hasNext()) {
    it.next();
    ++n;
  }
  return n;
}

qint64 memTotalKb(const QString& procRoot) { return memField(procRoot, "MemTotal"); }
qint64 memAvailableKb(const QString& procRoot) { return memField(procRoot, "MemAvailable"); }

double uptimeSeconds(const QString& procRoot) {
  const QString t = readAll(procRoot + "/uptime", 128).split(' ').value(0);
  bool ok = false;
  const double v = t.toDouble(&ok);
  return ok ? v : 0.0;
}

QString hostName() {
  char buf[256] = {};
  return ::gethostname(buf, sizeof(buf) - 1) == 0 ? QString::fromLocal8Bit(buf) : QString();
}

QString architecture() {
  utsname u{};
  return ::uname(&u) == 0 ? QString::fromLocal8Bit(u.machine) : QString();
}

QString formatBytes(qint64 bytes) {
  if (bytes < 0) bytes = 0;
  static const char* units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
  double v = static_cast<double>(bytes);
  int u = 0;
  while (v >= 1024.0 && u < 5) {
    v /= 1024.0;
    ++u;
  }
  return u == 0 ? QString("%1 B").arg(bytes) : QString("%1 %2").arg(v, 0, 'f', 1).arg(units[u]);
}

QString formatDuration(double seconds) {
  const qint64 s = static_cast<qint64>(seconds);
  const qint64 d = s / 86400, h = (s % 86400) / 3600, m = (s % 3600) / 60;
  if (d > 0) return QString("%1 day%2, %3 hour%4").arg(d).arg(d == 1 ? "" : "s").arg(h).arg(h == 1 ? "" : "s");
  if (h > 0) return QString("%1 hour%2, %3 minute%4").arg(h).arg(h == 1 ? "" : "s").arg(m).arg(m == 1 ? "" : "s");
  return QString("%1 minute%2").arg(m).arg(m == 1 ? "" : "s");
}

UserInfo currentUser() {
  UserInfo u;
  u.uid = static_cast<qint64>(::getuid());
  const passwd* pw = ::getpwuid(::getuid());
  if (pw != nullptr) {
    u.login = QString::fromLocal8Bit(pw->pw_name);
    const QString full = pw->pw_gecos != nullptr ? QString::fromLocal8Bit(pw->pw_gecos).section(',', 0, 0).trimmed() : QString();
    u.displayName = full.isEmpty() ? u.login : full;
  } else {
    u.login = qEnvironmentVariable("USER", "user");
    u.displayName = u.login;
  }
  u.administrator = u.uid == 0;
  if (!u.administrator) {
    std::vector<gid_t> groups(64);
    int n = ::getgroups(static_cast<int>(groups.size()), groups.data());
    for (int i = 0; i < n; ++i) {
      const group* g = ::getgrgid(groups[static_cast<size_t>(i)]);
      if (g != nullptr) {
        const QString name = QString::fromLocal8Bit(g->gr_name);
        if (name == "sudo" || name == "admin" || name == "wheel") u.administrator = true;
      }
    }
  }
  return u;
}

}  // namespace screw::settings::sysinfo
