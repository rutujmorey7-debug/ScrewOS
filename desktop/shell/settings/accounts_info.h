#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace screw::settings {

struct AccountEntry {
  QString login, displayName, home, shell;
  qint64 uid = -1;
  bool administrator = false;
};

/// Interactive accounts from passwd/group files: uid 1000-59999 with a real login shell. root and system accounts are
/// left out. Paths are parameters so tests can use fixtures.
QList<AccountEntry> listAccounts(const QString& passwdPath = "/etc/passwd", const QString& groupPath = "/etc/group");
/// Names of the groups a user belongs to (primary + supplementary), sorted.
QStringList groupsOf(const QString& login, const QString& passwdPath = "/etc/passwd", const QString& groupPath = "/etc/group");

}  // namespace screw::settings
