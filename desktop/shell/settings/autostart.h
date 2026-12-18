#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

#include "app_entries.h"

namespace screw::settings {

struct AutostartEntry {
  QString id, path, name, exec;
  bool enabled = true;
  bool system = false;       ///< Comes from a system folder (can only be switched off through a user override).
  bool addedByUser = false;  ///< Created in the user's autostart folder (can be removed).
};

/// freedesktop autostart (`~/.config/autostart` over `/etc/xdg/autostart`). Switching a system entry off writes a user-level
/// override (`Hidden=true`); nothing outside the user's own folder is ever modified.
class Autostart {
 public:
  Autostart(QString userDir = {}, QStringList systemDirs = {}, QStringList desktops = {});
  QList<AutostartEntry> list() const;
  QString setEnabled(const QString& id, bool on);  ///< Empty = done, otherwise why not.
  QString add(const AppEntry& app);
  QString remove(const QString& id);               ///< Only entries in the user's folder.

  struct Command {
    QString name;
    QStringList argv;
  };
  /// What to launch at login: enabled entries that apply to this desktop and whose TryExec exists.
  QList<Command> commandsToRun() const;

  static bool validId(const QString& id);
  static QString defaultUserDir();

 private:
  QString userDir_;
  QStringList systemDirs_, desktops_;
};

/// Launches what `commandsToRun()` returns through `launcher` (default: detached process, no shell). Returns how many started.
int runAutostart(const Autostart& autostart, std::function<bool(const QStringList& argv)> launcher = {});

}  // namespace screw::settings
