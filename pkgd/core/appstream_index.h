// Reads the AppStream (DEP-11) metadata Ubuntu publishes next to its package indexes. It tells us which
// packages are desktop applications and gives them a proper name, summary, icon and category.
#pragma once
#include <QHash>
#include <QString>
#include <QStringList>

namespace screw::pkg {

struct AppStreamEntry {
  QString package;
  QString name;
  QString summary;
  QString icon;  // cached icon file name or stock icon name
  bool iconIsStock = false;
  QStringList categories;
};

class AppStreamIndex {
 public:
  // Parses one gzip (or plain) DEP-11 "Components-<arch>.yml[.gz]" stream. Returns the number of entries added.
  int loadFile(const QString& path, const QString& locale = "C");
  // Parses every DEP-11 file in `dir` (default /var/lib/apt/lists). Files whose name contains `archFilter` only.
  int loadDirectory(const QString& dir, const QString& archFilter, const QString& locale = "C");
  // Parses already decompressed YAML text (used by tests and loadFile).
  int parse(const QByteArray& yaml, const QString& locale = "C");

  bool isEmpty() const { return entries_.isEmpty(); }
  const QHash<QString, AppStreamEntry>& entries() const { return entries_; }
  const AppStreamEntry* find(const QString& package) const;

 private:
  QHash<QString, AppStreamEntry> entries_;
};

// Locates an icon file cached by appstream (/var/lib/swcatalog/icons, /var/cache/swcatalog/icons, ...).
// Returns an empty string when no file exists; callers then use the icon theme or a generated tile.
QString findCachedIcon(const QString& fileName, const QStringList& roots);

}  // namespace screw::pkg
