#include "accounts_info.h"

#include <QFile>
#include <QSet>

namespace screw::settings {

namespace {
QStringList lines(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  return QString::fromUtf8(f.read(1 << 20)).split('\n', Qt::SkipEmptyParts);
}
bool isAdminGroup(const QString& g) { return g == "sudo" || g == "admin" || g == "wheel"; }
}  // namespace

QStringList groupsOf(const QString& login, const QString& passwdPath, const QString& groupPath) {
  QSet<QString> out;
  qint64 gid = -1;
  for (const QString& l : lines(passwdPath)) {
    const QStringList f = l.split(':');
    if (f.size() >= 4 && f[0] == login) gid = f[3].toLongLong();
  }
  for (const QString& l : lines(groupPath)) {
    const QStringList f = l.split(':');
    if (f.size() < 4) continue;
    if (f[2].toLongLong() == gid && gid >= 0) out.insert(f[0]);
    if (f[3].split(',', Qt::SkipEmptyParts).contains(login)) out.insert(f[0]);
  }
  QStringList r(out.begin(), out.end());
  r.sort();
  return r;
}

QList<AccountEntry> listAccounts(const QString& passwdPath, const QString& groupPath) {
  QList<AccountEntry> out;
  for (const QString& l : lines(passwdPath)) {
    if (l.startsWith('#')) continue;
    const QStringList f = l.split(':');
    if (f.size() < 7) continue;
    bool ok = false;
    const qint64 uid = f[2].toLongLong(&ok);
    if (!ok || uid < 1000 || uid > 59999) continue;
    const QString shell = f[6];
    if (shell.endsWith("/nologin") || shell.endsWith("/false") || shell.isEmpty()) continue;
    AccountEntry a;
    a.login = f[0];
    a.uid = uid;
    a.displayName = f[4].section(',', 0, 0).trimmed();
    if (a.displayName.isEmpty()) a.displayName = a.login;
    a.home = f[5];
    a.shell = shell;
    for (const QString& g : groupsOf(a.login, passwdPath, groupPath))
      if (isAdminGroup(g)) a.administrator = true;
    out << a;
  }
  return out;
}

}  // namespace screw::settings
