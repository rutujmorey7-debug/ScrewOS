#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>

namespace screw::explorer_app {

/// Explorer preferences and personal lists (pinned folders, recent files). Process-wide, so several Explorer windows (and the Settings
/// page) share one state. Stored in the desktop's settings file when hosted by the shell (useBackend), otherwise in
/// ~/.config/screw-os/explorer.json.
class Prefs : public QObject {
  Q_OBJECT
 public:
  using Getter = std::function<QString(const QString&)>;
  using Setter = std::function<void(const QString&, const QString&)>;
  static Prefs& instance();

  /// Replaces the storage. Existing values are not migrated.
  void useBackend(Getter get, Setter set);
  /// Redirects the default JSON backend to another file (tests). Also resets to the JSON backend.
  void useFile(const QString& path);

  QString get(const QString& key, const QString& def = QString()) const;
  bool getBool(const QString& key, bool def) const;
  int getInt(const QString& key, int def) const;
  QStringList getList(const QString& key, const QStringList& def = {}) const;
  bool has(const QString& key) const;
  void set(const QString& key, const QString& value);
  void setBool(const QString& key, bool v) { set(key, v ? "1" : "0"); }
  void setList(const QString& key, const QStringList& v);
  /// Call when the backend changed a value by itself (the Settings page): re-announces it.
  void notifyChanged(const QString& key) { emit changed(key); }

 signals:
  void changed(const QString& key);

 private:
  Prefs();
  QString filePath_;
  Getter get_;
  Setter set_;
};

/// A mounted volume worth showing in "This PC".
struct DriveInfo {
  QString root;         ///< Mount point.
  QString device;
  QString label;        ///< Volume label or empty.
  QString fsType;
  qint64 total = 0, free = 0;
  bool readOnly = false, network = false, isSystem = false;
  QString title() const;  ///< "Local Disk (/)" / "Data (/mnt/data)" / "Network share (host:/x)".
};

struct PlaceEntry {
  QString path;
  QString title;
  QString iconKey;  ///< desktop, downloads, documents, pictures, music, videos, folder
};

namespace places {
/// Desktop, Downloads, Documents, Pictures, Music, Videos that exist for this user.
QList<PlaceEntry> standardFolders();
QString homeFolder();
/// Mounted volumes (real, from the kernel's mount table), without pseudo filesystems, snaps, boot partitions.
QList<DriveInfo> drives();
/// Mounted network shares (NFS, SMB/CIFS, SSHFS, WebDAV) and GVFS mounts.
QList<DriveInfo> networkLocations();

/// Pinned ("Quick access") folders in the user's order. Defaults to the standard folders until the user changes it.
QStringList pinned();
bool isPinned(const QString& path);
bool pin(const QString& path);       ///< Appends. False if not an existing folder or already pinned.
bool unpin(const QString& path);
bool movePinned(const QString& path, int newIndex);  ///< Reorders; clamps the index.
QString titleFor(const QString& folderPath);          ///< Standard-folder name or last path component.
QString iconKeyFor(const QString& folderPath);

struct RecentFile {
  QString path;
  QDateTime when;
};
/// Files opened through the Explorer plus the desktop's recently-used list; existing files only, newest first.
QList<RecentFile> recentFiles(int max = 100);
void addRecent(const QString& path);
void clearRecent();
}  // namespace places

/// Where a tab is pointing. Real folders, the special pages, a search result list or the inside of a ZIP archive.
struct Location {
  enum Kind { Path, Home, Gallery, ThisPC, Network, Trash, Recent, Search, Zip };
  Kind kind = Home;
  QString path;       ///< Path: the folder. Search: the folder searched. Zip: the archive file.
  QString inner;      ///< Zip: folder inside the archive, "" or "a/b/".
  QString query;      ///< Search: the text.

  static Location folder(const QString& p) { Location l; l.kind = Path; l.path = p; return l; }
  static Location special(Kind k) { Location l; l.kind = k; return l; }
  static Location zip(const QString& archive, const QString& inner = {}) { Location l; l.kind = Zip; l.path = archive; l.inner = inner; return l; }
  static Location search(const QString& root, const QString& q) { Location l; l.kind = Search; l.path = root; l.query = q; return l; }
  bool operator==(const Location& o) const { return kind == o.kind && path == o.path && inner == o.inner && query == o.query; }
  bool isRealFolder() const { return kind == Path; }
  /// Real directory that "new folder", paste and drops act on; empty where nothing can be created.
  QString writableFolder() const { return kind == Path ? path : QString(); }
  QString title() const;
  QString toString() const;
  static Location fromString(const QString& s);
};

}  // namespace screw::explorer_app
