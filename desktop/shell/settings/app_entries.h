#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace screw::settings {

/// A freedesktop application launcher (`*.desktop`).
struct AppEntry {
  QString id;       ///< File name, e.g. "firefox.desktop".
  QString path;
  QString name, comment, exec, icon, tryExec;
  QStringList mimeTypes, categories, onlyShowIn, notShowIn;
  bool noDisplay = false, hidden = false, terminal = false;
  bool startMenu = false;  ///< X-Screw-StartMenu=true: system app that should also appear in the SCREW Start menu.
  bool userOwned = false;  ///< Lives in the user's own applications folder.
};

/// Parses the [Desktop Entry] group. Returns false for files that are not applications or have no name/command.
bool parseDesktopFile(const QString& path, AppEntry* out);

/// Reads every launcher below `dirs` (first directory wins for the same id). Hidden/NoDisplay entries are kept, flagged.
QList<AppEntry> scanApplications(const QStringList& dirs, const QString& userDir);
QStringList defaultApplicationDirs();  ///< $XDG_DATA_HOME/applications then $XDG_DATA_DIRS/*/applications.
QString userApplicationsDir();

/// Splits an Exec= line into program + arguments without a shell: quotes and escapes are honoured and the field codes
/// (%f %F %u %U %i %c %k ...) are dropped; "%%" becomes "%". Empty when the line is unusable.
QStringList execArgv(const QString& exec);

/// Default applications through ~/.config/mimeapps.list (freedesktop mime-apps spec). Only the [Default Applications] key
/// that is changed is touched; everything else in the file is preserved. Writes are atomic.
class MimeDefaults {
 public:
  explicit MimeDefaults(QString configDir = {});
  QString file() const { return file_; }
  QString defaultFor(const QString& mime) const;  ///< Desktop id, or empty if none is set in this file.
  bool setDefault(const QString& mime, const QString& desktopId, QString* error = nullptr);
  /// Applications that declare support for `mime`, sorted by name.
  static QList<AppEntry> candidates(const QString& mime, const QList<AppEntry>& apps);
  static bool validMime(const QString& mime);
  static bool validDesktopId(const QString& id);

 private:
  QString file_;
};

}  // namespace screw::settings
